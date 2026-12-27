import * as THREE from 'three';
import { Terrain } from './terrain.js';
import { Environment } from './environment.js';
import { Falcon } from './falcon.js';
import { Flight } from './flight.js';
import { Input } from './input.js';
import { Tracker } from './tracking.js';
import { FlightAudio } from './audio.js';
import { Nests } from './nests.js';
import { Flocks } from './flocks.js';
import { WEATHER } from './weather.js';
import { windAt, groundAt } from './world.js';

const $ = id => document.getElementById(id);

// ---------- Einstellungen (gespeichert) ----------
const DEFAULTS = { headSens: 1, armSens: 0.75, headTurn: 'steer', mouthFlap: true, invertPitch: false, mouseSteer: true, markers: true, vario: true, autoWeather: true };
const settings = (() => {
  try { return { ...DEFAULTS, ...JSON.parse(localStorage.getItem('farwing.settings') || '{}') }; } catch { return { ...DEFAULTS }; }
})();
const saveSettings = () => { try { localStorage.setItem('farwing.settings', JSON.stringify(settings)); } catch { /* egal */ } };

// ---------- Renderer / Szene ----------
const renderer = new THREE.WebGLRenderer({ canvas: $('c'), antialias: true, powerPreference: 'high-performance' });
renderer.setPixelRatio(Math.min(devicePixelRatio, 1.5));
renderer.setSize(innerWidth, innerHeight);
renderer.toneMapping = THREE.ACESFilmicToneMapping;
renderer.toneMappingExposure = 0.6;
renderer.shadowMap.enabled = true;
renderer.shadowMap.type = THREE.PCFSoftShadowMap;

const scene = new THREE.Scene();
const camera = new THREE.PerspectiveCamera(62, innerWidth / innerHeight, 0.1, 9000);
const terrain = new Terrain(scene, renderer);
const env = new Environment(scene, renderer);
env.onEnvMap = tex => { terrain.waterMaterial.envMap = tex; terrain.waterMaterial.needsUpdate = true; };
const falcon = new Falcon(); scene.add(falcon.root);
const flight = new Flight();
const input = new Input();
const tracker = new Tracker($('video'), $('camCanvas'), $('camStatus'));
tracker.settings = settings;
const audio = new FlightAudio();
const nests = new Nests(scene);
const flocks = new Flocks(scene);
const wind = { vec: new THREE.Vector3(), speed: 0, gust: 0 };
const W = env.weather;

terrain.update(flight.pos.x, flight.pos.z, Infinity);
windAt(0, W.p.wind, 0, wind);

const MODES = { head: 'Kopf', keys: 'Tastatur / Trackpad', arms: 'Arme + Kopf' };
let mode = 'head', paused = true, started = false, simTime = 0, msgTimer = null;

function msg(text, ms = 2500) {
  const el = $('msg'); el.textContent = text; el.classList.add('show');
  clearTimeout(msgTimer); msgTimer = setTimeout(() => el.classList.remove('show'), ms);
}

W.onThunder = s => audio.thunder(s);

