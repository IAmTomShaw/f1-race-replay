// Procedural physically-based HDRI sky model (linear radiance, values > 1.0 in the sun disc).
// Pure math with no WebGL/Three.js dependency so it can be unit-tested in Node and shared
// between the equirectangular IBL texture generator and the live sky dome.

const TWO_PI = Math.PI * 2;

function clamp(v, lo, hi) {
  return Math.min(hi, Math.max(lo, v));
}

function smoothstep(edge0, edge1, x) {
  const t = clamp((x - edge0) / (edge1 - edge0), 0, 1);
  return t * t * (3 - 2 * t);
}

function lerp(a, b, t) {
  return a + (b - a) * t;
}

// Fast deterministic value noise on the unit sphere for wispy clouds and stars.
function hash3(x, y, z) {
  const n = Math.sin(x * 127.1 + y * 311.7 + z * 74.7) * 43758.5453123;
  return n - Math.floor(n);
}

function noise2(x, y) {
  const ix = Math.floor(x);
  const iy = Math.floor(y);
  const fx = x - ix;
  const fy = y - iy;
  const ux = fx * fx * (3 - 2 * fx);
  const uy = fy * fy * (3 - 2 * fy);
  const a = hash3(ix, iy, 0);
  const b = hash3(ix + 1, iy, 0);
  const c = hash3(ix, iy + 1, 0);
  const d = hash3(ix + 1, iy + 1, 0);
  return lerp(lerp(a, b, ux), lerp(c, d, ux), uy);
}

function fbm2(x, y) {
  let sum = 0;
  let amp = 0.5;
  let freq = 1;
  for (let i = 0; i < 4; i++) {
    sum += amp * noise2(x * freq, y * freq);
    freq *= 2.04;
    amp *= 0.5;
  }
  return sum;
}

/**
 * Computes the normalized sun (or moon at night) direction vector and HDR sky parameters
 * from the smoothed atmosphere state produced by weather-model.js.
 *
 * @param {{
 *   daylight?: number,
 *   cloudCover?: number,
 *   cloudShade?: number,
 *   rainAmount?: number,
 *   sunIntensity?: number,
 *   skyColor?: number[],
 *   wetness?: number,
 * }} atmosphere
 * @param {{ sunAzimuthDeg?: number, sunElevationDeg?: number }} [options]
 */
export function computeHdriSkyParams(atmosphere = {}, options = {}) {
  const daylight = clamp(atmosphere.daylight ?? 1, 0, 1);
  const cloudCover = clamp(atmosphere.cloudCover ?? 0, 0, 1);
  const cloudShade = clamp(atmosphere.cloudShade ?? 1, 0.2, 1.2);
  const rainAmount = clamp(atmosphere.rainAmount ?? 0, 0, 1);
  const skyColor = atmosphere.skyColor ?? [0.33, 0.62, 0.86];

  // Match the legacy sun position (420, 780, 360) by default so venue layouts keep consistent lighting,
  // dipping lower toward golden-hour elevation when partially overcast or dusk.
  const azimuthRad = ((options.sunAzimuthDeg ?? 49.4) * Math.PI) / 180;
  const defaultElevDeg = lerp(24, 54, daylight) - cloudCover * 8 * daylight;
  const elevDeg = clamp(options.sunElevationDeg ?? defaultElevDeg, 6, 82);
  const elevRad = (elevDeg * Math.PI) / 180;

  const cosE = Math.cos(elevRad);
  const sunDir = [
    Math.sin(azimuthRad) * cosE,
    Math.sin(elevRad),
    Math.cos(azimuthRad) * cosE,
  ];

  // Visibility of direct solar disc drops smoothly through heavy cloud cover and rain.
  const sunClarity = (1 - cloudCover * 0.78) * (1 - rainAmount * 0.65);

  // Peak HDR radiance in linear space (> 1.0 gives crisp PBR reflections + ACES filmic bloom roll-off).
  const daySunRadiance = lerp(3.5, 28.0, sunClarity);
  const nightMoonRadiance = lerp(0.6, 2.8, sunClarity);
  const sunRadiance = lerp(nightMoonRadiance, daySunRadiance, daylight);

  // Linearized sky zenith & horizon colors blended with physical Rayleigh scattering.
  const srgbToLin = (c) => Math.pow(clamp(c, 0, 1), 2.2);
  const baseR = srgbToLin(skyColor[0]);
  const baseG = srgbToLin(skyColor[1]);
  const baseB = srgbToLin(skyColor[2]);

  const zenith = [
    lerp(0.008, Math.max(0.04, baseR * 0.82), daylight),
    lerp(0.015, Math.max(0.09, baseG * 0.88), daylight),
    lerp(0.042, Math.max(0.18, baseB * 1.06), daylight),
  ];

  const hazeWarmth = (1 - cloudCover * 0.7) * daylight;
  const horizon = [
    lerp(0.025, lerp(baseR * 1.15, 0.76, 0.35 * hazeWarmth + 0.25), daylight),
    lerp(0.036, lerp(baseG * 1.18, 0.80, 0.28 * hazeWarmth + 0.25), daylight),
    lerp(0.068, lerp(baseB * 1.12, 0.88, 0.20 * hazeWarmth + 0.25), daylight),
  ];

  // Warm solar tint near lower elevations, cool pale silver for night moon.
  const lowSun = 1 - smoothstep(10, 42, elevDeg);
  const sunTint = [
    lerp(0.72, lerp(1.0, 1.15, lowSun), daylight),
    lerp(0.80, lerp(0.95, 0.78, lowSun), daylight),
    lerp(1.00, lerp(0.86, 0.52, lowSun), daylight),
  ];

  // Ground hemisphere bounce color for realistic underside IBL reflections on F1 floor/sidepods.
  const groundBounce = [
    lerp(0.018, 0.11 * (1 - 0.35 * cloudCover), daylight),
    lerp(0.022, 0.125 * (1 - 0.35 * cloudCover), daylight),
    lerp(0.030, 0.115 * (1 - 0.30 * cloudCover), daylight),
  ];

  // Environment IBL intensity scales smoothly across weather and day/night.
  const envIntensity = lerp(0.42, lerp(1.18, 0.68, cloudCover * 0.65 + rainAmount * 0.35), daylight);

  // Directional sun light color (linear) synced to the HDRI sky.
  const directSunColor = [
    clamp(sunTint[0], 0, 1),
    clamp(sunTint[1], 0, 1),
    clamp(sunTint[2], 0, 1),
  ];

  return {
    sunDir,
    sunRadiance,
    sunClarity,
    sunTint,
    directSunColor,
    zenith,
    horizon,
    groundBounce,
    daylight,
    cloudCover,
    cloudShade,
    rainAmount,
    envIntensity,
    turbidity: lerp(2.2, 6.8, cloudCover * 0.7 + rainAmount * 0.3),
  };
}

