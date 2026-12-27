// The phone keyboard's area: only for a field that is typed in, and only when the visible part really shrank.
import assert from 'node:assert/strict';
import { keyboardArea } from '../../web/phone_keyboard.js';

const text = { tagName: 'INPUT', type: 'text' }, view = (height, offsetTop = 0, scale = 1) => ({ height, offsetTop, scale });
assert.deepEqual(keyboardArea(text, 844, view(524)), { top: 0, height: 524, bottom: 320 });
assert.deepEqual(keyboardArea(text, 844, view(524, 200)), { top: 200, height: 524, bottom: 120 }, 'iOS moved the page up');
assert.equal(keyboardArea(text, 844, view(524, 330)).bottom, 0);
assert.ok(keyboardArea({ tagName: 'TEXTAREA' }, 844, view(524)));
assert.equal(keyboardArea(text, 844, view(780)), null, "the browser's own bars are not a keyboard");
assert.equal(keyboardArea(text, 844, view(422, 0, 2)), null, 'a pinch zoom is not a keyboard');
assert.deepEqual(keyboardArea(text, 378, view(378), 760), { top: 0, height: 378, bottom: 0 }, 'a browser that shrinks the page');
for (const field of [null, { tagName: 'BODY' }, { tagName: 'BUTTON' }, { tagName: 'INPUT', type: 'range' }, { ...text, readOnly: true }]) assert.equal(keyboardArea(field, 844, view(524)), null);
console.log('Phone keyboard area checks passed');
