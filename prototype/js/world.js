// Deterministische Welt: Höhenfeld (Dünen + Tafelberge), Wind, Thermik.
// Alles hier ist reine Mathematik, damit Physik und Rendering dieselbe Welt sehen.

export const smoothstep = (a, b, x) => {
  const t = Math.min(1, Math.max(0, (x - a) / (b - a)));
  return t * t * (3 - 2 * t);
};
export const lerp = (a, b, t) => a + (b - a) * t;

export function mulberry(seed) {
  return () => {
    seed |= 0; seed = (seed + 0x6d2b79f5) | 0;
    let t = Math.imul(seed ^ (seed >>> 15), 1 | seed);
    t = (t + Math.imul(t ^ (t >>> 7), 61 | t)) ^ t;
    return ((t ^ (t >>> 14)) >>> 0) / 4294967296;
  };
}

function makeSimplex(seed) {
  const rnd = mulberry(seed);
  const p = new Uint8Array(256);
  for (let i = 0; i < 256; i++) p[i] = i;
  for (let i = 255; i > 0; i--) {
    const j = Math.floor(rnd() * (i + 1));
    const t = p[i]; p[i] = p[j]; p[j] = t;
  }
  const perm = new Uint8Array(512);
  for (let i = 0; i < 512; i++) perm[i] = p[i & 255];
  const gx = [1, -1, 1, -1, 1, -1, 0, 0], gy = [1, 1, -1, -1, 0, 0, 1, -1];
  const F2 = 0.5 * (Math.sqrt(3) - 1), G2 = (3 - Math.sqrt(3)) / 6;
  return (x, y) => {
    const s = (x + y) * F2;
    const i = Math.floor(x + s), j = Math.floor(y + s);
    const t = (i + j) * G2;
    const x0 = x - (i - t), y0 = y - (j - t);
    const i1 = x0 > y0 ? 1 : 0, j1 = x0 > y0 ? 0 : 1;
    const x1 = x0 - i1 + G2, y1 = y0 - j1 + G2;
    const x2 = x0 - 1 + 2 * G2, y2 = y0 - 1 + 2 * G2;
    const ii = i & 255, jj = j & 255;
    let n = 0;
    let t0 = 0.5 - x0 * x0 - y0 * y0;
    if (t0 > 0) { const g = perm[ii + perm[jj]] & 7; t0 *= t0; n += t0 * t0 * (gx[g] * x0 + gy[g] * y0); }
    let t1 = 0.5 - x1 * x1 - y1 * y1;
    if (t1 > 0) { const g = perm[ii + i1 + perm[jj + j1]] & 7; t1 *= t1; n += t1 * t1 * (gx[g] * x1 + gy[g] * y1); }
    let t2 = 0.5 - x2 * x2 - y2 * y2;
    if (t2 > 0) { const g = perm[ii + 1 + perm[jj + 1]] & 7; t2 *= t2; n += t2 * t2 * (gx[g] * x2 + gy[g] * y2); }
    return 70 * n;
  };
}

export const noise = makeSimplex(1337);

export function fbm(x, y, oct) {
  let s = 0, a = 1, f = 1, n = 0;
  for (let i = 0; i < oct; i++) {
    s += a * noise(x * f + i * 17.3, y * f - i * 9.1);
    n += a; a *= 0.5; f *= 2.03;
  }
  return s / n;
}

// Hauptwindrichtung formt die Dünen (Querdünen stehen senkrecht zum Wind).
export const DUNE_ANGLE = 0.55;
const CA = Math.cos(DUNE_ANGLE), SA = Math.sin(DUNE_ANGLE);
const A2 = DUNE_ANGLE + 0.9, CA2 = Math.cos(A2), SA2 = Math.sin(A2);

// Dünenprofil: flache Luvseite, steile Leeseite, scharfer Kamm, weiche Täler.
function dune(t) {
  const f = t - Math.floor(t);
  if (f < 0.72) return Math.pow(f / 0.72, 1.6);
  const y = (1 - f) / 0.28;
  return y * y;
}

// Zusatzinfos des letzten height()-Aufrufs (für Einfärbung)
export const hs = { mesa: 0, amp: 1, wet: 0, bank: 0 };

// ---------- Wasser: mäandernde Flüsse und Oasen-Seen ----------
const lowBase = (x, z) => fbm(x * 0.00038, z * 0.00038, 3) * 42;
// Wasserspiegel folgt dem großräumigen Gelände (überall definiert, nur sichtbar wo das Gelände tiefer liegt)
export const waterLevel = (x, z) => lowBase(x, z) - 4;

const wm = { wet: 0, bank: 0 };
export function waterMask(x, z) {
  const wx = x + noise(x * 0.0011, z * 0.0011 + 40) * 120;
  const wz = z + noise(x * 0.0011 + 40, z * 0.0011) * 120;
  const r = Math.abs(noise(wx * 0.00021 + 300, wz * 0.00021 - 120));
  const region = smoothstep(-0.15, 0.15, noise(x * 0.00009 + 9, z * 0.00009 - 4));
  const river = (1 - smoothstep(0.012, 0.035, r)) * region;
  const riverBank = (1 - smoothstep(0.012, 0.085, r)) * region;
  const ln = noise(wx * 0.0009 - 77, wz * 0.0009 + 31) + noise(x * 0.004, z * 0.004 + 3) * 0.06;
  const lake = smoothstep(0.6, 0.7, ln), lakeBank = smoothstep(0.5, 0.68, ln);
  wm.wet = Math.max(river, lake);
  wm.bank = Math.max(riverBank, lakeBank);
  return wm;
}