// ---------- Einstellungs-Panel ----------
function applySettings() {
  input.mouseSteer = mode === 'keys' && settings.mouseSteer;
  nests.markers = settings.markers;
  audio.vario = settings.vario;
  W.auto = settings.autoWeather;
}
function syncPanel() {
  $('sHead').value = settings.headSens; $('oHead').textContent = settings.headSens.toFixed(2);
  $('sArm').value = settings.armSens; $('oArm').textContent = settings.armSens.toFixed(2);
  $('sTurn').value = settings.headTurn;
  $('sMouth').checked = settings.mouthFlap; $('sInvert').checked = settings.invertPitch;
  $('sMouse').checked = settings.mouseSteer; $('sMarkers').checked = settings.markers;
  $('sVario').checked = settings.vario; $('sAutoW').checked = settings.autoWeather;
  $('sWeather').value = W.index;
}
WEATHER.forEach((w, i) => { const o = document.createElement('option'); o.value = i; o.textContent = w.name; $('sWeather').appendChild(o); });
const bind = (id, key, conv, ev = 'change') => $(id).addEventListener(ev, e => {
  settings[key] = conv(e.target);
  saveSettings(); applySettings(); syncPanel();
});
bind('sHead', 'headSens', t => +t.value, 'input');
bind('sArm', 'armSens', t => +t.value, 'input');
bind('sTurn', 'headTurn', t => t.value);
bind('sMouth', 'mouthFlap', t => t.checked);
bind('sInvert', 'invertPitch', t => t.checked);
bind('sMouse', 'mouseSteer', t => t.checked);
bind('sMarkers', 'markers', t => t.checked);
bind('sVario', 'vario', t => t.checked);
bind('sAutoW', 'autoWeather', t => t.checked);
$('sWeather').addEventListener('change', e => { W.set(+e.target.value); msg('Wetter: ' + W.target.name); e.target.blur(); });
$('sCal').addEventListener('click', () => { tracker.calibrate(); msg('Kalibrierung: Kopf gerade halten'); });
$('sReset').addEventListener('click', () => { Object.assign(settings, DEFAULTS); saveSettings(); applySettings(); syncPanel(); msg('Einstellungen zurückgesetzt'); });
// Fokus nach Benutzung abgeben, damit Tasten wieder steuern
document.querySelectorAll('#settings input, #settings select').forEach(el => el.addEventListener('change', () => el.blur()));
const toggleSettings = show => {
  const el = $('settings');
  const on = show ?? el.classList.contains('hidden');
  el.classList.toggle('hidden', !on);
  if (on) syncPanel();
};
$('gear').addEventListener('click', () => toggleSettings());
$('menuSettings').addEventListener('click', () => toggleSettings(true));
$('sClose').addEventListener('click', () => toggleSettings(false));

function nudge(key, d, min, max, label) {
  settings[key] = Math.round(Math.min(max, Math.max(min, settings[key] + d)) * 100) / 100;
  saveSettings(); syncPanel();
  msg(`${label} ${settings[key].toFixed(2)}`);
}

// ---------- Modi ----------
function selectMode(m) {
  mode = m;
  document.querySelectorAll('.mode').forEach(b => b.classList.toggle('active', b.dataset.mode === m));
  $('modeTag').textContent = MODES[m];
}

async function applyMode() {
  applySettings();
  if (mode === 'keys') {
    tracker.stop();
    $('camBox').classList.add('hidden');
    msg('Tastatur / Trackpad · Q/E umschauen · O Einstellungen');
    return;
  }
  $('camBox').classList.remove('hidden');
  try {
    await tracker.start(mode === 'arms');
    msg(mode === 'arms' ? 'Arme ausbreiten zum Gleiten · Kopf gerade halten' : 'Kopf gerade halten – kalibriere…');
  } catch (e) {
    console.error(e);
    $('camStatus').textContent = 'Kamera nicht verfügbar – im Chrome/Safari unter localhost:8080 öffnen';
    msg('Kamera/Tracking nicht verfügbar: ' + (e.message || e) + ' – Tastatur bleibt aktiv', 7000);
  }
}

document.querySelectorAll('.mode').forEach(b => b.addEventListener('click', () => selectMode(b.dataset.mode)));
$('go').addEventListener('click', () => {
  audio.start();
  $('menu').classList.add('hidden');
  $('hud').classList.remove('hidden');
  paused = false;
  if (!started) { started = true; $('go').textContent = 'Weiterfliegen'; }
  applyMode();
});

const fmtTime = t => `${String(Math.floor(t)).padStart(2, '0')}:${String(Math.floor((t % 1) * 60)).padStart(2, '0')}`;

