import * as THREE from 'three';
import { mulberry, smoothstep, lerp, noise, thermalsNear } from './world.js';

const TAU = Math.PI * 2;

// ---------- Wetterlagen ----------
// cover: Bewölkungsgrad · dark: Wolkendicke · wind: Grundwind m/s · dust: Sandsturm · rain · storm: Blitze · cu: Quellwolken über Thermik
export const WEATHER = [
  { id: 'clear', name: 'Klar', cover: 0.03, dark: 0.0, wind: 3, dust: 0, rain: 0, storm: 0, cu: 0.35, w: 3 },
  { id: 'cumulus', name: 'Quellwolken', cover: 0.2, dark: 0.08, wind: 5, dust: 0, rain: 0, storm: 0, cu: 1, w: 4 },
  { id: 'overcast', name: 'Bewölkt', cover: 0.82, dark: 0.5, wind: 7, dust: 0.05, rain: 0, storm: 0, cu: 0, w: 1.5 },
  { id: 'shower', name: 'Regenschauer', cover: 0.9, dark: 0.72, wind: 9, dust: 0, rain: 0.75, storm: 0, cu: 0, w: 1 },
  { id: 'storm', name: 'Gewitter', cover: 0.97, dark: 0.93, wind: 14, dust: 0.08, rain: 1, storm: 1, cu: 0, w: 0.6 },
  { id: 'sand', name: 'Sandsturm', cover: 0.12, dark: 0.15, wind: 18, dust: 1, rain: 0, storm: 0, cu: 0, w: 1 },
];
const KEYS = ['cover', 'dark', 'wind', 'dust', 'rain', 'storm', 'cu'];

// ---------- Kachelbares Bewölkungsfeld (gleich verteilt: cover = bedeckter Anteil) ----------
export const CLOUD_TILE = 14000;
const TN = 256;
const field = new Float32Array(TN * TN);
(() => {
  const r = mulberry(4242), waves = [];
  for (let i = 0; i < 48; i++) {
    const kx = Math.round((r() - 0.5) * 28), ky = Math.round((r() - 0.5) * 28);
    if (!kx && !ky) continue;
    waves.push([kx, ky, r() * TAU, 1 / Math.pow(Math.hypot(kx, ky), 1.15)]);
  }
  for (let y = 0; y < TN; y++) for (let x = 0; x < TN; x++) {
    let s = 0;
    for (const [kx, ky, p, a] of waves) s += a * Math.sin(TAU * (kx * x + ky * y) / TN + p);
    field[y * TN + x] = s;
  }
  // Histogramm-Ausgleich
  const order = Array.from(field.keys()).sort((a, b) => field[a] - field[b]);
  order.forEach((idx, rank) => { field[idx] = rank / (order.length - 1); });
})();

function sampleField(u, v) {
  u = (u % 1 + 1) % 1 * TN; v = (v % 1 + 1) % 1 * TN;
  const x0 = Math.floor(u), y0 = Math.floor(v), fx = u - x0, fy = v - y0;
  const x1 = (x0 + 1) % TN, y1 = (y0 + 1) % TN;
  const a = field[y0 * TN + x0], b = field[y0 * TN + x1], c = field[y1 * TN + x0], d = field[y1 * TN + x1];
  return lerp(lerp(a, b, fx), lerp(c, d, fx), fy);
}

const fieldTex = (() => {
  const d = new Uint8Array(TN * TN * 4);
  for (let i = 0; i < TN * TN; i++) { const v = field[i] * 255; d[i * 4] = v; d[i * 4 + 1] = v; d[i * 4 + 2] = v; d[i * 4 + 3] = 255; }
  const t = new THREE.DataTexture(d, TN, TN);
  t.wrapS = t.wrapT = THREE.RepeatWrapping;
  t.magFilter = t.minFilter = THREE.LinearFilter;
  t.needsUpdate = true;
  return t;
})();

