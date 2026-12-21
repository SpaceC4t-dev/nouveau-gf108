# GF108 TODO & Agent Handoff

## Current Baseline (`main` @ `f5d655e` + expanded `gf108_regress`)
- **Hardware:** NVIDIA Fermi **GF108** (`GeForce GT 730`, `10de:0f02`) on remote host `ssh gf108` (`user@192.168.1.104`, passwordless key auth via `~/.ssh/config`).
- **DRM nodes:** `/dev/dri/renderD129` = GF108 (`10de:0f02`, `nouveau`); `/dev/dri/renderD128` = Intel Haswell (`8086:0412`, `i915`).
- **Remote paths:**
  - `~/playground/nvk-fermi-build/mesa-26.3.2/` — **patched through `0047`** (`build/`, `install/`, `nouveau_icd_abs.json`). System-wide `/usr/local/lib64/libvulkan_nouveau.so` is still an older `Dec 15` build — always pass `VK_DRIVER_FILES=~/playground/nvk-fermi-build/nouveau_icd_abs.json`. Local `work/nvk/mesa-26.3.2/` (if present) is unpatched vanilla Mesa `26.3.2` — always diff against remote.
  - `~/playground/mesa-aliveos-build/install/` — Gallium `nvc0` (`NOUVEAU_BATCH_DRAWS=1`) + `zink`.
  - `~/playground/vulkan-nouveau-aliveos/testing/` — `vk_smoke`, `bench_compute_dispatch`.
  - `~/playground/nouveau-gf108/` — synced to `origin/main` (was previously stale at `45c91dd`).
- **Verified performance (`200k` small draws @ P-state `0f`, `699/1399/535 MHz`):**
  - `Zink+NVK` (`0038`): `329.52 ms` top-3 avg (**`606.9k draws/s`**), peak `328.79 ms` (**`608.3k/s`**), median `335.04 ms` (`596.9k/s`).
  - `nvc0` batched (`NOUVEAU_BATCH_DRAWS=1`): `~616–618k draws/s` median.
  - All gates green: `vk_smoke`, `bench_compute_dispatch`, `gf108_regress`, `0` new `dmesg` faults.
- **Note:** `patches/experiments/0023-fermi-flush-pending-writes.patch` is intentionally untracked.

## Environment & Safety Rules
- **Single GPU lock:** never run concurrent GPU tests on `gf108`.
- **Verification gate:** `./scripts/gf108-try.sh --patch patches/<file.patch> [--perf]` (runs dry-run, compile/install, `vk_smoke`, `bench_compute_dispatch`, `gf108_regress`, `3x200k` bench, `dmesg` delta, auto-reverts on failure).
- **Register lookup:** `./scripts/nv-mthd.py` (queries `cl{9097,a097,90c0,a0c0,9039,90b5}.h`).
- **Installed on `gf108`:** KDE Plasma 6 Wayland (`kde_plasma`, **no SDDM**: `multi-user.target` + `getty@tty1` autologin via `/etc/systemd/system/getty@tty1.service.d/autologin.conf` + `~/.profile` `exec /usr/bin/startplasma-wayland` on `XDG_VTNR=1`), real display connected on `card2-DVI-I-1` (`1920x1080`), Deskflow `1.27.0` client (`~/.config/Deskflow/Deskflow.conf` → Windows server `192.168.1.108:24800`, screen name `localhost.localdomain`, `firewalld` inactive), Steam + `Mesa-dri-nouveau-32bit` + `libdrm_nouveau2-32bit`, Blender `5.3` (`/usr/bin/blender-5.3`), `glmark2`, `glmark2-es2`, `glxgears`, `vkcube`, `vulkaninfo`, `ffmpeg`, `spectacle`, `Xvfb`, `python3`. (Also fixed `/etc/X11/xorg.conf.d/90-modeset.conf` by adding missing `Identifier "modesetting"`.)
- **Steam / Proton notes (32-bit DX9):**
  - Proton Experimental ships DXVK `v3.2.1` (requires Vulkan 1.3); both Haswell (`HD 4600`) and GF108 NVK are Vulkan 1.2, and no 32-bit NVK is built/installed yet.
  - Installed `Mesa-dri-nouveau-32bit` + `libdrm_nouveau2-32bit` so `PROTON_USE_WINED3D=1 %command%` renders on GF108 `NVC1` OpenGL (`Crash Time II` / `BurningWheels.exe` initializes cleanly with `0` D3D/dmesg faults).
  - For DXVK on Vulkan 1.2, use `Proton 7.0` (`DXVK 1.10.3`) or `Proton-Sarek` (plus a 32-bit NVK build if targeting GF108 instead of Intel Haswell).
