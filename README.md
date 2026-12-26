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

- `ui`: the components: buttons, segments, navs, fields, dropdown, searchable list, data grid, line charts, detail card, modals, confirmations, form rows, color swatches, a color picker, switches, badges, toasts, pan and zoom, drawer, sidebar, tooltip, scrolling, rows and columns. Each can draw itself while it loads.
- `web`: the browser host: keys, clipboard, touch, links and downloads
- `gallery`: every component with made-up data, shared by `gallery-web` and the desktop examples in [Nako Native](https://github.com/QuillDev/nako-native)
- `example`: a small browser app that splits a bill
- `kit`: a copy of Blood's UI kit, changed as listed in `kit/CHANGES.md`

## Use it

For desktop and mobile apps start with [Nako Native](https://github.com/QuillDev/nako-native). It pins this library, the renderer and platform services. For browser apps and shared components use this repository directly.

`nako.ui` includes retained controls for `ui.View` alongside `Paper`: actions, icon buttons, menu items, popups, sliders, scroll bars, title bars and resize grips. `file_paths` reads a dropped file list. See `gallery/controls.blood` for the same controls in a browser and a native window.

Built with Blood 0.0.24. For a browser app, put this in `package.blood` with a full commit hash, then run `blood pkg lock`:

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

From the repository root with Blood 0.0.24:

```sh
scripts/check.sh
```

To try the browser apps:

```sh
scripts/build-web.sh gallery-web build/web/gallery
scripts/build-web.sh example build/web/example
python3 -m http.server --bind 127.0.0.1 --directory build/web 8000
```

The font in `web/page` is Inter with fixed-width figures, under the SIL Open Font License beside it.
