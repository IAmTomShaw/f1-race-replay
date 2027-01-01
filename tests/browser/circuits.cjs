// Exercise the compiled C++ circuit simulator and the same scene used by recordings.
const { open, check, run, state, seek } = require("./harness.cjs");

run(async () => {
  const { browser, page, errors } = await open();
  try {
    await page.waitForSelector("#circuit-select:visible");
    const ids = await page.locator("#circuit-select option").evaluateAll((options) =>
      options.map((o) => o.value).filter(Boolean));
    check("circuit list", ids.length >= 40);
    const featured = ["monza", "monaco", "spa", "silverstone", "suzuka"];
    for (const id of process.argv.includes("--all") ? ids : featured) {
      await page.selectOption("#circuit-select", id);
      await page.waitForFunction((name) => f1App.meta.session_key === "circuit_" + name, id);
      await seek(page, 120);
      await page.waitForFunction(() => f1App.scene3d.debugState().shows.safetyCar);
      const scene = await state(page);
      check(id, (scene.venue === id || (!featured.includes(id) && scene.venue === "default")) &&
        scene.glError === 0 && scene.cars.length === 20 &&
        scene.cars.every((c) => c.visible && c.surface === "Tarmac" && c.trackDistance >= 0 && !c.allWheelsOut),
        { venue: scene.venue, triangles: scene.triangles, distance: scene.cars[0].trackDistance });
      if (process.env.PICTURES) await page.screenshot({ path: process.env.PICTURES + "/" + id + ".png" });
    }
    await page.click("#demo-btn");
    await page.waitForFunction(() => f1App.meta.session_key === "demo");
    check("return to showcase", (await state(page)).venue === "demo");
    check("no errors on the page", errors.size === 0, [...errors]);
  } finally {
    await browser.close();
  }
});
