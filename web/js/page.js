// Runs an app's module in the page: passes on what people do, shows what comes back, and keeps real fields and buttons for typing and screen readers.
import { app } from './app.js'
import { painter, FONT, WEIGHTS } from './draw.js'

const KIND = { key: 1, wheel: 2, down: 3, move: 4, up: 5, copy: 6, size: 13, leave: 15, theme: 20, remembered: 21, cancel: 22, focus: 23, typed: 24 }
const encoder = new TextEncoder(), decoder = new TextDecoder()
const stage = document.getElementById('stage'), access = document.getElementById('access')
const isCalm = matchMedia('(prefers-reduced-motion: reduce)').matches

const { instance: { exports: e } } = await WebAssembly.instantiate(await app.wasm, {})
const window_ = e.nako_open(isCalm ? 1 : 0)

function put(bytes, use) {
  const size = Math.max(bytes.length, 1), at = e.blood_alloc(size, 16) >>> 0
  new Uint8Array(e.memory.buffer, at, bytes.length).set(bytes)
  try { return use(at) } finally { e.blood_free(at, size) }
}
const tell = (kind, mods = 0, a = 0, b = 0, c = 0, d = 0, text = '') => {
  const bytes = encoder.encode(text)
  const used = put(bytes, at => e.nako_event(window_, kind, mods, a, b, c, d, at, bytes.length))
  wake()
  return used
}

/** How wide each printable ASCII character is at 1 px, for each weight. */
function measure() {
  const ink = document.createElement('canvas').getContext('2d')
  const widths = Float32Array.from(WEIGHTS.flatMap(weight => {
    ink.font = `${weight} 100px ${FONT}`
    return Array.from({ length: 95 }, (_, i) => ink.measureText(String.fromCharCode(32 + i)).width / 100)
  }))
  put(new Uint8Array(widths.buffer), at => e.nako_text(window_, at, widths.length))
}

// Showing a frame.
const paint = painter(document.getElementById('paper'), () => wake())
let asked = 0, copied, shown = { controls: [], focus: '' }
function wake() { asked ||= requestAnimationFrame(frame) }
function frame(now) {
  asked = 0
  const size = e.nako_frame(window_, now) >>> 0, at = e.blood_alloc(size, 16) >>> 0
  e.nako_read(window_, at, size)
  shown = JSON.parse(decoder.decode(new Uint8Array(e.memory.buffer, at, size)))
  e.blood_free(at, size)
  const shimmers = paint(shown.marks, innerWidth, innerHeight, Math.min(devicePixelRatio || 1, 3), isCalm ? null : now)
  place(shown.controls)
  for (const ask of shown.asks) answer(ask)
  if (shown.moves || shimmers) wake()
}
function answer({ kind, at, body }) {
  if (kind === 'theme') { document.documentElement.dataset.theme = at; keep('theme', at) }
  else if (kind === 'remember') keep('view', body)
  else if (kind === 'cursor') stage.style.cursor = at
  else if (kind === 'copy') copied = body
  else if (kind === 'focus') requestAnimationFrame(() => fields.get(at)?.focus({ preventScroll: true }))
}
const keep = (name, value) => { try { localStorage.setItem(`${app.keep}-${name}`, value) } catch {} }
const kept = name => { try { return localStorage.getItem(`${app.keep}-${name}`) } catch { return null } }

/** The real elements behind what is drawn. Fields by label, buttons by place. */
const fields = new Map(), buttons = []
let ring = ''
function place(controls) {
  const live = new Set()
  let used = 0
  for (const one of controls) {
    if (!one.is_field) {
      const own = buttons[used] ??= access.appendChild(Object.assign(document.createElement('button'), { tabIndex: -1, type: 'button' }))
      used += 1
      own.hidden = false
      if (own.ariaLabel !== one.label) own.ariaLabel = one.label
      own.role = one.is_switch ? 'switch' : 'button'
      own.ariaChecked = one.is_switch ? String(one.is_on) : null
      own.ariaPressed = !one.is_switch && one.is_on ? 'true' : null
      own.dataset.at = `${one.at.x + one.at.w / 2} ${one.at.y + one.at.h / 2}`
      Object.assign(own.style, { left: `${one.at.x}px`, top: `${one.at.y}px`, width: `${one.at.w}px`, height: `${one.at.h}px` })
      continue
    }
    let own = fields.get(one.label)
    if (!own) {
      own = access.appendChild(Object.assign(document.createElement('input'), { tabIndex: -1, spellcheck: false, autocomplete: 'off', ariaLabel: one.label }))
      fields.set(one.label, own)
      own.addEventListener('input', () => tell(KIND.typed, 0, 0, 0, 0, 0, `${own.dataset.key}\n${own.value}`))
      own.addEventListener('focus', () => { tell(KIND.focus, 0, 0, 0, 0, 0, own.ariaLabel); own.select() })
      own.addEventListener('blur', () => tell(KIND.focus))
    }
    live.add(own)
    own.dataset.key = one.key
    if (document.activeElement !== own && own.value !== one.text) own.value = one.text
    const { at, room, look } = one
    Object.assign(own.style, {
      left: `${at.x}px`, top: `${at.y}px`, width: `${at.w}px`, height: `${at.h}px`, textAlign: look.align.toLowerCase(),
      paddingLeft: `${Math.max(0, room.x - at.x)}px`, paddingRight: `${Math.max(0, at.x + at.w - room.x - room.w)}px`, font: `${WEIGHTS[look.face] ?? 400} ${look.size}px ${FONT}`,
    })
  }
  for (let i = used; i < buttons.length; i += 1) buttons[i].hidden = true
  for (const [label, own] of fields) if (!live.has(own)) { fields.delete(label); own.remove() }
  // Tab moved the keyboard: onto a field, or off the one that had it.
  if (shown.focus !== ring) {
    ring = shown.focus
    if (fields.has(ring)) fields.get(ring).focus({ preventScroll: true })
    else if (typing(document.activeElement)) document.activeElement.blur()
  }
}

