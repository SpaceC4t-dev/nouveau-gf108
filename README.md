# nouveau-gf108

Full open-source OpenGL + experimental Vulkan 1.2 stack for **NVIDIA Fermi GF108** (tested on **GeForce GT 730**, `10de:0f02`, openSUSE Tumbleweed kernel `7.3.8-1-default`), built around:

- [`Twilight0/nouveau-dkms`](https://github.com/Twilight0/nouveau-dkms) — kernel driver with VBIOS-driven Fermi DDR3 memory & core/shader reclocking (`03` / `07` / `0f`: up to `700 / 1400 / 535 MHz`)
- [`Twilight0/nouveau-utils`](https://github.com/Twilight0/nouveau-utils) — `nouveau-dynclockd` automatic frequency governor & `nouveau-ctrl` / `nouveau-tui`
- [`Twilight0/vulkan-nouveau-aliveos`](https://github.com/Twilight0/vulkan-nouveau-aliveos) — experimental NVK + NAK `SM20`/`SM21` Vulkan driver
- [`Twilight0/mesa-aliveos`](https://github.com/Twilight0/mesa-aliveos) — patched Gallium `nvc0` (`NOUVEAU_BATCH_DRAWS=1`) + `zink`

## Added GF108 Fixes (`patches/`)

1. **`0023-nouveau-nvk-fermi-wfi-end-rendering.patch`**
   Emits `NV9097_WAIT_FOR_IDLE` on Fermi (`cls_eng3d < KEPLER_A`) at the start of `nvk_CmdEndRendering2KHR`. Fixes back-to-back dynamic-rendering / `vk_meta_copy_buffer_to_image` state corruption on GF108 that caused `PT_NOT_PRESENT` PGRAPH write faults and zeroed `compute_fp16_tex` readbacks (`vk_smoke` passes 20/20, 0 faults).
2. **`0024-nouveau-ws-query-graph-units-after-ctx.patch`**
   Queries `NOUVEAU_GETPARAM_GRAPH_UNITS` *after* `nouveau_ws_context_create()`. On a freshly loaded `nouveau` before any GR context wakes `PGRAPH`, querying beforehand returned `gpc=0, tpc=0`, causing NVK to push `0` to `NV90C0_SET_MAX_SM_COUNT` (`mthd 0758`) and trigger `DATA_ERROR [INVALID_VALUE]`.

## Measured Performance (`GeForce GT 730` GF108 @ `0f`: `699 / 1399 / 535 MHz`)

| Driver | 5,000 small draws (`10x500`) | 200 blended quads (`512x512`) |
| :--- | :---: | :---: |
| `NVIDIA 390.157` (proprietary, no Vulkan) | `7.28 ms` (`687,146 draws/s`) | `21.62 ms` (`9,251 quads/s`) |
| `nvc0` + `NOUVEAU_BATCH_DRAWS=1` (`mesa-aliveos`) | `8.18 ms` (`611,320 draws/s`, **89%**) | `26.44 ms` (`7,564 quads/s`, **82%**) |
| `Zink` + patched `NVK GF108` | `17.10 ms` (`292,346 draws/s`, 43%) | `26.50 ms` (`7,547 quads/s`, **82%**) |
| `nvc0` (default, no batching) | `26.47 ms` (`188,876 draws/s`, 27%) | `27.26 ms` (`7,336 quads/s`, 79%) |

## Layout

- `patches/` — GF108 NVK/winsys patches (`0023`, `0024`)
- `configs/modprobe.d/` — openSUSE overrides enabling `nouveau` + `NvFermiMemReclock=true` while keeping `nvidia` blacklisted
- `scripts/install-kernel.sh` — installs `nouveau-dkms`, `nouveau-utils`, `modprobe.d` configs, and enables `nouveau-dynclockd.service`
- `scripts/build-nvk.sh` — builds isolated `libvulkan_nouveau.so` (`install/nvk/nouveau_icd_abs.json`)
- `scripts/build-mesa.sh` — builds isolated Gallium `nouveau` + `zink` (`install/mesa/`)
- `scripts/run-nvk.sh` / `scripts/run-gl.sh` — wrapper scripts without touching system Mesa
