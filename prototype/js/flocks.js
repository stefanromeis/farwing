import * as THREE from 'three';
import { groundAt, height, waterLevel, noise } from './world.js';

// Vogelschwärme: ein Leitvogel fliegt Wasserstellen an, der Schwarm folgt locker.
const TAU = Math.PI * 2;

function findWater(x, z, minD, maxD) {
  let best = null;
  for (let i = 0; i < 60; i++) {
    const a = Math.random() * TAU, d = minD + Math.random() * (maxD - minD);
    const px = x + Math.cos(a) * d, pz = z + Math.sin(a) * d;
    if (waterLevel(px, pz) > height(px, pz) + 0.5) { best = { x: px, z: pz, water: true }; break; }
  }
  if (!best) {
    const a = Math.random() * TAU, d = minD + Math.random() * (maxD - minD);
    best = { x: x + Math.cos(a) * d, z: z + Math.sin(a) * d, water: false };
  }
  return best;
}

class Flock {
  constructor(scene, n, geo, mat) {
    this.n = n;
    this.lead = new THREE.Vector3();
    this.heading = 0; this.speed = 15;
    this.target = null;
    this.birds = Array.from({ length: n }, (_, i) => ({
      off: new THREE.Vector3((Math.random() - 0.5) * 30, (Math.random() - 0.5) * 8, (Math.random() - 0.5) * 30 + 8),
      pos: new THREE.Vector3(), prev: new THREE.Vector3(), phase: Math.random() * TAU, seed: Math.random() * 100,
    }));
    this.body = new THREE.InstancedMesh(geo.body, mat, n);
    this.wingL = new THREE.InstancedMesh(geo.wing, mat, n);
    this.wingR = new THREE.InstancedMesh(geo.wing, mat, n);
    for (const m of [this.body, this.wingL, this.wingR]) { m.frustumCulled = false; scene.add(m); }
    this.followT = 0; this.announced = false;
  }

  spawn(near, fwd) {
    const side = (Math.random() - 0.5) * 900;
    this.lead.set(near.x + fwd.x * 500 - fwd.z * side, 0, near.z + fwd.z * 500 + fwd.x * side);
    this.lead.y = groundAt(this.lead.x, this.lead.z) + 70;
    this.heading = Math.random() * TAU;
    this.target = findWater(this.lead.x, this.lead.z, 900, 3000);
    for (const b of this.birds) { b.pos.copy(this.lead).add(b.off); b.prev.copy(b.pos); }
  }