- **Stale build artifact gotcha (resolved):** `build/src/nouveau/vulkan/libnvk.a.p/nvk_cmd_draw.c.o` had gone stale and emitted invalid `0x100` to `0x10fc`/`0x1290` (`DATA_ERROR [INVALID_BITFIELD]` on every queue init). `touch nvk_cmd_draw.c && meson compile && meson install` restored `0x10` (`10fc_100=0, 1290_100=0`).
- **Common env vars on `gf108`:**
  - `VK_ENV="VK_DRIVER_FILES=$HOME/playground/nvk-fermi-build/nouveau_icd_abs.json"`
  - `ZINK_BASE="$VK_ENV MESA_LOADER_DRIVER_OVERRIDE=zink LD_LIBRARY_PATH=$HOME/playground/mesa-aliveos-build/install/lib64 LIBGL_DRIVERS_PATH=$HOME/playground/mesa-aliveos-build/install/lib64/dri"`
    - X11/`Xvfb`: `DISPLAY=:99 $ZINK_BASE`
    - Headless ES2: `EGL_PLATFORM=surfaceless $ZINK_BASE`
  - `NVC0_BASE="MESA_LOADER_DRIVER_OVERRIDE=nouveau NOUVEAU_BATCH_DRAWS=1 DRI_PRIME=pci-0000_01_00_0 LD_LIBRARY_PATH=$HOME/playground/mesa-aliveos-build/install/lib64 LIBGL_DRIVERS_PATH=$HOME/playground/mesa-aliveos-build/install/lib64/dri"`
- **Cleanup:** always kill temporary `Xvfb` with `pkill -f '[X]vfb :99'` and restore P-state with `sudo nouveau-ctrl set auto` (`sudo` requires a password; pass via `GF108_PASS` env var when scripting).
- **Keep the reclocking daemon running while measuring:** with `sudo nouveau-ctrl daemon stop` the `set 0f` pin is not enforced and scenes get much slower (`[effect2d]` `1.141 ms` → `2.252 ms`). If glmark2 starts segfaulting at `0x0` with **zero** scenes printed (crash at the first submission), restart it: `sudo nouveau-ctrl daemon start`.
- **Debugging rule:** always print stdout + stderr (`2>&1`) when diagnosing failures; never loop retrying the same failing command with new temp filenames.
- **Shader-codegen dumps:** `NAK_DEBUG=print` prints NIR + NAK IR (per opt pass) + compile stats (`Instruction count`, `Static cycle count`, GPRs/spills) per stage to stderr; full text — redirect stderr to a file and slice by `NIR for …` / `NAK IR` / `Stage:` line numbers (glmark2 stdout must stay un-buffered or a segfault discards it: use `stdbuf -oL`).
- **glmark2-2023.01 crash rules (verified, both drivers):** a single `-b "scene:opt=val"` runs fine; **two `-b` entries where any one carries options segfault at `0x0`** (`-b clear -b "clear:duration=1"`, `-b clear -b "texture:use-vbo=true"`, either order — rc=`139`, crash before any banner/scene output). Two option-free entries (`-b clear -b texture`) and the global form `-b :duration=1` are fine. So a warm-up and an option-carrying scene cannot coexist in one process: option-run numbers below are cold-start contaminated, treat them as ballpark.
- **glmark2 measurement method:** use `--data-path /usr/share/glmark2`; run one process per variant (`--data-path` is global, last one wins); pass scene options as separate tokens (`-b "scene:opt=val"`); scene option names come from `--list-scenes` (e.g. `effect2d:kernel=<matrix>`, not `kernels=5x5`). `--results fps:cpu` reports only `clock()` CPU time, so time blocked inside a kernel ioctl does NOT show up in `User/System`/`CpuBusy` — use `strace -e trace=ioctl` to count blocking ioctls per frame.
- **Do NOT retry:** cross-draw `cbuf` `(addr, size)` caching or skipping `SELECT_CB0` on Zink (failed `vk_smoke` with `PAGE_NOT_PRESENT` at `0x0` and slowed draws).

---

## Priority Tasks

### 1. ~~Triage `VK_KHR_display` `ERROR_OUT_OF_HOST_MEMORY`~~ RESOLVED: not an NVK/GF108 bug
`vulkaninfo --summary` under `$VK_ENV` exits `1` with **zero** output (the display-surface error aborts the tool).
Root cause: NVK passes its render-node fd (`/dev/dri/renderD129`) to `wsi_display`, and `wsi_get_connectors()`
(`src/vulkan/wsi/wsi_common_display.c:894`) maps *any* `drmModeGetResources()` failure to `VK_ERROR_OUT_OF_HOST_MEMORY`.
Direct libdrm probe on `gf108` (ctypes, `use_errno=True`):
```text
/dev/dri/renderD129  drmModeGetResources = NULL   errno=13 (EACCES)   ← render node cannot be DRM master
/dev/dri/card2       drmModeGetResources = ok
/dev/dri/renderD128  drmModeGetResources = NULL   errno=13 (EACCES)   ← Intel behaves the same
```
`gf108` runs headless (no X/Wayland compositor), so no process holds DRM master; render nodes cannot acquire it
(`drmSetMaster` would fail). Driver-independent Mesa/headless limitation — presentation is unaffected (headless WSI;
the `No DRI3 support` line is unrelated noise).
Optional upstream one-liner if ever wanted: return `VK_SUCCESS` with `*pPropertyCount = 0` instead of
`VK_ERROR_OUT_OF_HOST_MEMORY` when the fd is not DRM master, so `vulkaninfo` degrades instead of aborting. Not
GF108-specific, so it belongs upstream, not in `patches/`.

