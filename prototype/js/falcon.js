import * as THREE from 'three';

// Prozeduraler Wanderfalke (Platzhalter – in Unreal später ein echtes Rig).
function poly(points) {
  const pos = [];
  for (let i = 1; i < points.length - 1; i++) {
    pos.push(points[0][0], 0, points[0][1], points[i + 1][0], 0, points[i + 1][1], points[i][0], 0, points[i][1]);
  }
  const g = new THREE.BufferGeometry();
  g.setAttribute('position', new THREE.Float32BufferAttribute(pos, 3));
  g.computeVertexNormals();
  return g;
}

export class Falcon {
  constructor() {
    this.root = new THREE.Group();
    const slate = new THREE.MeshStandardMaterial({ color: 0x525a66, roughness: 0.8, side: THREE.DoubleSide });
    const tips = new THREE.MeshStandardMaterial({ color: 0x30343a, roughness: 0.8, side: THREE.DoubleSide });
    const hood = new THREE.MeshStandardMaterial({ color: 0x26292e, roughness: 0.7 });
    const beakM = new THREE.MeshStandardMaterial({ color: 0xd2a63c, roughness: 0.5 });

    // Rumpf: Rotationskörper, Bauch hell, Rücken schiefergrau
    const prof = [[0, 0], [0.03, 0.02], [0.055, 0.06], [0.066, 0.12], [0.058, 0.2], [0.04, 0.27], [0.018, 0.32], [0, 0.33]]
      .map(([r, y]) => new THREE.Vector2(r, y));
    const bg = new THREE.LatheGeometry(prof, 18);
    bg.rotateX(Math.PI / 2); bg.translate(0, 0, -0.17); bg.scale(1, 0.85, 1);
    const n = bg.attributes.normal, cols = new Float32Array(n.count * 3);
    const cream = new THREE.Color(0xd9cdb4), back = new THREE.Color(0x4e5560), c = new THREE.Color();
    for (let i = 0; i < n.count; i++) {
      const t = THREE.MathUtils.smoothstep(n.getY(i), -0.35, 0.35);
      c.copy(cream).lerp(back, t);
      cols[i * 3] = c.r; cols[i * 3 + 1] = c.g; cols[i * 3 + 2] = c.b;
    }
    bg.setAttribute('color', new THREE.BufferAttribute(cols, 3));
    const body = new THREE.Mesh(bg, new THREE.MeshStandardMaterial({ vertexColors: true, roughness: 0.85 }));
    this.root.add(body);

    const head = new THREE.Mesh(new THREE.SphereGeometry(0.045, 14, 10), hood);
    head.position.set(0, 0.015, -0.16);
    this.root.add(head);
    const beak = new THREE.Mesh(new THREE.ConeGeometry(0.014, 0.04, 8), beakM);
    beak.rotation.x = -Math.PI / 2; beak.position.set(0, 0.005, -0.215);
    this.root.add(beak);

    this.tail = new THREE.Mesh(poly([[-0.03, 0], [0.03, 0], [0.055, 0.17], [-0.055, 0.17]]), slate);
    this.tail.position.set(0, 0.005, 0.12);
    this.root.add(this.tail);

    // Flügel: innerer Teil + Handschwingen am "Ellbogen"
    this.wings = [];
    for (const side of [1, -1]) {
      const mirror = new THREE.Group();
      mirror.scale.x = side;
      const shoulder = new THREE.Group();
      shoulder.position.set(0.05, 0.02, -0.05);
      shoulder.add(new THREE.Mesh(poly([[0, -0.07], [0.24, -0.075], [0.24, 0.07], [0.12, 0.11], [0, 0.12]]), slate));
      const elbow = new THREE.Group();
      elbow.position.x = 0.24;
      elbow.add(new THREE.Mesh(poly([[0, -0.075], [0.12, -0.06], [0.3, 0.06], [0.1, 0.085], [0, 0.07]]), tips));
      shoulder.add(elbow);
      mirror.add(shoulder);
      this.root.add(mirror);
      this.wings.push({ shoulder, elbow });
    }
    this.root.traverse(o => { if (o.isMesh) o.castShadow = true; });
  }

  update(dt, f) {
    this.root.position.copy(f.pos);
    this.root.rotation.set(f.pitch * 0.9, f.yaw, -f.roll, 'YXZ');
    const tuck = f.grounded ? 1 : f.tuck;
    const s = Math.sin(f.flapPhase) * f.flapAmt;
    const dihedral = 0.12 - tuck * 0.12 + Math.min(0.08, Math.max(0, f.updraft) * 0.02);
    for (const w of this.wings) {
      w.shoulder.rotation.set(0, -tuck * 0.85, dihedral + s * 0.85);
      w.elbow.rotation.set(0, -tuck * 1.6, -Math.sin(f.flapPhase - 0.6) * 0.3 * f.flapAmt);
    }
    this.tail.scale.x = 1 + THREE.MathUtils.clamp((20 - f.speed) / 12, 0, 1) * 0.9;
  }
}
