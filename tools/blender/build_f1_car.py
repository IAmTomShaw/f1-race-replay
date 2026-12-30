"""Models the web replay's F1 car in Blender and exports it as a GLB.

    uv venv -p 3.13 bvenv && uv pip install --python bvenv/bin/python bpy==5.3.1
    bvenv/bin/python tools/blender/build_f1_car.py [--preview preview.png]

It also runs inside Blender: blender -b -P tools/blender/build_f1_car.py

Coordinates below follow the replay: +Z is the nose, +Y is up, X is width, in metres.
Each exported object is named "<node>__<material>": the replay attaches it to that node of the
car rig (chassis, drs, wheel) and picks the material by name. Ambient occlusion is baked
into the vertex colours.
"""

import math
import sys
from pathlib import Path

import bpy  # must come first: it makes bmesh importable
import bmesh  # isort: skip

OUTPUT = Path(__file__).resolve().parents[2] / "src/web/static/models/f1-car.glb"
DRS_PIVOT = (0.0, 0.93, -2.36)
AO_SAMPLES = 48

parts: dict[str, list] = {}


def to_blender(x, y, z):
    """Replay axes to Blender's Z-up axes; the glTF exporter converts back."""
    return (x, -z, y)


def add_part(name, vertices, faces):
    parts.setdefault(name, []).append((vertices, faces))


def loft(name, rings, *, caps=True):
    """Skins closed rings that all have the same number of points."""
    count = len(rings[0])
    vertices = [p for ring in rings for p in ring]
    faces = []
    for r in range(len(rings) - 1):
        for i in range(count):
            j = (i + 1) % count
            faces.append((r * count + i, r * count + j, (r + 1) * count + j, (r + 1) * count + i))
    if caps:
        faces.append(tuple(range(count)))
        faces.append(tuple(range((len(rings) - 1) * count, len(rings) * count)))
    add_part(name, vertices, faces)


def superellipse(cx, cy, z, half_width, half_height, power=2.6, count=24):
    ring = []
    for i in range(count):
        a = math.tau * i / count
        c, s = math.cos(a), math.sin(a)
        ring.append((
            cx + half_width * math.copysign(abs(c) ** (2 / power), c),
            cy + half_height * math.copysign(abs(s) ** (2 / power), s),
            z,
        ))
    return ring


def smooth_sections(keys, steps):
    """Catmull-Rom interpolation between key sections (tuples of numbers)."""
    out = []
    for i in range(len(keys) - 1):
        p0, p1, p2, p3 = keys[max(i - 1, 0)], keys[i], keys[i + 1], keys[min(i + 2, len(keys) - 1)]
        for k in range(steps):
            t = k / steps
            out.append(tuple(
                0.5 * (2 * b + (c - a) * t + (2 * a - 5 * b + 4 * c - d) * t**2 + (3 * b - a - 3 * c + d) * t**3)
                for a, b, c, d in zip(p0, p1, p2, p3)
            ))
    return [*out, keys[-1]]


def tube(name, path, radius, sides=8, flatten=1.0):
    rings = []
    for i, (x, y, z) in enumerate(path):
        ax, ay, az = path[max(i - 1, 0)]
        bx, by, bz = path[min(i + 1, len(path) - 1)]
        t = _unit((bx - ax, by - ay, bz - az))
        up = (0, 1, 0) if abs(t[1]) < 0.9 else (1, 0, 0)
        side = _unit(_cross(t, up))
        lift = _cross(side, t)
        rings.append([
            tuple(c + radius * (math.cos(a) * s + math.sin(a) * flatten * u)
                  for c, s, u in zip((x, y, z), side, lift))
            for a in (math.tau * k / sides for k in range(sides))
        ])
    loft(name, rings)


def _cross(a, b):
    return (a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0])


def _unit(v):
    length = math.sqrt(sum(c * c for c in v)) or 1.0
    return tuple(c / length for c in v)


def wing(name, stations):
    """Aerofoil lofted across the car. Station: (x, y, z of leading edge, chord, angle, thickness)."""
    rings = []
    for x, y, z, chord, angle, thickness in stations:
        ring = []
        profile = [(1, 0), (0.7, 0.45), (0.35, 0.9), (0.1, 0.75), (0, 0), (0.1, -0.35), (0.35, -0.4), (0.7, -0.2)]
        for along, height in profile:
            u, v = along * chord, height * thickness
            ring.append((x, y + v * math.cos(angle) + u * math.sin(angle), z - u * math.cos(angle) + v * math.sin(angle)))
        rings.append(ring)
    loft(name, rings)


