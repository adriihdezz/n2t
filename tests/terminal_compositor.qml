import QtQuick
import QtWayland.Compositor
import QtWayland.Compositor.XdgShell

WaylandCompositor {
    socketName: "wayland-test"
    WaylandOutput {
        sizeFollowsWindow: true
        window: Window {
            width: Screen.width
            height: Screen.height
            visible: true
            color: "black"
            ShellSurfaceItem {
                id: item
                focus: true
                onShellSurfaceChanged: if (shellSurface) takeFocus()
            }
            // Keep the viewer mapped while a native picker takes focus.
            ShellSurfaceItem {
                id: overlay
                onSurfaceDestroyed: {
                    shellSurface = null
                    item.takeFocus()
                }
            }
        }
    }
    XdgShell {
        onToplevelCreated: (toplevel, xdgSurface) => {
            const target = item.shellSurface ? overlay : item
            target.shellSurface = xdgSurface
            target.takeFocus()
        }
    }
}
