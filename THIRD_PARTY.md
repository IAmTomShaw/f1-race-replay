# Third-party software and recordings in the 3D replay

| Software | Used for | Copyright | License |
| --- | --- | --- | --- |
| [three.js](https://threejs.org) r187 | The Three.js view; parts of the C++ renderer's shaders and sky lighting are adapted from it | © 2010-2026 three.js authors | MIT |
| [cgltf](https://github.com/jkuhlmann/cgltf) 1.15 | Reading the car model | © 2018-2021 Johannes Kuhlmann | MIT |
| [JSON for Modern C++](https://github.com/nlohmann/json) 3.12.0 | Reading JSON | © 2013-2025 Niels Lohmann | MIT |
| [Emscripten](https://emscripten.org) runtime | Loading the WebAssembly files | © 2010-2014 Emscripten authors | MIT |
| [Dear ImGui](https://github.com/ocornut/imgui) 1.93.1 | The desktop app's panels | © 2014-2026 Omar Cornut | MIT |
| [SDL](https://libsdl.org) 3 | The desktop app's window, input and sound | © Sam Lantinga | zlib |
| [libcurl](https://curl.se) | The desktop app's requests to the server | © Daniel Stenberg and contributors | curl |

SDL and libcurl are used as installed on the computer and are not part of this project.

## Track engine circuit data

The [circuit CSVs](cpp/track_engine/tracks) use outlines from Tomislav Bacinger's
[f1-circuits](https://github.com/bacinger/f1-circuits) under the [MIT license](cpp/track_engine/tracks/LICENSE.md).
The [track engine guide](cpp/track_engine/README.md) describes the coordinate conversion and simulated road properties.

## Sound recordings

The loops in `src/web/static/sounds` are made from these recordings on [Freesound](https://freesound.org) by `tools/sound/build_loops.py`. All of them are published under [Creative Commons Zero](https://creativecommons.org/publicdomain/zero/1.0/) (public domain), so no credit is required; it is given with thanks.

| Recording | By | Used for |
| --- | --- | --- |
| [Monza track side](https://freesound.org/s/410894/) | wandererscapes | F1 engine at high revs, V6 hybrids at the 2014 Italian Grand Prix |
| [6-cyl V-6 Formula Race Car](https://freesound.org/s/185152/) | Ears68 | F1 engine at low and middling revs |
| [Maserati GranTurismo](https://freesound.org/s/585215/) | myeclecticself | Safety car, a V8 |
| [Car Strong Wind Noise](https://freesound.org/s/439242/) | FunWithSound | Wind |
| [Rain, constant heavy wash](https://freesound.org/s/572701/) | TRP | Rain |
| [Large crowd from above](https://freesound.org/s/360699/) | eguobyte | Crowd |
| [Crowd Cheering](https://freesound.org/s/730908/) | SoundBiterSFX | Crowd as cars go past |
| [Helicopter overhead](https://freesound.org/s/345084/) | metrostock99 | TV helicopter |

## MIT License

Permission is hereby granted, free of charge, to any person obtaining a copy of this software and associated documentation files (the "Software"), to deal in the Software without restriction, including without limitation the rights to use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies of the Software, and to permit persons to whom the Software is furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.
