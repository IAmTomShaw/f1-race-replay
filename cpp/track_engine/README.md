# C++17 track engine

Include [track_engine.hpp](track_engine.hpp) in a simulation or build the [console demo](demo.cpp).
The header uses only the C++ standard library. Run these commands from the repository root.

```sh
g++ -std=c++17 -O2 cpp/track_engine/demo.cpp -o /tmp/track_demo
/tmp/track_demo
/tmp/track_demo cpp/track_engine/tracks/monza.csv cpp/track_engine/tracks/suzuka.csv
/tmp/track_demo cpp/track_engine/tracks/*.csv
```

Without arguments the demo uses two fictional circuits. Pine Valley GP has long straights,
chicanes, banking and gravel. Harbour Streets has a hairpin and walls immediately after the kerbs.
Both include sample DRS and pit windows.

## Drive a circuit in the 3D replay

Run `python main.py --web` or open the [desktop app](../README.md). Select the arrow
beside **Demo Track** and pick a circuit. **Chase** follows the selected driver.
**Top Map** shows the layout. Press **Demo Track** to restore the showcase.
For a direct link, use the filename stem, for example `/?circuit=spa`.

To add a layout, place a CSV in [tracks/](tracks/) with a filename such as `test_ring.csv`.
Use ASCII letters, digits, underscores and hyphens. Refresh the page or reopen the desktop app
to update the list. The server reads the file when selected. Both C++ clients generate the same
four-minute simulation with a fixed running order, a curvature-based speed profile and the
showcase weather and safety-car timeline. The eight circuits without venue profiles use generic scenery.

Recorded replays build the spline from the supplied FastF1 path in its original coordinate system.
The adapter filters duplicate points and reversals at the timing line, then maps recorded DRS indices to metres.
The road mesh, reflections and car queries share the same spline. Suspension contacts approximate the
road over one wheelbase using the local frame. The separate Three.js fallback retains its own geometry.

## Query a lap

```cpp
#include "track_engine.hpp"

int main() {
  using namespace f1::track;
  auto track = loadTrackFromCSV("cpp/track_engine/tracks/spa.csv");
  const double lap = track.definition().totalLength;
  const auto frame = track.sample(lap + 125.0);
  const Vec3 car = frame.position + frame.right * 2.0;
  const auto q = track.projectCarPosition(car);
  const auto mesh = track.generateTrackMesh(2.0f);
  return q.isOutOfBounds ? 1 : 0;
}
```

- All distances are metres. Y is elevation. The first node is the timing line. Increasing distance follows file order. Negative distances and multiple laps wrap to `[0, totalLength)`.
- The engine integrates the speed of each closed centripetal Catmull–Rom span into a lookup table. A binary search and local numerical refinement convert distance to spline parameter. The engine computes lap length from the 3D curve.
- `sample(s)` gives the centre, road properties and unit forward, up and right vectors. Positive bank raises the right edge. Positive offsets go right. Projection chooses the nearest 3D centreline point, so provide the car's height at bridges. At an exact tie between branches, position alone cannot identify the intended branch.
- `elevation` is the surface height at the projected offset, including banking and raised kerbs. A point on the white line is legal. Any point past it is out, including on paved runoff. Pass four wheel contact positions to `allWheelsOutOfBounds` for a whole-car test.
- DRS and pit flags indicate longitudinal windows. A pit window alone cannot tell whether the driver took a separate pit road. The engine supplies road geometry and queries. The simulator controls car motion and applies race rules.
- `generateTrackMesh(stepMeters)` samples at most that far apart and includes every node. It returns positions, normals, UVs, 32-bit triangle indices and one `triangleSurfaces` entry per triangle. U spans each strip and V is lap distance, with a duplicate finish row for texturing. Kerbs peak at 5 cm and walls rise 1.1 m. Narrow the runoff near hairpins if offset strips intersect.

## Add a circuit

Save a plain UTF-8 CSV like this one. Use a decimal point and unquoted fields without commas.
Blank lines and whole lines beginning with `#` are ignored.

```csv
name,Example Ring
lapRecordRef,32.45
splits,130,280
drs,350,25
drs,165,210
pit,370,40,60
# node,x,y,z,bankRadians,leftWidth,rightWidth,kerbWidth,runoffWidth,runoffType
node,0,0,0,0.01,6,7,1,8,Grass
node,0,2,-100,0.04,6,7,1,12,Gravel
node,100,5,-100,0.02,6,6,1,0,Wall
node,100,2,0,0,6,6,1,5,Tarmac
```

Supply a name and at least four nodes. Leave out the repeated closing point. Add nodes along long straights
and around tight corners to control curvature. Left and right widths end at the white lines. Kerb and runoff
widths apply on both sides. Numeric road properties interpolate by arc distance. Material normally follows
the starting node of the span. A zero-width `Wall` tapers into the next node's material as runoff widens.
Valid surfaces are `Tarmac`, `Kerb`, `Grass`, `Gravel` and `Wall`. Beyond the runoff is always a wall.

All metadata except the name is optional. `lapRecordRef` is seconds. `splits` sets the two sector boundaries
(default equal thirds). Each `drs` row gives start and end distances. One `pit` row gives entry, exit and
speed limit in km/h. Windows include their start and exclude their end. An end smaller than the start crosses
the timing line. Omitted windows return false.

## Included circuit data

The [40 CSV layouts](tracks/) cover all 32 real venues in the replay's venue list plus eight other circuits.
They use Tomislav Bacinger's [f1-circuits GeoJSON](https://github.com/bacinger/f1-circuits)
([MIT license](tracks/LICENSE.md), source blob `f9cc33f0e461ebc1a3777240bba9f5b2125ca252`).
Each file represents one approximate layout. Historical configurations and season-specific changes may differ.

Longitude and latitude were converted to local east and south coordinates about the first point.
Long segments were subdivided about every 40 m and the geometry was scaled uniformly to the source lap length.
The CSVs use simulated road widths and materials, zero banking and flat ground except for a modeled
Suzuka overpass. They use equal sector thirds and omit DRS, pit and lap-record data. Replace those
defaults with measured values for season-specific use.

## Verify

```sh
g++ -std=c++17 -O2 cpp/tests/track_engine_test.cpp -o /tmp/track_test
/tmp/track_test cpp/track_engine/tracks/*.csv
```

For a standalone CMake build, use `cmake -S cpp/track_engine -B cpp/build-tracks`,
`cmake --build cpp/build-tracks`, then `ctest --test-dir cpp/build-tracks --output-on-failure`.
The native replay build also registers both tests.