// Boden für Physik: Gelände oder Wasseroberfläche
export function groundAt(x, z) {
  return Math.max(height(x, z), waterLevel(x, z));
}

export function height(x, z) {
  const low = lowBase(x, z);
  let h = low;
  const { wet, bank } = waterMask(x, z);
  const dry = 1 - bank * 0.92;
  const u = x * CA + z * SA, v = -x * SA + z * CA;
  const warp = noise(u * 0.0018 + 4.1, v * 0.0011) * 70 + noise(u * 0.005, v * 0.0035 + 8.2) * 18;
  const amp = 0.55 + 0.45 * noise(x * 0.0007 + 11.7, z * 0.0007 - 7.3);
  h += dune((u + warp) / 230) * 30 * amp * dry;
  const u2 = x * CA2 + z * SA2;
  h += dune((u2 + warp * 0.4) / 63) * 4.5 * (0.5 + 0.5 * noise(x * 0.0031, z * 0.0031 + 2.2)) * dry;
  // Flussbett / Seegrund
  if (wet > 0) h = lerp(h, low - 7, smoothstep(0, 1, wet));

  // Tafelberge mit Terrassen
  const m = fbm(x * 0.00032 + 71.3, z * 0.00032 - 23.1, 3);
  const mesa = smoothstep(0.36, 0.44, m) * (1 - bank);
  hs.wet = wet; hs.bank = bank;
  if (mesa > 0) {
    const steps = Math.floor(mesa * 3.999) / 3;
    const prof = lerp(mesa, steps, 0.5);
    const top = 115 + noise(x * 0.0025 + 5, z * 0.0025) * 18;
    const k = Math.min(1, mesa * 1.6);
    h = h * (1 - 0.7 * k) + top * prof + fbm(x * 0.02, z * 0.02, 2) * 4 * k;
  }
  hs.mesa = mesa; hs.amp = amp;
  return h;
}

// ---------- Wind ----------
export function windAt(t, base, gusty, out) {
  const gust = noise(t * 0.11, 3.3) * 0.5 + 0.5 + noise(t * 0.9, 1.7) * 0.15 * (0.3 + gusty);
  const dir = DUNE_ANGLE + noise(t * 0.017, 9.1) * 0.3;
  const sp = base * (0.7 + 0.6 * Math.max(0, gust));
  out.vec.set(Math.cos(dir) * sp, 0, Math.sin(dir) * sp);
  out.speed = sp; out.gust = Math.max(0, Math.min(1, gust));
  return out;
}

// ---------- Thermik ----------
const CELL = 520;
const tcache = new Map();
function thermalCell(ci, cj) {
  const key = ci + ',' + cj;
  let t = tcache.get(key);
  if (t !== undefined) return t;
  const r = mulberry((Math.imul(ci, 73856093) ^ Math.imul(cj, 19349663) ^ 0x5bd1e995) | 0);
  if (r() < 0.55) {
    const x = (ci + 0.15 + r() * 0.7) * CELL, z = (cj + 0.15 + r() * 0.7) * CELL;
    const gz = height(x, z);
    t = { x, z, gz, R: 35 + r() * 45, S: 1.8 + r() * 3.6, top: gz + 450 + r() * 700 };
  } else t = null;
  tcache.set(key, t);
  return t;
}

export function thermalsNear(x, z, rad) {
  const out = [];
  const c0 = Math.floor((x - rad) / CELL), c1 = Math.floor((x + rad) / CELL);
  const r0 = Math.floor((z - rad) / CELL), r1 = Math.floor((z + rad) / CELL);
  for (let j = r0; j <= r1; j++) for (let i = c0; i <= c1; i++) {
    const t = thermalCell(i, j);
    if (t) out.push(t);
  }
  return out;
}

export function thermalLift(x, y, z, wind) {
  const ci = Math.floor(x / CELL), cj = Math.floor(z / CELL);
  let lift = 0;
  for (let j = cj - 1; j <= cj + 1; j++) for (let i = ci - 1; i <= ci + 1; i++) {
    const t = thermalCell(i, j);
    if (!t) continue;
    const alt = y - t.gz;
    if (alt < 0 || y > t.top) continue;
    // Thermik wird vom Wind versetzt, wird nach oben breiter
    const cx = t.x + wind.x * alt / t.S * 0.5, cz = t.z + wind.z * alt / t.S * 0.5;
    const R = t.R * (1 + alt / 600);
    const d2 = (x - cx) ** 2 + (z - cz) ** 2;
    const f = smoothstep(0, 60, alt) * (1 - smoothstep(t.top - 150, t.top, y));
    lift += t.S * f * (Math.exp(-d2 / (R * R)) - 0.25 * Math.exp(-d2 / (6 * R * R)));
  }
  return lift;
}
