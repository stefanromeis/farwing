import * as THREE from 'three';
import { height, hs, mulberry } from './world.js';

// Falkennester auf Tafelbergen: erstes Erkundungsziel.
const CELL = 1400;
const STORE = 'farwing.nests';
const cache = new Map();

function nestCell(ci, cj) {
  const key = ci + ',' + cj;
  if (cache.has(key)) return cache.get(key);
  const r = mulberry((Math.imul(ci, 15485863) ^ Math.imul(cj, 32452843) ^ 0x2f6b) | 0);
  let nest = null;
  for (let i = 0; i < 40 && !nest; i++) {
    const x = (ci + r()) * CELL, z = (cj + r()) * CELL;
    const h = height(x, z);
    if (hs.mesa < 0.97) continue;
    // flach genug?
    const e = 3;
    if (Math.abs(height(x + e, z) - h) > 0.8 || Math.abs(height(x, z + e) - h) > 0.8) continue;
    nest = { id: key, x, y: h, z };
  }
  cache.set(key, nest);
  return nest;
}

function loadFound() {
  try { return new Set(JSON.parse(localStorage.getItem(STORE) || '[]')); } catch { return new Set(); }
}

export class Nests {
  constructor(scene) {
    this.scene = scene;
    this.found = loadFound();
    this.objects = new Map();
    this.markers = true;
    this.nearest = null;
    this.timer = 0;
    this.time = 0;

    const twig = new THREE.MeshStandardMaterial({ color: 0x5a4330, roughness: 1 });
    const egg = new THREE.MeshStandardMaterial({ color: 0xc8a27a, roughness: 0.6 });
    this.template = new THREE.Group();
    const ring = new THREE.Mesh(new THREE.TorusGeometry(0.42, 0.14, 7, 18), twig);
    ring.rotation.x = Math.PI / 2; ring.position.y = 0.1;
    const bed = new THREE.Mesh(new THREE.CylinderGeometry(0.38, 0.3, 0.1, 14), twig);
    bed.position.y = 0.03;
    this.template.add(ring, bed);
    for (let i = 0; i < 3; i++) {
      const e = new THREE.Mesh(new THREE.SphereGeometry(0.05, 10, 8), egg);
      e.scale.set(1, 1.3, 1);
      e.position.set(Math.cos(i * 2.1) * 0.1, 0.12, Math.sin(i * 2.1) * 0.1);
      this.template.add(e);
    }
    this.template.traverse(o => { if (o.isMesh) { o.castShadow = true; o.receiveShadow = true; } });

    // Dezenter Lichtschein als Markierung (sichtbar durch den Dunst)
    this.beaconMat = new THREE.ShaderMaterial({
      uniforms: { uTime: { value: 0 }, uFade: { value: 1 } },
      vertexShader: `varying float vH; void main(){ vH = uv.y; gl_Position = projectionMatrix * modelViewMatrix * vec4(position, 1.0); }`,
      fragmentShader: `uniform float uTime; uniform float uFade; varying float vH;
        void main(){ float a = (1.0 - vH) * (0.55 + 0.45 * sin(uTime * 2.0 + vH * 6.0)) * 0.35 * uFade;
          gl_FragColor = vec4(1.0, 0.78, 0.45, a); }`,
      transparent: true, depthWrite: false, blending: THREE.AdditiveBlending, side: THREE.DoubleSide, fog: false,
    });
    this.beaconGeo = new THREE.CylinderGeometry(1.2, 2.2, 160, 16, 1, true).translate(0, 80, 0);
  }

  get count() { return this.found.size; }

  save() { try { localStorage.setItem(STORE, JSON.stringify([...this.found])); } catch { /* egal */ } }

  update(dt, flight, onFound) {
    this.time += dt;
    this.beaconMat.uniforms.uTime.value = this.time;
    const p = flight.pos;
    this.timer -= dt;
    if (this.timer <= 0) {
      this.timer = 1;
      const R = 5000, keep = new Set();
      const c0 = Math.floor((p.x - R) / CELL), c1 = Math.floor((p.x + R) / CELL);
      const r0 = Math.floor((p.z - R) / CELL), r1 = Math.floor((p.z + R) / CELL);
      let best = null, bestD = Infinity;
      for (let j = r0; j <= r1; j++) for (let i = c0; i <= c1; i++) {
        const n = nestCell(i, j);
        if (!n) continue;
        const d = Math.hypot(n.x - p.x, n.z - p.z);
        if (!this.found.has(n.id) && d < bestD) { best = n; bestD = d; }
        if (d > 3200) continue;
        keep.add(n.id);
        if (!this.objects.has(n.id)) {
          const g = this.template.clone();
          g.position.set(n.x, n.y - 0.05, n.z);
          const beacon = new THREE.Mesh(this.beaconGeo, this.beaconMat);
          beacon.position.copy(g.position);
          this.scene.add(g, beacon);
          this.objects.set(n.id, { g, beacon, n });
        }
      }
      for (const [id, o] of this.objects) if (!keep.has(id)) { this.scene.remove(o.g, o.beacon); this.objects.delete(id); }
      this.nearest = best;
    }
    for (const o of this.objects.values()) {
      const d = Math.hypot(o.n.x - p.x, o.n.z - p.z);
      o.beacon.visible = this.markers && !this.found.has(o.n.id) && d > 40;
      if (!this.found.has(o.n.id) && d < 7 && Math.abs(p.y - o.n.y) < 4 && (flight.grounded || flight.speed < 12)) {
        this.found.add(o.n.id);
        this.save();
        if (this.nearest === o.n) this.nearest = null;
        this.timer = 0;
        onFound(this.found.size);
      }
    }
  }
}
