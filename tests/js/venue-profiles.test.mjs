import { test } from "node:test";
import assert from "node:assert/strict";

import { scenarioForSession } from "../../src/web/static/race-scenarios.js";
import { getVenueProfile } from "../../src/web/static/venue-profiles.js";

const profile = (event_name, location, year = 2024, session_type = "R") =>
  getVenueProfile({ session_info: { event_name, location, year, session_type } });

test("historical aliases and sprints keep the scenery of the same circuit", () => {
  assert.equal(profile("Brazilian Grand Prix", "São Paulo", 2019).id, "interlagos");
  assert.equal(profile("São Paulo Grand Prix", undefined, 2024, "S").id, "interlagos");
  assert.equal(profile("Styrian Grand Prix", undefined, 2021).id, "spielberg");
  assert.equal(profile("70th Anniversary Grand Prix", "Silverstone", 2020).id, "silverstone");
  assert.equal(profile("Sakhir Grand Prix", "Sakhir", 2020).id, "bahrain");
  assert.equal(profile("Bahrain Grand Prix", "Kuala Lumpur", 2026).id, "bahrain");
});

test("the Spanish Grand Prix follows its venue while Barcelona stays selectable", () => {
  assert.equal(profile("Spanish Grand Prix", "Barcelona", 2025).id, "barcelona");
  assert.equal(profile("Spanish Grand Prix", "Madrid", 2026).id, "madrid");
  assert.equal(profile("Barcelona Grand Prix", "Barcelona", 2026).id, "barcelona");
  assert.equal(profile("Spanish Grand Prix", undefined, 2026).id, "madrid");
});

test("new venues get landscape scenery even when they lack a dedicated profile", () => {
  const unknown = profile("Some New Grand Prix", "New Venue", 2027);
  assert.equal(unknown.id, "default");
  assert.ok(unknown.ground && unknown.relief && unknown.trees);
  assert.equal(getVenueProfile({ is_demo: true }).id, "demo");
});

test("featured starting laps apply only to the matching season, round and session", () => {
  assert.equal(scenarioForSession(2024, 16, "R").lap, 47);
  assert.equal(scenarioForSession(2024, 21, "R").driver, "VER");
  assert.equal(scenarioForSession(2024, 21, "S"), null);
  assert.equal(scenarioForSession(2025, 16, "R"), null);
  assert.equal(scenarioForSession(2024, 15, "R"), null);
});
