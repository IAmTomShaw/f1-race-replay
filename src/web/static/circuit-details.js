// Each object is positioned relative to a turn, or to an approximate lap fraction
// when the timing provider has no corner annotation for that layout.
const DETAILS = {
  austin: { runoff: "red-blue", objects: [{ kind: "terrace", turn: "15", lap: 0.72, color: 0xaa3334 }] },
  bahrain: { objects: [{ kind: "canopies", lap: 0.02, color: 0xf5efe0 }] },
  baku: { barrier: "street", objects: [{ kind: "castle", turn: "8", lap: 0.37, color: 0xb39c73 }] },
  barcelona: { objects: [{ kind: "covered stand", lap: 0.04, color: 0x546d88 }] },
  budapest: { objects: [{ kind: "paddock", lap: 0.03, color: 0xb3bcc3 }] },
  imola: { objects: [{ kind: "memorial", turn: "2", lap: 0.14, color: 0x897554 }] },
  istanbul: { runoff: "gravel", objects: [{ kind: "terrace", turn: "8", lap: 0.44, color: 0x7d2f40 }] },
  jeddah: { barrier: "street", objects: [{ kind: "pavilion", lap: 0.055, color: 0x99857c }] },
  hockenheim: { objects: [{ kind: "covered stand", turn: "16", lap: 0.85, color: 0x6b8798 }] },
  interlagos: { objects: [{ kind: "terrace", turn: "15", lap: 0.88, color: 0x50866a }] },
  las_vegas: { barrier: "street", objects: [{ kind: "paddock", lap: 0.02, color: 0xb8adae }] },
  le_castellet: { barrier: "wide", runoff: "red-blue", objects: [{ kind: "paddock", lap: 0.04, color: 0x7895a6 }] },
  lusail: { barrier: "wide", objects: [{ kind: "covered stand", lap: 0.025, color: 0x886a91 }] },
  madrid: { barrier: "hybrid", objects: [{ kind: "terrace", turn: "12", lap: 0.58, color: 0xaf8e64 }] },
  melbourne: { barrier: "hybrid", objects: [{ kind: "pontoon", lap: 0.55, color: 0xbca685 }] },
  mexico_city: { barrier: "hybrid", objects: [{ kind: "terrace", turn: "13", lap: 0.85, color: 0xb78a48 }] },
  miami: { barrier: "hybrid", objects: [{ kind: "canopies", turn: "7", lap: 0.29, color: 0xe5f1ed }] },
  monaco: { barrier: "street", objects: [{ kind: "pool", turn: "15", lap: 0.76, color: 0x5ba9bf }, { kind: "tunnel canopy", turn: "9", lap: 0.56, color: 0xaca69a }] },
  montreal: { barrier: "hybrid", objects: [{ kind: "champions wall", turn: "14", lap: 0.96, color: 0xe6e0d1 }] },
  monza: { runoff: "gravel", objects: [{ kind: "banked oval", turn: "11", lap: 0.86, color: 0x948b7d }] },
  mugello: { runoff: "gravel", objects: [{ kind: "covered stand", lap: 0.04, color: 0xb79e73 }] },
  nurburgring: { runoff: "gravel", objects: [{ kind: "terrace", turn: "3", lap: 0.15, color: 0x687e8c }] },
  portimao: { runoff: "gravel", objects: [{ kind: "covered stand", lap: 0.027, color: 0xb7a373 }] },
  shanghai: { objects: [{ kind: "wing roof", lap: 0.031, color: 0xc6cdd1 }] },
  silverstone: { runoff: "gravel", objects: [{ kind: "wing roof", lap: 0.02, color: 0xacb8be }] },
  singapore: { barrier: "street", objects: [{ kind: "pedestrian bridge", turn: "13", lap: 0.61, color: 0xd9d0bc }] },
  sochi: { barrier: "hybrid", objects: [{ kind: "plaza", turn: "3", lap: 0.21, color: 0xa0bac0 }] },
  spa: { runoff: "gravel", objects: [{ kind: "covered stand", turn: "4", lap: 0.15, color: 0xa2a7a6 }] },
  spielberg: { runoff: "gravel", objects: [{ kind: "wing roof", lap: 0.035, color: 0xadb6bf }] },
  suzuka: { runoff: "gravel", objects: [{ kind: "covered stand", lap: 0.045, color: 0xb6c0c0 }] },
  yas_marina: { barrier: "hybrid", objects: [{ kind: "pavilion", turn: "9", lap: 0.68, color: 0xcddbe7 }] },
  zandvoort: { runoff: "gravel", objects: [{ kind: "terrace", turn: "1", lap: 0.07, color: 0xb66c39 }] },
};

const BARRIERS = {
  street: { setback: 3.95, wall: true, fence: true },
  hybrid: { setback: 7.5, wall: true, fence: true },
  permanent: { setback: 11.5, wall: false, fence: true },
  wide: { setback: 20, wall: false, fence: true },
};

export function circuitDetails(venueId) {
  const detail = Object.hasOwn(DETAILS, venueId) ? DETAILS[venueId] : { objects: [] };
  return { ...detail, barrier: BARRIERS[detail.barrier ?? "permanent"] };
}
