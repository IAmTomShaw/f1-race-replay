# The 3D replay in C++

The standalone [C++17 track engine](track_engine/README.md) includes 40 circuit CSVs,
two built-in presets, physics queries and a renderer-independent mesh generator.
Build it directly with `g++ -std=c++17 cpp/track_engine/demo.cpp -o track_demo` from the repository root.

One C++20 code base gives three results:

| Result | What it is |
| --- | --- |
| `src/web/static/cpp/f1-replay.*` | The web page's 3D view (WebGL 2) |
| `src/web/static/cpp/f1-maths.*` | The calculations alone, used for the page's sound and, on request, by the Three.js view |
| `f1-replay-desktop` | The desktop app for macOS and Linux (OpenGL 4.1) |

| Folder | Contents |
| --- | --- |
| `core/` | Calculations: suspension, ground, shadows, weather, sky, surfaces, venues, sound mix |
| `gfx/` | A small renderer: shaders, materials, shadows, sky lighting |
| `effects/` | Bloom, reflections, global illumination, clouds, motion blur, color grading |
| `scene/` | The replay's scene: track, cars, scenery, weather, cameras |
| `player/` | Playback, timing tower numbers and the mixer for the recordings in `src/web/static/sounds` |
| `native/` | The desktop app: window, panels, mouse and keys, sound output, talking to the server |
| `web/` | What JavaScript can call |

The Python server still downloads and prepares the race data. Both the page and the desktop app read it from there.

## Choosing a version in the browser

| Address | Drawing | Calculations |
| --- | --- | --- |
| `/` | C++ | C++ |
| `/?circuit=monaco` | C++ | Circuit simulation from the Monaco CSV |
| `/?car=LEC` | C++ with the demo in Car Detail view | C++ |
| `/?renderer=three` | Three.js | JavaScript |
| `/?renderer=three&maths=cpp` | Three.js | C++ |

## Cinematic rendering

Choose **Car Detail** and click a driver in the timing tower for a front three-quarter view. This camera isolates the selected car while the session continues. Pause to inspect the wing slots, double wishbones and sidepod inlets. The C++ renderer draws each driver's race number on both sides of the engine cover. The shared mesh comes from [the Blender generator](../tools/blender/build_f1_car.py).

Start the demo and choose **Chase** or **Onboard**. Leave **Weather**, **Cinematic**, **Reflections** and **Bloom** on and move the timeline to rain. Watch the road beneath the cars for reflected scenery, ripple distortion and tyre spray.

- **HDRI Sky** lights metal and rough surfaces with a filtered environment map. Procedurally placed floodlights share instanced geometry. Their emissive lenses feed HDR bloom. Normal maps add surface detail, and the shadow pass uses the same alpha cutouts as the visible fence mesh.
- **Reflections** renders one half-resolution mirrored view for the most reflective eligible surface. The road plane follows the local slope. Screen-space reflections cover other surfaces and sections that curve away from that plane.
- **Cinematic** combines volumetric lighting, camera and car motion blur, and color grading. C++ emits spray, dust and sparks into fixed-size buffers. Vertex shaders calculate their trajectories and fading from replay time.

## Building the desktop app

You need CMake 3.24, a C++20 compiler, SDL 3 and libcurl. CMake downloads the other libraries and checks them.

    cmake -S cpp -B cpp/build
    cmake --build cpp/build --parallel
    python main.py --desktop

The app has no Windows version: it relies on the system's own OpenGL functions, which Windows does not offer directly.

To use a server that is already running: `cpp/build/f1-replay-desktop --server http://127.0.0.1:8765`.

Press **M** to enable audio. To use another copy of the recordings, pass `--sounds FOLDER` pointing to a directory containing `sounds.json` and its WAV files.

## Building the web files

The compiled files are kept in git, so do this only after changing the C++. You need [Emscripten](https://emscripten.org) (built with 7.0.5).

    emcmake cmake -S cpp -B cpp/build-web
    cmake --build cpp/build-web --parallel

## Tests

    ctest --test-dir cpp/build --output-on-failure

This checks mirror geometry and particle buffers. With Node.js installed it also compares the C++ calculations with the JavaScript ones and checks playback and sound. The JavaScript unit tests can run against the C++ too:

    node --import ./tests/js/cpp-maths-hooks.mjs --test tests/js/*.test.mjs

`app_test` uses every control of the desktop app with real mouse and key events in a hidden window. It needs a running server:

    cpp/build/app_test http://127.0.0.1:8765                 # every control
    cpp/build/app_test http://127.0.0.1:8765 "" 2024 8       # a real race

For the browser, see [tests/browser](../tests/browser/README.md).
