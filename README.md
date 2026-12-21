# nouveau-gf108

Full open-source OpenGL + experimental Vulkan 1.2 stack for **NVIDIA Fermi GF108** (tested on **GeForce GT 730**, `10de:0f02`, openSUSE Tumbleweed kernel `7.3.8-1-default`), built around:

- [`Twilight0/nouveau-dkms`](https://github.com/Twilight0/nouveau-dkms) — kernel driver with VBIOS-driven Fermi DDR3 memory & core/shader reclocking (`03` / `07` / `0f`: up to `700 / 1400 / 535 MHz`)
- [`Twilight0/nouveau-utils`](https://github.com/Twilight0/nouveau-utils) — `nouveau-dynclockd` automatic frequency governor & `nouveau-ctrl` / `nouveau-tui`
- [`Twilight0/vulkan-nouveau-aliveos`](https://github.com/Twilight0/vulkan-nouveau-aliveos) — experimental NVK + NAK `SM20`/`SM21` Vulkan driver
- [`Twilight0/mesa-aliveos`](https://github.com/Twilight0/mesa-aliveos) — patched Gallium `nvc0` (`NOUVEAU_BATCH_DRAWS=1`) + `zink`

## Added GF108 Fixes (`patches/`)

1. **`0023-nouveau-nvk-fermi-wfi-end-rendering.patch`**
   Emits `NV9097_WAIT_FOR_IDLE` on Fermi (`cls_eng3d < KEPLER_A`) at the start of `nvk_CmdEndRendering2KHR`. Fixes back-to-back dynamic-rendering / `vk_meta_copy_buffer_to_image` state corruption on GF108 that caused `PT_NOT_PRESENT` PGRAPH write faults and zeroed `compute_fp16_tex` readbacks (`vk_smoke` passes 20/20, 0 faults). Tested `FLUSH_PENDING_WRITES` as a lighter alternative; it deterministically failed `vk_smoke` 3/3 with `PT_NOT_PRESENT`.
2. **`0024-nouveau-ws-query-graph-units-after-ctx.patch`**
   Queries `NOUVEAU_GETPARAM_GRAPH_UNITS` *after* `nouveau_ws_context_create()`. On a freshly loaded `nouveau` before any GR context wakes `PGRAPH`, querying beforehand returned `gpc=0, tpc=0`, causing NVK to push `0` to `NV90C0_SET_MAX_SM_COUNT` (`mthd 0758`) and trigger `DATA_ERROR [INVALID_VALUE]`.
3. **`0025-nouveau-nvk-clear-push-dirty.patch`**
   Clears `desc->push_dirty = 0` at the end of `nvk_cmd_buffer_flush_push_descriptors()` (previously never cleared because `u_foreach_bit()` iterates a local copy, causing redundant 1 KiB uploads + `LOAD_CONSTANT_BUFFER` updates on subsequent draws).
4. **`0026-nouveau-nvk-fermi-skip-redundant-select-cb0.patch`**
   Calls `NVK_MME_SELECT_CB0` in `nvk_cmd_flush_gfx_cbufs()` only when `bound_any_cbuf` is true on Fermi instead of unconditionally on every draw.
5. **`0027-nouveau-nvk-fermi-promote-all-ubo-cbufs.patch`**
   Promotes `NVK_CBUF_TYPE_UBO_DESC` to hardware constant banks on Fermi (`cls_eng3d < KEPLER_A`) across graphics stages even when `use_count < 16` (eliminating dependent global-memory pointer chases in small shaders).
6. **`0028-nouveau-nvk-fermi-cpu-set-ubo-desc.patch`**
   Reads static (`!UPDATE_AFTER_BIND_POOL_BIT`) `NVK_DESCRIPTOR_SET_TYPE_SET` UBO descriptors directly from `set->map` on the CPU on Fermi, avoiding indirect pushbuf splits (`nvk_cmd_buffer_push_indirect`) when `0027` promotes them.
7. **`0029-nouveau-nvk-fermi-m2mf-copy-memory.patch`**
   Routes `nvk_CmdCopyMemoryKHR` through `NV9039` M2MF linear DMA (chunked by 64 KiB) on Fermi (`cls_eng3d < KEPLER_A`) instead of `vk_meta_copy_memory` on `NV90C0` compute. Eliminates stale-VRAM (`0xff000000`) `glBufferData(GL_STATIC_DRAW)` readbacks and dropped draws after heavy UBO-promoted draw loops (`10/10` alternating `vk_ubo_bench` → Zink verification runs pass, 0 faults).
8. **`0030-nouveau-nvk-fermi-m2mf-fill-memory.patch`**
   Routes `nvk_CmdFillMemoryKHR` through the existing Fermi `NV9039` M2MF linear-DMA path in `nvk_cmd_fill_memory_ce()` instead of `vk_meta_fill_memory` on `NV90C0` compute (copy/fill edge-case suite passes 18/18 from 1 B / unaligned up to 2 MiB, 0 faults).
9. **`0031-nouveau-nak-sm20-promote-literals-to-cbuf.patch`**
   Enables NAK `c[1]` literal-constant promotion (`0019`) on Fermi (`SM20`/`SM21`) while keeping Kepler (`SM30`/`SM32`) on the old path. Wires `OpFFma`/`OpIMad` `src2` through `copy_alu_src_if_imm_or_cbuf()` in `sm20.rs` (both float and integer/SU `c[1]` silicon tests pass bit-exact on GF108, 0 faults).
10. **`0032-nouveau-nvk-fast-dirty-cbufs-mask.patch`**
   Replaces the `5×16` switch loop in `nvk_cmd_dirty_cbufs_for_descriptors()` with a precomputed `uint16_t set_cbuf_mask[NVK_MAX_SETS]` bitmask in `struct nvk_cbuf_group` (plus fast paths for `VK_SHADER_STAGE_ALL_GRAPHICS` and single-set updates). Drops `nvk_cmd_dirty_cbufs_for_descriptors` from `3.96%` → `1.84%` in `perf` (`200k` sustained draws via Zink+NVK @ `0f`: `560.6k` → `581.1k draws/s` median, peak `587.4k/s`, `+3.7%`).
11. **`0033-nouveau-nvk-fermi-m2mf-fill-64k.patch`**
   Raises the Fermi `nvk_cmd_fill_memory_ce()` pattern buffer from a 4 KiB stack array (`pat[1024]`) + `memcpy` to a direct `nvk_cmd_buffer_upload_alloc()` up to `NVK_CMD_MEM_SIZE` (64 KiB), cutting a 2 MiB fill from `512` → `32` `NV9039` launches, returning early for `size < 4`, and propagating upload errors via `vk_command_buffer_set_error()` (fill edge cases `4 B`–`4 MiB` + `multi_fill_wrap` pass with guards intact; `10×16 MiB` fill: `32.19 ms`, `4.85 GB/s`, 0 faults).
12. **`0034-nouveau-nvk-fermi-invalidate-meta-caches.patch`**
   Invalidates `cmd->state.gfx.fermi_tex`/`fermi_su` at the end of `nvk_meta_end_gfx()` (since meta draws run in `MODE_METHOD_PASSTHROUGH` and shadow RAM replay does not restore `TIC`/`TSC`/`SU` bind tables) and clears `cmd->state.cs.fermi_last_shader`/`fermi_tex`/`fermi_su` after `nvk_meta_end_compute()` restores `save->state` on Fermi (`vk_smoke` + `bench_compute_dispatch` pass, 0 faults).
13. **`0035-nouveau-nvk-fermi-indirect-dispatch-cb0-dirty.patch`**
   Moves `cmd->state.gfx.fermi_cb0_dirty = true` to the end of `nvk_cmd_dispatch_fermi_setup()` so `nvk_CmdDispatchIndirect2KHR()` also flags `CB0` dirty for 3D restoration on Fermi (previously missed when `0007` moved it into `nvk_cmd_dispatch_fermi()` only, leaving `CONSTANT_BUFFER_SELECTOR` pointing at a freed `NV90C0` `CB0` VA). Verified `20/20` `indirect_dispatch -> push_const draw` + `vk_smoke`, `0` faults.
14. **`0036-nouveau-nvk-fast-dirty-cbufs-all-stages.patch`**
   Short-circuits `nvk_cmd_dirty_cbufs_for_descriptors()` for a single descriptor set across all graphics stages by OR-ing the five `set_cbuf_mask[sets_start]` bits directly (covering `push_descriptor_set_with_template` stage masks that include `COMPUTE_BIT`). `perf` drops `nvk_cmd_dirty_cbufs_for_descriptors` from `3.06%` to below `0.8%`; 200k draws at `0f`: `338.18 / 339.28 / 334.85 ms` (`591.4k` draws/s median, peak `597.3k/s` vs pre-`0036` `579.9k/s` median), `0` faults.
15. **`0037-nouveau-nvk-trim-push-descriptor-upload.patch`**
   Tracks `nvk_push_descriptor_set::size` from the layout and uploads only the aligned used size instead of the full push-descriptor buffer. `write_from_template` drops below `0.8%` in `perf` prior to `0038`; 200k draws at `0f`: `338.43 / 333.48 / 331.95 ms` (`599.7k` draws/s median, peak `602.5k/s` vs `nvc0` batched median `618.4k/s`), `0` faults.
16. **`0038-nouveau-nvk-fast-flush-gfx-cbufs.patch`**
   Adds an early return when no graphics cbuf group is dirty, maps shader stages directly to cbuf groups in the meshless case, and deduplicates `SET_CONSTANT_BUFFER_SELECTOR` address/size writes within a single flush call. `perf` drops `nvk_cmd_flush_gfx_cbufs` from `2.77%` to `1.85%`; 7× interleaved 200k draws at `0f` vs `0037`: top-3 avg `329.52 ms` (`606.9k/s`) vs `331.39 ms` (`603.5k/s`), peak `328.79 ms` (`608.3k/s`) vs `330.59 ms` (`605.0k/s`), outlier-trimmed mean `332.76 ms` vs `333.18 ms`, median `335.04 ms` (`596.9k/s`) vs `332.52 ms` (`601.5k/s`) while `nvc0` batched median was `324.45 ms` (`616.4k/s`) and run 6 beat `nvc0` (`328.79` vs `329.66 ms`). All checks (`vk_smoke`, `bench_compute_dispatch`, `gf108_regress`) passed, `0` faults.
17. **`0039-nouveau-nvk-fermi-enable-compression.patch`** *(pairs with `nouveau-dkms` `0051-drm-nouveau-free-vram-comptags-on-dtor.patch`)*
   Lowers `nvkmd_nouveau_pdev.c`'s `.has_compression` gate from `MAXWELL_A` to `FERMI_A` when the kernel advertises `NOUVEAU_GETPARAM_COMPRESSION` (`1`, `128 KiB` pages on GF108). Together with the `nouveau-dkms` `0051` fix (which releases leaked UVMM `memory->tags` in `nvkm_vram_dtor()` so `fb->tags.mm` doesn't exhaust and drop both NVK and `nvc0` to uncompressed), `glmark2-es2-drm` jumped from **`1195` → `1562`** (`+30.7%`, `94.9%` of `nvc0`), `0` faults.
18. **`0040-nouveau-nak-sm20-drop-uniform-crs.patch`**
   Replaces `SYNC`/`BRK`/`CONT` with plain `Op::Bra` when every block referencing the CR target label is uniform (`!divergent`) so `opt_crs` drops the paired `SSY`/`PBK`/`PCNT`, and runs `opt_jump_thread()` when no CR branches remain (`loop.frag`: `58` → `52` instrs, `770` → `748` static cycles). All gates passed, `0` faults.
19. **`0041-nouveau-nvk-no-shader-int16-pre-volta.patch`**
   Disables `shaderInt16` pre-Volta so Zink stops emitting `int16` mediump loop counters that NAK widens to 32-bit and truncates back with `prmt [0x9910]` (`delay=9`) per iteration. `bench_loop2` `mediump` improved from `0.751 / 4.821 ms` → `0.651 / 4.006 ms` (`90.4` → **`74.6 µs/iter`**, vs `nvc0` `72.7 µs/iter`), `0` faults.
20. **`0042-nouveau-nvk-strip-unused-fs-color-outputs.patch`**
   Repurposes `nak_fs_key::pad` as `color_output_mask` (`0` = keep all 8, `sizeof == 4` unchanged) and strips unused non-dual-source `FRAG_RESULT_DATA0..7` stores when `state->rp` attachments are valid (`loop.frag`: `49` → `21` instrs, `40` → `24` GPRs, `omap.target` `0xffffffff` → `0x0000000f`). With `ZINK_DEBUG=noshobj` (now defaulted in `scripts/run-nvk.sh` so Zink supplies `state->rp`), `es2_fragcolor` matches `nvc0` (`0.524 / 3.782 ms` vs `0.519 / 3.777 ms`, **`99.9%`**), `200k` draws peaked at `314.00 ms` (`636.9k/s`), and `glmark2-es2-drm` hit **`1598`** (`97.1%` of `nvc0`), `0` faults.
21. **`0043-nouveau-nak-sm20-32k-reg-file.patch`**
   Fixes `max_warps_per_sm()` (`ir.rs`) and `next_occupancy_cliff()` (`opt_instr_sched_prepass.rs`) to use SM20's real `32,768`-GPR register file (`sm.sm() < 30`) instead of Kepler+'s hardcoded `65,536`. Previously NAK thought `40` GPRs still gave `48` warps/SM on Fermi when it actually dropped occupancy from `40` → `24` warps/SM (`-40%`). Drops `15_RGB` from `40` → `24` GPRs (`3.424` → **`2.399 ms`**, `-29.9%`), lifts `[desktop] blur` `258` → **`299 FPS`** (`+15.9%`), `200k` draws peaked `635.4k/s`, and `glmark2-es2-drm` hit **`1600`**, `0` faults.
22. **`0044-nouveau-nak-hoist-bcsel-fract-fmul.patch`**
   Adds two bit-exact IEEE 754 rules to `nak_nir_algebraic.py` (`is_used_once`-guarded) hoisting `bcsel` out of `x - floor(x)` (`ffract`) and common-factor `fmul`, avoiding evaluating both arms when a branch lowers to select. `cond_5`: `48` → `38` instrs (`451` → `351` static cycles), **`0.415` → `0.308 ms`** (`-25.8%`, beating `nvc0` `0.362 ms`), `[conditionals] 5/0` `1716` → **`1933 FPS`** (`+12.6%`), and `glmark2-es2-drm` hit **`1605`**, `0` faults.
23. **`0045-nouveau-nak-sm20-tex-pipelining.patch`**
   Splits read-only texture ops into `SideEffect::Tex` (reorderable with other `Tex` ops, strictly ordered wrt `SideEffect::Memory` writes/atomics/barriers), raises SM20 texture `estimate_variable_latency` from `32` → `128`, skips inserting Kepler's dead `nop (delay=2)` after texture ops on SM20 (keeping it after `Op::Exit` / `Op::MemBar` — removing `Exit`'s `nop` regressed `[loop] uniform=true` `1599` → `1457`), and encodes `.t` mode (`0x1`) instead of `.p` (`0x2`) in `sm20.rs` when the next instruction is an independent texture op. `[effect2d]` jumped `786 / 339` → **`1004 / 422 FPS`** (`+27.7% / +24.5%`), `[desktop] blur` `301 FPS`, `200k` draws peaked **`313.95 ms` (`637.0k draws/s`)**, quads **`26.28 ms`**, and `glmark2-es2-drm` hit **`1609`** (`97.8%` of `nvc0` `1646`), `0` faults.
24. **`0046-nouveau-nvk-fermi-lower-image-size.patch`**
   Lowers Fermi (`cls_eng3d < KEPLER_A`) `nir_intrinsic_image_deref_size` and `nir_intrinsic_image_deref_samples` directly from `fermi_su` descriptor metadata in `nvk_nir_lower_descriptors.c` (storing `nil_view.array_len << 12` in unused `fermi_su.z_tiling` for non-3D images and setting `array_stride_256B`/`z_tiling` for linear 3D in `nvk_image_view.c`). Fixes a Blender 5.3 startup NAK panic in `vk_backbuffer_blit_gamma22_compute` where `image_deref_size` fell through to bindless `OpTxq` (`assert!(e.sm.sm() >= 30)` at `sm20.rs:1924`). Passed `gf108-try.sh --no-bench` (`vk_smoke`, `bench_compute_dispatch`, `gf108_regress`, `0` faults).
25. **`0047-nouveau-nak-sm20-sph-does-load-or-store.patch`**
   Sets `SPHV3_T1_DOES_LOAD_OR_STORE` (bit 26 of `HDR0`) in `nak/sph.rs` when `(sm.is_fermi() || sm.is_kepler()) && slm_size > 0` (previously Kepler-only; matches `nvc0_program.c:718-723`). Fixes `ILLEGAL_SPH_INSTR_COMBO` traps triggered by Blender 5.3 UI shaders using local memory (`gpu_shader_text_fragment` `SLM=68`, `gpu_shader_2D_widget_base_vertex` `SLM=32`). Passed `gf108-try.sh --no-bench` (`vk_smoke`, `bench_compute_dispatch`, `gf108_regress`, `0` faults).

## Measured Performance (`GeForce GT 730` GF108 @ `0f`: `699 / 1399 / 535 MHz`)

| Driver | 5,000 small draws (`10x500`) | 200 blended quads (`512x512`) |
| :--- | :---: | :---: |
| `NVIDIA 390.157` (proprietary, no Vulkan) | `7.28 ms` (`687,146 draws/s`) | `21.62 ms` (`9,251 quads/s`) |
| `nvc0` + `NOUVEAU_BATCH_DRAWS=1` (`mesa-aliveos`) | `8.18 ms` (`611,320 draws/s`, **89%**) | `26.44 ms` (`7,564 quads/s`, **82%**) |
| `Zink` + patched `NVK GF108` (`0023`–`0030`) | `11.21 ms` (`446,026 draws/s`, **65%**) | `26.45 ms` (`7,561 quads/s`, **82%**) |
| `Zink` + patched `NVK GF108` (`0023`–`0024` baseline) | `17.54 ms` (`285,000 draws/s`, 41%) | `26.50 ms` (`7,547 quads/s`, **82%**) |
| `nvc0` (default, no batching) | `26.47 ms` (`188,876 draws/s`, 27%) | `27.26 ms` (`7,336 quads/s`, 79%) |

### 200k Sustained Small-Draw Progression (`GeForce GT 730` GF108 @ `0f`)

| Patch | Measurement | ms | draws/s | Peak |
| :--- | :--- | ---: | ---: | ---: |
| `0031` baseline | 3-run median | `356.76` | `560.6k` | — |
| `0032` | 3-run median | `344.17` | `581.1k` | `587.4k/s` |
| `0036` | 3-run median | `338.18` | `591.4k` | `597.3k/s` |
| `0037` | 3-run median | `333.48` | `599.7k` | `602.5k/s` |
| `0037` | 7× interleaved median | `332.52` | `601.5k` | `605.0k/s` |
| `0038` | 7× interleaved top-3 avg | `329.52` | `606.9k` | `608.3k/s` |
| `0038` | 7× interleaved median | `335.04` | `596.9k` | `608.3k/s` |
| `nvc0` + `NOUVEAU_BATCH_DRAWS=1` | reference median | — | `~616–618k` | — |

### Native Vulkan UBO Microbenchmark (`GeForce GT 730` GF108 @ `0f`, 5,000 draws)

| Case | Upstream `0022` | `0027` only | `0027` + `0028` + `0029` | Speedup |
| :--- | :---: | :---: | :---: | :---: |
| `SET_1_load_rotating` | `8.75 ms` | `11.41 ms` | `7.33 ms` (`681,796/s`) | **1.19×** |
| `SET_16_load_rotating` | `24.25 ms` | `11.80 ms` | `9.36 ms` (`534,090/s`) | **2.59×** |
| `PUSH_1_load_rotating` | `8.69 ms` | `6.88 ms` | `7.25 ms` (`689,770/s`) | **1.20×** |
| `PUSH_16_load_rotating` | `24.28 ms` | `9.15 ms` | `9.51 ms` (`525,896/s`) | **2.55×** |
| `SET_1_load_static` | `6.16 ms` | `6.00 ms` | `6.16 ms` (`812,252/s`) | **1.00×** |

### Real-World Validation: `glmark2-es2-drm` (`1024×768` @ `0f`, `duration=2`)

All **33/33 scenes passed** on `Zink+NVK` with **`0` new `dmesg` faults**. After enabling Fermi compression (`0039` + `nouveau-dkms` `0051`), loop/MRT fixes (`0040`–`0042` + `ZINK_DEBUG=noshobj`), and SM20 reg-file/branch-hoist/TEX-pipelining fixes (`0043`–`0045`), the overall score climbed from **`1195` (`72.6%`) → `1562` (`94.9%`) → `1598` (`97.1%`) → `1609` (`97.8%`)** vs `nvc0` batched (`NOUVEAU_BATCH_DRAWS=1`) **`1646`**:

| Scene | `Zink+NVK` `0038` | `Zink+NVK` `0039`–`0042` + `noshobj` | `Zink+NVK` `0039`–`0045` + `noshobj` | `nvc0` batched | % of `nvc0` |
| :--- | :---: | :---: | :---: | :---: | :---: |
| `[build]` use-vbo=false / true | `1964 / 2099` | `2646 / 2973` | **`2634 / 2971`** | `2315 / 2804` | **114% / 106%** |
| `[texture]` nearest / linear / mipmap | `1383 / 1371 / 1410` | `1907 / 1883 / 2146` | **`1907 / 1880 / 2146`** | `2114 / 2079 / 2189` | `90% / 90% / 98%` |
| `[shading]` gouraud / blinn / phong / cel | `1619 / 1610 / 1585 / 1591` | `2072 / 2063 / 1989 / 2018` | **`2071 / 2063 / 1986 / 2017`** | `1961 / 1961 / 1951 / 1931` | **102–106%** |
| `[bump]` high-poly / normals / height | `1265 / 1791 / 1544` | `1486 / 2428 / 1993` | **`1485 / 2439 / 1991`** | `1285 / 2768 / 2369` | **116%** / `88% / 84%` |
| `[effect2d]` 3×3 / 5×5 kernel | `668 / 316` | `785 / 339` | **`1004 / 422`** | `1052 / 533` | **`95.4%` / `79.2%`** |
| `[pulsar]` default | `1221` | `1878` | `1866` | `1876` | **99.5%** |
| `[desktop]` blur / shadow | `240 / 469` | `258 / 467` | **`301 / 467`** | `347 / 567` | **`86.7%`** / `82%` |
| `[buffer]` map / subdata (non-interleaved) | `1156 / 1159` | `1206 / 1209` | **`1231 / 1193`** | `1077 / 1106` | **114% / 108%** |
| `[buffer]` map (interleaved) | `1149` | `1373` | **`1373`** | `1256` | **109%** |
| `[ideas]` | `1397` | `1741` | `1580` | `1825` | `86.6%` |
| `[jellyfish]` | `597` | `730` | **`733`** | `662` | **110.7%** |
| `[terrain]` | `67` | `79` | **`81`** | `85` | **`95.3%`** |
| `[shadow]` | `627` | `1296` | **`1295`** | `1295` | **100.0%** |
| `[refract]` | `112` | `122` | `122` | `134` | `91.0%` |
| `[conditionals]` (0/0, 5/0, 0/5) | `1491 / 1414 / 1492` | `2194 / 1714 / 2192` | **`2192 / 1930 / 2193`** | `2200 / 2078 / 2200` | **99.6% / `92.9%` / 99.7%** |
| `[function]` low / medium | `1492 / 1398` | `2104 / 1692` | `2104 / 1689` | `2179 / 1964` | `96.6% / 86.0%` |
| `[loop]` false / uniform=false / **uniform=true** | `1492 / 1493 /` **`813`** | `2099 / 2100 /` **`1598`** | `2098 / 2099 /` **`1598`** | `2185 / 2186 /` **`1833`** | `96% / 96% /` **`87.2%`** |
| **Overall Score** | **`1195`** | **`1598`** | **`1609`** | **`1646`** | **`97.8%`** |

### Real-World Bugs Found & Resolved
1. **`glmark2-drm` (Desktop GL) crash was a Mesa version mismatch** (system Mesa `26.2.8` Zink talking to built `26.3.2` NVK); with matched build-tree libs it passes **33/33** scenes (score matched ES2).
2. **`vulkaninfo --summary` `ERROR_OUT_OF_HOST_MEMORY` is headless/DRM-master, not NVK:** render nodes (`/dev/dri/renderD129` and Intel `renderD128`) return `EACCES` on `drmModeGetResources()`, which Mesa `wsi_common_display.c` maps to `VK_ERROR_OUT_OF_HOST_MEMORY`.
3. **`glmark2-es2-drm --validate --off-screen` segfaults at `0x0` on both `nvc0` and `Zink+NVK`** (bug in `glmark2-2023.01` DRM validate mode).
4. **`glmark2-es2-drm` intermittently segfaults at `0x87185` on startup** when launched immediately after `echo on > status` because it does not null-check `drmModeGetCrtc()`; pass `--winsys-options drm-device=/dev/dri/cardX` and wait `sleep 1.5` after forcing the connector on.
5. **`nouveau-dkms` UVMM comptag leak (`0051`):** `nvkm_uvmm_mthd_raw_map()` set `.no_comp = false` on a stack-local `struct nvkm_vma` and dropped `vma.tags` without `nvkm_memory_tags_put()`, exhausting `fb->tags.mm` for both NVK and `nvc0`. Fixed in `nouveau-dkms` `patches/0051-drm-nouveau-free-vram-comptags-on-dtor.patch` (`nvkm_vram_dtor()`).

## Testing Methodology (Headless GF108)

- **DRM nodes:** `/dev/dri/renderD129` (`card2`) is GF108 (`10de:0f02`, `nouveau`); `/dev/dri/renderD128` (`card1`) is Intel Haswell (`8086:0412`, `i915`). Always select GF108 explicitly.
- **Why `Xvfb` doesn't work for hardware GL:** `Xvfb` lacks `DRI3`, so GLX/EGL (`glmark2`, `glmark2-es2`, `glxinfo`) fail with `DRI3 not available` / `failed to create dri2 screen` on both `Zink+NVK` and `nvc0`.
- **Headless `glmark2-es2-drm` / `glmark2-drm` recipe:**
  `glmark2-drm` requires a connected DRM connector even with `--off-screen`. On a headless machine, temporarily force the GF108 HDMI connector `on`, pin P-state `0f`, run with a `timeout`, check the `dmesg` fault delta, and **always restore both in a `trap EXIT` handler**:
  ```bash
  # Always run via bash -s (avoid pkill -f matching its own SSH shell line)
  restore() {
    sudo sh -c 'echo detect > /sys/class/drm/card2-HDMI-A-2/status' >/dev/null 2>&1 || true
    sudo nouveau-ctrl set auto >/dev/null 2>&1 || true
  }
  trap restore EXIT

  sudo sh -c 'echo on > /sys/class/drm/card2-HDMI-A-2/status'
  sudo nouveau-ctrl set 0f >/dev/null
  sleep 1.5
  MARK=$(sudo dmesg | wc -l)

  VK_ENV="VK_DRIVER_FILES=$HOME/playground/nvk-fermi-build/nouveau_icd_abs.json"
  ZINK_BASE="$VK_ENV MESA_LOADER_DRIVER_OVERRIDE=zink LD_LIBRARY_PATH=$HOME/playground/mesa-aliveos-build/install/lib64 LIBGL_DRIVERS_PATH=$HOME/playground/mesa-aliveos-build/install/lib64/dri"
  NVC0_BASE="MESA_LOADER_DRIVER_OVERRIDE=nouveau NOUVEAU_BATCH_DRAWS=1 LD_LIBRARY_PATH=$HOME/playground/mesa-aliveos-build/install/lib64 LIBGL_DRIVERS_PATH=$HOME/playground/mesa-aliveos-build/install/lib64/dri"

  timeout 240 env $ZINK_BASE glmark2-es2-drm --winsys-options drm-device=/dev/dri/card2 --off-screen -b :duration=2
  timeout 240 env $NVC0_BASE glmark2-es2-drm --winsys-options drm-device=/dev/dri/card2 --off-screen -b :duration=2

  sudo dmesg | tail -n +$((MARK + 1)) | grep -iE 'nouveau|pgraph|illegal|data_error|pt_not_present|page_not_present|fault|segfault|trap' | grep -viE 'NVRM:|DDR3:' || echo "dmesg: 0 new fault lines"
  ```
- **Driver patch gate:** `./scripts/gf108-try.sh --patch patches/<file.patch> [--perf]` (dry-run, compile/install, `vk_smoke`, `bench_compute_dispatch`, `gf108_regress`, `3×200k` Zink+NVK vs `nvc0` batched @ `0f`, `dmesg` delta, auto-revert on failure).
- **Important gotcha:** verify `GL_RENDERER` in stdout (`zink Vulkan 1.2(GeForce GT 730 (NVK GF108) (MESA_NVK))` vs `NVC1`) so runs never silently fall back to `i915`/`llvmpipe`. Avoid `glmark2-es2-drm --validate` until the `glmark2-2023.01` `0x0` segfault is bypassed.

## Layout

- `patches/` — GF108 NVK/NAK/winsys patches (`0023`–`0047`), `patches/dkms/` (`0051` comptag leak fix mirror), and `scripts/` benchmark/regression tooling (`gf108-try.sh`, `gf108_regress.c`, `nv-mthd.py`, `watch-agent.sh`, `bench-perf.sh`)
- `configs/modprobe.d/` — openSUSE overrides enabling `nouveau` + `NvFermiMemReclock=true` while keeping `nvidia` blacklisted
- `scripts/install-kernel.sh` — installs `nouveau-dkms`, `nouveau-utils`, `modprobe.d` configs, and enables `nouveau-dynclockd.service`
- `scripts/build-nvk.sh` — builds isolated `libvulkan_nouveau.so` (`install/nvk/nouveau_icd_abs.json`)
- `scripts/build-mesa.sh` — builds isolated Gallium `nouveau` + `zink` (`install/mesa/`)
- `scripts/run-nvk.sh` / `scripts/run-gl.sh` — wrapper scripts without touching system Mesa
