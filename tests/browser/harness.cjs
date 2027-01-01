// Shared helpers for the browser checks. See README.md in this folder.
const { chromium } = require(process.env.PLAYWRIGHT || "playwright");

const BASE_URL = process.env.REPLAY_URL || "http://localhost:8000";
const GPU_FLAGS = ["--enable-gpu", "--ignore-gpu-blocklist", ...(process.platform === "darwin" ? ["--use-angle=metal"] : [])];
let failures = 0;

async function open({ flags = GPU_FLAGS, viewport = { width: 1280, height: 800 }, query = "" } = {}) {
  const browser = await chromium.launch({ channel: "chrome", headless: true, args: flags });
  const page = await browser.newPage({ viewport });
  const errors = new Set();
  page.on("console", (m) => m.type() === "error" && errors.add(m.text().slice(0, 300)));
  page.on("pageerror", (e) => errors.add(e.stack.slice(0, 300)));
  await page.goto(`${BASE_URL}/${query}`);
  await page.waitForFunction(() => window.f1App?.meta, null, { timeout: 20000 });
  await page.waitForTimeout(1200);
  return { browser, page, errors };
}

function check(name, isOk, detail = "") {
  if (!isOk) failures++;
  console.log(isOk ? "PASS" : "FAIL", name, typeof detail === "string" ? detail : JSON.stringify(detail));
}

const state = (page) => page.evaluate(() => f1App.scene3d.debugState());
const seek = (page, seconds) => page.evaluate((s) => { f1App.frameIndex = s * f1App.meta.buffer_format.fps; }, seconds);

/** Average difference per colour channel between two screenshots, away from the panels. */
async function difference(page, a, b) {
  return page.evaluate(async (images) => {
    const [x, y] = await Promise.all(images.map(async (data) => {
      const image = new Image();
      image.src = `data:image/png;base64,${data}`;
      await image.decode();
      const context = new OffscreenCanvas(image.width, image.height).getContext("2d");
      context.drawImage(image, 0, 0);
      return context.getImageData(image.width * 0.25, image.height * 0.12, image.width * 0.5, image.height * 0.7).data;
    }));
    let sum = 0;
    for (let i = 0; i < x.length; i++) sum += Math.abs(x[i] - y[i]);
    return +(sum / (x.length * 0.75)).toFixed(2);
  }, [a.toString("base64"), b.toString("base64")]);
}

/** Runs a file's checks and sets the exit code. */
function run(work) {
  work().catch((error) => {
    failures++;
    console.log("FAIL script stopped:", error.message.slice(0, 500));
  }).finally(() => process.exit(failures ? 1 : 0));
}

module.exports = { open, check, state, seek, difference, run };
