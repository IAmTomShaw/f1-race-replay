// Weather, sound, the safety car, springs, ground that gives way and motion blur.
const { open, check, state, seek, run } = require("./harness.cjs");

const range = (values) => [Math.min(...values), Math.max(...values)].map((v) => +v.toFixed(2));

async function checkWeather(page) {
  await page.click("[data-cam=chase]");
  const seen = {};
  let wettest = { wetness: 0, particles: 0 };
  for (const seconds of [10, 50, 85, 115, 165, 215]) {
    await seek(page, seconds);
    await page.waitForTimeout(1800);
    const { atmosphere, particles } = await state(page);
    seen[await page.$eval("#wx-title", (e) => e.textContent)] = +atmosphere.rain.toFixed(2);
    if (atmosphere.wetness > wettest.wetness) wettest = { wetness: atmosphere.wetness, particles };
  }
  check("weather changes over the demo", Object.keys(seen).length >= 4 && Math.max(...Object.values(seen)) > 0.3, seen);
  check("wet road and tyre spray", wettest.wetness > 0.3 && wettest.particles > 0, wettest);
}

/** Without its recordings the page says so, stays silent and can be asked again. */
async function checkMissingRecording(page, errors) {
  await page.route("**/sounds/f1-high.wav", (route) => route.fulfill({ status: 404, body: "" }));
  await page.click("#toggle-sound");
  await page.waitForTimeout(1200);
  const [text, isOn] = await page.evaluate(() => [document.getElementById("sound-scene").textContent, f1App.raceAudio.enabled]);
  check("a missing recording is reported", !isOn && text.includes("f1-high.wav could not be loaded"), text);
  await page.unroute("**/sounds/f1-high.wav");
  for (const message of errors) if (/f1-high|404/.test(message)) errors.delete(message);
}

async function checkSound(page, errors) {
  await checkMissingRecording(page, errors);
  await page.click("#toggle-sound");
  await page.waitForFunction(() => f1App.raceAudio.isReady, null, { timeout: 8000 });
  check("speaker turns sound on", await page.evaluate(() => f1App.raceAudio.ctx?.state === "running"));
  await page.evaluate(() => {
    const { ctx, master } = f1App.raceAudio;
    window.analyser = ctx.createAnalyser();
    analyser.fftSize = 8192;
    master.connect(analyser);
  });
  const loudness = () => page.evaluate(async () => {
    let sum = 0;
    for (let k = 0; k < 5; k++) {
      const wave = new Float32Array(analyser.fftSize);
      analyser.getFloatTimeDomainData(wave);
      sum += Math.sqrt(wave.reduce((s, v) => s + v * v, 0) / wave.length);
      await new Promise((r) => setTimeout(r, 90));
    }
    return +(sum / 5).toFixed(4);
  });
  await seek(page, 20);
  const heard = {};
  for (const camera of ["orbit", "heli", "onboard", "top", "detail", "chase"]) {
    await page.click(`[data-cam=${camera}]`);
    await page.waitForTimeout(1100);
    heard[camera] = [await page.$eval("#sound-scene", (e) => e.textContent), await loudness()];
  }
  const names = new Set(Object.values(heard).map(([name]) => name));
  check("each camera sounds different", names.size === 6 && Object.values(heard).every(([, level]) => level > 0.0005), heard);
  await page.click("#btn-play");
  await page.waitForTimeout(1000);
  const paused = await loudness();
  await page.click("#btn-play");
  check("engines go quiet when paused", paused < heard.chase[1] * 0.35, [heard.chase[1], paused]);
  await page.keyboard.press("m");
  check("M mutes", await page.evaluate(() => !f1App.raceAudio.enabled));
}

async function checkSafetyCar(page) {
  const start = await page.evaluate(() => f1App.meta.events.find((e) => e.type === "safety_car").frame);
  await page.evaluate((f) => { f1App.frameIndex = f + 60; }, start);
  const lamps = new Set();
  for (let i = 0; i < 12; i++) {
    await page.waitForTimeout(70);
    lamps.add((await state(page)).light.lamp);
  }
  const { shows } = await state(page);
  const view = await page.evaluate(() => f1App.scene3d.audioView().safetyCar);
  check("safety car with flashing lights", shows.safetyCar && lamps.has(28) && lamps.has(6), [...lamps]);
  check("safety car speed for the sound", view && view.speedKph > 20 && view.speedKph < 320, view?.speedKph);
}

