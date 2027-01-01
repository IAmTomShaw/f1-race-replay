// Every circuit's scenery, in both renderers: it loads, draws without errors, and C++ looks like Three.js.
// Usage: node venues.cjs [part] [of]   e.g. "1 2" and "2 2" to split the work
const { open, check, run } = require("./harness.cjs");
const { readFileSync } = require("node:fs");
const { join } = require("node:path");

const [part = 1, of = 1] = process.argv.slice(2).map(Number);
const MAX_DIFFERENCE = 0.5;  // of 255, on average; only clouds and rain drops may move

function allVenues() {
  const source = readFileSync(join(__dirname, "../../src/web/static/venue-profiles.js"), "utf8");
  const block = source.match(/const LOCATIONS = \{([\s\S]*?)\n\};/)[1];
  const byId = new Map([["default", "nowhere"]]);
  for (const [, quoted, bare, id] of block.matchAll(/(?:"([^"]+)"|(\w+))\s*:\s*"([^"]+)"/g)) byId.set(id, byId.get(id) ?? quoted ?? bare);
  return [...byId].filter((_, i) => i % of === part - 1);
}

/** Loads the demo race as if it were at another circuit and looks across the start line. */
async function show(page, location) {
  await page.evaluate(async (place) => {
    window.demo ??= await (await fetch("/api/demo/meta.json")).json();
    const meta = structuredClone(demo);
    meta.is_demo = false;
    meta.session_info = { ...meta.session_info, location: place, event_name: "x" };
    const { scene3d } = f1App;
    f1App.isPlaying = false;
    f1App.frameIndex = 100;
    scene3d.loadSessionScene(meta);
    const [at, from] = [[0, 10, 0], [0, 260, 420]];
    if (scene3d.lookFrom) return scene3d.lookFrom(from, at);
    scene3d.controls.target.set(...at);
    scene3d.camera.position.set(...from);
  }, location);
  await page.waitForTimeout(700);
  return page.screenshot();
}

run(async () => {
  const viewport = { width: 960, height: 600 };
  const views = await Promise.all([open({ viewport }), open({ viewport, query: "?renderer=three" })]);
  const [cpp, three] = views.map((v) => v.page);
  for (const page of [cpp, three]) {
    await page.addStyleTag({ content: "body > *:not(#viewport) { visibility: hidden !important; }" });
    await page.evaluate(() => { for (const id of ["cinematic", "tags", "corners"]) document.getElementById(`toggle-${id}`).click(); });
  }
  const { difference } = require("./harness.cjs");
  for (const [id, location] of allVenues()) {
    const pictures = await Promise.all([show(cpp, location), show(three, location)]);
    const { venue, glError, mirrors, shows, drawCalls } = await cpp.evaluate(() => f1App.scene3d.debugState());
    const water = await three.evaluate(() => Boolean(f1App.scene3d.scenery.water));
    const apart = await difference(cpp, ...pictures);
    const isRight = venue === id && glError === 0 && shows.water === water && mirrors === (water ? 2 : 1) && apart < MAX_DIFFERENCE;
    check(`venue ${id}`, isRight, { apart, drawCalls, water: shows.water });
    if (process.env.PICTURES) pictures.forEach((p, i) => require("node:fs").writeFileSync(join(process.env.PICTURES, `${id}-${["cpp", "three"][i]}.png`), p));
  }
  check("no errors on the pages", views.every((v) => v.errors.size === 0), views.flatMap((v) => [...v.errors]));
  await Promise.all(views.map((v) => v.browser.close()));
});