const SKYLIGHT_MUTING = 0.6;

function muted(color) {
  const luma = color[0] * 0.2126 + color[1] * 0.7152 + color[2] * 0.0722;
  return color.map((c) => lerp(c, luma, SKYLIGHT_MUTING));
}

/**
 * The same sky as a light source. A clear zenith is about ten times bluer than it is red; lit by
 * that directly, with no white balance, grey asphalt turns navy.
 */
export function skylightParams(params) {
  return { ...params, zenith: muted(params.zenith), horizon: muted(params.horizon) };
}

/**
 * Evaluates linear HDR RGB radiance for a unit world direction (dx, dy, dz).
 *
 * @param {number} dx
 * @param {number} dy
 * @param {number} dz
 * @param {ReturnType<typeof computeHdriSkyParams>} p
 * @returns {[number, number, number]} linear HDR RGB radiance
 */
export function sampleHdriRadiance(dx, dy, dz, p) {
  const len = Math.hypot(dx, dy, dz) || 1;
  const x = dx / len;
  const y = dy / len;
  const z = dz / len;

  const [sx, sy, sz] = p.sunDir;
  const sunDot = clamp(x * sx + y * sy + z * sz, -1, 1);

  if (y < 0) {
    // Lower hemisphere: terrain/asphalt bounce fading from horizon glow down to dark nadir.
    const groundT = smoothstep(0, -0.45, y);
    const bounce = [
      lerp(p.horizon[0] * 0.55, p.groundBounce[0], groundT),
      lerp(p.horizon[1] * 0.55, p.groundBounce[1], groundT),
      lerp(p.horizon[2] * 0.55, p.groundBounce[2], groundT),
    ];
    // Subtle forward sun bounce on the horizon ground plane.
    const rim = Math.pow(Math.max(0, sunDot), 6) * 0.16 * (1 - groundT) * p.daylight * p.sunClarity;
    return [
      bounce[0] + rim * p.sunTint[0],
      bounce[1] + rim * p.sunTint[1],
      bounce[2] + rim * p.sunTint[2],
    ];
  }

  // Rayleigh vertical atmospheric gradient (zenith -> horizon).
  const elev = Math.max(0, y);
  const rayleighT = Math.pow(1 - elev, 2.35);
  let r = lerp(p.zenith[0], p.horizon[0], rayleighT);
  let g = lerp(p.zenith[1], p.horizon[1], rayleighT);
  let b = lerp(p.zenith[2], p.horizon[2], rayleighT);

  // Mie forward-scattering halo around the sun + broad horizon scattering band.
  const mieBroad = Math.pow(Math.max(0, sunDot), 5) * (0.28 + 0.14 * p.turbidity * 0.25) * p.sunClarity;
  const mieTight = Math.pow(Math.max(0, sunDot), 48) * 1.45 * p.sunClarity;
  const mieScale = lerp(0.18, 1.0, p.daylight);
  const mie = (mieBroad + mieTight) * mieScale;
  r += mie * p.sunTint[0];
  g += mie * p.sunTint[1];
  b += mie * p.sunTint[2];

  // Crisp HDR sun (or moon) disc with physically bright specular peak (> 1.0).
  const discCos = p.daylight > 0.35 ? 0.9991 : 0.99935;
  const disc = smoothstep(discCos - 0.0014, discCos + 0.0005, sunDot);
  if (disc > 0) {
    const peak = disc * p.sunRadiance;
    r += peak * p.sunTint[0];
    g += peak * p.sunTint[1];
    b += peak * p.sunTint[2];
  }

  // High-altitude procedural cloud deck projected onto a curved sky dome (visible in IBL & dome).
  const cloudAmount = Math.max(0.06 * p.daylight, p.cloudCover);
  if (elev > 0.025 && cloudAmount > 0.01) {
    const proj = 1 / (elev + 0.14);
    const cu = x * proj * 0.85;
    const cv = z * proj * 0.85;
    const n = fbm2(cu + 3.1, cv - 1.7);
    const threshold = lerp(0.66, 0.26, cloudAmount);
    const density = smoothstep(threshold, threshold + 0.26, n) * smoothstep(0.025, 0.18, elev);
    if (density > 0.001) {
      // Sun-lit cloud silver lining + ambient sky fill.
      const silverLining = Math.pow(Math.max(0, sunDot), 10) * 0.65 * p.sunClarity * p.daylight;
      const cloudBase = lerp(0.045, 0.78 * p.cloudShade, p.daylight);
      const cr = cloudBase + silverLining * p.sunTint[0];
      const cg = cloudBase * 1.01 + silverLining * p.sunTint[1];
      const cb = cloudBase * 1.05 + silverLining * p.sunTint[2];
      const blend = clamp(density * (0.45 + 0.5 * p.cloudCover), 0, 0.92);
      r = lerp(r, cr, blend);
      g = lerp(g, cg, blend);
      b = lerp(b, cb, blend);
    }
  }

  // Subtle night starfield when dark and clear.
  if (p.daylight < 0.35 && elev > 0.08) {
    const nightWeight = (1 - p.daylight / 0.35) * (1 - p.cloudCover * 0.85);
    const gx = Math.floor(x * 110);
    const gy = Math.floor(y * 110);
    const gz = Math.floor(z * 110);
    const starRoll = hash3(gx, gy, gz);
    if (starRoll > 0.9945) {
      const lum = ((starRoll - 0.9945) / 0.0055) * 1.8 * nightWeight * smoothstep(0.08, 0.3, elev);
      r += lum * 0.88;
      g += lum * 0.93;
      b += lum * 1.05;
    }
  }

  return [Math.max(0, r), Math.max(0, g), Math.max(0, b)];
}

