import { test } from "node:test";
import assert from "node:assert/strict";

import {
  buildEquirectangularHdriBuffer,
  computeHdriSkyParams,
  skylightParams,
  hdriStateSignature,
  sampleHdriRadiance,
} from "../../src/web/static/hdri-sky-model.js";

test("computeHdriSkyParams produces a unit sun direction and HDR sun radiance (> 1.0) in clear daylight", () => {
  const params = computeHdriSkyParams({ daylight: 1, cloudCover: 0, rainAmount: 0 });
  const len = Math.hypot(...params.sunDir);
  assert.ok(Math.abs(len - 1) < 1e-6);
  assert.ok(params.sunDir[1] > 0.4, "sun should be above horizon");
  assert.ok(params.sunRadiance > 10, "clear sun radiance should be true HDR (> 10)");
  assert.ok(params.envIntensity > 1.0);
});

test("overcast and night skies dim direct sun radiance and environment IBL intensity", () => {
  const clear = computeHdriSkyParams({ daylight: 1, cloudCover: 0, rainAmount: 0 });
  const overcast = computeHdriSkyParams({ daylight: 1, cloudCover: 1, rainAmount: 0.8 });
  const night = computeHdriSkyParams({ daylight: 0, cloudCover: 0, rainAmount: 0 });

  assert.ok(overcast.sunRadiance < clear.sunRadiance);
  assert.ok(overcast.envIntensity < clear.envIntensity);
  assert.ok(night.sunRadiance < clear.sunRadiance);
  assert.ok(night.envIntensity < clear.envIntensity);
  assert.ok(night.zenith[2] < clear.zenith[2]);
});

test("sampleHdriRadiance peaks strongly in the sun direction and provides ground bounce below the horizon", () => {
  const params = computeHdriSkyParams({ daylight: 1, cloudCover: 0, rainAmount: 0 });
  const [sr, sg, sb] = sampleHdriRadiance(params.sunDir[0], params.sunDir[1], params.sunDir[2], params);
  const [zr, zg, zb] = sampleHdriRadiance(0, 1, 0, params);
  const [gr, gg, gb] = sampleHdriRadiance(0, -1, 0, params);

  assert.ok(sr > 10 && sg > 8 && sb > 5, "sun disc direction must yield HDR linear radiance > 1.0");
  assert.ok(zb > zr, "clear daylight zenith should be bluer than red");
  assert.ok(gr > 0 && gg > 0 && gb > 0, "lower hemisphere should provide non-zero ground bounce");
  assert.ok(gr < sr && gg < sg, "ground bounce should be much dimmer than direct sun");
});

test("buildEquirectangularHdriBuffer writes finite positive RGBA Float32 HDR pixels and reuses buffers", () => {
  const params = computeHdriSkyParams({ daylight: 1, cloudCover: 0.2, rainAmount: 0 });
  const buf = buildEquirectangularHdriBuffer(32, 16, params);

  assert.equal(buf.length, 32 * 16 * 4);
  let maxLum = 0;
  for (let i = 0; i < buf.length; i += 4) {
    assert.ok(Number.isFinite(buf[i]) && buf[i] >= 0);
    assert.ok(Number.isFinite(buf[i + 1]) && buf[i + 1] >= 0);
    assert.ok(Number.isFinite(buf[i + 2]) && buf[i + 2] >= 0);
    assert.equal(buf[i + 3], 1.0);
    maxLum = Math.max(maxLum, buf[i], buf[i + 1], buf[i + 2]);
  }
  assert.ok(maxLum > 1.0, "HDRI buffer should contain values > 1.0");

  const reused = buildEquirectangularHdriBuffer(32, 16, params, buf);
  assert.equal(reused, buf);
});

test("hdriStateSignature stays stable for tiny jitter and changes on meaningful weather shifts", () => {
  const a = hdriStateSignature({ daylight: 1.0, cloudCover: 0.0, cloudShade: 1.0, rainAmount: 0.0 });
  const b = hdriStateSignature({ daylight: 0.99, cloudCover: 0.01, cloudShade: 0.99, rainAmount: 0.01 });
  const c = hdriStateSignature({ daylight: 1.0, cloudCover: 0.6, cloudShade: 0.75, rainAmount: 0.4 });

  assert.equal(a, b);
  assert.notEqual(a, c);
});

test("skylightParams keeps the sky's brightness but takes most of the blue out", () => {
  const params = computeHdriSkyParams({ skyColor: [0.33, 0.62, 0.86], daylight: 1, cloudCover: 0 });
  const light = skylightParams(params);
  const luma = ([r, g, b]) => r * 0.2126 + g * 0.7152 + b * 0.0722;
  assert.ok(Math.abs(luma(light.zenith) - luma(params.zenith)) < 1e-9);
  assert.ok(light.zenith[2] / light.zenith[0] < (params.zenith[2] / params.zenith[0]) / 2);
});