### 2. Investigate Real-World `glmark2-es2-drm` Perf Gaps & Desktop GL Crash (DONE: `1195` → `1609`, `97.8%` of `nvc0`)
- **Corrected earlier `SYNCOBJ_TIMELINE_WAIT` hypothesis:** gdb backtrace shows `glmark2-es2-drm --off-screen` itself calls `eglClientWaitSync(..., EGL_FOREVER_KHR)` at the end of every frame (`dri2_client_wait_sync` → `fence_finish` → `zink_fence_finish` → `zink_screen_timeline_wait`). It is **not** a mid-frame Zink stall.
- **Root cause #1 — Fermi compression disabled in NVK (`0039`):**
  - A/B on `nvc0` (`NVC0_NO_COMPRESSION=1` vs default, P-state `0f`):
    - `[clear]`: `0.234 ms` (`4270 FPS`) compressed vs `0.358 ms` (`2791 FPS`) uncompressed (vs `Zink+NVK 0038`: `0.361 ms` / `2772 FPS`).
    - `[texture]`: `0.452 ms` (`2214 FPS`) compressed vs `0.660 ms` (`1516 FPS`) uncompressed (vs `Zink+NVK 0038`: `0.700 ms` / `1429 FPS`).
    - `[shadow]`: `0.780 ms` (`1283 FPS`) compressed vs `1.586 ms` (`631 FPS`) uncompressed (vs `Zink+NVK 0038`: `1.614 ms` / `620 FPS`).
  - `nouveau-dkms` already returns `NOUVEAU_GETPARAM_COMPRESSION = 1` and `NOUVEAU_GETPARAM_COMP_PAGE_SHIFT = 17` (`128 KiB`) on GF108, **but** `nvkmd_nouveau_pdev.c:106-107` gated `.has_compression` on `ws_dev->info.cls_eng3d >= MAXWELL_A`.
  - **Patch `0039`** (`patches/0039-nouveau-nvk-fermi-enable-compression.patch`) lowers that guard to `FERMI_A`. All gates passed (`vk_smoke`, `bench_compute_dispatch`, `gf108_regress`, `200k` draws `592–604k/s`, `200` fullscreen blended quads `26.24 ms` vs `nvc0` `26.32 ms`, `0` new `dmesg` faults).
- **Root cause #2 — `nouveau-dkms` comptag leak on compressed `UVMM` maps (`dkms 0051`, FIXED):**
  - `/usr/src/nouveau-dkms-3.1.1/nvkm/subdev/mmu/uvmm.c:406` sets `.no_comp = false` on a **stack-local** `struct nvkm_vma vma` and calls `nvkm_memory_map()` (line 430); `vma.tags` was dropped without `nvkm_memory_tags_put()`, exhausting `fb->tags.mm` so **both `NVK` and `nvc0`** silently fell back to uncompressed.
  - **Fix applied on `gf108`:** `~/playground/nouveau-dkms/patches/0051-drm-nouveau-free-vram-comptags-on-dtor.patch` (added to `patches/series`, built/signed/installed via DKMS, reloaded live) releases any remaining `memory->tags` in `nvkm_vram_dtor()` (`nvkm/subdev/fb/ram.c`).
- **Root cause #3 — Uniform loop CR ops, `int16` counter `prmt`, and ES2 8-MRT broadcast (`0040`–`0042`, FIXED):**
  - **`0040`** (`patches/0040-nouveau-nak-sm20-drop-uniform-crs.patch`): drops `PBK`/`PCNT`/`SSY`/`BRK`/`CONT`/`SYNC` on uniform (`!divergent`) control flow and runs `opt_jump_thread()` when no CR branches remain (`58` → `52` instrs, `770` → `748` static cycles).
  - **`0041`** (`patches/0041-nouveau-nvk-no-shader-int16-pre-volta.patch`): disables `shaderInt16` pre-Volta so Zink stops emitting `int16` loop counters that NAK truncates with `prmt [0x9910]` (`delay=9`) per iteration. `bench_loop2` `mediump`: `0.751 / 4.821 ms` → **`0.651 / 4.006 ms`** (`90.4` → **`74.6 µs/iter`**, vs `nvc0` `72.7 µs/iter`).
  - **`0042`** (`patches/0042-nouveau-nvk-strip-unused-fs-color-outputs.patch`): repurposes `nak_fs_key::pad` as `color_output_mask` and strips unused non-dual-source `FRAG_RESULT_DATA0..7` stores when `state->rp` attachments are valid (`40` → `24` GPRs, `49` → `21` instrs, `omap.target` `0xffffffff` → `0x0000000f`). `bench_mrt` `es2_fragcolor` (with `ZINK_DEBUG=noshobj`): **`0.524 / 3.782 ms`** vs `nvc0` **`0.519 / 3.777 ms`** (`99.9%`!).
  - **Note on `EXT_shader_object`:** `0042` requires `state->rp != NULL`, which Zink bypasses when `VK_EXT_shader_object` is used (set `ZINK_DEBUG=noshobj` — `200k` draws even peaked at `314.00 ms` / `636.9k/s`). Hiding `EXT_shader_object` in NVK (`0043`, rejected) breaks `vk_smoke.c:3833` which unconditionally requests it; prefer a Zink-side toggle or updating `vk_smoke.c` to check extension support first.