// Geteilte Uniforms für Wolkenschatten auf Gelände und Wasser
export const cloudUniforms = {
  uCloudTex: { value: fieldTex },
  uCloudOff: { value: new THREE.Vector2() },
  uCloudCover: { value: 0 },
  uCloudSun: { value: new THREE.Vector3(0, 1, 0) },
  uCloudH: { value: 1400 },
  uCloudShadow: { value: 0 },
};
export const CLOUD_SHADOW_GLSL = `
uniform sampler2D uCloudTex; uniform vec2 uCloudOff; uniform float uCloudCover;
uniform vec3 uCloudSun; uniform float uCloudH; uniform float uCloudShadow;
float cloudShadow(vec3 wp){
  if(uCloudShadow < 0.001) return 1.0;
  vec3 s = normalize(uCloudSun);
  vec2 p = wp.xz + s.xz / max(s.y, 0.15) * max(uCloudH - wp.y, 0.0);
  float f = texture2D(uCloudTex, (p - uCloudOff) / ${CLOUD_TILE}.0).r;
  float c = smoothstep(1.0 - uCloudCover - 0.05, 1.0 - uCloudCover + 0.07, f);
  return 1.0 - c * uCloudShadow;
}
`;

// ---------- Wolken als Billboard-Puffs ----------
function puffTexture() {
  const N = 128, cv = document.createElement('canvas'); cv.width = cv.height = N;
  const ctx = cv.getContext('2d'), img = ctx.createImageData(N, N);
  for (let y = 0; y < N; y++) for (let x = 0; x < N; x++) {
    const dx = x / N * 2 - 1, dy = y / N * 2 - 1, r = Math.hypot(dx, dy);
    const n = 0.65 + 0.35 * (noise(x * 0.06, y * 0.06) * 0.6 + noise(x * 0.15 + 9, y * 0.15) * 0.4);
    const a = Math.max(0, 1 - r) ** 1.6 * n;
    const i = (y * N + x) * 4;
    img.data[i] = img.data[i + 1] = img.data[i + 2] = 255; img.data[i + 3] = Math.min(255, a * 300);
  }
  ctx.putImageData(img, 0, 0);
  return new THREE.CanvasTexture(cv);
}

function makeCloudMesh(max, tex) {
  const base = new THREE.PlaneGeometry(1, 1);
  const g = new THREE.InstancedBufferGeometry();
  g.index = base.index;
  g.setAttribute('position', base.attributes.position);
  g.setAttribute('uv', base.attributes.uv);
  const iPos = new THREE.InstancedBufferAttribute(new Float32Array(max * 3), 3).setUsage(THREE.DynamicDrawUsage);
  const iData = new THREE.InstancedBufferAttribute(new Float32Array(max * 4), 4).setUsage(THREE.DynamicDrawUsage);
  g.setAttribute('iPos', iPos); g.setAttribute('iData', iData);
  g.instanceCount = 0;
  const uniforms = {
    uTex: { value: tex }, uOffset: { value: new THREE.Vector3() }, uCam: { value: new THREE.Vector3() },
    uLit: { value: new THREE.Color(1, 1, 1) }, uShadow: { value: new THREE.Color(0.5, 0.55, 0.6) },
    uFogColor: { value: new THREE.Color() }, uSunView: { value: new THREE.Vector3(0, 1, 0) },
    uFar: { value: 6000 }, uOpacity: { value: 1 },
  };
  const mat = new THREE.ShaderMaterial({
    uniforms, transparent: true, depthWrite: false,
    vertexShader: `
      attribute vec3 iPos; attribute vec4 iData;
      uniform vec3 uOffset; uniform vec3 uCam;
      varying vec2 vUv; varying vec2 vQ; varying float vShade; varying float vAlpha; varying float vDist;
      void main(){
        vec3 c = iPos + uOffset;
        vec4 mv = viewMatrix * vec4(c, 1.0);
        float ang = iData.z * 6.2831;
        vec2 q = vec2(position.x * cos(ang) - position.y * sin(ang), position.x * sin(ang) + position.y * cos(ang));
        mv.xy += q * iData.x;
        gl_Position = projectionMatrix * mv;
        vUv = uv; vQ = q * 2.0; vShade = iData.y; vAlpha = iData.w; vDist = length(c - uCam);
      }`,
    fragmentShader: `
      uniform sampler2D uTex; uniform vec3 uLit; uniform vec3 uShadow; uniform vec3 uFogColor;
      uniform vec3 uSunView; uniform float uFar; uniform float uOpacity;
      varying vec2 vUv; varying vec2 vQ; varying float vShade; varying float vAlpha; varying float vDist;
      void main(){
        float a = texture2D(uTex, vUv).a * vAlpha * uOpacity;
        a *= smoothstep(25.0, 140.0, vDist) * (1.0 - smoothstep(uFar * 0.75, uFar, vDist));
        if(a < 0.004) discard;
        vec3 n = normalize(vec3(vQ, sqrt(max(0.0, 1.0 - dot(vQ, vQ))) + 0.3));
        float l = clamp(dot(n, normalize(uSunView)) * 0.5 + 0.5, 0.0, 1.0);
        float light = clamp(mix(0.25, 1.0, vShade) * mix(0.55, 1.15, l), 0.0, 1.0);
        vec3 col = mix(uShadow, uLit, light);
        col = mix(col, uFogColor, smoothstep(uFar * 0.45, uFar, vDist) * 0.8);
        gl_FragColor = vec4(col, a);
        #include <tonemapping_fragment>
        #include <colorspace_fragment>
      }`,
  });
  const mesh = new THREE.Mesh(g, mat);
  mesh.frustumCulled = false;
  mesh.renderOrder = 1;
  return { mesh, g, iPos, iData, uniforms, max };
}

