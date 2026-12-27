import * as THREE from 'three';
import { Sky } from 'three/addons/objects/Sky.js';
import { smoothstep, lerp, thermalsNear } from './world.js';
import { Weather } from './weather.js';

const srgb = (r, g, b) => new THREE.Color().setRGB(r, g, b, THREE.SRGBColorSpace);
const FOG_DAY = srgb(0.84, 0.80, 0.74);
const FOG_GOLD = srgb(0.93, 0.68, 0.47);
const FOG_NIGHT = srgb(0.05, 0.06, 0.09);
const FOG_STORM = srgb(0.72, 0.52, 0.32);
const FOG_GREY = srgb(0.58, 0.60, 0.63);
const FOG_CLOUD = srgb(0.86, 0.87, 0.89);
const SUN_HIGH = srgb(1.0, 0.95, 0.88);
const SUN_LOW = srgb(1.0, 0.56, 0.28);
const MOON = srgb(0.55, 0.65, 0.9);
const DUST = srgb(0.86, 0.68, 0.48);
const FLASH = srgb(0.85, 0.88, 1.0);
const CLOUD_SHADE = srgb(0.62, 0.66, 0.74);

const OUT = `
  #include <tonemapping_fragment>
  #include <colorspace_fragment>`;

function softPointsMaterial(vertex, uniforms) {
  return new THREE.ShaderMaterial({
    uniforms,
    vertexShader: vertex,
    fragmentShader: `
      uniform vec3 uColor; uniform float uOpacity;
      varying float vAlpha;
      void main(){
        vec2 c = gl_PointCoord - 0.5; float d = length(c);
        if(d > 0.5) discard;
        float a = 1.0 - d * 2.0;
        gl_FragColor = vec4(uColor, a * a * uOpacity * vAlpha);
        ${OUT}
      }`,
    transparent: true,
    depthWrite: false,
  });
}