def plate(name, outline, x, thickness=0.018):
    """Upright plate from a (z, y) outline."""
    loft(name, [[(x + s * thickness / 2, y, z) for z, y in outline] for s in (-1, 1)])


def slab(name, outline, y, thickness):
    """Flat slab from an (x, z) outline."""
    loft(name, [[(x, y + h, z) for x, z in outline] for h in (0, thickness)])


def lathe(name, profile, segments):
    """Spins an (x, radius) profile around the axle."""
    rings = [[(x, r * math.cos(a), r * math.sin(a)) for x, r in profile]
             for a in (math.tau * k / segments for k in range(segments))]
    count = len(profile)
    vertices = [p for ring in rings for p in ring]
    faces = [
        (k * count + i, k * count + i + 1, (k + 1) % segments * count + i + 1, (k + 1) % segments * count + i)
        for k in range(segments) for i in range(count - 1)
    ]
    add_part(name, vertices, faces)


def build_body():
    # z, centre height, half width, half height
    nose_and_tub = smooth_sections([
        (2.74, 0.235, 0.055, 0.030),
        (2.55, 0.250, 0.105, 0.055),
        (2.10, 0.305, 0.150, 0.090),
        (1.60, 0.370, 0.195, 0.130),
        (1.05, 0.420, 0.250, 0.175),
        (0.55, 0.440, 0.315, 0.200),
        (0.05, 0.440, 0.345, 0.215),
        (-0.55, 0.440, 0.330, 0.235),
        (-1.20, 0.420, 0.255, 0.215),
        (-1.85, 0.385, 0.150, 0.160),
        (-2.35, 0.350, 0.075, 0.085),
    ], 4)
    loft("chassis__paint", [superellipse(0, y, z, w, h, 2.9) for z, y, w, h in nose_and_tub])

    engine_cover = smooth_sections([
        (-0.20, 0.770, 0.120, 0.120),
        (-0.42, 0.765, 0.135, 0.135),
        (-0.80, 0.710, 0.130, 0.150),
        (-1.30, 0.610, 0.095, 0.150),
        (-1.85, 0.500, 0.055, 0.120),
        (-2.20, 0.430, 0.030, 0.070),
    ], 4)
    loft("chassis__paint", [superellipse(0, y, z, w, h, 2.3) for z, y, w, h in engine_cover])
    # Air intake mouth, and the fin running back from it
    loft("chassis__dark", [superellipse(0, 0.775, z, 0.092, 0.088, 2.3) for z in (-0.188, -0.21)])
    plate("chassis__paint", [(-0.75, 0.80), (-1.35, 0.735), (-2.10, 0.665), (-2.16, 0.46), (-1.30, 0.62)], 0, 0.014)

    # Head-rest surround and cockpit opening
    cockpit = smooth_sections([(0.66, 0.632, 0.120, 0.020), (0.42, 0.655, 0.200, 0.026), (0.05, 0.665, 0.225, 0.028), (-0.22, 0.672, 0.170, 0.030)], 4)
    loft("chassis__dark", [superellipse(0, y, z, w, h, 2.4) for z, y, w, h in cockpit])

    for side in (-1, 1):
        # z, centre x, centre height, half width, half height: undercut at the front, ramping down aft
        pod = smooth_sections([
            (0.62, 0.520, 0.500, 0.200, 0.105),
            (0.35, 0.540, 0.480, 0.255, 0.140),
            (-0.20, 0.535, 0.440, 0.275, 0.165),
            (-0.80, 0.470, 0.365, 0.245, 0.155),
            (-1.30, 0.360, 0.285, 0.170, 0.100),
            (-1.72, 0.250, 0.235, 0.085, 0.050),
        ], 4)
        loft("chassis__paint", [superellipse(side * x, y, z, w, h, 3.2) for z, x, y, w, h in pod])
        loft("chassis__dark", [superellipse(side * 0.525, 0.505, z, 0.165, 0.070, 3.0) for z in (0.60, 0.632)])

        # Mirror on two stays
        loft("chassis__paint", [superellipse(side * 0.60, 0.735, z, w, 0.040, 3.5, 16) for z, w in ((0.60, 0.075), (0.65, 0.090), (0.69, 0.050))])
        tube("chassis__carbon", [(side * 0.31, 0.60, 0.60), (side * 0.55, 0.72, 0.64)], 0.010, 6)


