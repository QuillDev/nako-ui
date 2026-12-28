# Linux host behind `ui.Window`

Wayland (xdg-shell), X11 (XCB) or headless. `ui.linux` handles input, sizing and accessibility changes. `linux-host` prepares scenes for the renderer. The shell owns the connections and native handles. `nako-text` places and draws ordinary text, HarfBuzz and FreeType the rest, and Fontconfig finds the fonts. Android also builds the text engine separately.

## Check

From the `nako-native` workspace root, build `blood build gallery.desktop.main -o /tmp/gallery` and run `/tmp/gallery --headless-render /tmp/gallery.png --frames 16`. Exercise a visible window under X11 and Wayland when available. Check `shell_linux.c` (includes the Wayland and X11 backends), `native_linux.c`, `text_linux.c`, `protocols_linux.c` and `a11y_linux.c` with clang `-std=c23 -Wall -Wextra -Wshadow -Werror` and the package include paths. `smoke_linux.c` is from the upstream wgpu host, not a standalone check of this renderer.

## Traps

- `third_party/` is `wayland-scanner` output for xdg-shell and xdg-decoration-unstable-v1; regenerate, never hand-edit. The optional text-input-v3 bindings are absent. AT-SPI stays off by default (`UI_LINUX_A11Y_ENABLED = 0`).
- Keep the C declarations in sync with Blood's exported ABI. Ctrl arrives as Cmd (bit 0), Super as the Mac's Ctrl (bit 3).
- App-specific desktop host pieces stay in each app's own host layer.
