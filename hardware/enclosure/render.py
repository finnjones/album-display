"""Preview pictures of the assembled enclosure. Runs inside Blender, not the project's Python:

    .venv/Scripts/python.exe build.py --assembled out/assembled
    "C:/Program Files/Blender Foundation/Blender 4.5/blender.exe" --background --python render.py

Reads out/assembled/*.stl and writes renders/front.png, back.png, side.png and exploded.png.
To redo only some, name them after "--":  ... --python render.py -- exploded
The picture on the display is a made-up test pattern.
"""

import math
import sys
from pathlib import Path

import bpy
import numpy as np
from mathutils import Matrix, Vector

HERE = Path(__file__).resolve().parent
SRC = HERE / "out" / "assembled"
OUT = HERE / "renders"

# numbers that mirror enclosure/params.py (this script cannot import the project's packages)
PANEL = 192.0
Z_FACE = -14.7
OUTER_HALF = 100.0
BACK_PLATE = 2.4
FOOT_LIFT = 2.0
LEAN_DEG = 8.0
MM = 0.001

# model frame (x right seen from behind, y up, z rearward, mm) -> Blender (z up, display facing -Y, metres),
# leaned back so the plane the feet stand on is level
PIVOT = Vector((0.0, -OUTER_HALF - FOOT_LIFT, BACK_PLATE))
TO_BLENDER = Matrix(((-1, 0, 0, 0), (0, 0, 1, 0), (0, 1, 0, 0), (0, 0, 0, 1)))
STAND = (
    Matrix.Scale(MM, 4)
    @ TO_BLENDER
    @ Matrix.Translation(PIVOT)
    @ Matrix.Rotation(math.radians(LEAN_DEG), 4, "X")
    @ Matrix.Translation(-PIVOT)
)
GROUND_Z = (STAND @ PIVOT).z

# how far each part moves (model frame, mm) in the exploded picture
EXPLODE = {
    "corner_tl": (-45, 45, 0), "corner_tr": (45, 45, 0), "corner_bl": (-45, -45, 0), "corner_br": (45, -45, 0),
    "tray": (0, 0, 45), "clamp_bar_esp32": (0, 0, 80), "clamp_bar_power": (0, 0, 80),
    "rear_cover": (0, 0, 135), "foot": (0, -40, 60), "foot_right": (0, -40, 60),
}
EXPLODE_LIFT = 70.0  # the whole exploded unit floats this far above the shelf, so the feet show


def material(name, colour, rough=0.5, emission=None):
    m = bpy.data.materials.new(name)
    m.use_nodes = True
    b = m.node_tree.nodes["Principled BSDF"]
    b.inputs["Base Color"].default_value = (*colour, 1.0)
    b.inputs["Roughness"].default_value = rough
    if emission is not None:
        tex = m.node_tree.nodes.new("ShaderNodeTexImage")
        tex.image = emission
        tex.interpolation = "Closest"
        m.node_tree.links.new(tex.outputs["Color"], b.inputs["Emission Color"])
        b.inputs["Emission Strength"].default_value = 1.0
        b.inputs["Base Color"].default_value = (0.0, 0.0, 0.0, 1.0)
    return m


def test_pattern():
    """A 64 x 64 made-up cover: a low sun over bands of colour."""
    n = 64
    y, x = np.mgrid[0:n, 0:n].astype(np.float32)
    t = y / (n - 1)
    img = np.zeros((n, n, 4), np.float32)
    img[..., 0] = 0.95 - 0.75 * t
    img[..., 1] = 0.25 + 0.35 * (1 - abs(t - 0.45) * 2).clip(0, 1)
    img[..., 2] = 0.15 + 0.75 * t
    sun = (x - 31.5) ** 2 + (y - 26) ** 2 < 13 ** 2
    img[sun] = (1.0, 0.85, 0.35, 1.0)
    for row in range(4, 24, 5):  # the sea
        img[row:row + 2, :, :3] *= 0.35
    img[:26, :, :3] *= 0.8
    img[..., 3] = 1.0
    image = bpy.data.images.new("test_pattern", n, n)
    image.pixels = img.ravel()
    return image


def load_parts(plastic, dark):
    parts = {}
    for path in sorted(SRC.glob("*.stl")):
        bpy.ops.wm.stl_import(filepath=str(path))
        obj = bpy.context.selected_objects[0]
        obj.name = path.stem
        obj.data.materials.append(dark if path.stem == "panel" else plastic)
        try:
            bpy.ops.object.shade_auto_smooth(angle=math.radians(25))
        except Exception:
            pass
        parts[path.stem] = obj
    return parts


