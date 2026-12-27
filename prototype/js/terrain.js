import * as THREE from 'three';
import { height, hs, noise, smoothstep, waterLevel, mulberry, DUNE_ANGLE } from './world.js';
import { cloudUniforms, CLOUD_SHADOW_GLSL } from './weather.js';

const srgb = (r, g, b) => new THREE.Color().setRGB(r, g, b, THREE.SRGBColorSpace);
const SAND_A = srgb(0.87, 0.64, 0.41);
const SAND_B = srgb(0.80, 0.50, 0.30);
const SAND_PALE = srgb(0.90, 0.75, 0.56);
const ROCK_A = srgb(0.50, 0.28, 0.17);
const ROCK_B = srgb(0.66, 0.42, 0.27);
const CAP = srgb(0.62, 0.43, 0.29);
const GREEN = srgb(0.36, 0.40, 0.19);
const WET = srgb(0.50, 0.37, 0.25);

const TEX_M = 6; // Meter pro Texturkachel
const CU = Math.cos(DUNE_ANGLE), SU = Math.sin(DUNE_ANGLE);

function canvasTex(N, fill, renderer, srgbTex = false) {
  const cv = document.createElement('canvas'); cv.width = cv.height = N;
  const ctx = cv.getContext('2d');
  const img = ctx.createImageData(N, N);
  fill(img.data, N);
  ctx.putImageData(img, 0, 0);
  const t = new THREE.CanvasTexture(cv);
  if (srgbTex) t.colorSpace = THREE.SRGBColorSpace;
  t.wrapS = t.wrapT = THREE.RepeatWrapping;
  t.anisotropy = renderer.capabilities.getMaxAnisotropy();
  return t;
}

// Normal Map aus einer kachelbaren Höhenfunktion h(fx, fy) ∈ [-1, 1]
function normalFromHeight(h, A, grain) {
  return (d, N) => {
    const e = 1 / N;
    for (let y = 0; y < N; y++) for (let x = 0; x < N; x++) {
      const fx = x / N, fy = y / N;
      const g = (Math.random() - 0.5) * grain;
      let nx = -(h(fx + e, fy) - h(fx - e, fy)) / (2 * e) * A + g;
      let ny = -(h(fx, fy + e) - h(fx, fy - e)) / (2 * e) * A + g * 0.7;
      let nz = 1;
      const l = Math.hypot(nx, ny, nz); nx /= l; ny /= l; nz /= l;
      const i = (y * N + x) * 4;
      d[i] = (nx * 0.5 + 0.5) * 255; d[i + 1] = (ny * 0.5 + 0.5) * 255; d[i + 2] = (nz * 0.5 + 0.5) * 255; d[i + 3] = 255;
    }
  };
}

const TAU = Math.PI * 2;
const rippleH = (fx, fy) => Math.sin(TAU * (28 * fx + 0.35 * Math.sin(TAU * (2 * fy + fx)) + 0.15 * Math.sin(TAU * (5 * fy - 3 * fx))));
const WAVES = Array.from({ length: 18 }, (_, i) => {
  const r = mulberry(i * 911 + 5);
  const kx = Math.round((r() - 0.5) * 16), ky = Math.round((r() - 0.5) * 16) || 1;
  return [kx, ky, r() * TAU, 1 / Math.hypot(kx, ky)];
});
const waveH = (fx, fy) => WAVES.reduce((s, [kx, ky, p, a]) => s + a * Math.sin(TAU * (kx * fx + ky * fy) + p), 0) * 0.5;

// Wolkenschatten in einen Standard-Material-Shader einbauen
function addCloudShadows(mat) {
  mat.onBeforeCompile = sh => {
    Object.assign(sh.uniforms, cloudUniforms);
    sh.vertexShader = 'varying vec3 vWPos;\n' + sh.vertexShader.replace('#include <project_vertex>',
      '#include <project_vertex>\n vWPos = (modelMatrix * vec4(transformed, 1.0)).xyz;');
    sh.fragmentShader = 'varying vec3 vWPos;\n' + CLOUD_SHADOW_GLSL + sh.fragmentShader.replace('#include <lights_fragment_end>',
      `#include <lights_fragment_end>
       float cs = cloudShadow(vWPos);
       reflectedLight.directDiffuse *= cs; reflectedLight.directSpecular *= cs;`);
  };
}

