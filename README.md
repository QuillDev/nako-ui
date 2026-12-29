# Nako UI

Black-and-white (plus custom accent) UI components for [Blood](https://github.com/anomalyco/blood) apps, drawn directly by the app itself. Write a screen once and run the exact same component code in a browser or a native window.

[![The gallery in light and dark mode, with the accent color changing](docs/gifs/gallery.gif)](https://quilldev.github.io/nako-ui/gallery/)

[Open the live gallery](https://quilldev.github.io/nako-ui/gallery/) · [Open the example app](https://quilldev.github.io/nako-ui/example/)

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

## Why Nako UI

- **One codebase for web and native.** Components render identically in the browser and in native desktop/mobile windows.
- **Full set of app controls.** Buttons, fields, searchable dropdowns, data grids, line charts, dialogs, drawers, sidebars, color pickers, toasts, pan/zoom, and built-in loading states.
- **Light, dark, and accent theming** out of the box.

## Use it

For desktop, mobile and browser apps, start with [Nako Native](https://github.com/QuillDev/nako-native). It pins Nako UI alongside the renderer and OS services. The browser window and `nako.web` live there too.

## Develop

From the repository root with Blood 0.0.24:

```sh
scripts/check.sh
```

The shared gallery screens live in `gallery/`. Build the two standalone browser sites from the [Nako Native](https://github.com/QuillDev/nako-native#setup) repository after setup:

```sh
scripts/build-wasm.sh gallery-wasm build/web/gallery
scripts/build-wasm.sh examples/bill build/web/example
python3 -m http.server --bind 127.0.0.1 --directory build/web 8000
```

Open `/gallery/` or `/example/`.