export class Weather {
  constructor(scene) {
    this.index = 1;
    this.target = WEATHER[1];
    this.p = { ...WEATHER[1] };
    this.auto = true;
    this.autoT = 200 + Math.random() * 200;
    this.offset = new THREE.Vector3();      // Wolkendrift
    this.flash = 0; this.flashSeq = []; this.stormT = 6;
    this.onThunder = null; this.pendingThunder = [];
    this.inCloud = 0;
    this.base = 1300; this.thick = 300;

    const tex = puffTexture();
    this.layer = makeCloudMesh(4000, tex);
    this.cumulus = makeCloudMesh(2000, tex);
    scene.add(this.layer.mesh, this.cumulus.mesh);
    this.rebuildT = 0;
    this.cuList = [];

    // Regen
    const n = 4000, box = new THREE.Vector3(70, 50, 70);
    const pos = new Float32Array(n * 2 * 3), end = new Float32Array(n * 2);
    for (let i = 0; i < n; i++) {
      const x = Math.random() * box.x, y = Math.random() * box.y, z = Math.random() * box.z;
      pos.set([x, y, z, x, y, z], i * 6); end[i * 2] = 0; end[i * 2 + 1] = 1;
    }
    const rg = new THREE.BufferGeometry();
    rg.setAttribute('position', new THREE.BufferAttribute(pos, 3));
    rg.setAttribute('aEnd', new THREE.BufferAttribute(end, 1));
    this.rainU = {
      uOff: { value: new THREE.Vector3() }, uCam: { value: new THREE.Vector3() }, uBox: { value: box },
      uVel: { value: new THREE.Vector3(0, -11, 0) }, uOpacity: { value: 0 }, uColor: { value: new THREE.Color(0.75, 0.78, 0.82) },
    };
    this.rain = new THREE.LineSegments(rg, new THREE.ShaderMaterial({
      uniforms: this.rainU, transparent: true, depthWrite: false,
      vertexShader: `
        attribute float aEnd; uniform vec3 uOff; uniform vec3 uCam; uniform vec3 uBox; uniform vec3 uVel;
        varying float vA;
        void main(){
          vec3 rel = mod(position + uOff - uCam + uBox * 0.5, uBox) - uBox * 0.5;
          vec3 wp = uCam + rel - normalize(uVel) * aEnd * 1.1;
          gl_Position = projectionMatrix * viewMatrix * vec4(wp, 1.0);
          vA = (1.0 - smoothstep(0.25, 0.5, length(rel / uBox))) * mix(0.2, 1.0, aEnd);
        }`,
      fragmentShader: `uniform float uOpacity; uniform vec3 uColor; varying float vA;
        void main(){ gl_FragColor = vec4(uColor, vA * uOpacity);
          #include <tonemapping_fragment>
          #include <colorspace_fragment>
        }`,
    }));
    this.rain.frustumCulled = false;
    scene.add(this.rain);
  }

  set(i) {
    this.index = (i + WEATHER.length) % WEATHER.length;
    this.target = WEATHER[this.index];
    this.autoT = 180 + Math.random() * 260;
    return this.target;
  }
  next() { return this.set(this.index + 1); }

