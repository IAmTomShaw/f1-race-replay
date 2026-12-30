// Without WebGL the panels, clock and sound still work.
const { open, check, run } = require("./harness.cjs");

run(async () => {
  const { browser, page, errors } = await open({ flags: ["--disable-gpu", "--disable-3d-apis"] });
  check("the empty scene is used", await page.evaluate(() => f1App.scene3d.constructor.name === "NullScene3D"));
  check("a notice explains it", (await page.$$("#viewport [role=alert]")).length === 1);
  for (const id of ["cinematic", "bloom", "hdri", "shadows", "terrain", "suspension", "crowds", "weather"]) await page.click(`#toggle-${id}`);
  await page.click("#reset-terrain-btn");
  await page.click("[data-cam=chase]");
  const from = await page.evaluate(() => f1App.frameIndex);
  await page.waitForTimeout(700);
  check("playback runs", (await page.evaluate(() => f1App.frameIndex)) > from);
  check("weather card", (await page.$eval("#wx-title", (e) => e.textContent)) !== "--");
  await page.click("#toggle-sound");
  await page.waitForTimeout(600);
  check("sound works", await page.evaluate(() => f1App.raceAudio.ctx?.state === "running"));
  const others = [...errors].filter((e) => !/webgl/i.test(e));
  check("no other errors", others.length === 0, others);
  await browser.close();
});
