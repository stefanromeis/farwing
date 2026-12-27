// Prozeduraler Sound mit WebAudio: Fahrtwind, Wüstenwind, Flügelschläge, Vario, Falkenruf.
export class FlightAudio {
  constructor() { this.ctx = null; this.vario = true; this.beepT = 0; }

  start() {
    if (this.ctx) { this.ctx.resume(); return; }
    const ctx = this.ctx = new AudioContext();
    const len = ctx.sampleRate * 4;
    const buf = this.buf = ctx.createBuffer(2, len, ctx.sampleRate);
    for (let ch = 0; ch < 2; ch++) {           // rosa Rauschen (Paul Kellet)
      const d = buf.getChannelData(ch);
      let b0 = 0, b1 = 0, b2 = 0, b3 = 0, b4 = 0, b5 = 0, b6 = 0;
      for (let i = 0; i < len; i++) {
        const w = Math.random() * 2 - 1;
        b0 = 0.99886 * b0 + w * 0.0555179; b1 = 0.99332 * b1 + w * 0.0750759; b2 = 0.969 * b2 + w * 0.153852;
        b3 = 0.8665 * b3 + w * 0.3104856; b4 = 0.55 * b4 + w * 0.5329522; b5 = -0.7616 * b5 - w * 0.016898;
        d[i] = (b0 + b1 + b2 + b3 + b4 + b5 + b6 + w * 0.5362) * 0.11; b6 = w * 0.115926;
      }
    }
    const comp = ctx.createDynamicsCompressor();
    comp.connect(ctx.destination);
    this.master = ctx.createGain(); this.master.gain.value = 0.9; this.master.connect(comp);

    const src = off => { const s = ctx.createBufferSource(); s.buffer = buf; s.loop = true; s.start(0, off); return s; };
    const filt = (type, f, q) => { const b = ctx.createBiquadFilter(); b.type = type; b.frequency.value = f; b.Q.value = q; return b; };
    const gain = v => { const g = ctx.createGain(); g.gain.value = v; return g; };

    // Fahrtwind
    this.rushF = filt('bandpass', 600, 0.6); this.rushG = gain(0); this.pan = ctx.createStereoPanner();
    src(0).connect(this.rushF); this.rushF.connect(this.rushG); this.rushG.connect(this.pan); this.pan.connect(this.master);
    // tiefes Dröhnen bei hoher Geschwindigkeit
    this.rumF = filt('lowpass', 170, 0.9); this.rumG = gain(0);
    src(1.3).connect(this.rumF); this.rumF.connect(this.rumG); this.rumG.connect(this.master);
    // Wüstenwind (Umgebung)
    this.ambF = filt('bandpass', 350, 1.4); this.ambG = gain(0.03);
    src(2.7).connect(this.ambF); this.ambF.connect(this.ambG); this.ambG.connect(this.master);
    // Regen
    this.rainF = filt('highpass', 2500, 0.5); this.rainG = gain(0);
    src(0.7).connect(this.rainF); this.rainF.connect(this.rainG); this.rainG.connect(this.master);
    // Vario
    this.vOsc = ctx.createOscillator(); this.vOsc.type = 'sine'; this.vG = gain(0);
    this.vOsc.connect(this.vG); this.vG.connect(this.master); this.vOsc.start();
  }

  update(dt, p) {
    if (!this.ctx) return;
    const t = this.ctx.currentTime, s = Math.min(1, p.speed / 90);
    this.rushF.frequency.setTargetAtTime(250 + p.speed * 22, t, 0.15);
    this.rushG.gain.setTargetAtTime((0.015 + s * s * 0.9 + s * 0.08) * (0.85 + 0.3 * p.gust), t, 0.12);
    this.rumG.gain.setTargetAtTime(0.04 + s * 0.6, t, 0.2);
    this.pan.pan.setTargetAtTime(Math.max(-0.6, Math.min(0.6, -p.roll * 0.4)), t, 0.2);
    this.ambF.frequency.setTargetAtTime(220 + p.windSpeed * 22 + p.gust * 120, t, 0.3);
    this.ambG.gain.setTargetAtTime((0.03 + p.windSpeed * 0.005 + p.weather * 0.25) * (0.7 + 0.6 * p.gust), t, 0.3);

    this.rainG.gain.setTargetAtTime(p.rain * 0.35, t, 0.5);
    if (this.vario && p.climb > 0.4 && !p.grounded) {
      const period = Math.max(0.12, 0.55 - p.climb * 0.08);
      this.beepT = (this.beepT + dt) % period;
      this.vOsc.frequency.setTargetAtTime(520 + Math.min(p.climb, 6) * 90, t, 0.02);
      this.vG.gain.setTargetAtTime(this.beepT < period * 0.5 ? 0.05 : 0, t, 0.008);
    } else {
      this.vG.gain.setTargetAtTime(0, t, 0.02);
    }
  }

