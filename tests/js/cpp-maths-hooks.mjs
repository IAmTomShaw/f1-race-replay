// Makes the unit tests in this folder run against the C++ calculations instead of the JavaScript ones:
//   node --import ./tests/js/cpp-maths-hooks.mjs --test tests/js/*.test.mjs
import { registerHooks } from "node:module";

const REPLACED = /\/static\/(suspension-physics|terrain-deformation-model|soft-shadows-model|surface-recipes|cloud-noise|race-audio-model)\.js$/;

registerHooks({
  resolve(specifier, context, nextResolve) {
    const found = nextResolve(specifier, context);
    return REPLACED.test(found.url) ? { ...found, url: found.url.replace("/static/", "/static/cpp-maths/") } : found;
  },
});