input.onKey = e => {
  if (e.target.tagName === 'INPUT' || e.target.tagName === 'SELECT') return;
  // immer verfügbar, auch im Menü
  switch (e.code) {
    case 'KeyO': toggleSettings(); return;
    case 'Equal': case 'BracketRight': case 'NumpadAdd': nudge('headSens', 0.1, 0.4, 2.5, 'Kopf-Empfindlichkeit'); return;
    case 'Minus': case 'Slash': case 'NumpadSubtract': nudge('headSens', -0.1, 0.4, 2.5, 'Kopf-Empfindlichkeit'); return;
    case 'Period': nudge('armSens', 0.1, 0.3, 2.0, 'Arm-Empfindlichkeit'); return;
    case 'Comma': nudge('armSens', -0.1, 0.3, 2.0, 'Arm-Empfindlichkeit'); return;
  }
  if (e.code === 'Escape') {
    if (!$('settings').classList.contains('hidden')) { toggleSettings(false); return; }
    paused = !paused;
    $('menu').classList.toggle('hidden', !paused);
    if (!paused) audio.start();
    return;
  }
  if (paused) return;
  switch (e.code) {
    case 'Digit1': selectMode('head'); applyMode(); break;
    case 'Digit2': selectMode('keys'); applyMode(); break;
    case 'Digit3': selectMode('arms'); applyMode(); break;
    case 'KeyC': tracker.calibrate(); msg('Kalibrierung: Kopf gerade halten'); break;
    case 'KeyM': settings.mouseSteer = !settings.mouseSteer; saveSettings(); applySettings(); msg('Trackpad-Lenkung ' + (settings.mouseSteer ? 'an' : 'aus')); break;
    case 'KeyT': env.time = (env.time + 2) % 24; msg('Uhrzeit ' + fmtTime(env.time)); break;
    case 'KeyP': msg('Wetter: ' + W.next().name); syncPanel(); break;
    case 'KeyV': settings.vario = !settings.vario; saveSettings(); applySettings(); msg('Vario ' + (settings.vario ? 'an' : 'aus')); break;
    case 'KeyF': audio.cry(); break;
    case 'KeyH': $('hud').classList.toggle('hidden'); break;
    case 'KeyR': flight.reset(); camInit = false; msg('Zurückgesetzt'); break;
  }
};

// ---------- Kamera ----------
const camPos = new THREE.Vector3(), fwd = new THREE.Vector3(), tmp = new THREE.Vector3(), desired = new THREE.Vector3();
let camInit = false, lookYaw = 0;
function updateCamera(dt, look) {
  lookYaw += (look * 1.6 - lookYaw) * (1 - Math.exp(-dt * 4));
  const yaw = flight.yaw + lookYaw;
  const back = tmp.set(Math.sin(yaw), 0, Math.cos(yaw));
  const dist = 4.2 + flight.speed * 0.035;
  const pc = flight.pitch * 0.6 * (1 - Math.min(1, Math.abs(lookYaw)));
  desired.copy(flight.pos).addScaledVector(back, dist * Math.cos(pc));
  desired.y += 1.1 - Math.sin(pc) * dist;
  if (!camInit) { camPos.copy(desired); camInit = true; }
  camPos.lerp(desired, 1 - Math.exp(-dt * 4));
  const gh = groundAt(camPos.x, camPos.z) + 1.5;
  if (camPos.y < gh) camPos.y = gh;
  camera.position.copy(camPos);
  fwd.set(-Math.sin(yaw), Math.sin(pc), -Math.cos(yaw));
  camera.lookAt(tmp.copy(flight.pos).addScaledVector(fwd, 3));
  camera.rotateZ(-flight.roll * 0.3 * (1 - Math.min(1, Math.abs(lookYaw))));
  const fov = 62 + THREE.MathUtils.clamp((flight.speed - 18) * 0.4, 0, 30);
  camera.fov += (fov - camera.fov) * (1 - Math.exp(-dt * 2));
  camera.updateProjectionMatrix();
}

