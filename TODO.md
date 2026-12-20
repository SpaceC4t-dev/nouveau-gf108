# GF108 TODO & Agent Handoff

## Current Baseline (`main` @ `2a80dce`)
- **Hardware:** NVIDIA Fermi **GF108** (`GeForce GT 730`, `10de:0f02`) on remote host `ssh gf108` (`user@192.168.1.104`, passwordless key auth via `~/.ssh/config`).
- **DRM nodes:** `/dev/dri/renderD129` = GF108 (`10de:0f02`, `nouveau`); `/dev/dri/renderD128` = Intel Haswell (`8086:0412`, `i915`).
- **Remote paths:**
  - `~/playground/nvk-fermi-build/mesa-26.3.2/` — **patched through `0038`** (`build/`, `install/`, `nouveau_icd_abs.json`). Local `work/nvk/mesa-26.3.2/` (if present) is unpatched vanilla Mesa `26.3.2` — always diff against remote.
  - `~/playground/mesa-aliveos-build/install/` — Gallium `nvc0` (`NOUVEAU_BATCH_DRAWS=1`) + `zink`.
  - `~/playground/vulkan-nouveau-aliveos/testing/` — `vk_smoke`, `bench_compute_dispatch`.
  - `~/playground/nouveau-gf108/` — synced through `2a80dce` (`0036`–`0038`, `gf108-try.sh`, `README.md`).
- **Verified performance (`200k` small draws @ P-state `0f`, `699/1399/535 MHz`):**
  - `Zink+NVK` (`0038`): `329.52 ms` top-3 avg (**`606.9k draws/s`**), peak `328.79 ms` (**`608.3k/s`**), median `335.04 ms` (`596.9k/s`).
  - `nvc0` batched (`NOUVEAU_BATCH_DRAWS=1`): `~616–618k draws/s` median.
  - All gates green: `vk_smoke`, `bench_compute_dispatch`, `gf108_regress`, `0` new `dmesg` faults.
- **Note:** `main` (`2a80dce`) is ahead of `origin/main` (not pushed yet). `patches/experiments/` is intentionally untracked.

## Environment & Safety Rules
- **Single GPU lock:** never run concurrent GPU tests on `gf108`.
- **Verification gate:** `./scripts/gf108-try.sh --patch patches/<file.patch> [--perf]` (runs dry-run, compile/install, `vk_smoke`, `bench_compute_dispatch`, `gf108_regress`, `3x200k` bench, `dmesg` delta, auto-reverts on failure).
- **Register lookup:** `./scripts/nv-mthd.py` (queries `cl{9097,a097,90c0,a0c0,9039,90b5}.h`).
- **Installed on `gf108`:** `glmark2`, `glmark2-es2`, `glxgears`, `vkcube`, `vulkaninfo`, `ffmpeg`, `Xvfb`, `python3`. (Not installed: `mpv`, `weston`, `xvfb-run`, `glmark2-egl`; no active X11/Wayland.)
- **Common env vars on `gf108`:**
  - `VK_ENV="VK_DRIVER_FILES=$HOME/playground/nvk-fermi-build/nouveau_icd_abs.json"`
  - `ZINK_BASE="$VK_ENV MESA_LOADER_DRIVER_OVERRIDE=zink LD_LIBRARY_PATH=$HOME/playground/mesa-aliveos-build/install/lib64 LIBGL_DRIVERS_PATH=$HOME/playground/mesa-aliveos-build/install/lib64/dri"`
    - X11/`Xvfb`: `DISPLAY=:99 $ZINK_BASE`
    - Headless ES2: `EGL_PLATFORM=surfaceless $ZINK_BASE`
  - `NVC0_BASE="MESA_LOADER_DRIVER_OVERRIDE=nouveau NOUVEAU_BATCH_DRAWS=1 DRI_PRIME=pci-0000_01_00_0 LD_LIBRARY_PATH=$HOME/playground/mesa-aliveos-build/install/lib64 LIBGL_DRIVERS_PATH=$HOME/playground/mesa-aliveos-build/install/lib64/dri"`
- **Cleanup:** always kill temporary `Xvfb` with `pkill -f '[X]vfb :99'` and restore P-state with `sudo nouveau-ctrl set auto` (`sudo` requires a password; pass via `GF108_PASS` env var when scripting).
- **Debugging rule:** always print stdout + stderr (`2>&1`) when diagnosing failures; never loop retrying the same failing command with new temp filenames.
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

### 2. Investigate Real-World `glmark2-es2-drm` Perf Gaps & Desktop GL Crash (DONE baseline, ready to optimize)
Full `glmark2-es2-drm --off-screen` (`1024×768` @ `0f`, `duration=2`) passed **33/33 scenes** on `Zink+NVK` with `0` new `dmesg` faults (score **`1195` vs `nvc0` batched `1646` = `72.6%`**). See `README.md` for full table & headless DRM methodology (`echo on > /sys/class/drm/card2-HDMI-A-2/status`, restored to `detect` on exit; `Xvfb` lacks `DRI3`).
- **Top real-world gaps to profile & fix:**
  1. `[loop] fragment-uniform=true`: `813` vs `1833 FPS` (**2.25× slower** — compare `NAK SM20` vs `nvc0` shader codegen/branching).
  2. `[shadow]`: `627` vs `1295 FPS` (**2.07× slower**).
  3. `[effect2d]` 5×5 / 3×3: `316 / 668` vs `533 / 1052 FPS` (**1.69× / 1.57× slower**).
  4. `[texture]` / `[bump]` normals+height / simple quad scenes: **~1.46–1.55× slower** (fill/TEX/shader setup, not draw-call CPU).
- **Bugs discovered:**
  - `glmark2-drm` (Desktop GL) **segfaults on `Zink+NVK`** right after `Best EGLConfig ID: 0x24` (`nvc0` batched passes with `796 FPS`).
  - `glmark2-es2-drm --validate --off-screen` segfaults at `0x0` on **both** `nvc0` and `Zink+NVK` (`glmark2-2023.01` DRM validate bug).

### 3. `NAK SM20` Improvements & Test Coverage
- Optimize 64-bit shuffle lowering on Fermi (`build_sm20_shuffle_scalar()` in NAK `sm20.rs`).
- Expand `scripts/tests/gf108_regress.c` with targeted cases for:
  - SM20 `c[1]` literal promotion edge cases (`0031`).
  - Meta save/restore invalidation across compute + gfx (`0034`).
  - Any failing `glmark2` scene repros reduced to small Vulkan tests.

### 4. Low-Priority / Skip
- **Skip NVK descriptor micro-optimization (`0039`):** after `0036`–`0038`, `Zink+NVK` is within `~1.5–3%` of `nvc0` batched (peak runs match/beat `nvc0`). Remaining `perf` overhead is mainly Gallium/Zink (`_mesa_flush_vertices_for_uniforms`, `zink_draw`, `_mesa_uniform`, `st_upload_constants`, `zink_set_constant_buffer_lazy`); `write_from_template` (`1.23%`) and `write_ubo_desc` (`1.21%`) are `<1%` diminishing returns.
- **Housekeeping:** done — pushed `main` (`2a80dce`) to `origin/main`. Remaining: decide whether to keep/remove `patches/experiments/` and whether to commit `TODO.md` (currently untracked).