- **Verified full 33-scene `glmark2-es2-drm --off-screen` (`1024×768` @ `0f`, `duration=2`):**
  - `0039` + `dkms 0051` (default): **`1562`** (`+30.7%` vs `1195`, `94.9%` of `nvc0` `1646`, `0` faults). Post-suite leak check stayed full compressed speed on both drivers.
  - **`0039`–`0045` + `dkms 0051` + `ZINK_DEBUG=noshobj`: `1609`** (`+34.6%` vs `1195`, **`97.8%`** of `nvc0` `1646`, `0` faults).
    - **`0043`** (`32,768` SM20 reg file in `max_warps_per_sm` / `next_occupancy_cliff`): drops `15_RGB` `40` → `24` GPRs (`3.424` → `2.399 ms`, `-29.9%`), lifts `[desktop] blur` `258` → **`299`**, score `1600`.
    - **`0044`** (hoist `bcsel` out of `ffract` and common-factor `fmul` in `nak_nir_algebraic.py`): `cond_5` `48` → `38` instrs (`0.415` → `0.308 ms`, beats `nvc0` `0.362 ms`), lifts `[conditionals] 5/0` `1716` → **`1933`**, score `1605`.
    - **`0045`** (`SideEffect::Tex`, SM20 tex `estimate_variable_latency = 128`, skip dead `nop` after tex ops on SM20 while keeping `nop` after `Op::Exit`/`MemBar`, emit `.t` `0x1` on independent adjacent tex ops): lifts `[effect2d]` `786 / 339` → **`1004 / 422`** (`+27.7% / +24.5%`), `[desktop] blur` **`301`**, `200k` draws peaked **`313.95 ms` (`637.0k draws/s`)**, quads **`26.28 ms`**, score **`1609`** (`0` faults).
    - Note: skipping `nop` after `Op::Exit` on SM20 regressed `[loop] uniform=true` `1599` → `1457` in `glmark2` (and tested identical to `0.001 ms` on settled surfaceless microbenches `tex_1`, `e2d_3x3`, `e2d_5x3`, `blur_11`, `loop_5`, `cond_5`) — intentionally kept out of `0045`. Bottom-up `Tex`-deferral in `opt_instr_sched_prepass.rs` (`0046` experiment) regressed `e2d_3x3` (`0.548` → `0.790 ms`) and was reverted.
    - `scripts/run-nvk.sh` now defaults `ZINK_DEBUG="${ZINK_DEBUG:-noshobj}"` so `0042` engages automatically under Zink without hiding `VK_EXT_shader_object` from `vk_smoke.c`.
    - `patches/dkms/0051-drm-nouveau-free-vram-comptags-on-dtor.patch` mirrors the live `nouveau-dkms` fix (`218bb00` on `gf108`).
    - Remaining minor gaps vs `nvc0`: `[effect2d] 5×5` (`422` vs `533`), `[desktop] blur` (`301` vs `347`), `[desktop] shadow` (`467` vs `567`), `[ideas]` (`1580` vs `1825`), `[function] medium` (`1689` vs `1964`), `[loop] uniform=true` (`1598` vs `1833`).
  - Headless DRM note: pass `--winsys-options drm-device=/dev/dri/cardX` (device minor may change after `modprobe` reload) and wait `sleep 1.5` after `echo on > status` + `nouveau-ctrl set 0f` to avoid `glmark2-2023.01` dereferencing a NULL `drmModeGetCrtc()` at `0x87185`.
