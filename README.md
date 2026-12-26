# Nako UI

Components for Blood apps, black and white, drawn by the app itself. The same component code runs in a browser and in a native window.

[![The gallery in light and dark mode, with the accent color changing](docs/gifs/gallery.gif)](https://quilldev.github.io/nako-ui/gallery/)

[Open the gallery](https://quilldev.github.io/nako-ui/gallery/) · [Open the example app](https://quilldev.github.io/nako-ui/example/)

<details>
<summary>See each component</summary>

**Buttons**

![Buttons](docs/gifs/buttons.gif)

**Segments and navs**

![Segments and navs](docs/gifs/segments-and-navs.gif)

**Fields**

![Fields](docs/gifs/fields.gif)

**Dropdown and searchable list**

![Dropdown and searchable list](docs/gifs/dropdown-and-list.gif)

**Data grid**

![Data grid](docs/gifs/data-grid.gif)

**Line chart**

![Line chart](docs/gifs/line-chart.gif)

**Detail card**

![Detail card](docs/gifs/detail-card.gif)

**Dialog**

![Dialog](docs/gifs/dialog.gif)

**Drawer**

![Drawer](docs/gifs/drawer.gif)

**Sidebar**

![Sidebar](docs/gifs/sidebar.gif)

**Tooltip**

![Tooltip](docs/gifs/tooltip.gif)

**Loading**

![Loading](docs/gifs/loading.gif)

</details>

- `ui`: the components: buttons, segments, navs, fields, dropdown, searchable list, data grid, line charts, detail card, modals, confirmations, form rows, color swatches, switches, badges, toasts, pan and zoom, drawer, sidebar, tooltip, scrolling, rows and columns. Each can draw itself while it loads.
- `web`: the browser host: keys, clipboard, touch, links and downloads
- `native`: Nako Native, the app entry point for windows, text, files, theme, notifications, audio, media and the tray. It connects the UI to the renderer hosts and platform services.
- `desktop`: native text measurement, file pickers, clipboard, dialogs and theme helpers
- `platform`: standalone services for files, links, audio, media, the tray, resources and process operations
- `gallery`: every component with made-up data, shared by `gallery-web`, `gallery-native` and the kit runner in `gallery-desktop`
- `renderer`: [nako-renderer](https://github.com/QuillDev/nako-renderer), the native renderer for both desktop examples
- `example`: a small browser app that splits a bill
- `kit`: a copy of Blood's UI kit, changed as listed in `kit/CHANGES.md`

## Targets

| Target | State |
|---|---|
| Browser (Wasm) | Used by a real app, tested in Chrome only |
| macOS | Kit runner and native gallery tested on Apple silicon with Metal |
| Linux | Kit runner tested on X11 and Wayland with software Vulkan (Mesa lavapipe) |
| Windows | Win32 gallery tested under Wine with lavapipe, not on a Windows machine |
| Android | The window is in `android-host`. The app provides its platform bridge. |
| iOS | Not tested. |

## Use it

For native apps, pin this repository as a submodule and run `git submodule update --init --recursive`. Include `kit/*`, `ui`, `native`, `desktop`, `platform`, `linux-host`, `mac-host` and the individual renderer directories in your [workspace](workspace.blood). Depend on `nako.native` with `allow_ffi: true` alongside the UI packages you draw with. The app doesn't need a dependency on a renderer or a platform host.

For just a window, [the desktop gallery](gallery-desktop/main.blood) uses `provide { nako.native.Window }` and `nako.native.text_sizes()`. For windows and device services, provide the host and shared devices together at the root:

```blood
provide { std.Unsafe } {
    provide { std.sys.Host, std.tasks.PoolTasks, nako.native.Host, nako.native.Devices, nako.native.Mobile.Absent } { start() }
}
```

On mobile, supply the activity's implementation of `nako.native.Mobile` instead of `Mobile.Absent`. The application chooses layout and behavior by available space, form factor and capabilities. The library chooses the native implementation.

For Windows services without a UI, include just `nako-ui/platform` and depend on `nako.platform` with `allow_ffi: true`. Provide `nako.platform.Win` at the root. For audio, add `nako.platform.Sound.Live` to the same `provide` so workers share one microphone and playback queue.

For a Linux tray icon, use the same standalone package. From a local FFI-enabled entry point, `provide { std.Unsafe } { provide { nako.platform.Bus } { ... } }`. Pass `Tray.open` a `TrayMenu`, square ARGB bytes and the side length. Call `wait` for icon and row presses, then `close` on the same worker. The system's `libdbus-1.so.3` is loaded at runtime. No tray library or session bus means `MissingBus`.

For in-memory playback, `provide { std.Unsafe } { provide { nako.platform.MediaApi, nako.platform.Media.Live } { ... } }`. `Media.open` takes a player id, bytes and a video flag. `Media.look` returns playback state and the latest RGBA frame. The independent H.264 decoder takes packets, not containers. Both load optional Linux libraries on demand: GStreamer with its app plugin for playback and libavcodec for H.264. On unsupported systems both opens return false.

The kit keeps its window and input APIs. Each window submits its marks, images and shaped text together. Linux uses HarfBuzz and FreeType with Vulkan on X11 or Wayland, macOS uses CoreText with Metal, and Windows uses the renderer’s Win32 host. The Mac host draws emoji and file icons as shaded masks and accepts external pixel uploads, not raw texture handles. Use headless windows for pixel readback. Android uses the same text code with Vulkan, or the CPU without a working driver. Include `android-host`, `renderer/{android,android_vulkan,gfx,host,paint,presenter,recovery,vulkan}` and the kit in the workspace. Depend on `android_host` with `allow_ffi: true`, and link `android`, `dl` and the activity bridge. The bridge calls `android_host.window` and `android_host.event` with `android_host.Native`. It supplies `ui_android_on_*`, `ui_android_clipboard_*` and 256 zeroed bytes aligned to 8 at `ui_android_state` for the LP64 window. Link `kit/ui/linux/text_linux.c` and `kit/ui/linux/measure_linux.h`, including the cache hooks `ui_measure_note_face` and `ui_measure_forget_text`.

`nako.ui` includes retained controls for `ui.View` alongside `Paper`: actions, icon buttons, menu items, popups, sliders, scroll bars, title bars and resize grips. `file_paths` reads a dropped file list. See `gallery/controls.blood` for the same controls in a browser and a native window.

Built with Blood 0.0.23. For a browser app, put this in `package.blood` with a full commit hash, then run `blood pkg lock`:

```blood
deps: [
    Dep { name: "nako.ui", source: .Git { url: "https://github.com/QuillDev/nako-ui.git", rev: "COMMIT", path: "ui" }, allow_ffi: true }
    Dep { name: "nako.web", source: .Git { url: "https://github.com/QuillDev/nako-ui.git", rev: "COMMIT", path: "web" } }
    Dep { name: "ui", source: .Git { url: "https://github.com/QuillDev/nako-ui.git", rev: "COMMIT", path: "kit/ui" }, allow_ffi: true, allow_callbacks: ["blood_ui_live_relayout_cb"] }
    Dep { name: "ui.web", source: .Git { url: "https://github.com/QuillDev/nako-ui.git", rev: "COMMIT", path: "kit/web" }, allow_ffi: true }
]
```

An app that only lists `nako.ui` needs grants for the kit instead:

```blood
grants: [
    Grant { via: ["nako.ui", "ui"], allow_ffi: true, allow_callbacks: ["blood_ui_live_relayout_cb"] }
]
```

Draw into a `Paper` and hand it to the kit:

```blood
let row = nako.ui.Row { at: nako.ui.spot(24.0, 24.0, 400.0, 36.0) }
paper.button(row.next(110.0), nako.ui.Button { label: "Save", kind: .Main }, Msg.Save)
```

`example/app.blood` is a whole app in one file, and the `gallery` package shows every component in use. Open **Forms & zoom** for the interactive map, form controls, modals and notifications.

## Work on it

From the repository root with Blood 0.0.23, set up the workspace before checking or building any target:

```sh
git submodule update --init renderer
blood pkg fetch
scripts/check.sh
```

To run the same gallery on macOS, Linux or Windows (use `gallery-run.exe` on Windows):

```sh
blood build gallery.native.main -o gallery-run
./gallery-run
./gallery-run --check
```

Run from the root so the gallery can read `gallery-native/inter.png`. This glyph mask comes from [Inter](web/page/inter-LICENSE.txt) and covers printable ASCII, × and … . Other characters display as `?`. The gallery has no full input method editor. Pictures show initials, loading bars don't shimmer, and clipboard, links and downloads aren't connected.

`--check` presents one frame at 1× and requires shapes, strokes, glyphs and the expected backend (Metal or Vulkan). It fails on renderer CPU fallback. A software Vulkan driver passes, so this doesn't prove hardware acceleration.

To try the browser apps:

```sh
scripts/build-web.sh gallery-web build/web/gallery
scripts/build-web.sh example build/web/example
python3 -m http.server --bind 127.0.0.1 --directory build/web 8000
```

The font in `web/page` is Inter with fixed-width figures, under the SIL Open Font License beside it. To exercise the kit runner, build `gallery-desktop`. On macOS it uses AppKit. Linux needs clang, HarfBuzz, FreeType, Fontconfig, Wayland, XCB, xkbcommon and D-Bus. Install a Vulkan driver for GPU presentation. Without Vulkan it copies CPU frames to the window:

```sh
blood build gallery.desktop.main -o build/gallery-desktop
scripts/desktop-shots.sh   # runs it on a spare X display and saves pictures in build/
```
