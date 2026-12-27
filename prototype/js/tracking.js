// Kopf- und Armtracking per Webcam mit MediaPipe (läuft komplett lokal im Browser).
const VISION = 'https://cdn.jsdelivr.net/npm/@mediapipe/tasks-vision@0.10.14';
const FACE_MODEL = 'https://storage.googleapis.com/mediapipe-models/face_landmarker/face_landmarker/float16/1/face_landmarker.task';
const POSE_MODEL = 'https://storage.googleapis.com/mediapipe-models/pose_landmarker/pose_landmarker_lite/float16/1/pose_landmarker_lite.task';

const clamp = (x, a = -1, b = 1) => Math.min(b, Math.max(a, x));

// Totzone + Expo-Kurve: kleine Bewegungen ruhig, große präzise
function shape(x, dz = 0.08) {
  const a = Math.max(0, Math.abs(x) - dz) / (1 - dz);
  return Math.sign(x) * Math.min(1, Math.pow(a, 1.35));
}

class OneEuro {
  constructor(minCutoff = 1.2, beta = 0.4, dCutoff = 1.0) {
    this.minCutoff = minCutoff; this.beta = beta; this.dCutoff = dCutoff; this.x = null; this.dx = 0;
  }
  static alpha(dt, c) { const tau = 1 / (2 * Math.PI * c); return 1 / (1 + tau / dt); }
  filter(x, dt) {
    if (this.x === null) { this.x = x; return x; }
    const dx = (x - this.x) / dt;
    this.dx += OneEuro.alpha(dt, this.dCutoff) * (dx - this.dx);
    const c = this.minCutoff + this.beta * Math.abs(this.dx);
    this.x += OneEuro.alpha(dt, c) * (x - this.x);
    return this.x;
  }
}

export class Tracker {
  constructor(video, canvas, statusEl) {
    this.video = video; this.canvas = canvas; this.ctx = canvas.getContext('2d'); this.statusEl = statusEl;
    this.running = false; this.poseEnabled = false;
    // Einstellungen werden von außen gesetzt (main.js)
    this.settings = { headSens: 1, armSens: 0.75, headTurn: 'steer', mouthFlap: true, invertPitch: false };
    this.head = { valid: false, pitch: 0, turn: 0, mouth: 0, look: 0 };
    this.arms = { valid: false, roll: 0, flap: 0, tuck: 0 };
    this.neutral = null; this.calib = null;
    this.f = { pitch: new OneEuro(), turn: new OneEuro(), look: new OneEuro(1.0, 0.3), armRoll: new OneEuro(1.2, 0.35) };
    this.lastVT = -1; this.lastT = performance.now();
    this.faceLost = 0; this.armsLost = 0;
    this.prevWy = null; this.flapLevel = 0;
    this.lm = null; this.plm = null;
  }

  status(t) { this.statusEl.textContent = t; }

  async start(withPose) {
    if (!this.lib) {
      this.status('Lade MediaPipe…');
      this.lib = await import(`${VISION}/vision_bundle.mjs`);
      this.fileset = await this.lib.FilesetResolver.forVisionTasks(`${VISION}/wasm`);
    }
    if (!this.face) {
      this.status('Lade Gesichtsmodell…');
      this.face = await this.lib.FaceLandmarker.createFromOptions(this.fileset, {
        baseOptions: { modelAssetPath: FACE_MODEL, delegate: 'GPU' },
        runningMode: 'VIDEO', numFaces: 1, outputFaceBlendshapes: true,
      });
    }
    if (!this.stream) {
      this.status('Kamera freigeben…');
      this.stream = await navigator.mediaDevices.getUserMedia({
        video: { width: { ideal: 640 }, height: { ideal: 480 }, facingMode: 'user' }, audio: false,
      });
      this.video.srcObject = this.stream;
      await this.video.play();
    }
    if (withPose && !this.pose) {
      this.status('Lade Körpermodell…');
      this.pose = await this.lib.PoseLandmarker.createFromOptions(this.fileset, {
        baseOptions: { modelAssetPath: POSE_MODEL, delegate: 'GPU' },
        runningMode: 'VIDEO', numPoses: 1,
      });
    }
    this.poseEnabled = withPose;
    this.running = true;
    this.calibrate();
  }

