const clamp = (x, a = -1, b = 1) => Math.min(b, Math.max(a, x));
const dz = (x, d = 0.1) => Math.sign(x) * Math.max(0, Math.abs(x) - d) / (1 - d);

// Führt Tastatur, Trackpad, Kopf und Arme zu einem Steuersignal zusammen.
export class Input {
  constructor() {
    this.keys = new Set();
    this.kb = { pitch: 0, roll: 0, look: 0 };
    this.mx = 0; this.my = 0; this.pointerActive = false; this.mouseDown = false;
    this.mouseSteer = false;
    this.onKey = null;
    addEventListener('keydown', e => {
      if (['Space', 'ArrowUp', 'ArrowDown', 'ArrowLeft', 'ArrowRight'].includes(e.code)) e.preventDefault();
      if (!this.keys.has(e.code) && this.onKey) this.onKey(e);
      this.keys.add(e.code);
    });
    addEventListener('keyup', e => this.keys.delete(e.code));
    addEventListener('blur', () => this.keys.clear());
    addEventListener('pointermove', e => {
      this.mx = e.clientX / innerWidth * 2 - 1;
      this.my = e.clientY / innerHeight * 2 - 1;
      this.pointerActive = true;
    });
    document.addEventListener('pointerleave', () => { this.pointerActive = false; });
    addEventListener('pointerdown', e => { if (e.target.tagName === 'CANVAS') this.mouseDown = true; });
    addEventListener('pointerup', () => { this.mouseDown = false; });
  }

  k(code) { return this.keys.has(code); }

  compute(dt, mode, tracker) {
    const kp = (this.k('KeyW') || this.k('ArrowUp') ? 1 : 0) - (this.k('KeyS') || this.k('ArrowDown') ? 1 : 0);
    const kr = (this.k('KeyD') || this.k('ArrowRight') ? 1 : 0) - (this.k('KeyA') || this.k('ArrowLeft') ? 1 : 0);
    this.kb.pitch += (kp - this.kb.pitch) * Math.min(1, dt * (kp ? 3 : 5));
    this.kb.roll += (kr - this.kb.roll) * Math.min(1, dt * (kr ? 3 : 5));

    const kl = (this.k('KeyE') ? 1 : 0) - (this.k('KeyQ') ? 1 : 0);
    this.kb.look += (kl - this.kb.look) * Math.min(1, dt * 3);
    let pitch = 0, roll = 0, flap = 0, tuck = 0, look = this.kb.look;
    if (mode === 'keys' && this.mouseSteer && this.pointerActive) {
      pitch = clamp(dz(-this.my * 1.25));
      roll = clamp(dz(this.mx * 1.25));
      if (this.mouseDown) flap = 1;
    }
    if (mode !== 'keys' && tracker.head.valid) {
      pitch = tracker.head.pitch; roll = tracker.head.turn; flap = tracker.head.mouth;
      look = Math.max(-1, Math.min(1, look + tracker.head.look));
    }
    if (mode === 'arms' && tracker.arms.valid) {
      roll = clamp(tracker.arms.roll * 0.85 + roll * 0.3);
      flap = Math.max(flap, tracker.arms.flap);
      tuck = Math.max(tuck, tracker.arms.tuck);
    }
    pitch = clamp(pitch + this.kb.pitch);
    roll = clamp(roll + this.kb.roll);
    if (this.k('Space')) flap = 1;
    if (this.k('ShiftLeft') || this.k('ShiftRight')) tuck = 1;
    if (pitch < -0.8) tuck = Math.max(tuck, (-pitch - 0.8) * 5);
    return { pitch, roll, look, flap: clamp(flap, 0, 1), tuck: clamp(tuck, 0, 1) };
  }
}
