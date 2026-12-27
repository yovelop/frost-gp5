// Frost web on a phone: the on-screen keyboard either covers the page (Safari, Chrome on Android), so bars fixed to the
// bottom and full-screen dialogs end up behind it, or shrinks it (Brave on iOS), so the bars fill what is left. While a field is being
// typed in, <html data-keyboard> and three lengths say what part of the page is really visible; mobile.css and
// studio-phone.css lay the bars and dialogs out from them.
const PHONE = '(max-width: 760px), (max-width: 1000px) and (max-height: 500px)';
const NO_KEYBOARD = new Set(['button', 'checkbox', 'color', 'file', 'hidden', 'image', 'radio', 'range', 'reset', 'submit']);
const SMALLEST = 120;   // px: more than a browser's own bars, less than any keyboard

const typesText = e => !!e && !e.readOnly && !e.disabled
  && (e.tagName === 'TEXTAREA' || (e.tagName === 'INPUT' && !NO_KEYBOARD.has(e.type)) || e.isContentEditable === true);

/** The visible part of the page, in page px: null without a keyboard. `height` is the layout viewport's, `full` what it was before typing. */
export function keyboardArea(field, height, view, full = height) {
  if (!typesText(field) || full - view.height * view.scale < SMALLEST) return null;
  return { top: Math.max(0, view.offsetTop), height: view.height, bottom: Math.max(0, height - view.offsetTop - view.height) };
}

export function startPhoneKeyboard(doc = document, win = globalThis) {
  const view = win.visualViewport, root = doc.documentElement;
  if (!view) return;
  const phone = win.matchMedia(PHONE);
  let shown = false, full = { width: 0, height: 0 };
  const update = () => {
    const width = root.clientWidth, height = root.clientHeight;
    if (!typesText(doc.activeElement) || width !== full.width || height > full.height) full = { width, height };
    const area = phone.matches ? keyboardArea(doc.activeElement, height, view, full.height) : null;
    if (area) for (const [name, px] of Object.entries(area)) root.style.setProperty(`--kb-${name}`, `${Math.round(px)}px`);
    if (!!area !== shown) {
      shown = !!area; root.toggleAttribute('data-keyboard', shown);
      if (!shown) for (const name of ['top', 'height', 'bottom']) root.style.removeProperty(`--kb-${name}`);
    }
    // The Flat skins' page never scrolls, but iOS moves it to show the field and can leave it there (also after the blur,
    // while the keyboard is still closing).
    if (phone.matches && win.scrollY && !typesText(doc.activeElement) && win.getComputedStyle(root).overflowY === 'hidden') win.scrollTo(0, 0);
  };
  view.addEventListener('resize', update); view.addEventListener('scroll', update);
  doc.addEventListener('focusin', update);
  doc.addEventListener('focusout', () => win.setTimeout(update, 0));   // the next field may take the focus: the keyboard stays
  phone.addEventListener('change', update);
  update();
}
