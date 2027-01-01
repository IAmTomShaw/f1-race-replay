// Loads the calculations written in C++ (cpp/core), compiled to WebAssembly. The other files in
// this folder stand in for the JavaScript modules of the same name; index.html's import map
// decides which of the two a page uses. Without WebAssembly they pass on the JavaScript versions.

import createMaths from "../cpp/f1-maths.js";

export const maths = await createMaths().catch((err) => {
  console.warn("C++ calculations unavailable, using the JavaScript ones:", err);
  return null;
});

/** Frees a C++ object once the JavaScript one that `owner` is has been collected. */
const collected = new FinalizationRegistry((object) => object.delete());
export function own(owner, object) {
  collected.register(owner, object);
  return object;
}