def build_floor():
    half = [(0.22, 1.12), (0.55, 1.02), (0.80, 0.80), (0.90, 0.30), (0.90, -0.95), (0.68, -1.32), (0.62, -2.05), (0.50, -2.30)]
    outline = [*half, *[(-x, z) for x, z in reversed(half)]]
    slab("chassis__carbon", outline, 0.105, 0.035)
    for side in (-1, 1):
        # Floor-edge wing, inlet fences and diffuser strakes
        plate("chassis__carbon", [(0.55, 0.14), (0.45, 0.225), (-0.75, 0.205), (-0.95, 0.14)], side * 0.89, 0.014)
        for k, x in enumerate((0.36, 0.48, 0.60)):
            plate("chassis__carbon", [(1.12 - k * 0.07, 0.12), (1.08 - k * 0.07, 0.30), (0.72, 0.33), (0.60, 0.12)], side * x, 0.012)
        for x in (0.14, 0.30, 0.46):
            plate("chassis__carbon", [(-1.70, 0.12), (-2.42, 0.30), (-2.42, 0.13)], side * x, 0.012)
    loft("chassis__carbon", [[(x, y, z) for x, y in ((-w, h), (w, h), (w, h + 0.02), (-w, h + 0.02))]
                             for z, w, h in ((-1.75, 0.52, 0.13), (-2.15, 0.54, 0.20), (-2.44, 0.55, 0.31))])
    slab("chassis__dark", [(0.15, 1.05), (0.15, -1.75), (-0.15, -1.75), (-0.15, 1.05)], 0.082, 0.024)


def build_wings():
    spans = [-0.96, -0.80, -0.55, -0.30, -0.13, 0, 0.13, 0.30, 0.55, 0.80, 0.96]
    # Front wing: four elements, dropping to the neutral section and rising to the endplates
    elements = [("carbon", 2.93, 0.120, 0.24, 0.05), ("paint", 2.72, 0.142, 0.19, 0.20), ("paint", 2.56, 0.186, 0.17, 0.34), ("carbon", 2.42, 0.250, 0.13, 0.48)]
    for index, (material, z, y, chord, angle) in enumerate(elements):
        stations = []
        for x in spans:
            t = abs(x) / 0.96
            if index and abs(x) < 0.12:
                continue
            stations.append((x, y + 0.035 * t * t, z - 0.20 * t * t, chord * (1.05 - 0.25 * t), angle, 0.020))
        halves = [stations] if not index else [[s for s in stations if s[0] < 0], [s for s in stations if s[0] > 0]]
        for half in halves:
            wing(f"chassis__{material}", half)
    for side in (-1, 1):
        plate("chassis__paint", [(2.76, 0.10), (2.70, 0.27), (2.36, 0.40), (2.18, 0.38), (2.16, 0.10)], side * 0.965, 0.016)

    # Rear wing: swept main plane, beam wing, endplates and swan neck
    wing("chassis__carbon", [(x, 0.775 + 0.03 * (abs(x) / 0.52) ** 3, -2.14, 0.30, 0.16, 0.030) for x in (-0.52, -0.40, -0.2, 0, 0.2, 0.40, 0.52)])
    wing("chassis__carbon", [(x, 0.42, -2.20, 0.19, 0.30, 0.018) for x in (-0.50, -0.25, 0, 0.25, 0.50)])
    for side in (-1, 1):
        plate("chassis__paint", [(-2.10, 0.70), (-2.12, 0.93), (-2.24, 1.03), (-2.64, 1.03), (-2.66, 0.62), (-2.50, 0.32), (-2.28, 0.32)], side * 0.53, 0.016)
        tube("chassis__carbon", [(side * 0.07, 0.42, -2.08), (side * 0.07, 0.72, -2.06), (side * 0.07, 0.86, -2.14), (side * 0.07, 0.83, -2.26)], 0.013, 6)
    # DRS flap, relative to its hinge
    wing("drs__drs", [(x, 0, 0, 0.23, 0.0, 0.018) for x in (-0.515, -0.25, 0, 0.25, 0.515)])


