// Draws a paper's marks on a canvas, from the bottom up.
export const FONT = '"Inter Variable",system-ui,sans-serif', WEIGHTS = [400, 500, 600, 700]
const color = (rgb, alpha = 1) => `rgb(${rgb >> 16 & 255} ${rgb >> 8 & 255} ${rgb & 255} / ${alpha})`
const pictures = new Map(), paths = new Map()
const spare = document.createElement('canvas')

/** The first address that loads. `null` while none has. */
function picture(sources, changed) {
  for (const url of sources.split('|').filter(Boolean)) {
    let own = pictures.get(url)
    if (!own) {
      own = { image: new Image(), state: 'loading' }
      pictures.set(url, own)
      own.image.onload = () => { own.state = 'ready'; changed() }
      own.image.onerror = () => { own.state = 'failed'; changed() }
      own.image.src = url
    }
    if (own.state === 'ready') return own.image
    if (own.state === 'loading') return null
  }
  return null
}

export function painter(canvas, changed) {
  const ink = canvas.getContext('2d')
  const round = (at, radius) => { ink.beginPath(); ink.roundRect(at.x, at.y, at.w, at.h, Math.min(radius, at.w / 2, at.h / 2)) }
  const words = (text, at, size, face, align) => {
    ink.font = `${WEIGHTS[face] ?? 400} ${size}px ${FONT}`
    ink.textAlign = align.toLowerCase()
    ink.textBaseline = 'alphabetic'
    const x = align === 'Right' ? at.x + at.w : align === 'Center' ? at.x + at.w / 2 : at.x
    ink.fillText(text, x, at.y + at.h / 2 + size * 0.364)
  }
  const draw = {
    Box({ at, fill, alpha, radius, border, line }) {
      if (alpha > 0) { round(at, radius); ink.fillStyle = color(fill, alpha); ink.fill() }
      if (line > 0) {
        const half = line / 2
        round({ x: at.x + half, y: at.y + half, w: at.w - line, h: at.h - line }, Math.max(0, radius - half))
        ink.strokeStyle = color(border); ink.lineWidth = line; ink.setLineDash([]); ink.stroke()
      }
    },
    Text({ at, text, size, face, ink: rgb, align }) { ink.fillStyle = color(rgb); words(text, at, size, face, align) },
    Path({ at, path, width, scale, dash, ink: rgb }) {
      let own = paths.get(path)
      if (!own) { if (paths.size > 2000) paths.clear(); paths.set(path, own = new Path2D(path)) }
      ink.save()
      ink.translate(at.x, at.y); ink.scale(scale, scale)
      ink.strokeStyle = color(rgb); ink.lineWidth = width; ink.lineCap = dash ? 'butt' : 'round'; ink.lineJoin = 'round'
      ink.setLineDash(dash.split(/[ ,]+/).filter(Boolean).map(Number))
      ink.stroke(own)
      ink.restore()
    },
    Picture({ at, sources, letters, ink: rgb, is_stamp }) {
      const image = picture(sources, changed)
      if (image && is_stamp) {
        const scale = ink.getTransform().a
        spare.width = Math.max(1, Math.round(at.w * scale)); spare.height = Math.max(1, Math.round(at.h * scale))
        const own = spare.getContext('2d')
        own.drawImage(image, 0, 0, spare.width, spare.height)
        own.globalCompositeOperation = 'source-in'; own.fillStyle = color(rgb); own.fillRect(0, 0, spare.width, spare.height)
        ink.drawImage(spare, at.x, at.y, at.w, at.h)
      } else if (image) {
        ink.save(); round(at, 6); ink.clip(); ink.drawImage(image, at.x, at.y, at.w, at.h); ink.restore()
      } else if (letters) {
        draw.Box({ at, fill: 0xffffff, alpha: 1, radius: Math.min(at.w, at.h) / 2, border: 0xd4d4d8, line: 1 })
        ink.fillStyle = color(rgb); words(letters, at, letters.length > 1 ? 9 : 12, 2, 'Center')
      }
    },
    Bar({ at, radius, ink: rgb }, now) {
      round(at, radius); ink.fillStyle = color(rgb, now === null ? 1 : 0.7 + 0.3 * Math.sin(now / 260 - at.x / 120)); ink.fill()
    },
  }
  /** `now` is null when nothing should shimmer. True while a bar still does. */
  return (marks, w, h, scale, now) => {
    const [wide, high] = [Math.round(w * scale), Math.round(h * scale)]
    if (canvas.width !== wide) canvas.width = wide
    if (canvas.height !== high) canvas.height = high
    ink.setTransform(scale, 0, 0, scale, 0, 0)
    ink.clearRect(0, 0, w, h)
    let clip = null, moves = false
    for (const one of marks) {
      const [kind, mark] = Object.entries(one)[0], c = mark.clip
      if (!clip || c.x !== clip.x || c.y !== clip.y || c.w !== clip.w || c.h !== clip.h) {
        if (clip) ink.restore()
        ink.save(); ink.beginPath(); ink.rect(c.x, c.y, c.w, c.h); ink.clip()
        clip = c
      }
      draw[kind](mark, now)
      moves ||= kind === 'Bar' && now !== null
    }
    if (clip) ink.restore()
    return moves
  }
}