def place(parts, screen, exploded):
    for name, obj in parts.items():
        dx, dy, dz = EXPLODE.get(name, (0, 0, 0)) if exploded else (0, 0, 0)
        lift = EXPLODE_LIFT if exploded else 0.0
        obj.matrix_world = STAND @ Matrix.Translation((dx, dy + lift, dz))
    screen.matrix_world = STAND @ Matrix.Translation((0, EXPLODE_LIFT if exploded else 0.0, Z_FACE - 0.05))


def make_screen(image):
    h = PANEL / 2
    mesh = bpy.data.meshes.new("screen")
    mesh.from_pydata([(-h, -h, 0), (h, -h, 0), (h, h, 0), (-h, h, 0)], [], [(0, 3, 2, 1)])
    uv = mesh.uv_layers.new()
    for loop, co in zip(mesh.loops, [(1, 0), (1, 1), (0, 1), (0, 0)]):
        uv.data[loop.index].uv = co
    obj = bpy.data.objects.new("screen", mesh)
    bpy.context.collection.objects.link(obj)
    obj.data.materials.append(material("screen", (0, 0, 0), 0.4, image))
    return obj


def light(name, loc, power, size):
    data = bpy.data.lights.new(name, "AREA")
    data.energy, data.size = power, size
    obj = bpy.data.objects.new(name, data)
    bpy.context.collection.objects.link(obj)
    obj.location = loc
    obj.rotation_euler = (Vector((0, 0, 0)) - Vector(loc)).to_track_quat("-Z", "Y").to_euler()


def shoot(cam, name, loc, target, lens):
    cam.location = loc
    cam.data.lens = lens
    cam.rotation_euler = (Vector(target) - Vector(loc)).to_track_quat("-Z", "Y").to_euler()
    bpy.context.scene.render.filepath = str(OUT / f"{name}.png")
    bpy.ops.render.render(write_still=True)


def main():
    bpy.ops.wm.read_factory_settings(use_empty=True)
    scene = bpy.context.scene
    scene.render.engine = "CYCLES"
    scene.cycles.samples = 64
    scene.cycles.use_denoising = True
    scene.render.resolution_x, scene.render.resolution_y = 1600, 1200
    scene.view_settings.view_transform = "Standard"
    scene.world = bpy.data.worlds.new("studio")
    scene.world.use_nodes = True
    scene.world.node_tree.nodes["Background"].inputs["Color"].default_value = (0.85, 0.86, 0.88, 1.0)
    scene.world.node_tree.nodes["Background"].inputs["Strength"].default_value = 0.22

    plastic = material("pla_black", (0.03, 0.03, 0.033), 0.42)
    dark = material("panel", (0.01, 0.01, 0.01), 0.7)
    parts = load_parts(plastic, dark)
    screen = make_screen(test_pattern())

    bpy.ops.mesh.primitive_plane_add(size=60.0, location=(0, 0, GROUND_Z))
    bpy.context.object.data.materials.append(material("shelf", (0.62, 0.60, 0.57), 0.6))

    light("key", (-0.5, -0.7, 0.7), 9, 0.6)
    light("fill", (0.7, -0.4, 0.3), 3, 0.8)
    light("back_key", (0.5, 0.8, 0.6), 12, 0.6)
    light("back_fill", (-0.7, 0.5, 0.3), 5, 0.8)

    cam = bpy.data.objects.new("camera", bpy.data.cameras.new("camera"))
    bpy.context.collection.objects.link(cam)
    scene.camera = cam
    OUT.mkdir(exist_ok=True)

    wanted = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
    views = {
        "front": (False, (-0.30, -0.80, 0.10), (0, 0.01, -0.005), 60),
        "back": (False, (0.38, 0.78, 0.22), (0, 0.01, -0.01), 60),
        "side": (False, (-1.30, 0.03, -0.02), (0, 0.03, -0.01), 110),
        "exploded": (True, (1.00, 0.62, 0.36), (0, 0.075, 0.045), 50),
    }
    for name, (exploded, loc, target, lens) in views.items():
        if wanted and name not in wanted:
            continue
        place(parts, screen, exploded)
        shoot(cam, name, loc, target, lens)


if __name__ == "__main__":
    main()
    sys.exit(0)