  pickRandom() {
    const total = WEATHER.reduce((s, w) => s + w.w, 0);
    let r = Math.random() * total;
    for (let i = 0; i < WEATHER.length; i++) { r -= WEATHER[i].w; if (r <= 0) return i === this.index ? (i + 1) % WEATHER.length : i; }
    return 0;
  }

  // Bewölkung (0..1) an einem Weltpunkt
  coverageAt(x, z) {
    const f = sampleField((x - this.offset.x) / CLOUD_TILE, (z - this.offset.z) / CLOUD_TILE);
    const c = this.p.cover;
    return smoothstep(1 - c - 0.05, 1 - c + 0.07, f);
  }

  update(dt, camera, focus, sunDir, windVec, look) {
    const p = this.p, k = Math.min(1, dt * 0.06);
    for (const key of KEYS) p[key] += (this.target[key] - p[key]) * k;
    if (this.auto) { this.autoT -= dt; if (this.autoT <= 0) { this.set(this.pickRandom()); this.changed = true; } }

    this.base = 1350 - p.dark * 450;
    this.thick = 220 + p.dark * 500 + p.storm * 900;

    // Wolken ziehen mit dem Höhenwind
    this.offset.x += windVec.x * 1.6 * dt; this.offset.z += windVec.z * 1.6 * dt;

    // Gewitter: Blitze und verzögerter Donner
    if (p.storm > 0.5) {
      this.stormT -= dt;
      if (this.stormT <= 0) {
        this.stormT = 4 + Math.random() * 11;
        const t0 = performance.now() / 1000;
        this.flashSeq = [[t0, 1], [t0 + 0.08, 0.15], [t0 + 0.14, 0.9], [t0 + 0.3, 0]];
        const dist = 400 + Math.random() * 3000;
        this.pendingThunder.push([t0 + dist / 340, 1 - dist / 4000]);
      }
    }
    const now = performance.now() / 1000;
    if (this.flashSeq.length) {
      while (this.flashSeq.length > 1 && now > this.flashSeq[1][0]) this.flashSeq.shift();
      this.flash = now >= this.flashSeq[0][0] ? this.flashSeq[0][1] : 0;
      if (this.flashSeq.length === 1 && now > this.flashSeq[0][0]) { this.flash = 0; this.flashSeq = []; }
    } else this.flash *= Math.exp(-dt * 20);
    this.pendingThunder = this.pendingThunder.filter(([t, s]) => {
      if (now < t) return true;
      if (this.onThunder) this.onThunder(s);
      return false;
    });

    // Schatten-Uniforms
    const cu = cloudUniforms;
    cu.uCloudOff.value.set(this.offset.x, this.offset.z);
    cu.uCloudCover.value = p.cover;
    cu.uCloudSun.value.copy(sunDir);
    cu.uCloudH.value = this.base + this.thick * 0.4;
    cu.uCloudShadow.value = sunDir.y > 0 ? 0.62 * (1 - p.dark * 0.6) : 0;

    // Puffs neu verteilen
    this.rebuildT -= dt;
    if (this.rebuildT <= 0) { this.rebuildT = 0.5; this.rebuild(camera.position, windVec); }

    // Material-Uniforms
    for (const m of [this.layer, this.cumulus]) {
      m.uniforms.uCam.value.copy(camera.position);
      m.uniforms.uSunView.value.copy(sunDir).transformDirection(camera.matrixWorldInverse);
      m.uniforms.uLit.value.copy(look.lit);
      m.uniforms.uShadow.value.copy(look.shadow);
      m.uniforms.uFogColor.value.copy(look.fog);
      m.uniforms.uOpacity.value = 1 - p.dust * 0.85;
    }
    this.layer.uniforms.uOffset.value.set(this.offset.x, 0, this.offset.z);

    // Regen
    const ru = this.rainU;
    ru.uVel.value.set(windVec.x * 0.5, -11, windVec.z * 0.5);
    ru.uOff.value.addScaledVector(ru.uVel.value, dt);
    ru.uCam.value.copy(camera.position);
    ru.uOpacity.value = p.rain * 0.38 * (camera.position.y < this.base ? 1 : 0);
    ru.uColor.value.copy(look.fog).lerp(new THREE.Color(1, 1, 1), 0.4);
    this.rain.visible = p.rain > 0.02;

    // Sind wir in einer Wolke?
    let inside = 0;
    const y = focus.y;
    const c = this.coverageAt(focus.x, focus.z);
    if (c > 0.15 && y > this.base && y < this.base + this.thick * c) inside = smoothstep(0.15, 0.5, c);
    for (const t of this.cuList) {
      const d = Math.hypot(focus.x - t.x, focus.z - t.z), dy = y - t.y;
      if (d < t.r && dy > -20 && dy < t.h) inside = Math.max(inside, (1 - d / t.r) * 1.5 * p.cu);
    }
    this.inCloud += (Math.min(1, inside) - this.inCloud) * Math.min(1, dt * 2);
  }

