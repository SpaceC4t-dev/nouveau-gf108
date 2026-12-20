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

## Layout

- `patches/` — GF108 NVK/winsys patches (`0023`–`0038`) and `scripts/` benchmark/regression tooling (`gf108-try.sh`, `gf108_regress.c`, `nv-mthd.py`, `watch-agent.sh`, `bench-perf.sh`)
- `configs/modprobe.d/` — openSUSE overrides enabling `nouveau` + `NvFermiMemReclock=true` while keeping `nvidia` blacklisted
- `scripts/install-kernel.sh` — installs `nouveau-dkms`, `nouveau-utils`, `modprobe.d` configs, and enables `nouveau-dynclockd.service`
- `scripts/build-nvk.sh` — builds isolated `libvulkan_nouveau.so` (`install/nvk/nouveau_icd_abs.json`)
- `scripts/build-mesa.sh` — builds isolated Gallium `nouveau` + `zink` (`install/mesa/`)
- `scripts/run-nvk.sh` / `scripts/run-gl.sh` — wrapper scripts without touching system Mesa
