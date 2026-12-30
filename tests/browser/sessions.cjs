// A real race, picked and loaded the way a person does it, drawn by both renderers.
// Usage: node sessions.cjs [year] [round]   The first load of a race downloads it, which can take minutes.
const { open, seek, state, check, difference, run } = require("./harness.cjs");

const [year = 2024, round = 8] = process.argv.slice(2).map(Number);
const MAX_LOAD_MS = 240000;
const MAX_DIFFERENCE = 6;  // of 255; moving clouds, motion blur and rain differ from moment to moment

async function load(page) {
  await page.selectOption("#year-select", String(year));
  await page.waitForFunction((r) => [...document.querySelectorAll("#event-select option")].some((o) => o.value === String(r)), round, { timeout: 30000 });
  await page.selectOption("#event-select", String(round));
  await page.selectOption("#session-select", "R");
  await page.click("#load-session-btn");
  await page.waitForFunction(() => f1App.meta && !f1App.meta.is_demo, null, { timeout: MAX_LOAD_MS });
  await page.waitForTimeout(1500);
}

/** The running order at a moment, as the timing tower shows it. */
const order = (page) => page.evaluate(() => [...document.querySelectorAll("#leaderboard-list > *")]
  .sort((a, b) => a.style.order - b.style.order).map((row) => row.textContent.replace("OUT", "").match(/[A-Z]{3}/)?.[0]).join(" "));

async function still(page, share, camera) {
  await page.evaluate(([s, c]) => {
    f1App._setCameraMode(c);
    f1App.isPlaying = true;
    f1App.frameIndex = Math.floor(s * (f1App.meta.buffer_format.num_frames - 1));
  }, [share, camera]);
  await page.waitForTimeout(1200);
  await page.evaluate((s) => {
    f1App.isPlaying = false;
    f1App.frameIndex = Math.floor(s * (f1App.meta.buffer_format.num_frames - 1)) + 12;
  }, share);
  await page.waitForTimeout(1500);
  return page.screenshot();
}

run(async () => {
  const views = await Promise.all([open(), open({ query: "?renderer=three" })]);
  const [cpp, three] = views.map((v) => v.page);
  await Promise.all([load(cpp), load(three)]);
  const about = await cpp.evaluate(() => ({ title: document.getElementById("session-subtitle").textContent, drivers: f1App.meta.drivers.length, frames: f1App.meta.buffer_format.num_frames, corners: f1App.meta.track.corners.length }));
  check(`${year} round ${round} loads`, about.drivers >= 18 && about.frames > 10000, about);
  for (const [share, camera] of [[0.02, "orbit"], [0.4, "chase"], [0.7, "onboard"], [0.9, "top"]]) {
    const [a, b] = await Promise.all([still(cpp, share, camera), still(three, share, camera)]);
    if (process.env.PICTURES) [a, b].forEach((p, i) => require("node:fs").writeFileSync(`${process.env.PICTURES}/${year}-${round}-${camera}-${["cpp", "three"][i]}.png`, p));
    const apart = await difference(cpp, a, b);
    const seen = await state(cpp);
    const running = seen.cars.filter((car) => car.visible ?? car.isVisible).length;
    check(`${camera} at ${share * 100}% of the race`, apart < MAX_DIFFERENCE && seen.glError === 0, { apart, venue: seen.venue, running, rain: +seen.atmosphere.rain.toFixed(2) });
    console.log("ORDER", share, await order(cpp));
  }
  check("no errors on the pages", views.every((v) => v.errors.size === 0), views.flatMap((v) => [...v.errors]));
  await Promise.all(views.map((v) => v.browser.close()));
});