def build_cockpit():
    arc = []
    for k in range(17):
        a = math.pi * (k / 16)
        arc.append((0.265 * math.cos(a), 0.820 + 0.045 * math.sin(a), -0.10 + 0.58 * math.sin(a)))
    tube("chassis__carbon", [(0.250, 0.66, -0.26), *arc, (-0.250, 0.66, -0.26)], 0.030, 10, 0.8)
    tube("chassis__carbon", [(0, 0.855, 0.475), (0, 0.76, 0.57), (0, 0.62, 0.66)], 0.020, 8)

    rings = []
    for k in range(1, 14):
        a = math.pi * k / 14
        rings.append([(0.128 * math.sin(a) * math.cos(b), 0.735 + 0.145 * math.cos(a), 0.07 + 0.150 * math.sin(a) * math.sin(b))
                      for b in (math.tau * i / 20 for i in range(20))])
    loft("chassis__helmet", rings)
    visor = []
    for height in (0.700, 0.730, 0.765):
        half = 0.145 * math.sqrt(max(0.0, 1 - ((height - 0.735) / 0.145) ** 2))
        outer = [(0.135 * half / 0.145 * math.sin(b), height, 0.07 + 0.158 * half / 0.145 * math.cos(b)) for b in (math.radians(-70 + 14 * i) for i in range(11))]
        inner = [(x * 0.85, y, 0.07 + (z - 0.07) * 0.85) for x, y, z in reversed(outer)]
        visor.append(outer + inner)
    loft("chassis__dark", visor)
    # On-board camera pods and the rear light
    loft("chassis__dark", [superellipse(0, 0.925, z, 0.085, 0.022, 3, 12) for z in (-0.40, -0.32)])
    loft("chassis__brake", [[(x, y, z) for x, y in ((-0.045, 0.27), (0.045, 0.27), (0.045, 0.42), (-0.045, 0.42))] for z in (-2.45, -2.50)])


def build_wheel():
    """One wheel with its outer face towards +X, centred on the axle."""
    half = 0.185
    lathe("wheel__rubber", [
        (-half + 0.015, 0.235), (-half, 0.262), (-half, 0.305), (-half + 0.012, 0.332), (-half + 0.040, 0.348),
        (-0.06, 0.352), (0.06, 0.352),
        (half - 0.040, 0.348), (half - 0.012, 0.332), (half, 0.305), (half, 0.262), (half - 0.015, 0.235),
    ], 40)
    lathe("wheel__rim", [(-half + 0.015, 0.236), (-half + 0.03, 0.222), (half - 0.03, 0.222), (half - 0.004, 0.232), (half - 0.015, 0.238)], 40)
    lathe("wheel__rim", [(0.095, 0.224), (0.110, 0.120), (0.135, 0.055), (0.135, 0.0)], 40)
    lathe("wheel__dark", [(-0.10, 0.222), (-0.10, 0.03)], 40)
    # Painted compound band on the outer sidewall
    lathe("wheel__band", [(half + 0.0015, 0.272), (half + 0.0035, 0.284), (half + 0.0015, 0.297)], 40)
    for k in range(10):
        a = math.tau * k / 10
        rings = []
        for r, x, w in ((0.05, 0.142, 0.016), (0.13, 0.130, 0.012), (0.224, 0.135, 0.018)):
            c, s = math.cos(a), math.sin(a)
            rings.append([(px, r * c - pw * s, r * s + pw * c) for px, pw in ((x - 0.03, -w), (x + 0.012, -w), (x + 0.012, w), (x - 0.03, w))])
        loft("wheel__rim", rings)


def create_objects():
    objects = []
    for name, pieces in parts.items():
        mesh = bpy.data.meshes.new(name)
        bm = bmesh.new()
        for vertices, faces in pieces:
            made = [bm.verts.new(to_blender(*v)) for v in vertices]
            for face in faces:
                bm.faces.new([made[i] for i in face])
        bmesh.ops.remove_doubles(bm, verts=bm.verts, dist=1e-5)
        bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
        bmesh.ops.triangulate(bm, faces=[f for f in bm.faces if len(f.verts) > 4])
        bm.to_mesh(mesh)
        bm.free()
        obj = bpy.data.objects.new(name, mesh)
        bpy.context.collection.objects.link(obj)
        obj.data.materials.append(material_for(name.split("__")[1]))
        objects.append(obj)
    return objects


PREVIEW_LOOK = {
    "paint": ((0.02, 0.10, 0.55), 0.3, 0.3), "carbon": ((0.02, 0.02, 0.025), 0.3, 0.45), "dark": ((0.005, 0.005, 0.006), 0, 0.7),
    "helmet": ((0.9, 0.5, 0.05), 0.2, 0.2), "rubber": ((0.012, 0.012, 0.013), 0, 0.85), "rim": ((0.12, 0.12, 0.14), 0.9, 0.3),
    "band": ((0.8, 0.02, 0.01), 0, 0.6), "brake": ((0.7, 0.01, 0.01), 0, 0.5), "drs": ((0.02, 0.10, 0.55), 0.3, 0.3),
}


def material_for(name):
    existing = bpy.data.materials.get(name)
    if existing:
        return existing
    colour, metallic, roughness = PREVIEW_LOOK[name]
    material = bpy.data.materials.new(name)
    material.use_nodes = True
    shader = material.node_tree.nodes["Principled BSDF"]
    shader.inputs["Base Color"].default_value = (*colour, 1)
    shader.inputs["Metallic"].default_value = metallic
    shader.inputs["Roughness"].default_value = roughness
    return material