// What people do.
const typing = target => target instanceof HTMLInputElement
const mods = v => (v.ctrlKey || v.metaKey ? 1 : 0) | (v.shiftKey ? 2 : 0) | (v.altKey ? 4 : 0)
let typedAt = 0
addEventListener('keydown', v => {
  if (v.isComposing || ((v.ctrlKey || v.metaKey) && v.key !== 'Escape')) return
  const isQuick = v.timeStamp - typedAt < 700
  typedAt = v.timeStamp
  if (tell(KIND.key, mods(v), typing(v.target) ? 1 : 0, isQuick ? 1 : 0, 0, 0, v.key)) v.preventDefault()
  else if (typing(v.target) && (v.key === 'Enter' || v.key === 'Escape')) v.target.blur()
}, true)
// A screen reader presses the element itself, which arrives without a place.
access.addEventListener('click', v => {
  if (v.detail || !v.target.dataset.at) return
  const [x, y] = v.target.dataset.at.split(' ').map(Number)
  tell(KIND.move, 0, x, y); tell(KIND.down, 0, x, y, 1); tell(KIND.up, 0, x, y)
})
stage.addEventListener('wheel', v => {
  if (v.ctrlKey) return
  v.preventDefault()
  const unit = v.deltaMode === 1 ? 24 : v.deltaMode === 2 ? innerHeight : 1
  const [dx, dy] = v.shiftKey && !v.deltaX ? [v.deltaY, 0] : [v.deltaX, v.deltaY]
  tell(KIND.wheel, mods(v), v.clientX, v.clientY, dx * unit, dy * unit)
}, { passive: false })

/** A finger that moves scrolls and glides on after it lifts, unless the app took hold of something. */
let finger = null, gliding = 0
stage.addEventListener('pointerdown', v => {
  if (v.button || !v.isPrimary) return
  cancelAnimationFrame(gliding)
  const isTouch = v.pointerType === 'touch'
  if (!typing(v.target)) { v.preventDefault(); if (typing(document.activeElement)) document.activeElement.blur(); stage.setPointerCapture(v.pointerId) }
  if (isTouch) tell(KIND.move, 0, v.clientX, v.clientY)
  const used = tell(KIND.down, mods(v), v.clientX, v.clientY, v.detail || 1, isTouch ? 1 : 0)
  finger = isTouch && used !== 2 ? { x: v.clientX, y: v.clientY, fromX: v.clientX, fromY: v.clientY, time: v.timeStamp, vx: 0, vy: 0, scrolls: false } : null
})
stage.addEventListener('pointermove', v => {
  if (!v.isPrimary) return
  if (!finger) { tell(KIND.move, mods(v), v.clientX, v.clientY); return }
  if (!finger.scrolls) {
    if (Math.hypot(v.clientX - finger.fromX, v.clientY - finger.fromY) < 8) return
    finger.scrolls = true
    tell(KIND.cancel)
  }
  const [dx, dy, time] = [finger.x - v.clientX, finger.y - v.clientY, Math.max(1, v.timeStamp - finger.time)]
  Object.assign(finger, { x: v.clientX, y: v.clientY, time: v.timeStamp, vx: 0.6 * dx / time + 0.4 * finger.vx, vy: 0.6 * dy / time + 0.4 * finger.vy })
  tell(KIND.wheel, 0, finger.fromX, finger.fromY, dx, dy)
})
function lift(v) {
  if (!v.isPrimary) return
  const own = finger
  finger = null
  if (v.type === 'pointercancel') tell(KIND.cancel)
  tell(KIND.up, mods(v), v.clientX, v.clientY)
  if (v.pointerType === 'touch') tell(KIND.leave)
  if (!own?.scrolls || isCalm) return
  let last = performance.now()
  const step = now => {
    const passed = Math.min(40, now - last), slow = 0.996 ** passed
    last = now
    own.vx *= slow; own.vy *= slow
    if (Math.hypot(own.vx, own.vy) < 0.03) return
    if (tell(KIND.wheel, 0, own.fromX, own.fromY, own.vx * passed, own.vy * passed)) gliding = requestAnimationFrame(step)
  }
  gliding = requestAnimationFrame(step)
}
stage.addEventListener('pointerup', lift)
stage.addEventListener('pointercancel', lift)
stage.addEventListener('pointerleave', () => tell(KIND.leave))
addEventListener('copy', v => {
  if (typing(document.activeElement) || !tell(KIND.copy)) return
  frame(performance.now())
  if (copied === undefined) return
  v.clipboardData.setData('text/plain', copied)
  v.preventDefault()
  copied = undefined
})
const resize = () => tell(KIND.size, matchMedia('(pointer: coarse)').matches ? 1 : 0, innerWidth, innerHeight)
addEventListener('resize', resize)

measure()
resize()
const worn = kept('theme') ?? 'light', view = kept('view')
document.documentElement.dataset.theme = worn
tell(KIND.theme, 0, worn === 'dark' ? 1 : 0)
if (view) tell(KIND.remembered, 0, 0, 0, 0, 0, view)
