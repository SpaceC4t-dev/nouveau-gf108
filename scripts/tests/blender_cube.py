import bpy, os
bpy.context.preferences.view.show_splash=False
print("GPU",__import__("gpu").platform.renderer_get(),flush=True)
n=0
def tick():
    global n
    win=bpy.context.window_manager.windows[0]
    with bpy.context.temp_override(window=win):
        if n in (3,15):
            bpy.ops.screen.screenshot(filepath=os.environ['OUT']+str(n)+'.png')
        if n==20:
            print('DONE',flush=True)
            bpy.ops.wm.quit_blender()
            return None
        bpy.data.objects['Cube'].rotation_euler.z += .06
        for a in win.screen.areas: a.tag_redraw()
        print('TICK',n,flush=True)
        n+=1
    return .18
bpy.app.timers.register(tick,first_interval=.6)