async function checkSuspension(page) {
  await seek(page, 30);
  await page.click("[data-cam=chase]");
  const samples = [];
  for (let i = 0; i < 14; i++) {
    await page.waitForTimeout(250);
    samples.push(await page.evaluate(() => f1App.scene3d.selectedSuspensionState()));
  }
  const moves = { ride: range(samples.map((s) => s.rideHeightMm)), pitch: range(samples.map((s) => s.pitchDeg)), roll: range(samples.map((s) => s.rollDeg)), frontLeft: range(samples.map((s) => s.compressionMm[0])), loadKn: range(samples.map((s) => s.normalLoadKn[0])) };
  check("springs move", Object.values(moves).every(([low, high]) => Number.isFinite(low) && high > low), moves);
  check("wheels leave ruts", samples.at(-1).terrainImprints > 0, samples.at(-1).terrainImprints);
  check("suspension panel", /RH .*mm/.test(await page.$eval("#susp-meta", (e) => e.textContent)));
  await page.click("#toggle-suspension");
  await page.waitForTimeout(300);
  const { cars } = await state(page);
  check("springs off rests the cars", cars.every((c) => Math.abs(c.heave) < 1e-6 && Math.abs(c.pitch) < 1e-6));
  await page.click("#toggle-suspension");
}

async function checkMotionBlur(page) {
  const shutters = [];
  for (let i = 0; i < 10; i++) shutters.push((await state(page)).shutter);
  check("motion blur", Math.max(...shutters) > 0, Math.max(...shutters));
}

async function checkDigging(page) {
  await page.click("#btn-play");
  await page.click("[data-cam=orbit]");
  await page.click("#reset-terrain-btn");
  await page.evaluate(() => {
    const { x, y, z } = f1App.meta.track;
    const [dx, dz] = [x[22] - x[20], z[22] - z[20]].map((v, _, d) => v / Math.hypot(...d));
    const place = [x[20] - dz * 30, y[20] * 2, z[20] + dx * 30];
    f1App.scene3d.lookFrom([place[0] - 60 * dx, place[1] + 45, place[2] - 60 * dz], place);
  });
  await page.waitForTimeout(500);
  const drag = async (...keys) => {
    for (const key of keys) await page.keyboard.down(key);
    await page.mouse.move(620, 420);
    await page.mouse.down();
    await page.mouse.move(716, 456, { steps: 12 });
    await page.mouse.up();
    for (const key of keys) await page.keyboard.up(key);
    await page.waitForTimeout(300);
    return (await state(page)).groundRange;
  };
  const before = (await state(page)).camera.position;
  const dug = await drag("Shift");
  check("Shift+drag digs and leaves the camera", dug[0] < -0.1 && Math.hypot(...before.map((v, i) => v)) > 0 && JSON.stringify((await state(page)).camera.position) === JSON.stringify(before), dug);
  await page.click("#reset-terrain-btn");
  await page.waitForTimeout(200);
  check("Reset Terrain", (await state(page)).groundRange.every((v) => v === 0));
  const raised = await drag("Shift", "Alt");
  check("Shift+Alt+drag raises", raised[1] > 0.1, raised);
}

/** The scene has to come back as it was after the graphics driver drops it. */
async function checkContextLoss(page) {
  await page.click("[data-cam=chase]");
  await page.click("#toggle-bloom");
  await page.click("#btn-play");
  await page.waitForTimeout(500);
  const before = await state(page);
  await page.evaluate(() => { window.loss = f1App.scene3d.canvas.getContext("webgl2").getExtension("WEBGL_lose_context"); loss.loseContext(); });
  await page.waitForTimeout(400);
  const notice = await page.$$eval(".viewport-notice, [role=alert]", (all) => all.length);
  await page.evaluate(() => loss.restoreContext());
  await page.waitForTimeout(1500);
  const after = await state(page);
  check("view survives a lost graphics context", notice > 0 && JSON.stringify(after.features) === JSON.stringify(before.features) && after.drawCalls > 20 && after.glError === 0 && after.selected === before.selected, { drawCalls: [before.drawCalls, after.drawCalls] });
}

run(async () => {
  const { browser, page, errors } = await open({ flags: [...["--enable-gpu", "--ignore-gpu-blocklist", "--autoplay-policy=no-user-gesture-required"], ...(process.platform === "darwin" ? ["--use-angle=metal"] : [])] });
  await checkWeather(page);
  await checkSound(page, errors);
  await checkSafetyCar(page);
  await checkSuspension(page);
  await checkMotionBlur(page);
  await checkDigging(page);
  await checkContextLoss(page);
  check("no errors on the page", errors.size === 0, [...errors]);
  await browser.close();
});
