# kit/ui — the frame engine (`ui` / `ui.engine`): layout, motion, accessibility, theming.

## The first check
From the repository root, run `scripts/check.sh` (or `blood check kit/ui/`).

## Landing and traps
- **Ratchet:** Edit files on disk and run `blood check kit/ui/` (zero new refusals). An edit that leaves a new rejected definition is not finished.
- **Check callers:** after a signature or trait change, inspect `blood show --callers SYM` and run `scripts/check.sh`.
- **Keep `kit/` changes small:** document every change to `kit/` in `kit/CHANGES.md`.
- **Motion, theme, text:** retarget mid-flight springs from current `(x, v)` (`ui.motion`), read colors from `ui.Theme`. Text on a spring is a run at its rest, `TextRun.shifted` by what is left: a run rect moved every frame steps a whole pixel at a time.

## Pointers
- `kit/ui/slab/slab.blood`, `slab/layout.blood`, `slab/motion.blood`, `step.blood`, `a11y.blood`, `slab/fenwick.blood` — the 4-phase engine, its layout kernel, motion tracks, window step, accessibility tree, and the virtual list index.
- `kit/ui/motion/motion.blood` + `kit/ui/motion/spring.blood` — the canonical `Spring`/`Pose`/`Segment` model every other widget samples.
- `kit/ui/gpu/abi.blood` + `kit/ui/host/abi.blood` + `kit/ui/window/shell.blood` + `kit/ui/window/display.blood` — the `@repr(C, nopad)` GPU ABI structs, single `encode_gpu` encoder (`IconRun` via `View.icon`/`View.system_symbol`, custom `GlassRim`/`CornerShape`/`Gradient`/`QUAD_FROST` optics, full `FACE_*` typography including `FACE_LIGHT` & `FACE_TABULAR_MONO`), and in-process `Window.open` (`SurfaceMode.{Standard,FloatingPanel,OverlayHud,Headless}`, `screenshot`, external textures via `ImageId.external`).
- `kit/ui/inspect/audit.blood` — pure-Blood post-encode layout auditor (`audit_frame_panes`).
- `kit/ui/canvas.blood` — strokes and their `Drift`, which phase 3 (`paint_live`) moves to each frame's time.
- `kit/ui/linux/` & `kit/ui/mac/` — platform host sources kept in this kit. See `kit/ui/linux/AGENTS.md` for Linux host checks.
