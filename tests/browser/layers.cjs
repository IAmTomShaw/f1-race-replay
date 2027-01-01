// Every switch in the view panel: what it turns off, and that it comes back.
const { open, check, state, seek, difference, run } = require("./harness.cjs");

const TOGGLES = ["tags", "drs", "corners", "trail", "crowds", "weather", "cinematic", "bloom", "ssr", "gi", "clouds", "hdri", "shadows", "terrain", "suspension"];

async function checkToggles(page, errors) {
  await page.click("[data-cam=chase]");
  await seek(page, 165);  // rain
  await page.waitForTimeout(3000);
  await page.click("#btn-play");
  await page.waitForTimeout(800);
  for (const id of TOGGLES) {
    const before = await state(page);
    await page.click(`#toggle-${id}`);
    await page.waitForTimeout(150);
    const off = await state(page);
    const isActive = await page.$eval(`#toggle-${id}`, (e) => e.classList.contains("active"));
    await page.click(`#toggle-${id}`);
    await page.waitForTimeout(150);
    const after = await state(page);
    const changed = Object.keys(off.features).filter((f) => off.features[f] !== before.features[f]);
    const isBack = JSON.stringify(after.features) === JSON.stringify(before.features);
    check(`toggle ${id}`, changed.length === 1 && !isActive && isBack && errors.size === 0, changed.join());
  }
}

/** Each layer goes when it is switched off, and the picture changes. */
async function checkLayers(page) {
  const off = async (id, wait = 500) => {
    const picture = await page.screenshot();
    await page.click(`#toggle-${id}`);
    await page.waitForTimeout(wait);
    const result = { state: await state(page), picture: await difference(page, picture, await page.screenshot()) };
    await page.click(`#toggle-${id}`);
    await page.waitForTimeout(wait);
    return result;
  };
  const on = await state(page);
  check("everything is drawn", ["drsZones", "trail", "crowds", "softGround"].every((k) => on.shows[k]) && on.light.hasSkyLight, on.shows);
  check("DRS zones off", !(await off("drs")).state.shows.drsZones);
  check("trail off", on.trailPoints > 0 && !(await off("trail")).state.shows.trail);
  check("crowds off", !(await off("crowds")).state.shows.crowds);
  check("terrain off", !(await off("terrain")).state.shows.softGround);
  const weather = await off("weather", 2500);
  check("weather off stops the rain", on.atmosphere.rain > 0.2 && weather.state.atmosphere.rain < on.atmosphere.rain / 2, { before: on.atmosphere.rain, after: weather.state.atmosphere.rain, picture: weather.picture });
  const sky = (await off("hdri")).state;
  check("HDRI off brings the gradient sky", !sky.light.hasSkyLight && sky.shows.gradientSky && !on.shows.gradientSky);
  const plain = (await off("cinematic")).state;
  check("cloud sprites only without 3D clouds", plain.shows.cloudSprites && !on.shows.cloudSprites && (await off("clouds")).state.shows.cloudSprites);
  check("contact shadows and soft shadows", on.cars.filter((c) => c.visible).every((c) => c.hasContactShadow) && on.light.shadowIntensity > 0);
  for (const id of ["ssr", "gi", "bloom", "shadows"]) {
    const { picture } = await off(id);
    check(`${id} changes the picture`, picture > 0.02, `difference ${picture}`);
  }
  const labels = () => page.$$eval(".car-label-3d, .corner-label-3d", (all) => all.filter((e) => e.style.display !== "none").map((e) => e.className.split(" ")[0]));
  const shown = await labels();
  await page.click("#toggle-tags");
  await page.click("#toggle-corners");
  await page.waitForTimeout(100);
  check("labels off", shown.length > 0 && (await labels()).length === 0, `${shown.length} shown before`);
  await page.click("#toggle-tags");
  await page.click("#toggle-corners");
}

run(async () => {
  const { browser, page, errors } = await open();
  await checkToggles(page, errors);
  await checkLayers(page);
  check("no errors on the page", errors.size === 0, [...errors]);
  await browser.close();
});