export class Terrain {
  constructor(scene, renderer) {
    this.scene = scene;
    this.size = 800;
    this.seg = 80;
    this.radius = 3; // 7×7 Kacheln ≈ 5,6 km
    this.chunks = new Map();
    this.material = new THREE.MeshStandardMaterial({
      vertexColors: true, roughness: 0.93, metalness: 0,
      map: canvasTex(256, (d, N) => {
        for (let i = 0; i < N * N; i++) { const v = 228 + Math.random() * 27; d[i * 4] = v; d[i * 4 + 1] = v * 0.99; d[i * 4 + 2] = v * 0.97; d[i * 4 + 3] = 255; }
      }, renderer, true),
      normalMap: canvasTex(512, normalFromHeight(rippleH, 0.012 / TEX_M, 0.25), renderer),
      normalScale: new THREE.Vector2(0.9, 0.9),
    });
    addCloudShadows(this.material);

    this.waterNormal = canvasTex(256, normalFromHeight(waveH, 0.06, 0), renderer);
    this.waterNormal.repeat.set(1 / 85, 1 / 85);
    this.waterMaterial = new THREE.MeshStandardMaterial({
      color: srgb(0.10, 0.26, 0.28), roughness: 0.06, metalness: 0.0,
      transparent: true, opacity: 0.9,
      normalMap: this.waterNormal, normalScale: new THREE.Vector2(0.18, 0.18),
      envMapIntensity: 1.2,
    });
    addCloudShadows(this.waterMaterial);

    // Ufervegetation (geteilte Geometrien)
    this.vegGeo = {
      shrub: new THREE.IcosahedronGeometry(1, 0).translate(0, 0.4, 0),
      trunk: new THREE.CylinderGeometry(0.12, 0.22, 1, 6).translate(0, 0.5, 0),
      crown: new THREE.ConeGeometry(1, 0.6, 9, 1, true).translate(0, -0.1, 0),
    };
    this.vegMat = {
      shrub: new THREE.MeshStandardMaterial({ color: srgb(0.30, 0.36, 0.17), roughness: 0.9, flatShading: true }),
      trunk: new THREE.MeshStandardMaterial({ color: srgb(0.42, 0.33, 0.23), roughness: 0.95 }),
      crown: new THREE.MeshStandardMaterial({ color: srgb(0.24, 0.34, 0.15), roughness: 0.85, side: THREE.DoubleSide, flatShading: true }),
    };
    this.center = null;
  }

  update(x, z, budget = 1) {
    const ci = Math.floor(x / this.size), cj = Math.floor(z / this.size);
    const key = ci + ',' + cj;
    if (key !== this.center) {
      this.center = key;
      for (const [k, ch] of this.chunks) {
        const [a, b] = k.split(',').map(Number);
        if (Math.abs(a - ci) > this.radius + 1 || Math.abs(b - cj) > this.radius + 1) {
          this.scene.remove(ch.group); ch.dispose(); this.chunks.delete(k);
        }
      }
    }
    const todo = [];
    for (let j = cj - this.radius; j <= cj + this.radius; j++)
      for (let i = ci - this.radius; i <= ci + this.radius; i++)
        if (!this.chunks.has(i + ',' + j)) todo.push([i, j, (i - ci) ** 2 + (j - cj) ** 2]);
    todo.sort((a, b) => a[2] - b[2]);
    for (let n = 0; n < Math.min(budget, todo.length); n++) {
      const [i, j] = todo[n];
      const ch = this.build(i, j);
      this.chunks.set(i + ',' + j, ch);
      this.scene.add(ch.group);
    }
  }

  animate(dt, wind) {
    this.waterNormal.offset.x += wind.x * dt * 0.0006;
    this.waterNormal.offset.y += wind.z * dt * 0.0006;
  }