  update(dt, t) {
    const L = this.lead;
    const dx = this.target.x - L.x, dz = this.target.z - L.z, dist = Math.hypot(dx, dz);
    if (dist < 120) this.target = findWater(L.x, L.z, 900, 3000);
    // sanft zum Ziel drehen
    const want = Math.atan2(dx, dz);
    let dh = want - this.heading; dh = Math.atan2(Math.sin(dh), Math.cos(dh));
    const turn = Math.max(-0.35, Math.min(0.35, dh)) + noise(t * 0.05, this.n) * 0.15;
    this.heading += turn * dt;
    const fx = Math.sin(this.heading), fz = Math.cos(this.heading);
    L.x += fx * this.speed * dt; L.z += fz * this.speed * dt;
    const g = Math.max(groundAt(L.x, L.z), groundAt(L.x + fx * 150, L.z + fz * 150), groundAt(L.x + fx * 300, L.z + fz * 300) - 20);
    const nearWater = this.target.water && dist < 500;
    const agl = nearWater ? 12 : 55 + 45 * (noise(t * 0.03, this.n * 3) * 0.5 + 0.5);
    L.y += (g + agl - L.y) * Math.min(1, dt * 0.6);
    this.bank = turn;

    const m4 = new THREE.Matrix4(), q = new THREE.Quaternion(), e = new THREE.Euler(), one = new THREE.Vector3(1, 1, 1);
    const ws = new THREE.Matrix4(), dir = new THREE.Vector3();
    const cos = Math.cos(this.heading), sin = Math.sin(this.heading);
    this.birds.forEach((b, i) => {
      const o = b.off;
      const wob = 5;
      const tx = L.x + o.x * cos + o.z * sin + noise(t * 0.4, b.seed) * wob;
      const tz = L.z - o.x * sin + o.z * cos + noise(b.seed, t * 0.4) * wob;
      const ty = L.y + o.y + noise(t * 0.5 + b.seed, 7) * 3;
      b.prev.copy(b.pos);
      b.pos.x += (tx - b.pos.x) * Math.min(1, dt * 1.6);
      b.pos.y += (ty - b.pos.y) * Math.min(1, dt * 1.6);
      b.pos.z += (tz - b.pos.z) * Math.min(1, dt * 1.6);
      dir.subVectors(b.pos, b.prev);
      const yaw = Math.atan2(-dir.x, -dir.z), pitch = Math.atan2(dir.y, Math.hypot(dir.x, dir.z) + 1e-4);
      e.set(pitch * 0.6, yaw, -this.bank * 1.5, 'YXZ'); q.setFromEuler(e);
      m4.compose(b.pos, q, one);
      this.body.setMatrixAt(i, m4);
      // Wellenflug: Schlagphasen und Gleitphasen
      const flapping = noise(t * 0.6, b.seed) > -0.1;
      b.phase += dt * (flapping ? 11 : 0);
      const a = flapping ? Math.sin(b.phase) * 0.9 : 0.15;
      ws.makeRotationZ(a); this.wingR.setMatrixAt(i, m4.clone().multiply(ws));
      ws.makeRotationZ(a).premultiply(new THREE.Matrix4().makeScale(-1, 1, 1));
      this.wingL.setMatrixAt(i, m4.clone().multiply(ws));
    });
    for (const m of [this.body, this.wingL, this.wingR]) m.instanceMatrix.needsUpdate = true;
  }

  center(out) {
    out.set(0, 0, 0);
    for (const b of this.birds) out.add(b.pos);
    return out.multiplyScalar(1 / this.n);
  }
}

export class Flocks {
  constructor(scene, count = 3, size = 24) {
    const tri = pts => {
      const g = new THREE.BufferGeometry();
      g.setAttribute('position', new THREE.Float32BufferAttribute(pts, 3));
      g.computeVertexNormals();
      return g;
    };
    const geo = {
      body: new THREE.CylinderGeometry(0.035, 0.02, 0.24, 5).rotateX(Math.PI / 2),
      wing: tri([0.02, 0, -0.05, 0.32, 0, 0.04, 0.02, 0, 0.06]),
    };
    const mat = new THREE.MeshStandardMaterial({ color: 0x3a332b, roughness: 0.9, side: THREE.DoubleSide });
    this.flocks = Array.from({ length: count }, () => new Flock(scene, size, geo, mat));
    this.spawned = false;
    this.tmp = new THREE.Vector3();
    this.bonus = 0;
  }

  update(dt, t, flight, onFollow) {
    const fwd = flight.forward(new THREE.Vector3());
    fwd.y = 0; fwd.normalize();
    if (!this.spawned) { this.flocks.forEach(f => f.spawn(flight.pos, fwd)); this.spawned = true; }
    this.bonus = 0;
    for (const f of this.flocks) {
      if (f.lead.distanceTo(flight.pos) > 3800) f.spawn(flight.pos, fwd);
      f.update(dt, t);
      const c = f.center(this.tmp);
      const d = c.distanceTo(flight.pos);
      if (d < 50) {
        f.followT += dt;
        this.bonus = Math.max(this.bonus, 0.7 * (1 - d / 50));  // Mitflieger-Effekt
        if (f.followT > 3 && !f.announced) { f.announced = true; onFollow(f.target.water); }
      } else {
        f.followT = Math.max(0, f.followT - dt);
        if (d > 400) f.announced = false;
      }
    }
  }
}
