import * as THREE from "three";

const CAPACITY = 2048;

function dynamicAttribute(count, itemSize) {
  return new THREE.BufferAttribute(new Float32Array(count * itemSize), itemSize)
    .setUsage(THREE.DynamicDrawUsage);
}

export class ReplayParticles {
  constructor(scene) {
    this.pool = [];
    this.emitters = new WeakMap();
    this.position = dynamicAttribute(CAPACITY, 3);
    this.appearance = dynamicAttribute(CAPACITY, 3);
    this.geometry = new THREE.BufferGeometry();
    this.geometry.setAttribute("position", this.position);
    this.geometry.setAttribute("appearance", this.appearance);
    this.geometry.setDrawRange(0, 0);

    this.points = new THREE.Points(this.geometry, new THREE.ShaderMaterial({
      uniforms: { pixelScale: { value: 1 } },
      vertexShader: `
        attribute vec3 appearance;
        uniform float pixelScale;
        varying vec2 style;
        void main() {
          vec4 view = modelViewMatrix * vec4(position, 1.0);
          gl_Position = projectionMatrix * view;
          float size = appearance.x * pixelScale / max(0.5, -view.z);
          gl_PointSize = clamp(size, 1.0, 96.0);
          style = vec2(appearance.y * min(size * size, 1.0), appearance.z);
        }
      `,
      fragmentShader: `
        varying vec2 style;
        void main() {
          vec2 p = gl_PointCoord * 2.0 - 1.0;
          float shape = max(0.0, 1.0 - dot(p, p));
          gl_FragColor = vec4(mix(vec3(0.34, 0.30, 0.25), vec3(0.56, 0.69, 0.80), style.y),
                              shape * shape * style.x);
          #include <tonemapping_fragment>
          #include <colorspace_fragment>
        }
      `,
      transparent: true,
      depthWrite: false,
    }));
    this.points.frustumCulled = false;
    scene.add(this.points);
  }

  reset() {
    this.pool.length = 0;
    this.emitters = new WeakMap();
    this.geometry.setDrawRange(0, 0);
  }

  update(dt, pixelHeight, camera, cars, atmosphere) {
    this.points.material.uniforms.pixelScale.value = pixelHeight * camera.projectionMatrix.elements[5] * 0.5;
    if (dt <= 0) return;

    const { wetness, windX, windZ } = atmosphere;
    let count = 0;
    for (let i = 0; i < this.pool.length; i++) {
      const p = this.pool[i];
      p.age += dt;
      if (p.age >= p.life) continue;

      const drag = Math.exp(-2.8 * dt);
      p.vx *= drag;
      p.vz *= drag;
      p.vy -= (p.spray ? 3.6 : -0.2) * dt;
      p.x += (p.vx + windX * 0.45) * dt;
      p.y += p.vy * dt;
      p.z += (p.vz + windZ * 0.45) * dt;
      if (p.y < p.floor) continue;

      const age = p.age / p.life;
      this.position.setXYZ(count, p.x, p.y, p.z);
      this.appearance.setXYZ(count, p.size * (0.65 + age * 1.7),
        (p.spray ? 0.39 : 0.25) * Math.min(age * 12, 1) * (1 - age) ** 2,
        p.spray ? 1 : 0);
      this.pool[count++] = p;
    }
    this.pool.length = count;
    this.geometry.setDrawRange(0, count);
    this.position.needsUpdate = true;
    this.appearance.needsUpdate = true;

    for (const car of cars) {
      let emitter = this.emitters.get(car);
      if (!car.visible || car.pos.distanceToSquared(camera.position) > 250 * 250) {
        if (emitter) emitter.ready = false;
        continue;
      }
      if (!emitter) {
        emitter = { position: new THREE.Vector3(), credit: 0, ready: false };
        this.emitters.set(car, emitter);
      }
      const distance = emitter.ready ? emitter.position.distanceTo(car.pos) : 0;
      if (distance > 40 || distance < 0.001) {
        emitter.credit = 0;
      } else {
        const speed = THREE.MathUtils.smoothstep(car.speedKph, 35, 240);
        const spray = wetness * speed;
        const dust = (1 - wetness) * speed * 0.35 *
          THREE.MathUtils.smoothstep(car.brakePct, 55, 95);
        emitter.credit += Math.max(0, spray * 90 + dust * 75) * dt;
        const amount = Math.min(Math.floor(emitter.credit), CAPACITY - this.pool.length);
        emitter.credit %= 1;
        for (let i = 0; i < amount; i++) {
          this.spawn(car, emitter.position, (i + 0.5) / amount, Math.random() * (spray + dust) < spray);
        }
      }
      emitter.ready = true;
      emitter.position.copy(car.pos);
    }
  }

  spawn(car, previous, fraction, spray) {
    const { pos, forward, group } = car;
    const scale = group.scale.x;
    const side = (Math.random() < 0.5 ? -1 : 1) * (0.7 + Math.random() * 0.38);
    const rear = 1.65 + Math.random() * 0.55;
    const y = THREE.MathUtils.lerp(previous.y, pos.y, fraction) - forward.y * rear * scale;
    const drift = Math.sign(side) * (0.8 + Math.random() * 2.0);
    const wake = (spray ? 7 : 3) + Math.random() * 5;
    this.pool.push({
      x: THREE.MathUtils.lerp(previous.x, pos.x, fraction) + (forward.z * side - forward.x * rear) * scale,
      y: y + (0.20 + Math.random() * 0.34) * scale,
      z: THREE.MathUtils.lerp(previous.z, pos.z, fraction) - (forward.x * side + forward.z * rear) * scale,
      floor: y - 0.25,
      vx: forward.z * drift - forward.x * wake,
      vy: (spray ? 1.1 : 0.45) + Math.random() * 2,
      vz: -forward.x * drift - forward.z * wake,
      age: 0,
      life: (spray ? 0.55 : 0.32) + Math.random() * 0.45,
      size: (spray ? 0.7 : 0.55) + Math.random() * 1.4,
      spray,
    });
  }
}