def select_only(obj):
    bpy.ops.object.select_all(action="DESELECT")
    obj.select_set(True)
    bpy.context.view_layer.objects.active = obj


def finish(obj):
    """Smooth shading with hard edges, UVs in metres, and baked occlusion in the vertex colours."""
    select_only(obj)
    bpy.ops.object.shade_smooth_by_angle(angle=math.radians(38))
    bpy.ops.object.mode_set(mode="EDIT")
    bpy.ops.mesh.select_all(action="SELECT")
    bpy.ops.uv.cube_project(cube_size=1.0, correct_aspect=False, scale_to_bounds=False)
    bpy.ops.object.mode_set(mode="OBJECT")
    obj.data.color_attributes.new("AO", "FLOAT_COLOR", "POINT")
    obj.data.color_attributes.active_color = obj.data.color_attributes["AO"]
    obj.data.color_attributes.render_color_index = 0


def bake_occlusion(objects):
    scene = bpy.context.scene
    scene.render.engine = "CYCLES"
    scene.cycles.samples = AO_SAMPLES
    scene.render.bake.target = "VERTEX_COLORS"
    scene.world = scene.world or bpy.data.worlds.new("World")
    scene.world.light_settings.distance = 0.6
    # The DRS flap and wheels are exported at their own origins, so keep them out of the car's bake
    for group in ("chassis", "drs", "wheel"):
        for obj in objects:
            obj.hide_render = not obj.name.startswith(group)
        for obj in objects:
            if obj.hide_render:
                continue
            select_only(obj)
            bpy.ops.object.bake(type="AO")


def render_preview(objects, path):
    scene = bpy.context.scene
    for obj in objects:
        obj.hide_render = False
        if obj.name.startswith("drs"):
            obj.location = to_blender(*DRS_PIVOT)
            obj.rotation_euler.x = -0.38
        if obj.name.startswith("wheel"):
            for i, (x, y, z) in enumerate(((0.88, 0.35, 1.72), (-0.88, 0.35, 1.72), (0.90, 0.36, -1.78), (-0.90, 0.36, -1.78))):
                copy = obj.copy()
                copy.location = to_blender(x, y, z)
                copy.rotation_euler.z = 0 if x > 0 else math.pi
                bpy.context.collection.objects.link(copy)
            obj.hide_render = True
    bpy.ops.mesh.primitive_plane_add(size=40)
    camera = bpy.data.objects.new("camera", bpy.data.cameras.new("camera"))
    bpy.context.collection.objects.link(camera)
    camera.data.lens = 50
    camera.location = to_blender(4.6, 2.5, 5.4)
    target = bpy.data.objects.new("target", None)
    target.location = to_blender(0, 0.35, 0.1)
    bpy.context.collection.objects.link(target)
    track = camera.constraints.new("TRACK_TO")
    track.target = target
    sun = bpy.data.objects.new("sun", bpy.data.lights.new("sun", "SUN"))
    sun.data.energy = 3
    sun.rotation_euler = (0.7, 0.3, 0.5)
    bpy.context.collection.objects.link(sun)
    scene.world.use_nodes = True
    scene.world.node_tree.nodes["Background"].inputs[0].default_value = (0.55, 0.68, 0.85, 1)
    scene.camera = camera
    scene.cycles.samples = 24
    scene.render.resolution_x, scene.render.resolution_y = 1100, 640
    scene.render.filepath = str(path)
    bpy.ops.render.render(write_still=True)


def main():
    bpy.ops.wm.read_factory_settings(use_empty=True)
    build_body()
    build_floor()
    build_wings()
    build_cockpit()
    build_wheel()
    objects = create_objects()
    for obj in objects:
        finish(obj)
    bake_occlusion(objects)

    OUTPUT.parent.mkdir(parents=True, exist_ok=True)
    bpy.ops.export_scene.gltf(
        filepath=str(OUTPUT), export_format="GLB", export_yup=True, export_apply=True,
        export_vertex_color="ACTIVE", export_all_vertex_colors=False, export_animations=False,
        export_materials="EXPORT",
    )
    triangles = {o.name: sum(len(p.vertices) - 2 for p in o.data.polygons) for o in objects}
    print("triangles", triangles, "bytes", OUTPUT.stat().st_size)
    if "--preview" in sys.argv:
        render_preview(objects, sys.argv[sys.argv.index("--preview") + 1])


if __name__ == "__main__":
    main()