  flap(strength) {
    if (!this.ctx) return;
    const ctx = this.ctx, t = ctx.currentTime;
    const s = ctx.createBufferSource(); s.buffer = this.buf;
    const f = ctx.createBiquadFilter(); f.type = 'bandpass'; f.frequency.value = 700 + Math.random() * 300; f.Q.value = 0.9;
    const g = ctx.createGain();
    g.gain.setValueAtTime(0, t);
    g.gain.linearRampToValueAtTime(0.45 * strength, t + 0.03);
    g.gain.exponentialRampToValueAtTime(0.001, t + 0.2);
    s.connect(f); f.connect(g); g.connect(this.master);
    s.start(t, Math.random() * 3); s.stop(t + 0.25);
  }

  burst(type, freq, q, peak, attack, len, start = 0) {
    const ctx = this.ctx, t = ctx.currentTime + start;
    const s = ctx.createBufferSource(); s.buffer = this.buf; s.loop = true;
    const f = ctx.createBiquadFilter(); f.type = type; f.frequency.value = freq; f.Q.value = q;
    const g = ctx.createGain();
    g.gain.setValueAtTime(0, t); g.gain.linearRampToValueAtTime(peak, t + attack); g.gain.exponentialRampToValueAtTime(0.001, t + len);
    s.connect(f); f.connect(g); g.connect(this.master);
    s.start(t, Math.random() * 3); s.stop(t + len + 0.05);
    return f;
  }

  splash(strength) {
    if (!this.ctx) return;
    this.burst('lowpass', 1400, 0.7, 0.5 * strength + 0.15, 0.02, 0.6);
    this.burst('bandpass', 3500, 1, 0.2 * strength, 0.01, 0.35, 0.05);
  }

  thunder(strength) {
    if (!this.ctx) return;
    const f = this.burst('lowpass', 220, 0.8, 0.9 * strength + 0.2, 0.08 + (1 - strength) * 0.3, 3.5);
    f.frequency.setTargetAtTime(90, this.ctx.currentTime + 0.3, 1.2);
    this.burst('lowpass', 600, 0.5, 0.4 * strength, 0.01, 0.5);
  }

  chime() {
    if (!this.ctx) return;
    const ctx = this.ctx;
    [660, 880, 1320].forEach((fr, i) => {
      const t = ctx.currentTime + i * 0.12;
      const o = ctx.createOscillator(); o.type = 'sine'; o.frequency.value = fr;
      const g = ctx.createGain();
      g.gain.setValueAtTime(0, t); g.gain.linearRampToValueAtTime(0.12, t + 0.02); g.gain.exponentialRampToValueAtTime(0.001, t + 1.2);
      o.connect(g); g.connect(this.master); o.start(t); o.stop(t + 1.3);
    });
  }

  cry() {
    if (!this.ctx) return;
    const ctx = this.ctx;
    for (let i = 0; i < 3; i++) {
      const t = ctx.currentTime + i * 0.26;
      const o = ctx.createOscillator(); o.type = 'sawtooth';
      o.frequency.setValueAtTime(3100, t); o.frequency.exponentialRampToValueAtTime(2250, t + 0.18);
      const f = ctx.createBiquadFilter(); f.type = 'bandpass'; f.frequency.value = 2700; f.Q.value = 6;
      const g = ctx.createGain();
      g.gain.setValueAtTime(0, t); g.gain.linearRampToValueAtTime(0.25, t + 0.02); g.gain.exponentialRampToValueAtTime(0.001, t + 0.2);
      o.connect(f); f.connect(g); g.connect(this.master);
      o.start(t); o.stop(t + 0.22);
    }
  }
}