- **Previous baseline (`0038`, uncompressed, for reference):** Full `glmark2-es2-drm --off-screen` (`1024×768` @ `0f`, `duration=2`) passed **33/33 scenes** (`1195` vs `nvc0` batched `1646` = `72.6%`). See `README.md` for full table & headless DRM methodology.
- **Top real-world gaps — attributed (`--data-path /usr/share/glmark2`, warm-up `-b clear` first, P-state `0f`, `--results fps:cpu`):** all GPU-side; CPU per-frame time is `0.09–0.32 ms` and `CpuBusy` `3–13%` on both drivers, so Zink/NVK descriptor + state upload is **not** the cause.

  | scene | Zink+NVK frame | nvc0 frame | delta above `[clear]` | ratio of scene work |
  |---|---|---|---|---|
  | `[clear]` | `0.361 ms` | `0.234 ms` | — | `1.54×` (fixed per-frame cost) |
  | `[texture]` | `0.713 ms` | `0.467 ms` | `+0.119 vs +0.233` | `1.51×` |
  | `[shadow]` | `1.617 ms` | `0.786 ms` | `+0.607 vs +0.463` | `2.31×` |
  | `[shadow]` texture-free fragment | `1.431 ms` | `0.697 ms` | `+0.607 vs +0.463` | `2.30×` |
  | `[shadow]` one shadowmap fetch | `1.613 ms` | `0.785 ms` | same as above | branch costs **0**; the fetch costs `+0.186` vs nvc0 `+0.089` |
  | `[effect2d]` identity kernel (9 taps) | `1.141 ms` | `0.672 ms` | identical to a single tap | tap count costs **0** on both |
  | `[effect2d]` real 5×5 kernel | `5.647 ms` | `2.956 ms` | `+5.286 vs +2.722` | `1.94×` |

  Findings:
  - Frame times are **resolution-independent**: `512x384` gives byte-identical results to `1024x768` for `[clear]`, `[texture]`, `[shadow]`. These scenes are not fill-rate bound — the cost is per-frame command/pass processing.
  - `shadow:use-vbo=true` changes nothing (`1.617` / `0.786`), so per-frame vertex upload is not the cause.
  - The fragment shader itself is nearly irrelevant in `[shadow]`: removing the conditional costs nothing, and the shadowmap fetch is a small share. The `[shadow]` gap is the offscreen pass (FBO render + reuse as sampler), `~2.3×`.
  - `strace -e trace=ioctl` over `duration=5`: Zink+NVK does exactly **1 `DRM_IOCTL_SYNCOBJ_TIMELINE_WAIT` per frame** in `[clear]`, `[texture]` and `[shadow]` (27578 / 20808 / 16904 waits vs ~27.6k / 20.8k / 16.9k frames) — a blocking frame-end sync, ~`0.13 ms`, which alone accounts for the `[clear]` gap. Source sites (`src/gallium/drivers/zink`): `zink_screen_timeline_wait()` called from `zink_fence.c:216` (`zink_fence_flush`), `zink_context.c:4114` (`stall()`), `zink_context.c:4717` (`zink_wait_on_batch`), `4732` (`zink_check_batch_completion`, timeout 0).
  - nvc0 instead issues `51536 GEM_PUSHBUF` + `33605 GEM_NEW`/`GEM_CLOSE` (~3.3 pushbuf + ~11 buffer create/close per frame) and never blocks on a syncobj — its frame sync is pipelined.
  - So: `[clear]`-level gap = one blocking syncobj wait per frame (Zink+NVK side, invisible to `CpuBusy` because the ioctl blocks in kernel). The larger `[shadow]` gap is batch/pass serialization around the offscreen FBO, not shader codegen. `[effect2d]` 5×5 (`1.94×`) is the one genuinely shader/TEX-throughput-bound case; the default identity kernel costs nothing on either driver.
  - `[effect2d]` 25-tap kernel is **not** a codegen problem: `NAK_DEBUG=print` on the expanded shader (`/tmp/gmsh_15tap/shaders/effect-2d-convolution.frag`, 25 `texture2D(Texture0, TextureCoord + vec2(dx,dy)*0.01)` fetches) gives `219` instrs, `1078` static cycles, `40` GPRs, `0` spills/fills — ~9 instrs per fetch, no blowup. So the `1.94×` there is texture-fetch throughput in hardware, nothing to fix in NAK.
  - Render size **cannot** be varied in glmark2-2023.01: `--size 512x384` gives identical FPS to the default, `--size 1024x768` with `--off-screen` fails (rc=`1`), and `scene size=WxH` segfaults on both drivers at every size — scenes render to their own internal FBO. So "is `[effect2d]` fill-bound?" is not answerable with glmark2. To vary shader work instead, patch a shader file in a copied data dir (`cp -a /usr/share/glmark2/shaders/. <dir>/shaders/` + symlink `models`/`textures`) and run plain `-b effect2d`.
  - **Next candidates:** (a) test whether Zink's per-frame `stall()`/`zink_fence_flush` wait can be deferred (frame-end sync only, no mid-frame batch stalls) — measurable as the timeline-wait count per frame; that is a **Gallium/Zink** change in `~/playground/mesa-aliveos`, outside this repo's NVK/NAK scope; (b) FBO→sampler reuse in Zink (`zink_resource_handle` / unordered-access resolve) for the `[shadow]`-class serialization, also Zink-side.
- **Loop scene analysis (`NAK_DEBUG=print`, P-state `0f`):** the suite variant is `loop:vertex-steps=5:fragment-steps=5:fragment-uniform=true`; the scene defaults are `fragment-steps=1`/`vertex-steps=1`, so a bare `-b loop:fragment-uniform=true` runs the *same shader* with a trip count of 1 and measures ~`1270–1305 FPS` — it is **not** comparable to the suite's `813`. With `NAK_DEBUG=print` on the fragment shader:
  - dynamic loop (`fragment-uniform=true`): `58` instrs, `770` static cycles, `40` GPRs, `0` spills.
  - constant bound (`fragment-uniform=false`, unrolled by NIR): `44` instrs, `187` static cycles, same GPRs/spills.
  - Per iteration the emitted code is `pcnt`, `prmt` (mediump `int16` loop counter sign-extend), `isetp.ge.i32` (dep delay `12`), `ssy`, predicated `bra`, `sync`, then the body (`fmul`/`f2f`/`fadd`/`iadd2`) and `cont` — i.e. **4 convergence-register ops per iteration** (`pcnt`/`ssy`/`sync`/`brk`) that the unrolled form has none of.
  - So NVK's dynamic loop costs `1.83×` its own unrolled loop ( `813` vs `1492`) while `nvc0`'s costs `1.19×` (`1834` vs `2184`). The headline `2.25×` is `~1.46×` general Zink+NVK overhead (item 4) × `~1.25×` extra dynamic-loop cost.
  - `opt_crs` already drops `ssy`/`pbk`/`pcnt` whose label has no waiter; here `sync L3` is a real waiter, so the CR chain is required by the CFG shape. A real fix needs a loop-shape transform (single-block predicated loop, no `ssy`/`sync`) in NAK — not a peephole. The `int16` counter `prmt` is already copy-propagated to one op per iteration.