// ---------- HUD ----------
let hudT = 0;
function updateHud(dt) {
  hudT -= dt; if (hudT > 0) return; hudT = 0.1;
  $('hAgl').textContent = Math.round(flight.agl);
  $('hAlt').textContent = Math.round(flight.pos.y);
  $('hSpd').textContent = Math.round(flight.speed * 3.6);
  const cl = flight.climb;
  $('hVar').textContent = (cl >= 0 ? '+' : '') + cl.toFixed(1);
  $('hVar').className = cl > 0.4 ? 'up' : cl < -2 ? 'down' : '';
  $('hWind').textContent = Math.round(wind.speed * 3.6);
  $('hTime').textContent = fmtTime(env.time);
  $('hWeather').textContent = W.target.name;
  $('hNests').textContent = nests.count;
  $('hState').textContent = flight.grounded ? 'gelandet – Flügelschlag zum Starten'
    : W.inCloud > 0.4 ? 'in der Wolke' : flight.tuck > 0.5 ? 'Sturzflug' : flight.overWater && flight.agl < 15 ? 'über dem Wasser'
    : flight.updraft > 0.8 ? 'Aufwind' : '';
  // Kompass zum nächsten Nest
  const n = nests.nearest, cmp = $('compass');
  if (n && settings.markers) {
    const dx = n.x - flight.pos.x, dz = n.z - flight.pos.z, d = Math.hypot(dx, dz);
    const fx = -Math.sin(flight.yaw), fz = -Math.cos(flight.yaw);
    const ang = Math.atan2(fx * dz - fz * dx, fx * dx + fz * dz);
    $('cArrow').style.transform = `rotate(${ang}rad)`;
    $('cDist').textContent = d > 1000 ? (d / 1000).toFixed(1) + ' km' : Math.round(d) + ' m';
    cmp.classList.remove('hidden');
  } else cmp.classList.add('hidden');
}

// ---------- Loop ----------
const clock = new THREE.Clock();
let lastLook = 0;
function frame() {
  requestAnimationFrame(frame);
  const dt = Math.min(clock.getDelta(), 0.05);
  if (!paused) {
    simTime += dt;
    tracker.update();
    const c = input.compute(dt, mode, tracker);
    lastLook = c.look;
    windAt(simTime, W.p.wind, W.p.dust + W.p.storm, wind);
    flight.thermalFactor = env.thermalFactor;
    flight.extraLift = flocks.bonus;
    flight.update(dt, c, wind, simTime);
    if (flight.flapEvent) { audio.flap(Math.max(0.3, flight.flapAmt)); flight.flapEvent = false; }
    if (flight.splash) { audio.splash(flight.splash); flight.splash = 0; }
    terrain.update(flight.pos.x, flight.pos.z, 1);
    terrain.animate(dt, wind.vec);
    nests.update(dt, flight, count => { audio.chime(); msg(`Nest gefunden! (${count})`, 4000); });
    flocks.update(dt, simTime, flight, water => msg(water ? 'Du fliegst mit dem Schwarm – er zieht zum Wasser' : 'Du fliegst mit dem Schwarm', 4000));
    if (W.changed) { W.changed = false; msg('Wetter wechselt: ' + W.target.name, 3500); }
    audio.update(dt, {
      speed: flight.speed, roll: flight.roll, climb: flight.climb, grounded: flight.grounded,
      gust: wind.gust, windSpeed: wind.speed, weather: W.p.dust, rain: W.p.rain,
    });
    updateHud(dt);
  }
  falcon.update(dt, flight);
  updateCamera(paused ? 0.016 : dt, lastLook);
  env.update(paused ? 0 : dt, flight.pos, camera, wind.vec, flight.agl);
  renderer.render(scene, camera);
}
applySettings();
syncPanel();
frame();
selectMode('head');

addEventListener('resize', () => {
  camera.aspect = innerWidth / innerHeight; camera.updateProjectionMatrix();
  renderer.setSize(innerWidth, innerHeight);
});
