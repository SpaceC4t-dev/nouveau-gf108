"""Factory scene only. Use with the isolated blender-wire-trace ICD."""
import os

import bpy
import gpu

if not os.environ.get("NVK_TRACE_WIRE"):
    raise RuntimeError("Enable NVK_TRACE_WIRE with the diagnostic ICD")

bpy.context.preferences.view.show_splash = False
if os.getenv("AA_OFF"):
    bpy.context.preferences.system.viewport_aa = "OFF"
print("GPU", gpu.platform.renderer_get(), flush=True)


def wireframe():
    window = bpy.context.window_manager.windows[0]
    area = next(a for a in window.screen.areas if a.type == "VIEW_3D")
    view = area.spaces.active
    view.shading.type = "WIREFRAME"
    view.overlay.show_overlays = False
    view.shading.color_type = "SINGLE"
    view.shading.single_color = (1, 0.12, 0.04)
    area.tag_redraw()


bpy.app.timers.register(wireframe, first_interval=0.6)
