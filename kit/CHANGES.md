# Changes to Blood's UI kit

The shared kit uses Blood's `ui` and `ui.app` from 0.0.20 (MIT, see `LICENSE`). Built with 0.0.27. Native apps link `nako-renderer` through the hosts in `nako-native`.

- `View.memo`, `memo_bytes`, `memo_prefixed`, `col_rev` and `row_rev` require `Msg: std.Storable` to pass the view to a mutable callback (`ui/slab/memo.blood`, `ui/view.blood`).

- Removed the old `ui.web` adapter and leftover WGSL. Browser windows, events and accessibility now use `nako-native/web-host`; the shaders come from `nako-renderer/browser`.
- The Linux shell, its text engine shared with Android, and the common C headers and tests moved to `nako-native`. Removed unused Metal shader copies, shader wrappers and their parity script.

- `ui/linux/` forwards partial image updates and uses the renderer’s damage bounds for XCB transfers. Expose and resize still present the whole window.
- `ui/text/sizes.blood` is new: text sizes and line breaks from a table of character widths that the host measures.
- Each `package.blood` drops the hosts and tests that aren't here.
- `ui/linux/`: the right and middle mouse buttons reach the app on Wayland and X11, not only the left one.
- Files dragged from another app: `Window.file_drag` says where they are and `Window.take_drop` hands over the list they leave, on Wayland and X11 (`ui/window/core.blood`, `ui/host/abi.blood`, `ui/ui_host_abi_gen.h`, `ui/linux/`).
- Windows without the system frame: `WindowKind.Standard` and `SurfaceMode.Standard` take `frame`, `Window.act` minimizes, maximizes, moves and resizes, and `Window.state` says how the window stands (`app/spec.blood`, `ui/window/core.blood`, `ui/host/abi.blood`, `ui/ui_host_abi.h`, `ui/ui_host_abi_gen.h`, `ui/linux/`).
- `ui/linux/`: the pointer entering or leaving the window counts as movement, so hover follows it.
- `Window.raise` brings the window forward, with xdg-activation on Wayland and `_NET_ACTIVE_WINDOW` on X11 (`ui/window/core.blood`, `ui/host/abi.blood`, `ui/ui_host_abi_gen.h`, `ui/linux/`).
- Wasm builds: `ui.live_relayout_fn` gives no resize callback there, since Wasm can't link that function's address as data (`ui/window/shell.blood`, `app/runner.blood`).
- `Window.take_pinch` reads a trackpad pinch, on Wayland only, through `pointer-gestures-unstable-v1` (`ui/window/core.blood`, `ui/host/abi.blood`, `ui/ui_host_abi_gen.h`, `ui/linux/`).
- `Scene.hold_end` keeps a scroll at its end through the next layout, and `Scene.hold_place` keeps what it shows in place when something above changes. That layout also brings back any scroll left past its end. All of it happens before the frame is drawn (`ui/routing/routes.blood`, `ui/routing/ephemera.blood`, `ui/step.blood`).
- `ui/ios/surface.blood` leaves scroll bounds to layout so a rebuild no longer cuts a glide short or encodes the frame twice.
- Keyboard focus: `Style.focus_look` picks a blue ring, the ring with a fill, a gray button ring or a fill alone, in the Rust app's sizes and colors. The focused control draws it without `focus_for`, a row with an `on_click` can have one, and a text field has none (`ui/slab/slab.blood`, `ui/gpu/encode.blood`, `ui/routing/projection.blood`, `ui/inspect/layout_lint.blood`).
- Tab order: `Style.tab_stop` puts a control last or leaves it out, and a node with only `on_input` is no stop unless it asks to be (`ui/slab/slab.blood`, `ui/routing/routes.blood`, `ui/step.blood`, `ui/window/reserve.blood`). `FocusLook.Edge` gives such a node the blue ring (`ui/routing/projection.blood`).
- The Android shell moved from `ui/android/` into `android_host`. The Blood package now handles surface changes, input and text calls alongside presentation. Linux and Android share `ui/linux/measure_linux.h`, split from the former wgpu file. Removed the Android callbacks and webgpu probe from the Linux adapter and updated the host, clip, smoke and web renderer comments.
- The editor reads document text and revisions through the public accessors from Blood 0.0.23 (`doc/contract.blood`, `ui/editor.blood`, `ui/routing/ephemera.blood`).
- Color emoji on Linux: runs draw emoji with the system's color font into a sheet of their own, and measure them by the same rules. Without such a font they stay ordinary text (`ui/linux/emoji_linux.h`, `ui/linux/text_linux.c`, `ui/linux/measure_linux.h`, `ui/linux/ui_linux.h`).
- Scrolled content is shown on whole pixels, and text that moved by whole pixels isn't loosened (`ui/routing/projection.blood`, `ui/routing/ephemera.blood`, `ui/window/core.blood`, `app/runner.blood`).
- `ui/linux/`: shaped and measured lines are remembered, and the shell limits frame rate on CPU fallback (`ui/linux/text_linux.c`, `ui/linux/measure_linux.h`, `ui/linux/shell_linux.c`).
- `Runner.focused` says whether a window has the keyboard without asking the desktop about its display (`app/runner.blood`).
- `ui/gpu/abi.blood` exposes `text_run_is_wrapped` for hosts using the 0.0.22 text interface. `ui/a11y.blood` exposes the label bytes to consumers on 0.0.23.
- Functions that call the window or text host no longer impose a zero-allocation budget on the host. The Windows implementation allocates while measuring text. Pure layout and rendering functions keep their budgets.
- `Runner.next` tells `update` which window a message came from, so windows can keep state of their own (`app/runner.blood`).
- `ui/package.blood` and `ui/linux/`: desktop builds use `native_linux.c` instead of wgpu. It passes the shell's native surface and font handles to `linux_host`, which prepares text, icons, image slots, clips and frames and writes headless PNGs (replacing `png_linux.h`). The adapter copies CPU fallback pixels to XCB or Wayland shared memory. Layout and text measurement can link without `linux_host`.
- `ui/linux/input.blood` replaces `ui/ui_inbox.h` and handles keyboard, pointer, wheel and scripted headless events. `keyboard.blood` resolves live X11 remaps, `size.blood` computes window sizes and `access.blood` tracks optional AT-SPI changes. `shell_linux.c`, `shell_linux.h`, `ui_linux.h`, `wayland_linux.c`, `x11_linux.c` and `a11y_linux.c` use these exports. The package allows indirect calls for XKB case conversion and D-Bus notifications. Updated `ui/linux/AGENTS.md` for the renderer build.
- `WindowHost.renderers`, `renderer` and `set_renderer` list what can draw here, say what drew a window, and pick one. Windows takes a new pick for windows opened later (`ui/host/abi.blood`, `ui/ui_host_abi.h`, `ui/ui_host_abi_gen.h`, `ui/linux/`, `android-host/`).
- Updated `kit/` README and `AGENTS.md` package paths from upstream `pkg/` to `kit/`.
- `Style.scroll_x` makes a `scroll` move sideways, for sideways wheels and fingers only (`ui/slab/slab.blood`, `ui/slab/layout.blood`, `ui/routing/routes.blood`, `ui/routing/projection.blood`, `ui/motion/morph.blood`, `ui/step.blood`).
- `WHEEL_TOUCH` marks a scroll made by a finger that is down. It ends a press, and a control being dragged keeps the finger (`ui/window/core.blood`, `ui/ui_host_abi.h`, `ui/step.blood`).
- `FieldSpec.secret` is for passwords. The frame, screen readers and input methods get one dot per character, and copy and cut do nothing. `SECRET` marks the field for hosts (`ui/view.blood`, `ui/field/input.blood`, `ui/slab/field.blood`, `ui/a11y.blood`, `ui/ui_host_abi.h`).
- `ImeCursor.active` is `IME_SECRET` in a password field, so a phone can open its password keyboard. Hosts that only check for zero need no change (`ui/host/abi.blood`, `ui/slab/field.blood`).
- `Scene.arrow_focus` lets arrows move the keyboard to the nearest control and scroll it into view, for TV remotes. Off by default. `Scene.focus_into_view` does the same for one control, `Scene.scroll_into_view` only moves one scroller, and `Style.focus_ink` colors its ring (`ui/slab/slab.blood`, `ui/gpu/encode.blood`, `ui/routing/arrows.blood`, `ui/step.blood`, `ui/routing/projection.blood`, `ui/routing/routes.blood`).
- `ui/linux/`: `Window.register_hotkey` and `unregister_hotkey` work on X11. The key is an X11 keycode, and registering fails when another app holds the combination. Wayland still refuses.
- `ui/linux/wayland_linux.c`: hiding a window drops its `xdg_toplevel` and showing it makes a new one, since Hyprland never configures one that was unmapped.
- `ui/linux/`: `Window.panel_origin` works on X11 and gives the outer corner that `set_panel_origin` takes. Wayland still gives none.
- `ui/linux/`: a click carries the modifiers held with it, such as Ctrl, on Wayland and X11.
- Tests can open a scene without touching anything shared by the process: `Scene.open_as` takes the number that tells its `ui.Group` handles from another scene's. `Scene.open`, `Scene.open_in` and `View.new` still take a unique one, now once per scene or view instead of once per draw (`ui/view.blood`, `ui/step.blood`, `ui/slab/slab.blood`).
- Text edits no longer reserve their buffer up front, since `std.text.reserve` keeps Blood from reusing test results (`ui/field/field.blood`, `ui/slab/field.blood`, `doc/doc.blood`).
- Blood can reuse test results for packages that link the Linux host: `ui/package.blood` no longer lists `m`, which Blood links itself, `UI_LINUX_DEP_LIB` uses a pragma under Clang instead of inline assembly, and `ui/linux/` finds the shared headers through the include path instead of `../`.
- A double press in a single-line field selects the word and a triple press selects everything (`ui/step.blood`, `ui/slab/field.blood`, `ui/routing/ephemera.blood`).
- `View.describe_field` tells hosts that a node taking `on_input` is a text field the app draws itself (`ui/view.blood`).
- Color emoji on Android: the phone's own text code measures and draws them, since FreeType can't read its emoji fonts here. The host passes its Java VM to `ui_text_android_vm` first; without it they stay ordinary text (`ui/linux/emoji_android.h`, `ui/linux/emoji_linux.h`, `ui/linux/text_linux.c`).
- `View.spring_from` starts a new spring somewhere other than its target, for something that moves into place as it appears (`ui/view.blood`, `ui/motion/book.blood`).
- Focus sent to a control that is out of view waits while a `View.spring` moves, so a field in a panel that slides in gets it (`ui/step.blood`).
- Linux and Android place and draw ordinary text with the [nako-text](https://github.com/QuillDev/nako-text) package. HarfBuzz and FreeType keep other scripts, marks and emoji, and all text when the host doesn't link it. Japanese, Chinese and Korean fall back to the system's fonts for them (`ui/linux/letters_linux.h`, `ui/linux/text_linux.c`, `ui/linux/measure_linux.h`).
