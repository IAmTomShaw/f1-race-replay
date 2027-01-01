// Cameras, sliders, playback, keys and mouse gestures.
const { open, check, state, run } = require("./harness.cjs");

async function checkCameras(page) {
  const places = new Set();
  for (const camera of ["orbit", "chase", "onboard", "heli", "top", "detail"]) {
    await page.click(`[data-cam=${camera}]`);
    await page.waitForTimeout(700);
    const { camera: view, focus, selected, cars } = await state(page);
    const away = Math.hypot(...view.position.map((v, i) => v - cars[selected].pos[i]));
    const isRight = { orbit: away > 40, top: view.forward[1] < -0.99, chase: away > 5 && away < 60, onboard: away < 8, heli: away > 60 && away < 260, detail: away > 15 && away < 23 }[camera];
    places.add(view.position.map(Math.round).join());
    check(`camera ${camera}`, isRight, { metresFromCar: +away.toFixed(1), focus: focus.map(Math.round) });
  }
  check("six different views", places.size === 6);
  await page.keyboard.press("c");
  check("key C", await page.evaluate(() => f1App.scene3d.cameraMode === "orbit"));
}

async function checkOrbitGestures(page) {
  const position = async () => (await state(page)).camera.position;
  const moved = (a, b) => Math.hypot(...a.map((v, i) => v - b[i]));
  const drag = async (button) => {
    await page.mouse.move(640, 500);
    await page.mouse.down({ button });
    await page.mouse.move(720, 420, { steps: 6 });
    await page.mouse.up({ button });
    await page.waitForTimeout(600);
  };
  let from = await position();
  await drag("left");
  check("drag turns the camera", moved(from, await position()) > 20);
  from = (await state(page)).focus;
  await drag("right");
  check("right drag moves the target", moved(from, (await state(page)).focus) > 5);
  from = await state(page);
  await page.mouse.move(640, 500);
  await page.mouse.wheel(0, -600);
  await page.waitForTimeout(600);
  const near = await state(page);
  check("wheel zooms in", moved(near.camera.position, near.focus) < moved(from.camera.position, from.focus) * 0.95);
}

async function checkPicking(page) {
  await page.click("[data-cam=chase]");
  await page.evaluate(() => f1App.selectDriver(6));
  await page.waitForTimeout(1200);
  await page.keyboard.press("Space");
  await page.waitForTimeout(500);
  const box = await page.evaluate(() => {
    const tag = f1App.scene3d.labels.cars[6].element.getBoundingClientRect();
    f1App.selectDriver(6);
    return { x: tag.left + tag.width / 2, y: tag.bottom };
  });
  // The car is right under its tag; the camera stays where it is while another car is selected
  const hit = await page.evaluate(async ({ x, y }) => {
    const { scene3d } = f1App;
    const chosen = [];
    const original = scene3d.onSelectDriver;
    scene3d.onSelectDriver = (i) => chosen.push(i);
    for (const offset of [30, 45, 60]) {
      for (const type of ["pointerdown", "pointerup"]) scene3d.canvas.dispatchEvent(new PointerEvent(type, { clientX: x, clientY: y + offset, pointerId: 1, bubbles: true }));
    }
    scene3d.onSelectDriver = original;
    return chosen;
  }, box);
  check("click on a car selects it", hit.includes(6), hit);
  await page.keyboard.press("Space");
}

async function checkSliders(page) {
  for (const [id, value] of [["elev-scale", "4"], ["car-scale", "3.6"]]) {
    await page.$eval(`#${id}`, (e, v) => { e.value = v; e.dispatchEvent(new Event("input")); }, value);
    await page.waitForTimeout(500);
  }
  const { cars, glError } = await state(page);
  const heights = await page.evaluate(() => {
    const { floats, meta, frameIndex, selectedDriverIdx } = f1App;
    const { slots_per_frame: slots, floats_per_slot: size } = meta.buffer_format;
    return floats[(Math.floor(frameIndex) * slots + 1 + selectedDriverIdx) * size + 1];
  });
  const car = cars[await page.evaluate(() => f1App.selectedDriverIdx)];
  check("elevation and car scale", car.scale === 3.6 && Math.abs(car.pos[1] - heights * 4) < 1.5 && glError === 0, { y: car.pos[1], data: heights });
}

async function checkPlayback(page) {
  const frame = () => page.evaluate(() => f1App.frameIndex);
  await page.locator("#leaderboard-list > *").nth(4).click();
  await page.waitForTimeout(200);
  const { selected, cars } = await state(page);
  check("select a driver in the tower", cars[selected].code === await page.$eval("#pod-code", (e) => e.textContent), cars[selected].code);
  let from = await frame();
  await page.keyboard.press("ArrowRight");
  check("arrow key jumps 5 s", (await frame()) - from > 50);
  await page.click('[data-spd="4"]');
  from = await frame();
  await page.waitForTimeout(1000);
  const rate = (await frame()) - from;
  check("4x speed", rate > 30 && rate < 75, `${rate.toFixed(0)} frames a second`);
  await page.keyboard.press("r");
  await page.waitForTimeout(100);
  check("restart", (await frame()) < 20);
  await page.setViewportSize({ width: 900, height: 700 });
  await page.waitForTimeout(400);
  check("resize", await page.evaluate(() => f1App.scene3d.canvas.clientWidth === 900));
}

run(async () => {
  const { browser, page, errors } = await open();
  await checkCameras(page);
  await checkOrbitGestures(page);
  await checkPicking(page);
  await checkSliders(page);
  await checkPlayback(page);
  check("no errors on the page", errors.size === 0, [...errors]);
  await browser.close();
});
