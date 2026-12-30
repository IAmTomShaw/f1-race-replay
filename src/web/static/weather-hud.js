// The "Track conditions" card: an animated icon and a plain-words summary of the
// weather (for example "Rain · Windy"), plus wind, temperatures and humidity.

import { conditionKey, conditionOf, describeConditions } from "./weather-model.js";
import { weatherIconSvg } from "./weather-icons.js";

const MS_TO_KMH = 3.6;
const COMPASS = ["N", "NE", "E", "SE", "S", "SW", "W", "NW"];
const NO_DATA_KEY = "no-data";

const formatTemp = (v) => (Number.isFinite(v) ? `${v.toFixed(1)}°` : "--");

function compassFrom(degrees) {
  if (!Number.isFinite(degrees)) return "";
  return COMPASS[Math.round((((degrees % 360) + 360) % 360) / 45) % 8];
}

export class WeatherHud {
  /** @param {HTMLElement} card the #weather-card section */
  constructor(card) {
    const $ = (id) => card.querySelector(`#${id}`);
    this.icon = $("wx-icon");
    this.title = $("wx-title");
    this.tags = $("wx-tags");
    this.wind = $("w-wind");
    this.windArrow = $("wx-wind-arrow");
    this.track = $("w-track");
    this.air = $("w-air");
    this.humidity = $("w-hum");
    this.key = null;
  }

  /** Shows a weather sample from the session's weather timeline, or null for none. */
  update(sample) {
    this._showSummary(sample);
    this.track.textContent = formatTemp(sample?.track_temp);
    this.air.textContent = formatTemp(sample?.air_temp);
    this.humidity.textContent = Number.isFinite(sample?.humidity) ? `${Math.round(sample.humidity)}%` : "--";

    const speed = sample?.wind_speed;
    const direction = sample?.wind_direction;
    this.wind.textContent = Number.isFinite(speed)
      ? `${Math.round(speed * MS_TO_KMH)} km/h ${compassFrom(direction)}`.trim()
      : "--";
    // The arrow shows where the wind blows to; the reading names where it comes from
    this.windArrow.style.visibility = Number.isFinite(direction) ? "visible" : "hidden";
    if (Number.isFinite(direction)) this.windArrow.style.transform = `rotate(${direction + 180}deg)`;
  }

  _showSummary(sample) {
    const condition = conditionOf(sample);
    const key = sample ? conditionKey(condition) : NO_DATA_KEY;
    if (key === this.key) return;
    this.key = key;

    if (!sample) {
      this.icon.innerHTML = "";
      this.icon.setAttribute("aria-label", "No weather data");
      this.title.textContent = "No weather data";
      this.tags.textContent = "";
      return;
    }
    const { title, tags } = describeConditions(condition);
    this.icon.innerHTML = weatherIconSvg(condition);
    this.icon.setAttribute("aria-label", [title, ...tags].join(", "));
    this.title.textContent = title;
    this.tags.textContent = tags.join(" · ");
  }
}