- **Bugs discovered:**
  - ~~`glmark2` segfaults on `-b loop:fragment-steps=5`~~ was a **bash quoting artifact in scripts**: `"$b"` passed `-b shadow` as one argv token (`-bshadow`), and glmark2 segfaults at `0x0` on an unparseable `-b` argument instead of erroring. Scene options DO work when passed as separate tokens (`-b "shadow:use-vbo=true"`, `-b "effect2d:kernel=0.04,...;..."` both ran fine).
  - Without `--data-path`, glmark2 resolves assets from a relative default (`data/`) that does not exist here: `[texture]` segfaults in a script run from `$HOME`, and scenes that load textures measure lower (`[texture]` `923` without vs `1403` with `--data-path /usr/share/glmark2`). **Always pass `--data-path /usr/share/glmark2`.**
  - ~~Desktop GL crashes on `Zink+NVK`~~ was a **version mismatch**, not a driver bug. With the repo's env recipe (`scripts/gf108-try.sh:15`: `VK_DRIVER_FILES=~/playground/nvk-fermi-build/nouveau_icd_abs.json` + `MESA_LOADER_DRIVER_OVERRIDE=zink` + `LD_LIBRARY_PATH`/`LIBGL_DRIVERS_PATH` from `~/playground/mesa-aliveos-build/install/lib64`) `glmark2-drm` completes **33/33** scenes with **score `1194`** — byte-for-byte the ES2 score — and `nvc0` batched is `1645` (also identical to ES2), `0` faults. So desktop GL is not a separate axis. The crash (rc=`139`) reproduces when **system Mesa 26.2.8's Zink** talks to the NVK built from `mesa-26.3.2`; under gdb the whole backtrace is inside the glmark2 binary (`info symbol` → no symbols, no scene output), i.e. glmark2 dereferences a config/visual that the mismatched pair did not provide.
  - `/usr/lib64/liblavapipe_nvk.so` and `/usr/share/vulkan/icd.d/lavapipe_nvk_icd.x86_64.json` no longer exist on the test host (installed `Mesa-26.2.8`). A preloaded shim that is missing is **silently ignored by ld.so** and the run falls back to llvmpipe — always confirm `GL_RENDERER` / `deviceName` in the output; use the build-tree paths above instead.
  - `glmark2-es2-drm --validate --off-screen` segfaults at `0x0` on **both** `nvc0` and `Zink+NVK` (`glmark2-2023.01` DRM validate bug).

### 3. `NAK SM20` Improvements & Test Coverage
- ~~Optimize 64-bit shuffle lowering on Fermi (`build_sm20_shuffle_scalar()` in NAK `sm20.rs`)~~ **stale — no such function exists.** The real path is `impl SM20Op for OpShfl` (`nak/sm20.rs:1611`, `SM20Unit::Mem` op `0x22`, op field `55..57` = `Idx/Up/Down/Bfly`) fed by `nir_intrinsic_shuffle{,_down,_up,_xor}` (`nak/from_nir.rs:3711-3742`), which asserts a 32-bit scalar src and dst. NVK requests `nir_lower_subgroup_shuffle64` (`nak/api.rs:158` inverts nearly all `lower_int64_options`, then `OPT(nir, nir_lower_int64)` at `nak_nir.c:1814`) while advertising `.shaderInt64 = true` (`nvk_physical_device.c:395`), so 64-bit shuffles never reach NAK: there is nothing here to optimize. Only the test coverage below is open.
- Expand `scripts/tests/gf108_regress.c` with targeted cases for:
  - ~~SM20 `c[1]` literal promotion edge cases (`0031`).~~ (covered by `lit_promotion`)
  - Meta save/restore invalidation across compute + gfx (`0034`). (gfx blit covered by `meta_blit_state`)
  - Any failing `glmark2` scene repros reduced to small Vulkan tests.

### 4. Low-Priority / Skip
- **Skip NVK descriptor micro-optimization (`0039`):** after `0036`–`0038`, `Zink+NVK` is within `~1.5–3%` of `nvc0` batched (peak runs match/beat `nvc0`). Remaining `perf` overhead is mainly Gallium/Zink (`_mesa_flush_vertices_for_uniforms`, `zink_draw`, `_mesa_uniform`, `st_upload_constants`, `zink_set_constant_buffer_lazy`); `write_from_template` (`1.23%`) and `write_ubo_desc` (`1.21%`) are `<1%` diminishing returns.
- **Housekeeping:** `patches/experiments/` intentionally untracked. Remote repo copy still at `45c91dd` (dirty with copied files).