export class Environment {
  constructor(scene, renderer) {
    this.scene = scene;
    this.renderer = renderer;
    this.time = 17.3;          // Uhrzeit in Stunden
    this.timeSpeed = 1 / 240;  // 1 Spielstunde = 4 Minuten
    this.sunDir = new THREE.Vector3();
    this.fogColor = new THREE.Color();
    this.weather = new Weather(scene);
    this.thermalFactor = 1;
    this.look = { lit: new THREE.Color(), shadow: new THREE.Color(), fog: this.fogColor };

    // Himmel
    this.sky = new Sky();
    this.sky.scale.setScalar(10000);
    const u = this.sky.material.uniforms;
    u.turbidity.value = 7; u.rayleigh.value = 1.2; u.mieCoefficient.value = 0.006; u.mieDirectionalG.value = 0.86;
    scene.add(this.sky);

    // Dunstkuppel: Horizont, Bedeckung und Sandsturm in die Nebelfarbe blenden
    const domeMat = new THREE.ShaderMaterial({
      uniforms: { color: { value: new THREE.Color() }, weather: { value: 0 }, band: { value: 0.09 }, overcast: { value: 0 }, grey: { value: new THREE.Color() } },
      vertexShader: `varying vec3 vDir; void main(){ vDir = normalize(position); gl_Position = projectionMatrix * modelViewMatrix * vec4(position,1.0); }`,
      fragmentShader: `uniform vec3 color; uniform float weather; uniform float band; uniform float overcast; uniform vec3 grey; varying vec3 vDir;
        void main(){
          float hz = 1.0 - smoothstep(-0.03, band, vDir.y);
          vec3 c = mix(grey, color, hz);
          float a = max(max(hz * 0.92, weather), overcast * (0.75 + 0.25 * hz));
          gl_FragColor = vec4(c, a); ${OUT} }`,
      side: THREE.BackSide, transparent: true, depthWrite: false, fog: false,
    });
    this.dome = new THREE.Mesh(new THREE.SphereGeometry(3000, 32, 16), domeMat);
    this.dome.renderOrder = -1;
    scene.add(this.dome);

    // Szene nur für die Umgebungsspiegelung (Wasser)
    this.pmrem = new THREE.PMREMGenerator(renderer);
    this.envScene = new THREE.Scene();
    this.envScene.add(this.envSkyMesh());
    this.envScene.add(new THREE.Mesh(this.dome.geometry, domeMat));
    this.envMap = null; this.envT = 0; this.onEnvMap = null;

    // Licht
    this.sun = new THREE.DirectionalLight(0xffffff, 3);
    this.sun.castShadow = true;
    this.sun.shadow.mapSize.set(2048, 2048);
    const sc = this.sun.shadow.camera;
    sc.left = sc.bottom = -25; sc.right = sc.top = 25; sc.near = 1; sc.far = 600;
    this.sun.shadow.bias = -0.0004; this.sun.shadow.normalBias = 0.04;
    scene.add(this.sun, this.sun.target);
    this.hemi = new THREE.HemisphereLight(0xbfd4ff, 0xc8925a, 0.8);
    scene.add(this.hemi);

    scene.fog = new THREE.Fog(0xffffff, 150, 2700);

    // Treibender Sand rund um die Kamera
    const n = 3000, box = new THREE.Vector3(240, 120, 240);
    const g = new THREE.BufferGeometry();
    const p = new Float32Array(n * 3), r = new Float32Array(n);
    for (let i = 0; i < n; i++) {
      p[i * 3] = Math.random() * box.x; p[i * 3 + 1] = Math.random() * box.y; p[i * 3 + 2] = Math.random() * box.z;
      r[i] = Math.random();
    }
    g.setAttribute('position', new THREE.BufferAttribute(p, 3));
    g.setAttribute('aRand', new THREE.BufferAttribute(r, 1));
    this.dustU = {
      uOffset: { value: new THREE.Vector3() }, uCam: { value: new THREE.Vector3() }, uBox: { value: box },
      uTime: { value: 0 }, uScale: { value: 500 }, uColor: { value: DUST.clone() }, uOpacity: { value: 0.3 },
    };
    this.dust = new THREE.Points(g, softPointsMaterial(`
      uniform vec3 uOffset; uniform vec3 uCam; uniform vec3 uBox; uniform float uTime; uniform float uScale;
      attribute float aRand; varying float vAlpha;
      void main(){
        vec3 p = position + uOffset * (0.8 + 0.4 * aRand);
        p.y += sin(uTime * 0.7 + aRand * 40.0) * 1.5;
        vec3 rel = mod(p - uCam + uBox * 0.5, uBox) - uBox * 0.5;
        vec4 mv = viewMatrix * vec4(uCam + rel, 1.0);
        gl_Position = projectionMatrix * mv;
        float big = step(0.88, aRand);
        float size = mix(0.06 + 0.08 * aRand, 2.5 + 3.0 * aRand, big);
        gl_PointSize = clamp(size * uScale / -mv.z, 0.0, 300.0);
        vAlpha = (1.0 - smoothstep(0.25, 0.5, length(rel / uBox))) * mix(1.0, 0.12, big);
      }`, this.dustU));
    this.dust.frustumCulled = false;
    scene.add(this.dust);

    // Staubteufel über starken Thermiken
    this.devils = [];
    for (let k = 0; k < 4; k++) {
      const m = 600, dg = new THREE.BufferGeometry();
      const a = new Float32Array(m * 3);
      for (let i = 0; i < m; i++) { a[i * 3] = Math.random(); a[i * 3 + 1] = Math.random() * 6.283; a[i * 3 + 2] = Math.random(); }
      dg.setAttribute('position', new THREE.BufferAttribute(a, 3));
      const uni = {
        uTime: { value: 0 }, uCenter: { value: new THREE.Vector3() }, uHeight: { value: 80 }, uLean: { value: new THREE.Vector3() },
        uScale: { value: 500 }, uCam: { value: new THREE.Vector3() }, uFog: { value: new THREE.Vector2(150, 2700) },
        uColor: { value: DUST.clone() }, uOpacity: { value: 0.35 },
      };
      const pts = new THREE.Points(dg, softPointsMaterial(`
        uniform float uTime; uniform vec3 uCenter; uniform float uHeight; uniform vec3 uLean; uniform float uScale;
        uniform vec3 uCam; uniform vec2 uFog; varying float vAlpha;
        void main(){
          float h = fract(position.x + uTime * 0.05);
          float ang = position.y + uTime * (1.5 + 3.0 * (1.0 - h));
          float r = (1.5 + h * h * 20.0) * (0.55 + 0.45 * position.z);
          vec3 wp = uCenter + vec3(cos(ang) * r, h * uHeight, sin(ang) * r) + uLean * h;
          vec4 mv = viewMatrix * vec4(wp, 1.0);
          gl_Position = projectionMatrix * mv;
          gl_PointSize = clamp((1.5 + h * 5.0) * uScale / -mv.z, 0.0, 200.0);
          float fog = 1.0 - smoothstep(uFog.x, uFog.y, length(wp - uCam));
          vAlpha = (1.0 - h) * smoothstep(0.0, 0.06, h) * fog;
        }`, uni));
      pts.frustumCulled = false;
      pts.visible = false;
      scene.add(pts);
      this.devils.push({ pts, uni });
    }
    this.devilTimer = 0;
    this.simTime = 0;
  }