  build(ci, cj) {
    const N = this.seg, S = this.size, st = S / N, W = N + 3;
    const ox = ci * S, oz = cj * S;
    const H = new Float32Array(W * W), Mz = new Float32Array(W * W), Am = new Float32Array(W * W);
    const Wt = new Float32Array(W * W), Bk = new Float32Array(W * W);
    for (let j = 0; j < W; j++) for (let i = 0; i < W; i++) {
      const k = j * W + i;
      H[k] = height(ox + (i - 1) * st, oz + (j - 1) * st);
      Mz[k] = hs.mesa; Am[k] = hs.amp; Wt[k] = hs.wet; Bk[k] = hs.bank;
    }
    const V = (N + 1) * (N + 1);
    const pos = new Float32Array(V * 3), nor = new Float32Array(V * 3), col = new Float32Array(V * 3), uv = new Float32Array(V * 2);
    const c = new THREE.Color(), rc = new THREE.Color();
    const rnd = mulberry(ci * 92821 + cj * 68917 + 7);
    const veg = { shrub: [], palm: [] };
    let anyWater = false;
    let p = 0;
    for (let j = 0; j <= N; j++) for (let i = 0; i <= N; i++, p++) {
      const k = (j + 1) * W + (i + 1);
      const x = ox + i * st, z = oz + j * st, h = H[k];
      pos[p * 3] = x; pos[p * 3 + 1] = h; pos[p * 3 + 2] = z;
      let nx = -(H[k + 1] - H[k - 1]), ny = 2 * st, nz = -(H[k + W] - H[k - W]);
      const l = Math.hypot(nx, ny, nz); nx /= l; ny /= l; nz /= l;
      nor[p * 3] = nx; nor[p * 3 + 1] = ny; nor[p * 3 + 2] = nz;
      uv[p * 2] = (x * CU + z * SU) / TEX_M; uv[p * 2 + 1] = (-x * SU + z * CU) / TEX_M;

      const slope = 1 - ny;
      const n1 = noise(x * 0.0011 + 3, z * 0.0011 - 9) * 0.5 + 0.5;
      const n2 = noise(x * 0.013, z * 0.013) * 0.5 + 0.5;
      c.copy(SAND_A).lerp(SAND_B, Math.min(1, n1 * 0.9 + n2 * 0.2));
      c.lerp(SAND_PALE, (1 - smoothstep(0.2, 0.6, Am[k])) * 0.55);
      const mesa = Mz[k];
      if (mesa > 0.02) {
        const band = 0.5 + 0.5 * Math.sin(h * 0.33 + noise(x * 0.004, z * 0.004) * 2.5);
        rc.copy(ROCK_A).lerp(ROCK_B, band);
        c.lerp(rc, smoothstep(0.05, 0.4, mesa) * smoothstep(0.1, 0.3, slope));
        c.lerp(CAP, smoothstep(0.85, 1, mesa) * (1 - smoothstep(0.05, 0.15, slope)) * 0.7);
      }
      // Ufer: feuchter Sand und Grün
      const wl = waterLevel(x, z);
      if (Wt[k] > 0.02) anyWater = true;
      if (Bk[k] > 0.05) {
        const above = h - wl;
        const patch = smoothstep(-0.2, 0.4, noise(x * 0.02 + 50, z * 0.02));
        const green = smoothstep(0.15, 0.6, Bk[k]) * smoothstep(0.3, 1.5, above) * (1 - smoothstep(8, 18, above)) * patch;
        c.lerp(WET, (1 - smoothstep(0.2, 2.5, above)) * smoothstep(0.1, 0.4, Bk[k]));
        c.lerp(GREEN, green * 0.8);
        if (green > 0.25 && i < N && j < N) {
          const jx = x + rnd() * st, jz = z + rnd() * st;
          if (rnd() < green * 0.7) veg.shrub.push([jx, h - 0.2, jz, 0.8 + rnd() * 2.2]);
          if (green > 0.5 && rnd() < 0.16) veg.palm.push([jx + rnd() * 3, h - 0.3, jz + rnd() * 3, 6 + rnd() * 7]);
        }
      }
      col[p * 3] = c.r; col[p * 3 + 1] = c.g; col[p * 3 + 2] = c.b;
    }

    const group = new THREE.Group();
    const geos = [];
    const g = gridGeometry(N, pos, nor, col, uv);
    geos.push(g);
    const mesh = new THREE.Mesh(g, this.material);
    mesh.receiveShadow = true;
    group.add(mesh);

    if (anyWater) {
      const M = 40, ws = S / M, wp = new Float32Array((M + 1) * (M + 1) * 3), wuv = new Float32Array((M + 1) * (M + 1) * 2);
      let q = 0;
      for (let j = 0; j <= M; j++) for (let i = 0; i <= M; i++, q++) {
        const x = ox + i * ws, z = oz + j * ws;
        wp[q * 3] = x; wp[q * 3 + 1] = waterLevel(x, z); wp[q * 3 + 2] = z;
        wuv[q * 2] = x; wuv[q * 2 + 1] = z;
      }
      const wg = gridGeometry(M, wp, null, null, wuv);
      wg.computeVertexNormals();
      geos.push(wg);
      const water = new THREE.Mesh(wg, this.waterMaterial);
      water.receiveShadow = true;
      group.add(water);
    }

    const m4 = new THREE.Matrix4(), q4 = new THREE.Quaternion(), s3 = new THREE.Vector3(), p3 = new THREE.Vector3(), e3 = new THREE.Euler();
    const inst = (geo, mat, list, fn) => {
      if (!list.length) return;
      const im = new THREE.InstancedMesh(geo, mat, list.length);
      list.forEach((it, n) => { fn(it, n); im.setMatrixAt(n, m4); });
      im.computeBoundingSphere();
      group.add(im);
    };
    inst(this.vegGeo.shrub, this.vegMat.shrub, veg.shrub, ([x, y, z, s]) => {
      e3.set(0, rnd() * 6, 0); q4.setFromEuler(e3);
      m4.compose(p3.set(x, y, z), q4, s3.set(s, s * (0.5 + rnd() * 0.4), s));
    });
    inst(this.vegGeo.trunk, this.vegMat.trunk, veg.palm, ([x, y, z, hgt]) => {
      e3.set((rnd() - 0.5) * 0.25, 0, (rnd() - 0.5) * 0.25); q4.setFromEuler(e3);
      m4.compose(p3.set(x, y, z), q4, s3.set(1, hgt, 1));
    });
    inst(this.vegGeo.crown, this.vegMat.crown, veg.palm, ([x, y, z, hgt]) => {
      e3.set(0, rnd() * 6, 0); q4.setFromEuler(e3);
      const r = 2.6 + hgt * 0.15;
      m4.compose(p3.set(x, y + hgt, z), q4, s3.set(r, 1.6, r));
    });

    return { group, dispose: () => geos.forEach(x => x.dispose()) };
  }
}

function gridGeometry(N, pos, nor, col, uv) {
  const idx = new Uint32Array(N * N * 6);
  let q = 0;
  for (let j = 0; j < N; j++) for (let i = 0; i < N; i++) {
    const a = j * (N + 1) + i, b = a + 1, c = a + N + 1, d = c + 1;
    idx[q++] = a; idx[q++] = c; idx[q++] = b;
    idx[q++] = b; idx[q++] = c; idx[q++] = d;
  }
  const g = new THREE.BufferGeometry();
  g.setAttribute('position', new THREE.BufferAttribute(pos, 3));
  if (nor) g.setAttribute('normal', new THREE.BufferAttribute(nor, 3));
  if (col) g.setAttribute('color', new THREE.BufferAttribute(col, 3));
  g.setAttribute('uv', new THREE.BufferAttribute(uv, 2));
  g.setIndex(new THREE.BufferAttribute(idx, 1));
  g.computeBoundingSphere();
  return g;
}