  setPose(on) { this.poseEnabled = on && !!this.pose; }
  stop() { this.running = false; this.head.valid = false; this.arms.valid = false; }

  calibrate() { this.calib = { t: 1.2, acc: [] }; this.head.valid = false; }

  headRaw(lm) {
    const asp = this.video.videoWidth / this.video.videoHeight || 4 / 3;
    const P = i => ({ x: lm[i].x * asp, y: lm[i].y });
    const A = P(33), B = P(263);              // rechtes Auge (Bild links), linkes Auge
    const nose = P(1), cl = P(234), cr = P(454), top = P(10), chin = P(152);
    const roll = -Math.atan2(B.y - A.y, B.x - A.x);          // + = Kopf nach rechts geneigt
    const w = Math.abs(cr.x - cl.x) || 1e-3;
    const yaw = -(nose.x - (cl.x + cr.x) / 2) / w;           // + = nach rechts gedreht
    const pitch = (nose.y - top.y) / ((chin.y - top.y) || 1e-3); // größer = nach unten genickt
    return { roll, yaw, pitch };
  }

  update() {
    if (!this.running || this.video.readyState < 2) return;
    if (this.video.currentTime === this.lastVT) return;
    this.lastVT = this.video.currentTime;
    const now = performance.now();
    const dt = Math.min(0.1, Math.max(0.008, (now - this.lastT) / 1000));
    this.lastT = now;

    // ---- Kopf ----
    const fr = this.face.detectForVideo(this.video, now);
    if (fr.faceLandmarks && fr.faceLandmarks.length) {
      this.lm = fr.faceLandmarks[0];
      const raw = this.headRaw(this.lm);
      this.faceLost = 0;
      if (this.calib) {
        this.calib.acc.push(raw);
        this.calib.t -= dt;
        if (this.calib.t <= 0) {
          const n = this.calib.acc.length;
          this.neutral = this.calib.acc.reduce((s, r) => ({ roll: s.roll + r.roll / n, yaw: s.yaw + r.yaw / n, pitch: s.pitch + r.pitch / n }), { roll: 0, yaw: 0, pitch: 0 });
          this.calib = null;
        }
      }
      if (this.neutral) {
        const st = this.settings, s = st.headSens;
        const rollN = (raw.roll - this.neutral.roll) / 0.3 * s;
        const yawN = (raw.yaw - this.neutral.yaw) / 0.22 * s;
        const pitchN = -(raw.pitch - this.neutral.pitch) / 0.07 * s * (st.invertPitch ? -1 : 1);
        if (st.headTurn === 'look') {
          // Drehen = umschauen, nur Neigen lenkt
          this.head.turn = this.f.turn.filter(shape(clamp(rollN)), dt);
          this.head.look = this.f.look.filter(shape(clamp(yawN / s * 0.9), 0.12), dt);
        } else {
          this.head.turn = this.f.turn.filter(shape(clamp(rollN * 0.7 + yawN * 0.5)), dt);
          this.head.look = 0;
        }
        this.head.pitch = this.f.pitch.filter(shape(clamp(pitchN)), dt);
        const jaw = fr.faceBlendshapes?.[0]?.categories.find(c => c.categoryName === 'jawOpen')?.score ?? 0;
        this.head.mouth = st.mouthFlap ? clamp((jaw - 0.3) / 0.3, 0, 1) : 0;
        this.head.valid = true;
      }
    } else {
      this.lm = null;
      this.faceLost += dt;
      if (this.faceLost > 0.5) { this.head.valid = false; this.head.turn *= 0.9; this.head.pitch *= 0.9; this.head.look *= 0.9; this.head.mouth = 0; }
    }

    // ---- Arme ----
    if (this.poseEnabled && this.pose) {
      const pr = this.pose.detectForVideo(this.video, now);
      const lm = pr.landmarks?.[0];
      const ok = lm && [11, 12, 15, 16].every(i => (lm[i].visibility ?? 1) > 0.5);
      if (ok) {
        this.plm = lm;
        const asp = this.video.videoWidth / this.video.videoHeight || 4 / 3;
        const P = i => ({ x: lm[i].x * asp, y: lm[i].y });
        const ls = P(11), rs = P(12), lw = P(15), rw = P(16);
        const sw = Math.hypot(ls.x - rs.x, ls.y - rs.y) || 1e-3;
        const ang = Math.atan2(lw.y - rw.y, lw.x - rw.x);
        this.arms.roll = this.f.armRoll.filter(shape(clamp(-ang / 0.75 * this.settings.armSens), 0.1), dt);
        const spread = Math.hypot(lw.x - rw.x, lw.y - rw.y) / sw;
        this.arms.tuck = clamp((1.7 - spread) / 0.7, 0, 1);
        const wy = ((lw.y + rw.y) / 2 - (ls.y + rs.y) / 2) / sw;   // + = Hände unter den Schultern
        if (this.prevWy !== null && spread > 1.3) {
          const vel = (wy - this.prevWy) / dt;                       // + = Abschlag
          if (vel > 0.6) this.flapLevel = Math.min(1, this.flapLevel + (vel - 0.6) * dt * 2.5);
        }
        this.prevWy = wy;
        this.armsLost = 0;
        this.arms.valid = true;
      } else {
        this.plm = null;
        this.armsLost += dt;
        if (this.armsLost > 0.5) { this.arms.valid = false; this.prevWy = null; }
      }
      this.flapLevel *= Math.exp(-dt * 2.5);
      this.arms.flap = this.flapLevel;
    } else {
      this.arms.valid = false;
    }

    this.draw();
  }

