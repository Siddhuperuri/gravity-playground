"""Builds a Gravity Playground scene in Blender 4.2 or newer.

Keep this file beside scene_data.json and the models folder. In Blender, open it in the Scripting workspace and press
Run Script: the scene is added to the open file. Or run it in the background:

    blender -b --factory-startup --python-exit-code 1 --python export_to_blender.py -- --output scene.blend

The output may also end in .usdc, .usda, .usd, .abc or .fbx.
"""

import json
import math
import os
import sys

import bpy

CONSTANT, LINEAR = 0, 1  # numbers of the interpolation enum


def data_folder():
    for path in (globals().get("__file__"), getattr(getattr(bpy.context.space_data, "text", None), "filepath", None)):
        if path:
            folder = os.path.dirname(os.path.abspath(bpy.path.abspath(path)))
            if os.path.exists(os.path.join(folder, "scene_data.json")):
                return folder
    raise FileNotFoundError("scene_data.json must be in the same folder as this script. Open the script from there.")


def progress(part):
    print("PROGRESS %.3f" % part, flush=True)


def fcurves_of(owner):
    """The curves of an object, light, camera or node tree. Blender 4.4 put them into slots."""
    data = owner.animation_data or owner.animation_data_create()
    if data.action is None:
        data.action = bpy.data.actions.new(owner.name)
    action = data.action
    if not hasattr(action, "slots"):
        return action.fcurves
    if data.action_slot is None:
        data.action_slot = action.slots.new(owner.id_type, owner.name)
    layer = action.layers[0] if action.layers else action.layers.new("Layer")
    strip = layer.strips[0] if layer.strips else layer.strips.new(type="KEYFRAME")
    return strip.channelbag(data.action_slot, ensure=True).fcurves


def add_keys(owner, path, index, frames, values, interpolation=LINEAR):
    curves = fcurves_of(owner)
    curve = curves.new(path, index=index) if index >= 0 else curves.new(path)
    curve.keyframe_points.add(len(frames))
    flat = [0.0] * (2 * len(frames))
    flat[0::2] = frames
    flat[1::2] = values
    curve.keyframe_points.foreach_set("co", flat)
    curve.keyframe_points.foreach_set("interpolation", [interpolation] * len(frames))
    curve.update()


def animate(owner, path, index, frames, track, convert=lambda v: v):
    """Tracks hold one value if nothing changes. The caller has set that one already."""
    if len(track) > 1:
        add_keys(owner, path, index, frames, [convert(v) for v in track])


def principled(material):
    return next(node for node in material.node_tree.nodes if node.type == "BSDF_PRINCIPLED")


def make_glow(material, color, strength):
    shader = principled(material)
    base = shader.inputs["Base Color"]
    if base.is_linked:
        material.node_tree.links.new(base.links[0].from_socket, shader.inputs["Emission Color"])
    else:
        shader.inputs["Emission Color"].default_value = (*color, 1.0)
    shader.inputs["Emission Strength"].default_value = strength


def new_material(name, color):
    material = bpy.data.materials.new(name)
    if material.node_tree is None:
        material.use_nodes = True
    shader = principled(material)
    shader.inputs["Base Color"].default_value = (*color, 1.0)
    shader.inputs["Roughness"].default_value = 0.9
    material.diffuse_color = (*color, 1.0)
    return material


def sphere_mesh(name, segments, rings):
    """Radius 1, poles on z, with a map that wraps once around."""
    vertices, uvs, faces = [], [], []
    for j in range(rings + 1):
        for i in range(segments + 1):
            polar, turn = math.pi * j / rings, 2.0 * math.pi * i / segments
            vertices.append((-math.cos(turn) * math.sin(polar), -math.sin(turn) * math.sin(polar), math.cos(polar)))
            uvs.append((i / segments, 1.0 - j / rings))
    at = lambda i, j: j * (segments + 1) + i
    for j in range(rings):
        for i in range(segments):
            if j > 0:
                faces.append((at(i, j), at(i + 1, j + 1), at(i + 1, j)))
            if j < rings - 1:
                faces.append((at(i, j), at(i, j + 1), at(i + 1, j + 1)))
    mesh = bpy.data.meshes.new(name)
    mesh.from_pydata(vertices, [], faces)
    layer = mesh.uv_layers.new(name="UVMap")
    layer.data.foreach_set("uv", [c for loop in mesh.loops for c in uvs[loop.vertex_index]])
    mesh.shade_smooth()
    mesh.materials.append(None)
    return mesh


