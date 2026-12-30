// The switch between C++ and JavaScript calculations, and that both give the same picture.
const { open, check, difference, run } = require("./harness.cjs");

const usesCpp = (page) => page.evaluate(async () => {
  const [springs, ground, sound] = await Promise.all(["suspension-physics", "terrain-deformation-model", "race-audio-model"].map((name) => import(`/static/${name}.js`)));
  const isLoaded = performance.getEntriesByType("resource").some((r) => r.name.endsWith("/cpp/f1-maths.wasm"));
  const isCpp = [Boolean(new springs.F1SuspensionRig().rig), ground.TerrainDeformationField.name.startsWith("Cpp"), sound.mixSoundscape.toString().includes("maths.")];
  return isLoaded && isCpp.every(Boolean) ? "C++" : isCpp.some(Boolean) ? "a mixture" : "JavaScript";
});

/** The same still moment, seen from the chase camera, after two seconds of driving. */
async function picture(page) {
  await page.evaluate(() => {
    f1App._setCameraMode("chase");
    f1App.frameIndex = 20 * f1App.meta.buffer_format.fps;
  });
  await page.waitForTimeout(2000);
  await page.evaluate(() => {
    f1App.isPlaying = false;
    f1App.frameIndex = 22 * f1App.meta.buffer_format.fps;
  });
  await page.waitForTimeout(1500);
  return page.screenshot();
}

const dig = (page) => page.evaluate(() => {
  const { scene3d, meta: { track } } = f1App;
  const [x, z] = [track.x[20] + 60, track.z[20] + 60];
  const { scenery } = scene3d;
  scenery.sculptTerrain(x, z, { radiusM: 14, strengthM: 0.45, mode: "crater", ignoreSoftness: true });
  const { field } = scenery.deform;
  const lowest = () => field.deltas.reduce((a, b) => Math.min(a, b), 0);
  const dug = lowest();
  scenery.resetTerrainDeformation();
  return { dug: +dug.toFixed(4), after: lowest(), wheelLoads: scene3d.selectedSuspensionState().normalLoadKn };
});

async function checkPage(query, expected) {
  const { browser, page, errors } = await open({ query });
  check(`"${query}" calculates in ${expected}`, (await usesCpp(page)) === expected, await usesCpp(page));
  const shot = await picture(page);
  const dug = query ? await dig(page) : null;
  await page.click("#toggle-sound");
  await page.evaluate(() => { f1App.isPlaying = true; });
  await page.waitForTimeout(500);
  const label = await page.evaluate(() => f1App.raceAudio.ctx.state);
  check(`"${query}" plays sound`, label === "running", label);
  check(`"${query}" has no errors`, errors.size === 0, [...errors]);
  return { browser, page, shot, dug };
}

async function checkWithoutMaths() {
  const { browser, page } = await open();
  await page.route("**/f1-maths.wasm", (route) => route.abort());
  await page.reload();
  await page.waitForFunction(() => window.f1App?.meta, null, { timeout: 20000 });
  await page.waitForTimeout(1000);
  await page.click("#toggle-sound");
  await page.waitForTimeout(300);
  const seen = await page.evaluate(() => ({ sound: f1App.raceAudio.ctx.state, drawn: Boolean(f1App.scene3d.debugState) }));
  check("without the C++ calculations the page uses JavaScript", (await usesCpp(page)) === "JavaScript" && seen.sound === "running" && seen.drawn, seen);
  await browser.close();
}

run(async () => {
  const [js, cpp, page] = await Promise.all([
    checkPage("?renderer=three", "JavaScript"), checkPage("?renderer=three&maths=cpp", "C++"), checkPage("", "C++"),
  ]);
  const apart = await difference(js.page, js.shot, cpp.shot);
  check("both calculations give the same picture", apart < 1.5, `difference ${apart} of 255`);
  check("digging is the same", js.dug.dug < -0.1 && js.dug.dug === cpp.dug.dug && cpp.dug.after === 0 && cpp.dug.wheelLoads.every((load) => load > 0), [js.dug, cpp.dug]);
  await Promise.all([js, cpp, page].map(({ browser }) => browser.close()));
  await checkWithoutMaths();
});
