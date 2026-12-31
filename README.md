# window.blood

Cross-platform window management library for the Blood programming language,
ported from [Window.c3](https://github.com/tonis2/Window.c3) for use with
Vulkan (`vk.blood`).

- **Zero link-time display dependencies on Linux**: dynamically loads `libwayland-client.so.0`, `libX11.so.6`, `libxcb.so.1`, and optional `libxkbcommon.so.0` / `libxkbcommon-x11.so.0` via `dlopen` — no `-dev` headers required.
- **Cross-platform C shims**: Linux (Wayland + X11/XCB auto-detection), Windows (Win32), and macOS (Cocoa + `CAMetalLayer`).
- **Effect-driven `service win.WindowHost`**: runs on real OS windows via `win.WindowHost.Live` or headlessly via `win.WindowHost.Sim` + `win.WindowSimTape` for unit tests, fault injection, and property tests.
- **Linear window handles**: `win.Window` must be released with `win.WindowHost.close`.
- **Decoupled Vulkan surface creation**: `win.WindowHost.create_vk_surface(w, vk_instance, get_instance_proc_addr)` creates a `VkSurfaceKHR` on any backend using the caller's `vkGetInstanceProcAddr` (or opening the system Vulkan loader as a fallback).

## Quick start

```bash
blood check
blood lint
blood test --show-output
blood run win_demo.main -- --smoke
```

For an interactive window loop:

```bash
blood run win_demo.main
```

## Adding `win` to your project

```blood
Package {
    name: "my_app"
    entry: "my_app.main"
    deps: [
        Dep {
            name: "win"
            source: .Git {
                url: "https://github.com/tonis2/window.blood.git"
                branch: "main"
                path: "win"
            }
            allow_ffi: true
        }
    ]
}
```

## Basic usage

```blood
provide { win.WinShim, win.WindowHost.Live } {
    let w = win.WindowHost.open(win.WindowDesc {
        title: "Vulkan Window"
        width: 800i32
        height: 600i32
    })?
    defer win.WindowHost.close(move w)

    let exts = win.WindowHost.backend(w)?.required_vk_extensions()
    while true {
        let st = win.WindowHost.poll(w, true)?
        if st.should_close || st.is_pressed(.Escape) {
            break
        }
    }
}
```

Swap `win.WindowHost.Live` for `win.WindowHost.Sim` in tests to drive input,
resizes, clipboard, wake calls, and fault injection without opening a display.

## Platform notes

- **Linux:** Auto-detects Wayland vs X11 from `XDG_SESSION_TYPE` (with fallback). Supports `xdg-shell`, `zxdg_decoration_manager_v1`, `wp_viewporter`, `wp_cursor_shape_manager_v1`, `zwp_pointer_constraints_v1`, `zwp_relative_pointer_manager_v1`, HiDPI output scale, wake pipe / `ClientMessage`, and `libxkbcommon`.
- **Windows:** Win32 (`user32`, `gdi32`) with per-monitor DPI awareness v2, UTF-16 `WM_CHAR` surrogate pairs, borderless fullscreen, pointer lock, and `CF_UNICODETEXT` clipboard.
- **macOS:** Cocoa (`Cocoa`, `QuartzCore`, `CoreGraphics`, `objc`) with `CAMetalLayer`, backing-scale awareness, `flagsChanged` modifiers, and pointer lock.

> Note: Linux (Wayland + X11) has been compiled and tested live; Windows and macOS C backends have not yet been compiled on those operating systems.

## Project structure

```
workspace.blood        Blood workspace (win, win-demo)
win/
  package.blood        Library manifest (win, v0.1.0, per-OS C sources)
  c/
    win_abi.h          Shared C ABI structs, constants, and key bitset helpers
    win_linux.c        Linux Wayland + X11/XCB runtime-dlopen backend
    win_win32.c        Windows Win32 backend
    win_macos.c        macOS Cocoa / CAMetalLayer backend
  src/
    error.blood        win.Error
    types.blood        Backend, CursorShape, EventType, Key, KeyState, WindowDesc, FrameState
    handles.blood      linear Window and VkSurfaceHandle
    service.blood      service WindowHost and service WindowSimTape
    live.blood         extern service WinShim and layer WindowHost.Live
    sim.blood          layer WindowHost.Sim
    win_tests.blood    Unit, simulator, property, and live Wayland/X11/Auto tests
win-demo/
  package.blood        Demo manifest
  src/main.blood       Interactive & --smoke demo binary
```

## License

MIT — see [LICENSE](LICENSE).
