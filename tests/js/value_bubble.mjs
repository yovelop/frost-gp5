// The floating knob value: above the control and the finger, inside the screen, only for touch.
import assert from 'node:assert/strict';
import { bubblePlace, valueBubble } from '../../web/value_bubble.js';

const size = { width: 100, height: 50 }, screen = { width: 390, height: 800 }, knob = { left: 100, top: 400, width: 60 };
assert.deepEqual(bubblePlace(knob, { x: 130, y: 430 }, size, screen), { left: 80, top: 332 }, 'over the finger on the knob');
assert.deepEqual(bubblePlace(knob, { x: 130, y: 560 }, size, screen), { left: 80, top: 338 }, 'over the knob when the finger went down');
assert.deepEqual(bubblePlace(knob, { x: 130, y: 300 }, size, screen), { left: 80, top: 202 }, 'over a finger that went up');
assert.equal(bubblePlace({ ...knob, left: 0 }, { x: 30, y: 430 }, size, screen).left, 8);
assert.equal(bubblePlace({ ...knob, left: 330 }, { x: 360, y: 430 }, size, screen).left, 282);
assert.deepEqual(bubblePlace(knob, { x: 130, y: 60 }, size, screen), { left: 178, top: 8 }, 'beside the finger at the top');
assert.deepEqual(bubblePlace(knob, { x: 360, y: 60 }, size, screen), { left: 212, top: 8 }, 'on its other side at the right edge');
valueBubble({ pointerType: 'mouse' }, null, () => assert.fail('no bubble for a mouse'))({});
console.log('Floating knob value checks passed');
