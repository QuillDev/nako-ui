// Blood's renderer. A picture that arrives after its frame is drawn asks for another, and a frame that looks like the last one isn't drawn again.
import { marks, renderer as open } from './blood-render.js'
export * from './blood-render.js'

let isAsked = false, isStale = true
marks.onPicture = () => {
  isStale = true
  if (isAsked) return
  isAsked = true
  requestAnimationFrame(() => { isAsked = false; dispatchEvent(new Event('nako-wake')) })
}

const isSame = (a, b) => a.length === b.length && a.every((v, i) => v === b[i])

export async function renderer(...args) {
  const [kind, paint, destroy] = await open(...args)
  let look = [], bytes = [], result = false
  const draw = (frame, w, h, scale, targets) => {
    const focused = frame.controls.find(one => one.id === frame.focus)
    const nextLook = [w, h, scale, targets?.showShapes, targets?.showLabels, frame.pointerFocus, frame.focus, focused?.role, focused?.flags, ...focused?.rect ?? []]
    const nextBytes = [frame.quads, frame.clips, frame.runBytes, frame.text]
    if (!isStale && isSame(look, nextLook) && nextBytes.every((one, i) => isSame(bytes[i], one))) return result
    // Drawing sets this again when a picture is still on its way or a bar shimmers.
    isStale = false
    look = nextLook
    // The frame points into Blood's memory, which the next step writes over.
    bytes = nextBytes.map(one => one.slice())
    result = paint(frame, w, h, scale, targets)
    return result
  }
  return [kind, draw, destroy]
}
