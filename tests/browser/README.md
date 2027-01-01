# Browser checks

These open the web replay in Chrome and check it like a person would. They are not part of `pytest`, because they need Chrome, a graphics card and a running server.

    npm install playwright          # anywhere; then set PLAYWRIGHT to its folder if it is not found
    python main.py --web --no-browser
    REPLAY_URL=http://localhost:8765 node tests/browser/layers.cjs

| File | What it checks |
| --- | --- |
| `layers.cjs` | Every switch in the display panel changes the picture |
| `controls.cjs` | Cameras, playback, timeline, sliders, mouse |
| `circuits.cjs --all` | Load every CSV, check the cars and safety car, then return to the original demo. Omit `--all` to check five layouts. |
| `effects.cjs` | Weather, sound, safety car, suspension, ground, lost graphics context |
| `fallback.cjs` | The page still works without 3D |
| `maths.cjs` | C++ and JavaScript calculations give the same picture, and the page copes without the C++ ones |
| `panels.cjs` | Panels stay clear of each other at common window sizes |
| `venues.cjs` | All circuits look the same in C++ and Three.js |
| `sessions.cjs 2024 8` | A real race loads and looks the same in both |
| `speed.cjs` | Frame rate and cost of a frame. Run it alone. |

Set `PICTURES` to a folder to keep the pictures of `venues.cjs` and `sessions.cjs`.
