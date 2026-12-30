// The panels stay clear of each other at common window sizes.
const { open, check, run } = require("./harness.cjs");

run(async () => {
  const { browser, page, errors } = await open();
  for (const [width, height] of [[1280, 720], [1280, 800], [1366, 768], [1440, 900], [1536, 864], [1920, 1080]]) {
    await page.setViewportSize({ width, height });
    await page.waitForTimeout(250);
    const seen = await page.evaluate(() => {
      const box = (element) => element.getBoundingClientRect();
      const canvas = f1App.scene3d.canvas;
      const [pod, column] = [box(document.querySelector("#telemetry-pod")), box(document.querySelector("#left-hud"))];
      const isApart = pod.right <= column.left || pod.left >= column.right || pod.bottom <= column.top || pod.top >= column.bottom;
      return { isApart, scrollsSideways: document.documentElement.scrollWidth > innerWidth, fills: canvas.clientWidth === innerWidth && canvas.clientHeight === innerHeight };
    });
    check(`${width}x${height}`, seen.isApart && !seen.scrollsSideways && seen.fills, seen);
  }
  check("no errors on the page", errors.size === 0, [...errors]);
  await browser.close();
});