### 5. Strategy: General Driver Polish First (Blender 5.3 as Stress Test)
- **Direction:** Prioritize general Fermi/NVK/NAK stability, features, and performance over reboot-looping full Blender GUI. Each Blender hang wedges the Fermi runlist (`nv50_runl_wait` timeout, crashing the desktop and costing ~70–90s/reboot), whereas small headless tests isolate the exact same primitives in seconds.
- **Already resolved (general fixes surfaced by Blender 5.3):**
  - **`0046`** (`patches/0046-nouveau-nvk-fermi-lower-image-size.patch`): lowers Fermi `image_deref_size` and `image_deref_samples` from `fermi_su` metadata (`z_tiling` stores `array_len << 12` for non-3D; linear 3D populates `array_stride_256B`/`z_tiling`). Fixed `vk_backbuffer_blit_gamma22_compute` panic (`assert!(e.sm.sm() >= 30)` in `sm20.rs:1924` `OpTxq::encode` with `TexRef::Bindless`). Gate passed (`0` faults).
  - **`0047`** (`patches/0047-nouveau-nak-sm20-sph-does-load-or-store.patch`): sets `SPHV3_T1_DOES_LOAD_OR_STORE` (bit 26) for `(sm.is_fermi() || sm.is_kepler()) && slm_size > 0` in `nak/sph.rs`. Fixed `ILLEGAL_SPH_INSTR_COMBO` traps from `gpu_shader_text_fragment` (`SLM=68`) and `gpu_shader_2D_widget_base_vertex` (`SLM=32`). Gate passed (`0` faults).
  - Rebuilt stale `nvk_cmd_draw.c.o` that caused `DATA_ERROR [INVALID_BITFIELD]` on `0x10fc`/`0x1290` (`data 00000100` → `00000010`).
- **Ruled out via testing (2026-12-21):**
  - **Wayland WSI (separate issue):** Blender 5.3 on **Wayland** was a black screen even under `llvmpipe`, while **X11/XWayland** (`WAYLAND_DISPLAY` unset) rendered cube/camera/UI (with minor viewport artifacts under `llvmpipe`).
  - **SU blit (`OPTIMAL`):** Standalone GF108 `RGBA16F` `imageSize` + `imageLoad` + `imageStore` test **passed bit-exact** (`1.000, 0.500, 0.250, 1.000`, `0` faults) for `VK_IMAGE_TILING_OPTIMAL`.
  - **DDR3 reclocking:** Silent `job timeout` still reproduced **locked at P-state `0f`** (`blender-5.3[1825]: job timeout, channel 11 killed!`, `VK_ERROR_DEVICE_LOST` at `nvkmd_nouveau_ctx.c:156`, `0` traps / `0` `DATA_ERROR` / `0` page faults / `0` reclocks). Also reproduced on X11 with `auto` clocks (`ch 10 killed`).
  - **Deskflow autostart:** Fixed via `~/.config/autostart/deskflow.desktop` (verified running after reboot: `deskflow` + `deskflow-core client`).
