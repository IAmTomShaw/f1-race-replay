// Frame rate and cost of a frame in both renderers. Run it with nothing else going on.
const { open, seek, check, run } = require("./harness.cjs");

const frameRate = (page) => page.evaluate(() => new Promise((resolve) => {
  const gaps = [];
  let last = performance.now();
  const step = (now) => {
    gaps.push(now - last);
    last = now;
    if (gaps.length < 120) return requestAnimationFrame(step);
    gaps.sort((a, b) => a - b);
    resolve({ fps: Math.round(1000 * gaps.length / gaps.reduce((a, b) => a + b)), slowest5PercentMs: +gaps[Math.floor(gaps.length * 0.95)].toFixed(1) });
  };
  requestAnimationFrame(step);
}));

/** Milliseconds per frame, CPU alone and until the GPU has finished. */
const cost = (page) => page.evaluate(() => {
  const { scene3d, floats, frameIndex, meta: { buffer_format: f } } = f1App;
  const gl = (scene3d.canvas ?? scene3d.renderer.domElement).getContext("webgl2");
  const draw = (count) => {
    const start = performance.now();
    for (let i = 0; i < count; i++) scene3d.updateFrame(floats, frameIndex + i * 0.2, f.num_frames, f.slots_per_frame, f.floats_per_slot, 1 / 60, true);
    const submitted = performance.now();
    gl.readPixels(0, 0, 1, 1, gl.RGBA, gl.UNSIGNED_BYTE, new Uint8Array(4));
    return { cpuMs: +((submitted - start) / count).toFixed(2), totalMs: +((performance.now() - start) / count).toFixed(2) };
  };
  draw(5);
  return draw(40);
});

run(async () => {
  for (const [name, query] of [["C++", ""], ["Three.js", "?renderer=three"]]) {
    const start = Date.now();
    const { browser, page } = await open({ query, viewport: { width: 1440, height: 900 } });
    console.log(name, "ready after", Date.now() - start - 1200, "ms");
    for (const [camera, seconds] of [["orbit", 30], ["chase", 30], ["onboard", 30], ["chase", 165]]) {
      await page.click(`[data-cam=${camera}]`);
      await seek(page, seconds);
      await page.waitForTimeout(1500);
      const rate = await frameRate(page);
      const label = `${name} ${camera}${seconds > 100 ? " in rain" : ""}`;
      console.log(label.padEnd(26), JSON.stringify({ ...rate, ...await cost(page) }));
      if (!query) check(`${label} is smooth`, rate.fps >= 55);
    }
    await browser.close();
  }
});