def import_model(path):
    """The mesh of a model whose radius is 1. Its poles end up on z."""
    before = set(bpy.data.objects)
    bpy.ops.import_scene.gltf(filepath=path)
    added = [o for o in bpy.data.objects if o not in before]
    mesh = next(o.data for o in added if o.type == "MESH")  # the exporter writes exactly one
    mesh.use_fake_user = True
    for o in added:
        bpy.data.objects.remove(o)
    mesh.use_fake_user = False
    return mesh


class Builder:
    def __init__(self, folder, data):
        self.folder, self.data, self.frames = folder, data, data["frames"]
        self.scene = bpy.data.scenes.new(data["title"][:60])
        self.meshes, self.collections = {}, {}

    def collection(self, name, parent=None):
        if name not in self.collections:
            made = bpy.data.collections.new(name)
            (parent or self.scene.collection).children.link(made)
            self.collections[name] = made
        return self.collections[name]

    def mesh_of(self, body):
        path = body["model"]
        if path:
            if path not in self.meshes:
                self.meshes[path] = import_model(os.path.join(self.folder, path))
            return self.meshes[path]
        name = "Dot" if body["particle"] else "Sphere"
        if name not in self.meshes:
            self.meshes[name] = sphere_mesh(name, *((8, 6) if body["particle"] else (64, 32)))
        return self.meshes[name]

    def shared_material(self, body):
        """Belts and galaxies have thousands of bodies in a few colours."""
        color = tuple(round(c, 2) for c in body["color"])
        name = "%s %.2f %.2f %.2f" % (body["type"], *color)
        material = bpy.data.materials.get(name)
        if material is None:
            material = new_material(name, color)
            if body["luminous"]:
                make_glow(material, color, max(body["glow"], 0.1))
        return material

    def dress(self, body, thing):
        recolored = "glow_track" in body
        if not body["model"]:
            slot = thing.material_slots[0]
            slot.link = "OBJECT"
            slot.material = self.shared_material(body) if body["particle"] and not recolored else new_material(body["name"], body["color"])
        for slot in thing.material_slots:
            if slot.material is None or (body["particle"] and not recolored):
                continue
            if body["model"] and (body["luminous"] or recolored):
                own = slot.material.copy()  # others may use the same model
                slot.link = "OBJECT"
                slot.material = own
            if body["luminous"] or (recolored and max(body["glow_track"]) > 0.0):
                make_glow(slot.material, body["color"], body["glow"] if body["luminous"] else 0.0)
            if recolored:
                tree = slot.material.node_tree
                shader = principled(slot.material)
                field = 'nodes["%s"].inputs["%%s"].default_value' % bpy.utils.escape_identifier(shader.name)
                for index, channel in enumerate(("red", "green", "blue")):
                    for socket in ("Base Color", "Emission Color"):
                        if not shader.inputs[socket].is_linked:
                            animate(tree, field % socket, index, self.frames, body[channel])
                shader.inputs["Emission Strength"].default_value = body["glow_track"][0]
                animate(tree, field % "Emission Strength", -1, self.frames, body["glow_track"])

    def add_body(self, body, root):
        thing = bpy.data.objects.new(body["name"], self.mesh_of(body))
        self.collection(body["group"] or body["type"], self.collection("Bodies")).objects.link(thing)
        thing.parent = root
        thing.location = (body["x"][0], body["y"][0], body["z"][0])
        thing.rotation_mode = "ZYX"
        thing.rotation_euler = (math.radians(body["tilt_deg"][0]), 0.0, body["spin"][0])
        size = lambda radius: radius * body["model_scale"]
        thing.scale = [size(body["size_" + axis][0]) for axis in "xyz"]
        for index, axis in enumerate("xyz"):
            animate(thing, "location", index, self.frames, body[axis])
            animate(thing, "scale", index, self.frames, body["size_" + axis], size)
        animate(thing, "rotation_euler", 0, self.frames, body["tilt_deg"], math.radians)
        animate(thing, "rotation_euler", 2, self.frames, body["spin"])
        thing.delta_rotation_euler[2] = math.radians(body["azimuth_deg"][0])  # turns the tilted pole, on top of the rest
        animate(thing, "delta_rotation_euler", 2, self.frames, body["azimuth_deg"], math.radians)
        born, gone = body["first_frame"], body["last_frame"]
        keys = [] if born <= self.frames[0] else [(self.frames[0], 1.0), (born, 0.0)]
        if gone is not None:
            keys = (keys or [(self.frames[0], 0.0)]) + [(gone + 1, 1.0)]
        for path in ("hide_viewport", "hide_render") if keys else ():
            add_keys(thing, path, -1, [k[0] for k in keys], [k[1] for k in keys], CONSTANT)
        for key in ("mass_kg", "density_kg_m3", "radius_m", "temperature_k"):
            thing[key] = float(body[key])
        thing["celestial_type"] = body["type"]
        thing["gravity_playground_id"] = str(body["id"])
        self.dress(body, thing)
        return thing

    def add_starlight(self, body, star):
        """Bright enough for the bodies at the middle distance; a point light fades with the square of it."""
        at = lambda b: (b["x"][0], b["y"][0], b["z"][0])
        distances = sorted(math.dist(at(b), at(body)) for b in self.data["bodies"] if not b["luminous"] and not b["particle"])
        reach = distances[len(distances) // 2] if distances else 10.0
        light = bpy.data.lights.new(body["name"] + " light", "POINT")
        power = lambda intensity: 40.0 * reach * reach * intensity
        light.energy = power(body["light"][0])
        animate(light, "energy", -1, self.frames, body["light"], power)
        light.color = body["color"]
        light.shadow_soft_size = body["radius"][0]
        thing = bpy.data.objects.new(light.name, light)
        self.collection("Lights").objects.link(thing)
        thing.parent = star
        thing.matrix_parent_inverse.identity()
        star.visible_shadow = False  # the light is inside

    def add_camera(self, camera, root):
        lens = bpy.data.cameras.new(camera["name"])
        lens.sensor_fit = "VERTICAL"
        lens.sensor_height = 24.0
        thing = bpy.data.objects.new(camera["name"], lens)
        self.collection("Cameras").objects.link(thing)
        thing.parent = root
        thing.location = (camera["x"][0], camera["y"][0], camera["z"][0])
        slope = lambda elevation: math.radians(90.0 - elevation)
        thing.rotation_euler = (slope(camera["elevation_deg"][0]), 0.0, math.radians(camera["rotation_deg"][0]))
        for index, axis in enumerate("xyz"):
            animate(thing, "location", index, self.frames, camera[axis])
        animate(thing, "rotation_euler", 0, self.frames, camera["elevation_deg"], slope)
        animate(thing, "rotation_euler", 2, self.frames, camera["rotation_deg"], math.radians)
        lens.lens = camera["focal_length_mm"][0]
        animate(lens, "lens", -1, self.frames, camera["focal_length_mm"])
        lens.clip_start = min(camera["distance"]) / 1000.0
        lens.clip_end = max(camera["distance"]) * 1000.0
        if max(camera["f_stop"]) > 0.0:
            stop = lambda f: f if f > 0.0 else 128.0  # 0 means everything is sharp
            lens.dof.use_dof = True
            lens.dof.focus_distance = camera["distance"][0]
            lens.dof.aperture_fstop = stop(camera["f_stop"][0])
            animate(lens, "dof.focus_distance", -1, self.frames, camera["distance"])
            animate(lens, "dof.aperture_fstop", -1, self.frames, camera["f_stop"], stop)
        return thing

    def build(self):
        data, scene = self.data, self.scene
        scene.render.fps = data["fps"]
        scene.frame_start, scene.frame_end = data["frame_start"], data["frame_end"]
        scene.render.resolution_x, scene.render.resolution_y = 1920, 1080
        if bpy.context.window:
            bpy.context.window.scene = scene  # the importer works in the open scene
        root = bpy.data.objects.new(data["title"], None)
        scene.collection.objects.link(root)
        for key in ("metres_per_unit", "seconds_per_frame"):
            root[key] = float(data[key])
        root["origin_m"] = [float(v) for v in data["origin_m"]]
        lights = 0
        for count, body in enumerate(data["bodies"]):
            thing = self.add_body(body, root)
            if body["luminous"] and not body["particle"] and lights < 8:
                self.add_starlight(body, thing)
                lights += 1
            if count % 50 == 0:
                progress(0.8 * count / len(data["bodies"]))
        if lights == 0:  # as in the program: from the viewer's side
            sun = bpy.data.lights.new("Viewer light", "SUN")
            sun.energy = 3.0
            self.collection("Lights").objects.link(bpy.data.objects.new(sun.name, sun))
        cameras = [self.add_camera(camera, root) for camera in data["cameras"]]
        scene.camera = cameras[0]
        for cut in data["camera_cuts"]:
            marker = scene.timeline_markers.new(cameras[cut["camera"]].name, frame=cut["frame"])
            marker.camera = cameras[cut["camera"]]
        if data["camera_cuts"]:
            scene.camera = cameras[data["camera_cuts"][0]["camera"]]
        for marker in data["markers"]:
            scene.timeline_markers.new(marker["name"], frame=marker["frame"])
        world = bpy.data.worlds.new("Space")
        if world.node_tree is None:
            world.use_nodes = True
        for node in world.node_tree.nodes:
            if node.type == "BACKGROUND":
                node.inputs["Color"].default_value = (0.002, 0.002, 0.004, 1.0)
        scene.world = world
        scene.frame_set(scene.frame_start)


def save(output, scene):
    extension = os.path.splitext(output)[1].lower()
    first, last = scene.frame_start, scene.frame_end
    if extension == ".blend":
        bpy.ops.file.pack_all()
        bpy.ops.wm.save_as_mainfile(filepath=output, compress=True, check_existing=False)
    elif extension == ".abc":
        bpy.ops.wm.alembic_export(filepath=output, start=first, end=last, check_existing=False, as_background_job=False)
    elif extension in (".usd", ".usda", ".usdc"):
        bpy.ops.wm.usd_export(filepath=output, export_animation=last > first, check_existing=False)
    elif extension == ".fbx":
        # Without these two, every body gets the motion of every other.
        bpy.ops.export_scene.fbx(filepath=output, bake_anim=last > first, bake_anim_use_all_actions=False, bake_anim_use_nla_strips=False,
                                 bake_anim_simplify_factor=0.0, use_custom_props=True, path_mode="COPY", embed_textures=True, check_existing=False)
    else:
        raise ValueError("Cannot write " + output + ". Use .blend, .usdc, .abc or .fbx.")
    if not os.path.exists(output):
        raise RuntimeError("Blender did not write " + output)


def moves(thing):
    return bool((thing.animation_data and thing.animation_data.action) or thing.constraints)


def check(output, scene):
    """Opens the file again. A file that has lost something must not count as made. The open scene is gone afterwards."""
    count = lambda things: [sum(o.type == kind for o in things) for kind in ("MESH", "CAMERA")]
    meshes, cameras = count(scene.objects)
    motion = any(moves(o) for o in scene.objects if o.type == "MESH")
    extension = os.path.splitext(output)[1].lower()
    if extension == ".blend":
        bpy.ops.wm.open_mainfile(filepath=output, load_ui=False)
    else:
        bpy.ops.wm.read_factory_settings(use_empty=True)
        if extension == ".abc":
            bpy.ops.wm.alembic_import(filepath=output, as_background_job=False)
        elif extension == ".fbx":
            bpy.ops.import_scene.fbx(filepath=output)
        else:
            bpy.ops.wm.usd_import(filepath=output)
    found = count(bpy.data.objects)
    if found[0] < meshes or found[1] < cameras:
        raise RuntimeError("The file has %d of %d bodies and %d of %d cameras" % (found[0], meshes, found[1], cameras))
    if motion and not any(moves(o) for o in bpy.data.objects):
        raise RuntimeError("The file has lost the motion")
    print("CHECKED %d bodies, %d cameras" % tuple(found))


def main():
    arguments = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
    output = arguments[arguments.index("--output") + 1] if "--output" in arguments else None
    folder = data_folder()
    with open(os.path.join(folder, "scene_data.json"), encoding="utf-8") as file:
        data = json.load(file)
    if data.get("app") != "GravityPlayground" or data.get("version") != 1:
        raise ValueError("scene_data.json is not from this version of Gravity Playground.")
    builder = Builder(folder, data)
    builder.build()
    progress(0.85)
    if output:
        if bpy.app.background:  # nothing but this scene, not even Blender's cube
            for other in [s for s in bpy.data.scenes if s != builder.scene]:
                bpy.data.scenes.remove(other)
            bpy.data.orphans_purge(do_recursive=True)
        save(os.path.abspath(output), builder.scene)
        if bpy.app.background:
            progress(0.95)
            check(os.path.abspath(output), builder.scene)
    progress(1.0)
    print("DONE %d bodies, %d cameras" % (len(data["bodies"]), len(data["cameras"])))


main()
