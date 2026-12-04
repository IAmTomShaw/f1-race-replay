// Local colors, terrain and landmarks for the venues in the replay calendar.
// Water coordinates are fractions of the track bounds with (0, 0) at their center.
const DEFAULT_PROFILE = { ground: 0x647951, relief: 16, trees: 47 };

const VENUES = {
  demo: { ground: 0x5a7245, relief: 12 },
  austin: { ground: 0x879151, relief: 19, trees: 62, landmark: "observation tower" },
  bahrain: { ground: 0xc8a374, relief: 17, trees: 0, floodlights: true, landmark: "sakhir tower" },
  baku: { ground: 0xa9a18e, relief: 13, trees: 0, city: "coastal", water: { kind: "coast", axis: "z", edge: 0.36, color: 0x42909b } },
  barcelona: { ground: 0x9a995e, relief: 27, trees: 57, hills: 36 },
  budapest: { ground: 0x728b47, relief: 36, trees: 39, hills: 39 },
  imola: { ground: 0x779752, relief: 29, trees: 32, city: "village", water: { kind: "river", axis: "x", edge: -0.48, color: 0x537c72 } },
  istanbul: { ground: 0xa29d65, relief: 37, trees: 66, hills: 38 },
  jeddah: { ground: 0xbbad94, relief: 5, trees: 0, city: "coastal", floodlights: true, water: { kind: "coast", axis: "z", edge: 0.31, color: 0x348d9a } },
  hockenheim: { ground: 0x678749, relief: 8, trees: 27 },
  interlagos: { ground: 0x5e763b, relief: 27, city: "skyline" },
  las_vegas: { ground: 0x9d8d78, relief: 12, trees: 0, hills: 50, city: "strip", floodlights: true, landmark: "sphere" },
  le_castellet: { ground: 0x9a9765, relief: 26, trees: 35, hills: 34 },
  lusail: { ground: 0xc6a783, relief: 7, trees: 0, floodlights: true },
  madrid: { ground: 0x9c946e, relief: 23, trees: 67, city: "modern", landmark: "exhibition halls" },
  melbourne: { ground: 0x719655, relief: 7, trees: 36, city: "skyline", water: { kind: "lake", x: -0.035, z: 0.24, rx: 0.34, rz: 0.18, infield: true, color: 0x518492 } },
  mexico_city: { ground: 0x88935f, relief: 7, trees: 58, city: "skyline", hills: 29 },
  miami: { ground: 0x79975f, relief: 3, trees: 43, city: "modern", landmark: "stadium" },
  monaco: { ground: 0x9a917f, relief: 52, trees: 22, city: "harbour", water: { kind: "harbour", color: 0x3c98a4 } },
  montreal: { ground: 0x6a8856, relief: 5, trees: 37, water: { kind: "island", axis: "z", edge: 0.37, color: 0x557f95 } },
  monza: { ground: 0x607c42, relief: 9, trees: 25 },
  mugello: { ground: 0x929854, relief: 38, trees: 40, hills: 63 },
  nurburgring: { ground: 0x5b784a, relief: 38, trees: 27, hills: 54 },
  portimao: { ground: 0x9d985b, relief: 34, trees: 60, hills: 52 },
  shanghai: { ground: 0x799353, relief: 5, trees: 54, city: "modern", water: { kind: "lake", x: 0.05, z: -0.23, rx: 0.21, rz: 0.15, color: 0x588e87 } },
  silverstone: { ground: 0x779959, relief: 8, trees: 72, landmark: "airfield" },
  singapore: { ground: 0x728477, relief: 6, trees: 57, city: "coastal", floodlights: true, landmark: "flyer", water: { kind: "lake", x: 0.17, z: -0.05, rx: 0.27, rz: 0.32, color: 0x3d7e8a } },
  sochi: { ground: 0x87987b, relief: 9, trees: 62, city: "modern", hills: 53, water: { kind: "coast", axis: "z", edge: -0.49, color: 0x497c9c } },
  spa: { ground: 0x526d45, relief: 47, trees: 25, hills: 55 },
  spielberg: { ground: 0x739455, relief: 46, trees: 36, hills: 82 },
  suzuka: { ground: 0x6d905b, relief: 19, trees: 39, landmark: "ferris wheel" },
  yas_marina: { ground: 0xbda986, relief: 6, trees: 69, city: "marina", floodlights: true, landmark: "marina hotel", water: { kind: "lake", x: 0.19, z: 0.06, rx: 0.26, rz: 0.28, color: 0x3e858f } },
  zandvoort: { ground: 0xb1a477, relief: 23, trees: 76, hills: 31, water: { kind: "coast", axis: "z", edge: 0.67, color: 0x698996 } },
};

const LOCATIONS = {
  "yas island": "yas_marina", "yas marina": "yas_marina",
  melbourne: "melbourne", spielberg: "spielberg", baku: "baku", sakhir: "bahrain",
  "spa francorchamps": "spa", "sao paulo": "interlagos", montreal: "montreal",
  shanghai: "shanghai", "le castellet": "le_castellet", hockenheim: "hockenheim",
  nurburgring: "nurburgring", silverstone: "silverstone", budapest: "budapest",
  imola: "imola", monza: "monza", mugello: "mugello", suzuka: "suzuka",
  "mexico city": "mexico_city", monaco: "monaco", "monte carlo": "monaco",
  zandvoort: "zandvoort", portimao: "portimao", lusail: "lusail", losail: "lusail",
  sochi: "sochi", jeddah: "jeddah", singapore: "singapore", "marina bay": "singapore",
  barcelona: "barcelona", montmelo: "barcelona", madrid: "madrid", istanbul: "istanbul",
  austin: "austin", "las vegas": "las_vegas", miami: "miami", "miami gardens": "miami",
};

// Older metadata and other FastF1 schedule backends may omit or rename Location.
const EVENTS = {
  "abu dhabi": "yas_marina", australian: "melbourne", austrian: "spielberg",
  styrian: "spielberg", azerbaijan: "baku", bahrain: "bahrain", sakhir: "bahrain",
  belgian: "spa", brazilian: "interlagos", "sao paulo": "interlagos", canadian: "montreal",
  chinese: "shanghai", french: "le_castellet", german: "hockenheim", eifel: "nurburgring",
  british: "silverstone", "70th anniversary": "silverstone", hungarian: "budapest",
  "emilia romagna": "imola", italian: "monza", tuscan: "mugello", japanese: "suzuka",
  mexican: "mexico_city", "mexico city": "mexico_city", monaco: "monaco",
  dutch: "zandvoort", portuguese: "portimao", qatar: "lusail", russian: "sochi",
  "saudi arabian": "jeddah", singapore: "singapore", barcelona: "barcelona",
  turkish: "istanbul", "united states": "austin", "las vegas": "las_vegas", miami: "miami",
};

function normalize(value) {
  return String(value ?? "").normalize("NFD").replace(/\p{Diacritic}/gu, "")
    .toLowerCase().replace(/[^a-z0-9]+/g, " ").trim();
}

export function getVenueProfile(meta) {
  const info = meta.session_info ?? {};
  const location = normalize(info.location);
  const event = normalize(info.event_name).replace(/ grand prix$/, "");
  let id = meta.is_demo ? "demo" : undefined;
  if (!id && Object.hasOwn(LOCATIONS, location)) id = LOCATIONS[location];
  if (!id && Object.hasOwn(EVENTS, event)) id = EVENTS[event];
  if (!id && event === "spanish") id = info.year >= 2026 ? "madrid" : "barcelona";
  return { ...DEFAULT_PROFILE, ...VENUES[id], id: id ?? "default" };
}