/**
 * Generates an equirectangular RGBA Float32Array HDRI image buffer suitable for
 * THREE.DataTexture(..., THREE.RGBAFormat, THREE.FloatType) and PMREMGenerator.
 *
 * @param {number} width equirectangular width in pixels (e.g., 192 or 256)
 * @param {number} height equirectangular height in pixels (e.g., 96 or 128)
 * @param {ReturnType<typeof computeHdriSkyParams>} params
 * @param {Float32Array} [outBuffer] optional reusable Float32Array of length width * height * 4
 * @returns {Float32Array}
 */
export function buildEquirectangularHdriBuffer(width, height, params, outBuffer) {
  const expected = width * height * 4;
  const data = outBuffer && outBuffer.length === expected ? outBuffer : new Float32Array(expected);

  for (let row = 0; row < height; row++) {
    // Three.js DataTexture row 0 is at the bottom (v = 0 -> nadir, v = 1 -> zenith).
    const v = (row + 0.5) / height;
    const phi = (1 - v) * Math.PI; // 0 at zenith (+Y), PI at nadir (-Y)
    const sinPhi = Math.sin(phi);
    const dy = Math.cos(phi);

    for (let col = 0; col < width; col++) {
      const u = (col + 0.5) / width;
      const theta = (u - 0.5) * TWO_PI; // -PI..PI azimuth
      const dx = Math.cos(theta) * sinPhi;
      const dz = Math.sin(theta) * sinPhi;

      const [r, g, b] = sampleHdriRadiance(dx, dy, dz, params);
      const offset = (row * width + col) * 4;
      data[offset] = r;
      data[offset + 1] = g;
      data[offset + 2] = b;
      data[offset + 3] = 1.0;
    }
  }

  return data;
}

/**
 * Quantized key for deciding when to rebake the PMREM HDRI environment texture.
 */
export function hdriStateSignature(atmosphere = {}) {
  const q = (v, step) => Math.round(clamp(v ?? 0, 0, 1) / step);
  return [
    q(atmosphere.daylight ?? 1, 0.05),
    q(atmosphere.cloudCover ?? 0, 0.05),
    q(atmosphere.cloudShade ?? 1, 0.1),
    q(atmosphere.rainAmount ?? 0, 0.1),
  ].join("|");
}
