import * as THREE from 'three';
import { height, groundAt, waterLevel, thermalLift, noise } from './world.js';

const G = 9.81;

// Vereinfachtes, energiebasiertes Flugmodell:
// Höhe ↔ Geschwindigkeit, Gleitzahl ~11, Thermik und Hangaufwind, Sturzflug bis ~400 km/h.
export class Flight {
  constructor() { this.reset(); }

  reset() {
    this.pos = new THREE.Vector3(0, 240, 0);
    this.vel = new THREE.Vector3();
    this.yaw = 0; this.pitch = -0.05; this.roll = 0;
    this.speed = 19; this.climb = 0; this.agl = 200;
    this.grounded = false;
    this.flapPhase = 0; this.flapAmt = 0; this.tuck = 0;
    this.updraft = 0; this.flapEvent = false; this.splash = 0;
    this.thermalFactor = 1; this.extraLift = 0;
  }

  forward(out) {
    const cp = Math.cos(this.pitch);
    return out.set(-Math.sin(this.yaw) * cp, Math.sin(this.pitch), -Math.cos(this.yaw) * cp);
  }

  update(dt, c, wind, t) {
    const k = r => Math.min(1, dt * r);

    if (this.grounded) {
      this.speed = 0; this.roll *= 1 - k(4); this.tuck = 0;
      this.pitch += (0.15 - this.pitch) * k(3);
      this.yaw -= c.roll * 1.5 * dt;
      this.flapAmt += (c.flap - this.flapAmt) * k(6);
      if (c.flap > 0.4 || c.pitch > 0.6) {
        this.grounded = false; this.speed = 11; this.pitch = 0.5; this.pos.y += 0.8; this.flapAmt = 1;
      } else {
        this.pos.y = groundAt(this.pos.x, this.pos.z) + 0.5;
        this.agl = 0.5; this.climb = 0; this.updraft = 0;
        this.advancePhase(dt);
        return;
      }
    }

    this.tuck += (c.tuck - this.tuck) * k(3);
    const ft = c.flap * (1 - 0.8 * this.tuck);
    this.flapAmt += (ft - this.flapAmt) * k(ft > this.flapAmt ? 7 : 2.5);

    // Turbulenz: stärker bei Wind, in Thermiken und in Bodennähe
    const turb = 0.15 + wind.speed * 0.025 + Math.abs(this.updraft) * 0.04 + (this.agl < 40 ? 0.15 : 0);
    const tr = noise(t * 1.9, 3.7) * turb, tp = noise(t * 1.6, 8.1) * turb * 0.5;

    const maxRoll = 1.05 * (1 - 0.45 * this.tuck);
    this.roll += (c.roll * maxRoll - this.roll) * k(2.4) + tr * dt * 2;

    let pt = c.pitch >= 0 ? c.pitch * 0.55 : c.pitch * (0.55 + 0.8 * this.tuck);
    if (this.tuck > 0.25) pt = Math.min(pt, -this.tuck * 1.25);
    const stall = 9.5;
    if (this.speed < stall) pt = Math.min(pt, -0.05 - 0.6 * (stall - this.speed) / stall);
    this.pitch += (pt - this.pitch) * k(1.8) + tp * dt * 2;

    this.yaw -= G * Math.tan(this.roll) / Math.max(this.speed, 7) * dt;

    const drag = 0.0042 * (1 - this.tuck) + 0.00075 * this.tuck + 0.0008 * Math.abs(this.roll);
    const thrust = this.flapAmt * 9 * Math.max(0, 1 - this.speed / 34);
    this.speed += (-G * Math.sin(this.pitch) - drag * this.speed * this.speed + thrust) * dt;
    this.speed = Math.min(Math.max(this.speed, 0), 125);

    // Aufwinde
    const p = this.pos, e = 4;
    const th = thermalLift(p.x, p.y, p.z, wind.vec) * this.thermalFactor;
    const hx = (height(p.x + e, p.z) - height(p.x - e, p.z)) / (2 * e);
    const hz = (height(p.x, p.z + e) - height(p.x, p.z - e)) / (2 * e);
    const ridge = Math.max(-2.5, wind.vec.x * hx + wind.vec.z * hz) * Math.exp(-Math.max(0, this.agl) / 70);
    this.updraft = th + ridge + this.extraLift;

    const slowSink = Math.max(0, 12 - this.speed) * 0.35 * (1 - this.flapAmt * 0.7);
    this.forward(this.vel).multiplyScalar(this.speed);
    this.vel.x += wind.vec.x; this.vel.z += wind.vec.z;   // der Vogel treibt mit der Luftmasse
    this.vel.y += this.updraft + this.flapAmt * 1.2 - slowSink;
    p.addScaledVector(this.vel, dt);

    const th0 = height(p.x, p.z), wl = waterLevel(p.x, p.z);
    const onWater = wl > th0;
    const gh = Math.max(th0, wl);
    this.agl = p.y - gh;
    this.overWater = onWater;
    if (this.agl < 0.5) {
      p.y = gh + 0.5; this.agl = 0.5;
      if (this.pitch < 0) this.pitch *= 0.3;
      if (onWater) {
        // Wasser trägt nicht: abbremsen, bei zu wenig Tempo automatisch wieder hochschlagen
        if (this.splashCool <= 0) { this.splash = Math.min(1, this.speed / 25); this.splashCool = 0.6; }
        this.speed *= Math.exp(-dt * 1.5);
        if (this.speed < 8) { this.speed = 11; this.pitch = 0.45; this.flapAmt = 1; p.y += 0.5; }
      } else {
        this.speed *= Math.exp(-dt * (this.speed < 12 ? 3 : 0.8));
        if (this.speed < 8 && c.flap < 0.3) this.grounded = true;
      }
    }
    this.splashCool = (this.splashCool || 0) - dt;
    this.climb += (this.vel.y - this.climb) * k(2);
    this.advancePhase(dt);
  }

  advancePhase(dt) {
    if (this.flapAmt < 0.03) return;
    const TAU = Math.PI * 2, prev = this.flapPhase;
    this.flapPhase += dt * TAU * (3.6 + this.flapAmt * 1.2);
    if (Math.floor(prev / TAU) !== Math.floor(this.flapPhase / TAU)) this.flapEvent = true;
  }
}
