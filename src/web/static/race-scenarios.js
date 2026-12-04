const SCENARIOS = {
  "2024_1_R": { name: "Bahrain · Desert night race", driver: "VER", lap: 1 },
  "2024_8_R": { name: "Monaco · Street circuit", driver: "LEC", lap: 1 },
  "2024_16_R": { name: "Monza · High-speed finish", driver: "LEC", lap: 47 },
  "2024_21_R": { name: "Interlagos · Wet-weather race", driver: "VER", lap: 29 },
};

export function scenarioForSession(year, round, sessionType) {
  return SCENARIOS[`${year}_${round}_${sessionType}`] ?? null;
}