  draw() {
    const { ctx, canvas, video } = this;
    const W = canvas.width, H = canvas.height;
    ctx.save();
    ctx.translate(W, 0); ctx.scale(-1, 1);      // Spiegelbild
    ctx.drawImage(video, 0, 0, W, H);
    ctx.fillStyle = '#ffd27a';
    if (this.lm) for (const i of [1, 33, 263, 234, 454, 10, 152]) {
      ctx.beginPath(); ctx.arc(this.lm[i].x * W, this.lm[i].y * H, 2.5, 0, 7); ctx.fill();
    }
    if (this.plm && this.poseEnabled) {
      ctx.strokeStyle = '#7ad0ff'; ctx.lineWidth = 3;
      ctx.beginPath();
      for (const [a, b] of [[15, 13], [13, 11], [11, 12], [12, 14], [14, 16]]) {
        ctx.moveTo(this.plm[a].x * W, this.plm[a].y * H); ctx.lineTo(this.plm[b].x * W, this.plm[b].y * H);
      }
      ctx.stroke();
    }
    ctx.restore();

    // Steuer-Anzeige
    const cx = W - 34, cy = H - 34, r = 26;
    ctx.fillStyle = 'rgba(0,0,0,0.45)';
    ctx.beginPath(); ctx.arc(cx, cy, r, 0, 7); ctx.fill();
    ctx.strokeStyle = 'rgba(255,255,255,0.35)'; ctx.stroke();
    const turn = this.poseEnabled && this.arms.valid ? this.arms.roll : this.head.turn;
    ctx.fillStyle = this.head.valid ? '#ffd27a' : '#888';
    ctx.beginPath(); ctx.arc(cx + turn * r, cy - this.head.pitch * r, 4, 0, 7); ctx.fill();

    let s = this.calib ? 'Kopf gerade halten – kalibriere…' : this.head.valid ? 'Kopf erkannt' : 'Kein Gesicht erkannt';
    if (this.poseEnabled) s += this.arms.valid ? ' · Arme erkannt' : ' · Arme nicht sichtbar';
    if (this.head.mouth > 0.1) s += ' · Flügelschlag';
    this.status(s);
  }
}
