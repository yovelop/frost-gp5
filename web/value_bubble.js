// A finger covers the knob it turns and the number under it: while a knob or slider is dragged by touch, its value floats
// above it in large type. A mouse covers nothing, so it gets no bubble.
const GAP = 12, FINGER = 48, EDGE = 8;   // px: over the control, over the middle of the fingertip, from the screen's edges

/** Where the bubble goes (left, top): over the control, or over the finger once that is higher; beside it at the top of the screen. */
export function bubblePlace(control, finger, size, screen) {
  const inside = x => Math.min(screen.width - EDGE - size.width, Math.max(EDGE, x));
  const top = Math.min(control.top - GAP, finger.y - FINGER) - size.height;
  if (top >= EDGE) return { left: inside(control.left + control.width / 2 - size.width / 2), top };
  const room = finger.x + FINGER + size.width + EDGE <= screen.width;
  return { left: inside(room ? finger.x + FINGER : finger.x - FINGER - size.width), top: EDGE };
}

let box = null, stop = null;
/** Show `read()` for the drag that starts with pointerdown `ev` on `control`. Call the result after each move. */
export function valueBubble(ev, control, read) {
  if (ev.pointerType !== 'touch' && ev.pointerType !== 'pen') return () => {};
  stop?.();
  if (!box) {
    box = document.createElement('div'); box.className = 'valuebubble';
    box.setAttribute('aria-hidden', 'true'); box.setAttribute('data-i18n-skip', '');   // the range input says its value itself
    document.body.append(box);
  }
  const id = ev.pointerId;
  const paint = e => {
    if (!stop || e.pointerId !== id) return;
    box.textContent = read();
    const at = bubblePlace(control.getBoundingClientRect(), { x: e.clientX, y: e.clientY }, { width: box.offsetWidth, height: box.offsetHeight }, { width: innerWidth, height: innerHeight });
    box.style.left = `${Math.round(at.left)}px`; box.style.top = `${Math.round(at.top)}px`;
  };
  // on the window: the bubble goes even if the control was redrawn under the finger
  const end = e => { if (e.pointerId === id) stop?.(); };
  stop = () => { stop = null; box.hidden = true; for (const type of ['pointerup', 'pointercancel']) removeEventListener(type, end, true); };
  for (const type of ['pointerup', 'pointercancel']) addEventListener(type, end, true);
  box.hidden = false; paint(ev);
  return paint;
}