- **Priority Order:**
  1. ~~**Fix `LINEAR` storage image `90c0 mthd 270c` bug**~~ **Resolved / not a driver bug:** `nvk_image.c:97` already withholds `VK_FORMAT_FEATURE_2_STORAGE_IMAGE_BIT` for `VK_IMAGE_TILING_LINEAR` on Fermi (`RGBA16F` `linear=0xd401`, `STORAGE_IMAGE=0x2` unset). Meanwhile, `STORAGE_TEXEL_BUFFER` (`nvk_buffer_view.c:105`, `height = 1u | (1u << 20)` = `0x00100001`) **is** advertised (`buffer=0x58`, `STORAGE_TBUF=0x10`) and **passes bit-exact with 0 `dmesg` faults** — Fermi hardware accepts `LAYOUT_IN_MEMORY_PITCH` (`bit 20`) with `HEIGHT == 1`, only rejecting `HEIGHT > 1` (`00100040`).
  2. ~~**Add isolated micro-repros to `scripts/tests/gf108_regress.c`**~~ **Done (all PASS, `0` new `dmesg` faults via `gf108-try.sh --no-bench`):**
     - `storage_texel_buf` (`RGBA16F` `imageBuffer` `imageLoad`/`imageStore`, 64 texels)
     - `compute_atomics_and_img3d` (SSBO `atom.{add,and,or,min,max,cmpexch}` + `R32_UINT` `imageAtomicAdd` + `imageSize(2D/3D)` + 3D `imageStore`; `NAK_DEBUG=print` verified all atom ops emitted)
     - `compute_slm_shared` (`NV90C0` `ld.local`/`st.local` verified via `NAK_DEBUG=print` + `shared` + `barrier()`)
     - `gfx_slm` (`VS+FS` `SLM size: 64`, `ld.local`/`st.local` verified via `NAK_DEBUG=print`)
     - `draw_indirect` (CS → barrier → `vkCmdDrawIndirect` + `vkCmdDrawIndexedIndirect`, `drawCount=2`, non-zero `firstInstance`)
     - `geometry_shader` (point → 2 cut triangles via `EmitVertex()`/`EndPrimitive()`, cut gap verified)
     - Also added `*.geom` compilation to `scripts/gf108-try.sh` and `--only <test>` selector + 5s fence timeout to `gf108_regress.c`.
     - **Source audit note:** `nvk_cmd_buffer.c:643,648` emits `NVA097`/`NVA0C0_INVALIDATE_SHADER_CACHES` (`0x021c`) with `.flush_data = FLUSH_DATA_TRUE` (bit 2, `0x04`), which is not defined in `cl9097.h`/`cl90c0.h` (causes no `DATA_ERROR` in tests, worth double-checking on Fermi).
  3. **General GF108 polish:**
     - Remaining `glmark2` perf gaps vs `nvc0` (`[effect2d] 5×5`, `[desktop] blur/shadow`, `[ideas]` — note `1741` → `1580` drop after `0045`, `[function] medium`, `[loop] uniform=true`).
     - **32-bit NVK build** + `Proton 7.0` / `Proton-Sarek` if targeting 32-bit Vulkan 1.2 Windows games (e.g. Crash Time II) on GF108 instead of WineD3D `nvc0`.
     - Update system `/usr/local/lib64/libvulkan_nouveau.so` from the older `Dec 15` build once `0046`–`0047` settle.
     - Investigate `nouveau-dkms` runlist recovery after silent channel kill (`nv50_runl_wait` timeout causing `atomic commit fence wait timed out` and crashing the desktop).
  4. **Re-check Blender 5.3 as a smoke/stress test** — **CAPTURED (`2026-12-21`)!**
     - **Gotcha fixed:** `NVK_DEBUG=push_sync` alone did NOT dump the failing pushbuffer because `nvkmd_nouveau_exec_ctx_sync()` (`nvkmd_nouveau_ctx.c:277`) gates its post-wait empty `DRM_NOUVEAU_EXEC` error check behind **`NVK_SYNC_ERROR_CHECK=1`**.
     - Running with `NVK_DEBUG=push_sync NVK_SYNC_ERROR_CHECK=1` captured the exact **328,663-line / 8.6 MiB** failing submit (`11` `execs[]` entries, `blender-5.3[1762]: job timeout, channel 10 killed!` at `t=85.68s`, `nvkmd_nouveau_ctx.c:284`).
     - **Smoking gun found:** Out of the 11 `execs[]` entries, there are only **2** `NO_PREFETCH` indirect draw pushbuffers (`NVK_MME_DRAW_INDEXED_INDIRECT`, `MME(14)`, `count=1, pad=0`):
       - `B21663` → `B21664..B21668`: `[0x24, 0x1, 0x0, 0x0, 0x0]` (`36` indices, `1` instance — valid, preceded by `CS#4` `0x17740` + `CS#5` `0x15b80`).
       - `B22635` → **`B22636`: `[0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff]`** (`vk_push_print` decoded header `0xffffffff` as `subch 7 mthd 3ffc`, printing `8191` `0xffffffff` words — `4.29B` indices × `4.29B` instances → silent 10s `job timeout` in MME/PGRAPH with `0` traps / `0` `DATA_ERROR` / `0` page faults!). Preceded by `CS#6` (`0x17740`, `crs=0x800`, `gprs=0x3f`) + `CS#7` (`0x15b80`) + `CS#8` (`0x15b80`, reused shader).
     - **Next step:** Print `exec->addr`, `mem_offset_B`, `mem->size_B`, and `mem->flags` (VRAM vs GART) in `nvkmd_ctx_exec_dump()` (`nvkmd.c:290`) and inspect whether `B22636` is truly `0xffffffff` in the indirect buffer written by `CS#6`/`CS#7`/`CS#8` (or a PCIe/VRAM/bar read issue or Blender uninit/`0xffffffff` sentinel). Also check `nvk_mme_draw_indexed_indirect` / `CS#6` (`CRS=0x800`) + `CS#8` (`0x15b80`).
     - **Source audit cleared:** `nvc0_3d.xml.h:151` and `nvc0_compute.xml.h:98` confirm bit 2 (`0x04`) of `0x021c` (`NVC0_3D_MEM_BARRIER_UNK2` / `FLUSH_DATA`) exists on Fermi — just unnamed in `cl9097.h`/`cl90c0.h`.
     - **Clocks note:** With Plasma 6 Wayland live on `card2`, `nouveau-ctrl status` shows `Cap: 07` (`405/810/270 MHz`), so live `glmark2` runs are ~half of headless `0f` scores (`[ideas]` `755` vs `nvc0` `763`, `99.0%`).
- **Other note:** Blender `5.3 --gpu-backend opengl` on *system* Mesa `26.2.8` `nvc0` also failed with `EGL_BAD_MATCH` and `PAGE_NOT_PRESENT` READ at `0x0` (`OOR_ADDR`, channel 7 killed) — patched `mesa-aliveos` `nvc0` not yet tested.
- **Current host state:** `user@192.168.1.104` runlist is wedged from the `NVK_DEBUG=push_sync NVK_SYNC_ERROR_CHECK=1` capture (`ch 10 killed`); log saved at `~/blender_exact_hang.log` (and locally in session scratch). Reboot before next GPU test.