  rebuild(cam, windVec) {
    const p = this.p;
    // Wolkenschicht (im Wolkenraum, driftet per uOffset)
    {
      const L = this.layer, cell = 380, R = 11;
      const cx = cam.x - this.offset.x, cz = cam.z - this.offset.z;
      const ci = Math.floor(cx / cell), cj = Math.floor(cz / cell);
      let n = 0;
      const cover = p.cover;
      if (cover > 0.015) {
        for (let j = cj - R; j <= cj + R && n < L.max; j++) for (let i = ci - R; i <= ci + R && n < L.max; i++) {
          const ox = (i + 0.5) * cell, oz = (j + 0.5) * cell;
          const fv = sampleField(ox / CLOUD_TILE, oz / CLOUD_TILE);
          const c = smoothstep(1 - cover - 0.05, 1 - cover + 0.07, fv);
          if (c < 0.04) continue;
          const r = mulberry((Math.imul(i, 7919) ^ Math.imul(j, 104729)) | 0);
          const count = 2 + Math.floor(c * 5 + p.dark * 3);
          for (let q = 0; q < count && n < L.max; q++) {
            const px = ox + (r() - 0.5) * cell * 1.1, pz = oz + (r() - 0.5) * cell * 1.1;
            const c2 = Math.min(c, smoothstep(1 - cover - 0.05, 1 - cover + 0.07, sampleField(px / CLOUD_TILE, pz / CLOUD_TILE)) + 0.2);
            const hgt = r() * this.thick * c2;
            L.iPos.setXYZ(n, px, this.base + hgt, pz);
            L.iData.setXYZW(n, (150 + r() * 190) * (0.45 + 0.7 * c2), hgt / this.thick, r(), Math.min(1, c2 * 1.4) * (0.55 + 0.45 * r()));
            n++;
          }
        }
      }
      L.g.instanceCount = n;
      L.iPos.needsUpdate = L.iData.needsUpdate = true;
    }
    // Quellwolken über starken Thermiken (Weltkoordinaten)
    {
      const C = this.cumulus;
      let n = 0;
      this.cuList = [];
      if (p.cu > 0.05) {
        const dir = windVec.clone().normalize().multiplyScalar(p.wind);
        for (const t of thermalsNear(cam.x, cam.z, 4500)) {
          if (t.S < 2.6) continue;
          const alt = t.top - t.gz;
          const x = t.x + dir.x * alt / t.S * 0.5, z = t.z + dir.z * alt / t.S * 0.5, y = t.top + 30;
          const size = (70 + t.S * 30) * p.cu, h = (80 + t.S * 55) * p.cu;
          this.cuList.push({ x, z, y, r: size * 1.3, h });
          const r = mulberry(Math.floor(t.x * 13 + t.z * 7));
          const count = 6 + Math.floor(t.S * 2);
          for (let q = 0; q < count && n < C.max; q++) {
            const a = r() * TAU, rr = Math.sqrt(r()) * size, hh = Math.pow(r(), 0.8) * h;
            const shrink = 1 - hh / h * 0.5;
            C.iPos.setXYZ(n, x + Math.cos(a) * rr * shrink, y + hh, z + Math.sin(a) * rr * shrink);
            C.iData.setXYZW(n, (size * 0.9 + r() * size * 0.7) * shrink, 0.25 + 0.75 * hh / h, r(), 0.85 * Math.min(1, p.cu * 1.2));
            n++;
          }
        }
      }
      C.g.instanceCount = n;
      C.iPos.needsUpdate = C.iData.needsUpdate = true;
    }
  }
}
