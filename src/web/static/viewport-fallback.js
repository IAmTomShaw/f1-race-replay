// Keeps the replay usable when the 3D view cannot run. If WebGL fails to start, the app
// drives NullScene3D instead of F1Scene3D, so the controls, calendar, timing tower and
// telemetry keep working, and a notice over the viewport explains what happened.

const NOTICE_CLASS = "viewport-notice";

export const WEBGL_UNAVAILABLE_MESSAGE =
  "3D view unavailable: this browser could not start WebGL. Timing, telemetry and playback " +
  "still work. For the 3D track, turn on hardware acceleration (Chrome: Settings → System → " +
  "\"Use graphics acceleration when available\", then Relaunch), or open this page in Safari.";

export const WEBGL_CONTEXT_LOST_MESSAGE =
  "3D view paused: the graphics context was lost, often after sleep or a GPU reset. " +
  "It resumes if the browser restores it; otherwise reload the page.";

/** Stand-in for F1Scene3D with the members app.js uses; every call is a no-op. */
export class NullScene3D {
  constructor() {
    this.cameraMode = "orbit";
  }

  setCameraMode(mode) {
    this.cameraMode = mode;
  }

  setElevationScale() {}
  setCarScale() {}
  setShowTags() {}
  setShowDrsZones() {}
  setShowCorners() {}
  setShowTrail() {}
  setShowCrowds() {}
  setShowWeather() {}
  setShowCinematic() {}
  setShowHdriSky() {}
  setShowSoftShadows() {}
  setShowTerrainDeformation() {}
  resetTerrainDeformation() {}
  setShowSuspension() {}
  setLightingEffect() {}
  selectedSuspensionState() {
    return null;
  }
  resetCinematicMotion() {}
  setWeather() {}

  // No 3D positions: the sound falls back to the selected car's engine alone
  audioView() {
    return null;
  }

  selectDriver() {}
  loadSessionScene() {}
  updateFrame() {}
}

/**
 * Shows a message over the 3D viewport, replacing any message already shown.
 * @param {HTMLElement} container
 * @param {string} message
 */
export function showViewportNotice(container, message) {
  let notice = container.querySelector(`.${NOTICE_CLASS}`);
  if (!notice) {
    notice = document.createElement("div");
    notice.className = `${NOTICE_CLASS} glass-panel`;
    notice.setAttribute("role", "alert");
    container.appendChild(notice);
  }
  notice.textContent = message;
}

/** @param {HTMLElement} container */
export function hideViewportNotice(container) {
  container.querySelector(`.${NOTICE_CLASS}`)?.remove();
}

/**
 * Shows a notice while the WebGL context is lost and clears it once restored.
 * @param {HTMLCanvasElement} canvas
 * @param {HTMLElement} container
 */
export function watchContextLoss(canvas, container) {
  canvas.addEventListener("webglcontextlost", () => {
    showViewportNotice(container, WEBGL_CONTEXT_LOST_MESSAGE);
  });
  canvas.addEventListener("webglcontextrestored", () => {
    hideViewportNotice(container);
  });
}