  envSkyMesh() {
    const m = new THREE.Mesh(this.sky.geometry, this.sky.material);
    m.scale.setScalar(1000);
    return m;
  }

  update(dt, focus, camera, wind, agl) {
    this.simTime += dt;
    this.time = (this.time + dt * this.timeSpeed + 24) % 24;
    const W = this.weather;
    W.update(dt, camera, focus, this.sunDir, wind, this.look);
    const wp = W.p, dust = wp.dust, cloudy = wp.cover * wp.dark;

    // Sonnenstand
    const DEG = Math.PI / 180;
    const elev = Math.sin(Math.PI * (this.time - 6) / 12) * 62 * DEG;
    const theta = Math.PI + (this.time - 12) * (Math.PI / 12) * 0.9;
    this.sunDir.setFromSphericalCoords(1, Math.PI / 2 - elev, theta);
    this.sky.material.uniforms.sunPosition.value.copy(this.sunDir);
    const day = smoothstep(-0.06, 0.12, this.sunDir.y);
    const golden = 1 - smoothstep(0.04, 0.45, this.sunDir.y);

    const u = this.sky.material.uniforms;
    u.turbidity.value = 6 + dust * 14 + cloudy * 6;
    u.rayleigh.value = lerp(1.3, 0.8, golden);

    // Sonnen- bzw. Mondlicht
    const lightDir = this.sunDir.y > -0.02 ? this.sunDir.clone() : this.sunDir.clone().negate();
    lightDir.y = Math.max(lightDir.y, 0.03);
    lightDir.normalize();
    const dim = (1 - 0.75 * dust) * (1 - 0.7 * cloudy) * (1 - 0.5 * W.inCloud);
    if (this.sunDir.y > -0.02) {
      this.sun.color.copy(SUN_HIGH).lerp(SUN_LOW, golden);
      this.sun.intensity = 3.2 * day * dim + 0.05;
    } else {
      this.sun.color.copy(MOON);
      this.sun.intensity = 0.25 * dim;
    }
    this.sun.position.copy(focus).addScaledVector(lightDir, 250);
    this.sun.target.position.copy(focus);
    this.hemi.intensity = (0.15 + 0.85 * day) * (1 - 0.35 * cloudy) + W.flash * 2.5;
    this.hemi.color.setRGB(0.6, 0.72, 1.0).lerp(FOG_STORM, dust * 0.7).lerp(FOG_GREY, cloudy).lerp(FLASH, Math.min(1, W.flash));

    // Thermik braucht Sonne
    this.thermalFactor = day * (1 - 0.8 * cloudy) * (1 - 0.6 * dust) * (1 - 0.7 * wp.rain);

    // Nebel / Dunst
    this.fogColor.copy(FOG_DAY).lerp(FOG_GOLD, golden * day * (1 - cloudy));
    this.fogColor.lerp(FOG_GREY.clone().multiplyScalar(0.35 + 0.65 * day), cloudy * 0.9);
    this.fogColor.lerp(FOG_NIGHT, 1 - day);
    this.fogColor.lerp(FOG_STORM.clone().multiplyScalar(0.25 + 0.75 * day), dust);
    this.fogColor.lerp(FOG_CLOUD.clone().multiplyScalar(0.3 + 0.7 * day), W.inCloud);
    this.fogColor.lerp(FLASH, Math.min(1, W.flash) * 0.5);
    const fog = this.scene.fog;
    fog.color.copy(this.fogColor);
    const thick = Math.max(Math.sqrt(dust), wp.rain * 0.55, W.inCloud);
    fog.near = lerp(150, W.inCloud > 0.5 ? 2 : 8, thick);
    fog.far = lerp(2700, W.inCloud > 0.5 ? 60 : 230, thick);

    this.dome.position.copy(camera.position);
    const du_ = this.dome.material.uniforms;
    du_.color.value.copy(this.fogColor);
    du_.weather.value = Math.min(1, Math.max(dust * 1.3, W.inCloud, wp.rain * 0.6));
    du_.overcast.value = smoothstep(0.35, 0.85, wp.cover) * wp.dark;
    du_.grey.value.copy(FOG_GREY).multiplyScalar((0.25 + 0.75 * day) * (1 - wp.dark * 0.45)).lerp(FLASH, Math.min(1, W.flash) * 0.6);
    this.renderer.toneMappingExposure = 0.55 + (1 - day) * 0.2;

    // Wolkenfarben
    this.look.lit.setRGB(1, 1, 1).lerp(this.sun.color, 0.45 * golden + 0.1)
      .multiplyScalar(1.5 * (1 - wp.dark * 0.6) * (0.1 + 0.9 * day)).lerp(FLASH, Math.min(1, W.flash));
    this.look.shadow.copy(CLOUD_SHADE).multiplyScalar((0.25 + 0.75 * day) * (1 - wp.dark * 0.6)).lerp(this.fogColor, 0.15);

    // Spiegelung fürs Wasser gelegentlich neu rendern
    this.envT -= dt;
    if (this.envT <= 0) {
      this.envT = 2;
      const rt = this.pmrem.fromScene(this.envScene, 0, 1, 20000);
      if (this.envMap) this.envMap.dispose();
      this.envMap = rt;
      if (this.onEnvMap) this.onEnvMap(rt.texture);
    }

    // Staub
    const scale = this.renderer.domElement.height / (2 * Math.tan(camera.fov * DEG / 2));
    const du = this.dustU;
    du.uOffset.value.addScaledVector(wind, dt);
    du.uCam.value.copy(camera.position);
    du.uTime.value = this.simTime;
    du.uScale.value = scale;
    du.uColor.value.copy(DUST).lerp(this.fogColor, 0.4);
    du.uOpacity.value = (0.45 * (1 - smoothstep(10, 140, agl)) * (1 - dust) + 0.85 * dust) * (1 - wp.rain * 0.8);

    // Staubteufel
    this.devilTimer -= dt;
    if (this.devilTimer <= 0) {
      this.devilTimer = 0.8;
      const list = thermalsNear(focus.x, focus.z, 1500).filter(t => t.S > 3.4)
        .sort((a, b) => ((a.x - focus.x) ** 2 + (a.z - focus.z) ** 2) - ((b.x - focus.x) ** 2 + (b.z - focus.z) ** 2));
      this.devils.forEach((d, i) => {
        const t = list[i];
        d.pts.visible = !!t && dust < 0.6 && this.thermalFactor > 0.3;
        if (t) {
          d.uni.uCenter.value.set(t.x, t.gz - 1, t.z);
          d.uni.uHeight.value = 50 + t.S * 18;
          d.thermal = t;
        }
      });
    }
    for (const d of this.devils) {
      if (!d.pts.visible) continue;
      d.uni.uTime.value = this.simTime;
      d.uni.uScale.value = scale;
      d.uni.uCam.value.copy(camera.position);
      d.uni.uFog.value.set(fog.near, fog.far);
      d.uni.uLean.value.copy(wind).multiplyScalar(d.uni.uHeight.value * 0.5 / d.thermal.S);
      d.uni.uColor.value.copy(DUST).lerp(this.fogColor, 0.3);
      d.uni.uOpacity.value = 0.4 * this.thermalFactor;
    }
  }
}
