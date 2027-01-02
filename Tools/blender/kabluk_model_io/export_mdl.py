# vim:ts=4:et
# ##### BEGIN GPL LICENSE BLOCK #####
#
#  This program is free software; you can redistribute it and/or
#  modify it under the terms of the GNU General Public License
#  as published by the Free Software Foundation; either version 2
#  of the License, or (at your option) any later version.
#
#  This program is distributed in the hope that it will be useful,
#  but WITHOUT ANY WARRANTY; without even the implied warranty of
#  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
#  GNU General Public License for more details.
#
#  You should have received a copy of the GNU General Public License
#  along with this program; if not, write to the Free Software Foundation,
#  Inc., 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301, USA.
#
# ##### END GPL LICENSE BLOCK #####

# <pep8 compliant>

import bpy
from bpy_extras.object_utils import object_data_add
from mathutils import Vector,Matrix

from .qfplist import pldata, PListError
from .quakepal import quakepal
from .quakepal_nf import quakepal_nf
from .hexen2pal import hexen2pal
from .quakenorm import map_normal
from .mdl import MDL
from . import SYNCTYPE, EFFECTS

def check_faces(mesh):
    #Check that all faces are tris because mdl does not support anything else.
    #Because the diagonal on which a quad is split can make a big difference,
    #quad to tri conversion will not be done automatically.
    faces_ok = True
    save_select = []
    for f in mesh.polygons:
        save_select.append(f.select)
        f.select = False
        if len(f.vertices) > 3:
            f.select = True
            faces_ok = False
    if not faces_ok:
        mesh.update()
        return False
    #reset selection to what it was before the check.
    for f, s in map(lambda x, y: (x, y), mesh.polygons, save_select):
        f.select = s
    mesh.update()
    return True

def convert_image(image, palette, kmd=False):
    if(palette == 0):
        pal = quakepal
    elif(palette == 1):
        pal = quakepal_nf
    else:
        pal = hexen2pal
        
    size = image.size
    skin = MDL.Skin()
    skin.type = 0
    skin.channels = 4 if kmd else 1
    skin.pixels = bytearray(size[0] * size[1] * skin.channels)
    cache = {}
    pixels = image.pixels[:]
    if kmd:
        for y in range(size[1]):
            for x in range(size[0]):
                src = ((size[1] - 1 - y) * size[0] + x) * 4
                dst = (y * size[0] + x) * 4
                skin.pixels[dst:dst + 4] = bytes(max(0, min(255, int(pixels[src + c] * 255 + 0.5))) for c in range(4))
        return skin
    for y in range(size[1]):
        for x in range(size[0]):
            outind = y * size[0] + x
            # quake textures are top to bottom, but blender images
            # are bottom to top
            inind = ((size[1] - 1 - y) * size[0] + x) * 4
            rgb = pixels[inind : inind + 3] # ignore alpha
            rgb = tuple(map(lambda x: int(x * 255 + 0.5), rgb))
            if rgb not in cache:
                best = (3*256*256, -1)
                for i, p in enumerate(pal):
                    if i > 255:     # should never happen
                        break
                    r = 0
                    for x in map(lambda a, b: (a - b) ** 2, rgb, p):
                        r += x
                    if r < best[0]:
                        best = (r, i)
                cache[rgb] = best[1]
            skin.pixels[outind] = cache[rgb]
    return skin

def null_skin(size, kmd=False):
    skin = MDL.Skin()
    skin.type = 0
    skin.channels = 4 if kmd else 1
    skin.pixels = bytearray(size[0] * size[1] * skin.channels) # black skin
    return skin

def active_uv(mesh):
    for uvt in mesh.uv_layers:
        if uvt.active:
            return uvt
    return None

def _material_skin_images(material):
    """Find optional KMD Skin N image nodes, indexed from 1."""
    result = {}
    if not material or not material.use_nodes or not material.node_tree:
        return result
    for node in material.node_tree.nodes:
        if node.type != "TEX_IMAGE" or not node.image:
            continue
        label = (node.label or node.name or "").strip()
        prefix = "KMD Skin "
        if not label.startswith(prefix):
            continue
        try:
            index = int(label[len(prefix):].strip())
        except ValueError:
            continue
        if index >= 1:
            result[index] = node.image
    return result


def _material_image(material, skin_index=None):
    """Return a material image; skin_index selects a named KMD Skin N node."""
    if not material or not material.use_nodes or not material.node_tree:
        return None
    variant_images = _material_skin_images(material)
    if skin_index is not None:
        if skin_index in variant_images:
            return variant_images[skin_index]
        settings = getattr(material, "kmd_model_io", None)
        assigned = getattr(settings, "skin_index", None) if settings else None
        if assigned is not None:
            try:
                if int(assigned) != skin_index:
                    return None
            except (TypeError, ValueError):
                pass
    for node in material.node_tree.nodes:
        if node.type != "TEX_IMAGE" or not node.image:
            continue
        if (node.label in ("KMD Chrome Mask", "KMD Reflection Mask")
                or node.name in ("KMD Chrome Mask", "KMD Reflection Mask")
                or (node.label or "").strip().startswith("KMD Skin ")
                or (node.name or "").strip().startswith("KMD Skin ")):
            continue
        return node.image
    if skin_index is None and variant_images:
        return variant_images[min(variant_images)]
    return None

def _bake_uv_skin(operator, mdl, meshes, skin_index=None, target_size=None):
    """Bake image-textured mesh faces into one UV-space skin.

    Face traversal order is deterministic: selected-object order, then polygon
    order. Later faces overwrite earlier pixels where UVs overlap. The atlas
    keeps the largest source-image width and height so a single texture (and
    its effect masks) retain their original dimensions.
    """
    source_images = []
    for mesh in meshes:
        for material in mesh.materials:
            image = _material_image(material, skin_index)
            if image is not None:
                source_images.append(image)
    width = (target_size[0] if target_size else
             max((int(image.size[0]) for image in source_images), default=4))
    height = (target_size[1] if target_size else
              max((int(image.size[1]) for image in source_images), default=4))
    width = max(width, 1)
    height = max(height, 1)
    colors = [0.0] * (width * height * 4)
    for i in range(3, len(colors), 4):
        colors[i] = 1.0

    covered = bytearray(width * height)
    pixel_cache = {}
    for mesh in meshes:
        uv_layer = active_uv(mesh)
        if uv_layer is None:
            operator.report({'ERROR'}, "Every selected mesh needs an active UV map to bake a skin")
            return None
        mesh.calc_loop_triangles()
        for tri in mesh.loop_triangles:
            poly = mesh.polygons[tri.polygon_index]
            material = (mesh.materials[poly.material_index]
                        if poly.material_index < len(mesh.materials) else None)
            source = _material_image(material, skin_index)
            if source is None:
                continue
            source_key = source.as_pointer()
            if source_key not in pixel_cache:
                pixel_cache[source_key] = list(source.pixels[:])
            source_pixels = pixel_cache[source_key]
            sw, sh = int(source.size[0]), int(source.size[1])
            if sw < 1 or sh < 1:
                continue
            loop_ids = tri.loops
            uvs = [tuple(uv_layer.data[loop_id].uv) for loop_id in loop_ids]
            pts = [(uv[0] * (width - 1), uv[1] * (height - 1)) for uv in uvs]
            minx = max(0, int(min(pt[0] for pt in pts)))
            maxx = min(width - 1, int(max(pt[0] for pt in pts) + 1))
            miny = max(0, int(min(pt[1] for pt in pts)))
            maxy = min(height - 1, int(max(pt[1] for pt in pts) + 1))
            (x0, y0), (x1, y1), (x2, y2) = pts
            denom = (y1 - y2) * (x0 - x2) + (x2 - x1) * (y0 - y2)
            if abs(denom) < 1e-12:
                continue
            for py in range(miny, maxy + 1):
                for px in range(minx, maxx + 1):
                    x, y = px + 0.5, py + 0.5
                    a = ((y1-y2)*(x-x2) + (x2-x1)*(y-y2)) / denom
                    b = ((y2-y0)*(x-x2) + (x0-x2)*(y-y2)) / denom
                    c = 1.0 - a - b
                    if min(a, b, c) < -1e-7:
                        continue
                    u = a*uvs[0][0] + b*uvs[1][0] + c*uvs[2][0]
                    v = a*uvs[0][1] + b*uvs[1][1] + c*uvs[2][1]
                    sx = max(0, min(sw-1, int(u * (sw-1) + 0.5)))
                    sy = max(0, min(sh-1, int(v * (sh-1) + 0.5)))
                    src = (sy * sw + sx) * 4
                    dst = (py * width + px) * 4
                    colors[dst:dst+4] = source_pixels[src:src+4]
                    covered[py * width + px] = 1

    # Color-bleed a small gutter from UV islands into unused texels. This keeps
    # linear filtering/mipmaps from pulling the black canvas into island edges.
    for _ in range(3):
        next_colors = colors[:]
        next_covered = bytearray(covered)
        for py in range(height):
            for px in range(width):
                pixel = py * width + px
                if covered[pixel]:
                    continue
                neighbors = []
                if px > 0:
                    neighbors.append(pixel - 1)
                if px + 1 < width:
                    neighbors.append(pixel + 1)
                if py > 0:
                    neighbors.append(pixel - width)
                if py + 1 < height:
                    neighbors.append(pixel + width)
                for neighbor in neighbors:
                    if covered[neighbor]:
                        dst = pixel * 4
                        src = neighbor * 4
                        next_colors[dst:dst+4] = colors[src:src+4]
                        next_covered[pixel] = 1
                        break
        colors, covered = next_colors, next_covered

    image = bpy.data.images.new("KMD_BakedSkin", width=width, height=height, alpha=True)
    image.pixels[:] = colors
    mdl.skinwidth, mdl.skinheight = width, height
    return image


def make_skin(operator, mdl, meshes):
    # Labeled image nodes provide alternative skins. Every material can have
    # nodes named/labeled "KMD Skin 1", "KMD Skin 2", etc.; one atlas is baked
    # per index, preserving a common UV layout across variants.
    variant_indices = set()
    for mesh in meshes:
        for material in mesh.materials:
            labeled = _material_skin_images(material)
            if labeled:
                variant_indices.update(labeled.keys())
            else:
                settings = getattr(material, "kmd_model_io", None)
                assigned = getattr(settings, "skin_index", None) if settings else None
                if assigned is not None:
                    try:
                        variant_indices.add(int(assigned))
                    except (TypeError, ValueError):
                        pass

    if variant_indices:
        skin_count = max(variant_indices)
        if variant_indices != set(range(1, skin_count + 1)):
            operator.report({'ERROR'},
                "KMD skin image nodes must be numbered consecutively from KMD Skin 1")
            return False
        variant_sources = []
        for skin_index in range(1, skin_count + 1):
            images = {}
            for mesh in meshes:
                for material in mesh.materials:
                    image = _material_image(material, skin_index)
                    if image is not None:
                        images[image.as_pointer()] = image
            if not images:
                operator.report({'ERROR'}, "No images found for KMD Skin %d" % skin_index)
                return False
            variant_sources.append(list(images.values()))

        width = max(int(image.size[0]) for images in variant_sources for image in images)
        height = max(int(image.size[1]) for images in variant_sources for image in images)
        mdl.skinwidth, mdl.skinheight = width, height
        for skin_index, images in enumerate(variant_sources, 1):
            if len(images) == 1 and tuple(images[0].size) == (width, height):
                mdl.skins.append(convert_image(images[0], mdl.palette, mdl.is_kmd))
                continue
            try:
                image = _bake_uv_skin(operator, mdl, meshes, skin_index,
                                      (width, height))
            except Exception as err:
                operator.report({'ERROR'},
                    "Could not bake KMD Skin %d: %s" % (skin_index, err))
                return False
            if image is None:
                return False
            mdl.skins.append(convert_image(image, mdl.palette, mdl.is_kmd))
        return True

    # Preserve the historical single-skin path when no KMD Skin N nodes exist.
    unique_images = {}
    for mesh in meshes:
        for material in mesh.materials:
            image = _material_image(material)
            if image is not None:
                unique_images[image.as_pointer()] = image
    if len(unique_images) == 1:
        image = next(iter(unique_images.values()))
        mdl.skinwidth, mdl.skinheight = map(int, image.size)
        mdl.skins.append(convert_image(image, mdl.palette, mdl.is_kmd))
        return True
    if not meshes:
        mdl.skinwidth = mdl.skinheight = 4
        mdl.skins.append(null_skin((4, 4), mdl.is_kmd))
        return True
    try:
        image = _bake_uv_skin(operator, mdl, meshes)
    except Exception as err:
        operator.report({'ERROR'}, "Could not bake selected mesh textures: %s" % err)
        return False
    if image is None:
        return False
    mdl.skins.append(convert_image(image, mdl.palette, mdl.is_kmd))
    return True

def collect_kmd_masks(operator, mdl, normal_map=None):
    count = len(mdl.skins)
    mdl.chrome_masks = [None] * count
    mdl.reflection_masks = [None] * count
    mdl.normal_maps = [None] * count
    if normal_map is None:
        mats = mdl.obj.data.materials
        normal_map = next((getattr(getattr(m, "kmd_model_io", None), "normal_map", None) for m in mats if m and getattr(getattr(m, "kmd_model_io", None), "normal_map", None)), None)
    if normal_map is not None:
        if tuple(normal_map.size) != (mdl.skinwidth, mdl.skinheight):
            operator.report({'ERROR'},
                "Normal map '%s' must match exported skin size %dx%d" %
                (normal_map.name, mdl.skinwidth, mdl.skinheight))
            return False
        normal_image = normal_map.copy()
        try:
            normal_image.colorspace_settings.name = "Non-Color"
        except (AttributeError, TypeError):
            pass
        pixels = convert_image(normal_image, MDL.PALETTE['PAL_QUAKE'], True).pixels
        for i in range(count):
            mdl.normal_maps[i] = bytes(pixels)
    materials = mdl.obj.data.materials

    def find_mask(mat, label):
        if not mat or not mat.use_nodes:
            return None
        for node in mat.node_tree.nodes:
            if node.type == "TEX_IMAGE" and (node.label == label or node.name == label):
                return node.image
        return None

    for i in range(min(count, len(materials))):
        mat = materials[i]
        settings = getattr(mat, "kmd_model_io", None) if mat else None
        for label, setting_name, destination, display in (
                ("KMD Chrome Mask", "chrome_mask", mdl.chrome_masks, "chrome"),
                ("KMD Reflection Mask", "reflection_mask", mdl.reflection_masks, "reflection")):
            image = getattr(settings, setting_name, None) if settings else None
            if image is None:
                image = find_mask(mat, label)
            if image is None:
                continue
            if tuple(image.size) != (mdl.skinwidth, mdl.skinheight):
                operator.report({'ERROR'},
                    "%s mask '%s' must match skin size %dx%d" %
                    (display, image.name, mdl.skinwidth, mdl.skinheight))
                return False
            destination[i] = bytes(convert_image(image, MDL.PALETTE['PAL_QUAKE'], True).pixels)
    return True


def build_tris(meshes):
    # mdl files have a 1:1 relationship between stverts and 3d verts.
    # a bit sucky, but it does allow faces to take less memory
    #
    # modelgen's algorithm for generating UVs is very efficient in that no
    # vertices are duplicated (thanks to the onseam flag), but it can result
    # in fairly nasty UV layouts, and worse: the artist has no control over
    # the layout. However, there seems to be nothing in the mdl format
    # preventing the use of duplicate 3d vertices to allow complete freedom
    # of the UV layout.

    stverts = []
    tris = []
    vertmap = list()    # map mdl vert num to blender vert num (for 3d verts)
    vuvdict = {}

    for m in range(len(meshes)):
        mesh = meshes[m]
        uvfaces = mesh.uv_layers.active.data
        vertmap.append([])
        # Use Blender's evaluated tessellation, not a vertex-zero triangle fan.
        # The fan can choose a different diagonal for concave/non-planar faces
        # and visibly deform those faces in the exported model.
        mesh.calc_loop_triangles()
        for triangle in mesh.loop_triangles:
            # Blender and Quake use opposite triangle winding.
            loop_ids = (triangle.loops[0], triangle.loops[2], triangle.loops[1])
            vertex_ids = (triangle.vertices[0], triangle.vertices[2], triangle.vertices[1])
            tv = []
            for vertex_id, loop_id in zip(vertex_ids, loop_ids):
                vuv = (vertex_id, tuple(uvfaces[loop_id].uv))
                key = (m, vuv)
                if key not in vuvdict:
                    vuvdict[key] = len(stverts)
                    vertmap[m].append(vertex_id)
                    stverts.append(vuv[1])
                tv.append(vuvdict[key])
            tris.append(MDL.Tri(tv))
    return tris, stverts, vertmap

def convert_stverts(mdl, stverts):
    for i, st in enumerate(stverts):
        s, t = st
        # quake textures are top to bottom, but blender images
        # are bottom to top
        s = int(s * (mdl.skinwidth - 1) + 0.5)
        t = int((1 - t) * (mdl.skinheight - 1) + 0.5)
        # ensure st is within the skin
        s = ((s % mdl.skinwidth) + mdl.skinwidth) % mdl.skinwidth
        t = ((t % mdl.skinheight) + mdl.skinheight) % mdl.skinheight
        stverts[i] = MDL.STVert((s, t))

def make_frame(frame, mesh, vertmap):
    #frame = MDL.Frame()
    #frame.name = "frame" + str(idx)

    #if bpy.context.object.data.shape_keys:
    #    shape_keys_amount = len(bpy.context.object.data.shape_keys.key_blocks)
    #    if shape_keys_amount > idx:
    #        frame.name = bpy.context.object.data.shape_keys.key_blocks[idx].name

    for v in vertmap:
        mv = mesh.vertices[v]
        vert = MDL.Vert(tuple(mv.co), map_normal(mv.normal))
        frame.add_vert(vert)
    return frame

def scale_verts(mdl):
    tf = MDL.Frame()
    for f in mdl.frames:
        tf.add_frame(f, 0.0)    # let the frame class do the dirty work for us
    size = Vector(tf.maxs) - Vector(tf.mins)
    rsqr = tuple(map(lambda a, b: max(abs(a), abs(b)) ** 2, tf.mins, tf.maxs))
    mdl.boundingradius = (rsqr[0] + rsqr[1] + rsqr[2]) ** 0.5
    mdl.scale_origin = tf.mins
    mdl.scale = tuple(map(lambda x: x / 255.0, size))
    for f in mdl.frames:
        f.scale(mdl)

def calc_average_area(mdl):
    frame = mdl.frames[0]
    if frame.type:
        frame = frame.frames[0]
    totalarea = 0.0
    for tri in mdl.tris:
        verts = tuple(map(lambda i: frame.verts[i], tri.verts))
        a = Vector(verts[0].r) - Vector(verts[1].r)
        b = Vector(verts[2].r) - Vector(verts[1].r)
        c = a.cross(b)
        totalarea += (c @ c) ** 0.5 / 2.0
    return totalarea / len(mdl.tris)

def get_properties(
            operator,
            mdl,
            palette,
            eyeposition,
            synctype,
            rotate,
            alpha,
            effects,
            xform,
            md16):
    mdl.palette = MDL.PALETTE[palette]
    mdl.eyeposition = eyeposition
    mdl.synctype = MDL.SYNCTYPE[synctype]
    mdl.flags = ((rotate and MDL.EF_ROTATE or 0)
                 | (alpha and MDL.MF_HOLEY or 0)
                 | MDL.EFFECTS[effects])
    if md16:
        mdl.ident = "MD16"

    script = None
    mdl.script = None

    '''
    #tomporarily disabled
    #script = obj.qfmdl.script
    if script:
        try:
            script = bpy.data.texts[script].as_string()
        except KeyError:
            operator.report({'ERROR'},
                            "Script '%s' not found." % script)
            return False
        pl = pldata(script)
        try:
            mdl.script = pl.parse()
        except PListError as err:
            operator.report({'ERROR'}, "Script error: %s." % err)
            return False
    '''
    return True

def process_skin(mdl, skin, ingroup=False):
    if 'skins' in skin:
        if ingroup:
            raise ValueError("nested skin group")
        intervals=['0.0']
        if 'intervals' in skin:
            intervals += list(skin['intervals'])
        intervals = list(map(lambda x: float(x), intervals))
        while len(intervals) < len(skin['skins']):
            intervals.append(intervals[-1] + 0.1)
        sk = MDL.Skin()
        sk.type = 1
        sk.times = intervals[1:len(skin['skins']) + 1]
        sk.skins = []
        for s in skin['skins']:
            sk.skins.append(process_skin(mdl, s, True))
        return sk
    else:
        #FIXME error handling
        name = skin['name']
        image = bpy.data.images[name]
        if hasattr(mdl, 'skinwidth'):
            if (mdl.skinwidth != image.size[0]
                or mdl.skinheight != image.size[1]):
                raise ValueError("%s: different skin size (%d %d) (%d %d)"
                                 % (name, mdl.skinwidth, mdl.skinheight,
                                    int(image.size[0]), int(image.size[1])))
        else:
            mdl.skinwidth, mdl.skinheight = image.size
        sk = convert_image(image, mdl.palette, mdl.is_kmd)
        return sk

def process_frame(mdl, scene, frame, vertmap, ingroup = False,
                  frameno = None, name = 'frame'):
    sc = bpy.context.scene
    if frameno == None:
        frameno = scene.frame_current + scene.frame_subframe
    if 'frameno' in frame:
        frameno = float(frame['frameno'])
    if 'name' in frame:
        name = frame['name']
    if 'frames' in frame:
        if ingroup:
            raise ValueError("nested frames group")
        intervals=['0.0']
        if 'intervals' in frame:
            intervals += list(frame['intervals'])
        intervals = list(map(lambda x: float(x), intervals))
        while len(intervals) < len(frame['frames']) + 1:
            intervals.append(intervals[-1] + 0.1)
        fr = MDL.Frame()
        for i, f in enumerate(frame['frames']):
            fr.add_frame(process_frame(mdl, scene, f, vertmap, True,
                                       frameno + i, name + str(i + 1)),
                         intervals[i + 1])
        if 'intervals' in frame:
            return fr
        mdl.frames += fr.frames[:-1]
        return fr.frames[-1]
    scene.frame_set(int(frameno), frameno - int(frameno))
    mesh = mdl.obj.to_mesh(scene, True, 'PREVIEW') #wysiwyg?
    if mdl.obj.qfmdl.xform:
        mesh.transform(mdl.obj.matrix_world)
    fr = make_frame(mesh, vertmap)
    fr.name = name
    return fr

def name_frame(frame_number, obj=None):
    obj = obj or bpy.context.object
    if obj and obj.type == 'MESH' and obj.data.shape_keys:
        shape_keys_amount = len(obj.data.shape_keys.key_blocks)
        if shape_keys_amount > frame_number:
            return obj.data.shape_keys.key_blocks[frame_number].name
    #else:
    return "frame" + str(frame_number)

def find_kmd_armature(context, mesh_objects):
    armatures = [obj for obj in context.selected_objects if obj.type == 'ARMATURE']
    if not armatures:
        for mesh_obj in mesh_objects:
            armature_mod = next((mod for mod in mesh_obj.modifiers
                                 if mod.type == 'ARMATURE' and mod.object), None)
            if armature_mod:
                armatures.append(armature_mod.object)
                break
    return armatures[0] if armatures else None


def build_kmd_skeleton(operator, context, mdl, mesh_objects, vertmap, armature, poses, export_fps):
    if not armature:
        operator.report({'ERROR'},
                        "Skeletal KMD export needs a selected armature or an armature modifier")
        return False
    source_bones = list(armature.data.bones)
    if not source_bones:
        operator.report({'ERROR'}, "Skeletal KMD export needs at least one armature bone")
        return False
    if len(source_bones) > 256:
        operator.report({'ERROR'}, "KMD skeletal models support at most 256 bones in the engine")
        return False
    bone_index = {bone.name: index for index, bone in enumerate(source_bones)}
    bones = []
    for index, bone in enumerate(source_bones):
        # Match the vertex-frame KMD coordinate convention: the Armature
        # object's transform is baked into the model, so the engine sees both
        # mesh vertices and the rest skeleton in the same model-space basis.
        head = armature.matrix_world @ bone.head_local
        tail = armature.matrix_world @ bone.tail_local
        # Match the normalized vertex coordinates in KMD frames. The reader
        # applies scale and origin when constructing the mesh and armature.
        head = tuple((head[i] - mdl.scale_origin[i]) / mdl.scale[i]
                     if mdl.scale[i] else 0.0 for i in range(3))
        tail = tuple((tail[i] - mdl.scale_origin[i]) / mdl.scale[i]
                     if mdl.scale[i] else 0.0 for i in range(3))
        rest_matrix = armature.matrix_world @ bone.matrix_local
        bone_flags = ((1 if bone.use_connect else 0)
                      | (2 if bone.use_inherit_rotation else 0)
                      | (4 if getattr(bone, "use_local_location", False) else 0)
                      | (8 if getattr(bone, "use_relative_parent", False) else 0))
        bones.append({"name": bone.name,
                      "parent": bone_index[bone.parent.name] if bone.parent else -1,
                      "head": head, "tail": tail,
                      "matrix": tuple(value for row in rest_matrix for value in row),
                      "flags": bone_flags,
                      "inherit_scale": getattr(bone, "inherit_scale", "FULL")})

    weights = []
    for mesh_obj, vertex_map in zip(mesh_objects, vertmap):
        groups = {group.index: bone_index[group.name]
                  for group in mesh_obj.vertex_groups
                  if group.name in bone_index}
        for source_vertex in vertex_map:
            influences = []
            if source_vertex < len(mesh_obj.data.vertices):
                for assignment in mesh_obj.data.vertices[source_vertex].groups:
                    target = groups.get(assignment.group)
                    if target is not None and assignment.weight > 0.0:
                        influences.append((target, float(assignment.weight)))
            weights.append(influences)
    mdl.skeleton = {"bones": bones, "weights": weights, "poses": poses,
                    "frame_interval": 1.0 / export_fps}
    return True


def export_mdl(
    operator,
    context,
    filepath = "",
    palette = 'PAL_QUAKE',
    eyeposition = (0.0, 0.0, 0.0),
    synctype = SYNCTYPE[1],
    rotate = False,
    alpha = False,
    effects = EFFECTS[1],
    xform = True,
    md16 = False,
    kmd = False,
    animation_type = "VERTEX",
    export_fps = "10"
    ):

    print("Start MDL Export...\n")

    mesh_objects = [obj for obj in context.selected_objects if obj.type == 'MESH']
    if not mesh_objects:
        operator.report({'ERROR'}, "Select at least one mesh object to export")
        return {'CANCELLED'}

    active = context.view_layer.objects.active
    if active not in mesh_objects:
        active = mesh_objects[0]

    mdl = MDL(active.name)
    mdl.obj = active
    if kmd:
        mdl.ident = "KMD\0"
        mdl.version = 3
        mdl.is_kmd = True
    if not get_properties(operator, mdl, palette, eyeposition, synctype,
                          rotate, alpha, effects, xform, md16):
        return {'CANCELLED'}
    if kmd and animation_type == "SKELETAL":
        # KMD v3's high flag bit records intent only; bones/weights are not serialized.
        mdl.flags |= (1 << 30)

    # Build the shared UV/triangle layout once from evaluated meshes.
    depsgraph = context.evaluated_depsgraph_get()
    meshes = []
    try:
        for obj in mesh_objects:
            if obj.mode == 'EDIT':
                obj.update_from_editmode()
            evaluated = obj.evaluated_get(depsgraph)
            mesh = evaluated.to_mesh()
            if mesh is None:
                operator.report({'ERROR'}, "Could not evaluate mesh '%s'" % obj.name)
                return {'CANCELLED'}
            meshes.append(mesh)
        if any(active_uv(mesh) is None for mesh in meshes):
            operator.report({'ERROR'}, "Every selected mesh needs an active UV map")
            return {'CANCELLED'}
        mdl.tris, mdl.stverts, vertmap = build_tris(meshes)
        if not mdl.tris:
            operator.report({'ERROR'}, "Selected meshes contain no faces to export")
            return {'CANCELLED'}
        if not make_skin(operator, mdl, meshes):
            return {'CANCELLED'}
    finally:
        for obj in mesh_objects:
            evaluated = obj.evaluated_get(depsgraph)
            if evaluated and evaluated.data:
                try:
                    evaluated.to_mesh_clear()
                except RuntimeError:
                    pass

    # Both animation modes bake the selected mesh into model/world space. The
    # skeletal rest matrices include the Armature object's matching transform.
    original_frame = context.scene.frame_current
    original_subframe = context.scene.frame_subframe
    skeletal = kmd and animation_type == "SKELETAL"
    armature = find_kmd_armature(context, mesh_objects) if skeletal else None
    if skeletal and armature is None:
        operator.report({'ERROR'},
                        "Skeletal KMD export needs a selected armature or an armature modifier")
        return {'CANCELLED'}
    bone_poses = []
    render = context.scene.render
    source_fps = render.fps / render.fps_base if render.fps_base else render.fps
    if source_fps <= 0:
        source_fps = 24.0
    target_fps = float(export_fps) if kmd else source_fps
    if target_fps <= 0:
        target_fps = source_fps
    first_frame = context.scene.frame_start
    last_frame = context.scene.frame_end
    if kmd:
        duration = max(0.0, (last_frame - first_frame) / source_fps)
        sample_count = max(1, int(round(duration * target_fps)) + 1)
        sample_frames = [min(last_frame, first_frame + i * source_fps / target_fps)
                         for i in range(sample_count)]
    else:
        sample_frames = list(range(first_frame, last_frame + 1))
    try:
        for sample_index, sample_frame in enumerate(sample_frames):
            whole_frame = int(sample_frame)
            context.scene.frame_set(whole_frame,
                                    subframe=sample_frame - whole_frame)
            depsgraph = context.evaluated_depsgraph_get()
            # A skeletal model has one static bind mesh; only the bone poses
            # vary by frame. Do not duplicate identical vertex arrays in every
            # frame as the legacy vertex-animation path does.
            frame = MDL.Frame() if not skeletal or not mdl.frames else None
            if frame is not None:
                frame.name = name_frame(sample_index, active)
            if skeletal:
                evaluated_armature = armature.evaluated_get(depsgraph)
                frame_pose = []
                for source_bone in armature.data.bones:
                    pose_bone = evaluated_armature.pose.bones.get(source_bone.name)
                    basis_matrix = (source_bone.matrix_local if pose_bone is None
                                    else pose_bone.matrix_basis)
                    frame_pose.append({"basis": tuple(
                        value for row in basis_matrix for value in row)})
                bone_poses.append(frame_pose)
            if frame is None:
                continue
            for mesh_index, obj in enumerate(mesh_objects):
                if obj.mode == 'EDIT':
                    obj.update_from_editmode()
                evaluated = obj.evaluated_get(depsgraph)
                mesh = obj.data.copy() if skeletal else evaluated.to_mesh()
                try:
                    if len(mesh.vertices) <= max(vertmap[mesh_index], default=-1):
                        operator.report({'ERROR'},
                            "Mesh topology changed during animation for '%s'" % obj.name)
                        return {'CANCELLED'}
                    mesh.transform(evaluated.matrix_world)
                    make_frame(frame, mesh, vertmap[mesh_index])
                finally:
                    if skeletal:
                        bpy.data.meshes.remove(mesh)
                    else:
                        evaluated.to_mesh_clear()
            mdl.frames.append(frame)
    finally:
        context.scene.frame_set(original_frame, subframe=original_subframe)

    convert_stverts(mdl, mdl.stverts)
    mdl.size = calc_average_area(mdl)
    scale_verts(mdl)
    if kmd and animation_type == "SKELETAL":
        if not build_kmd_skeleton(operator, context, mdl, mesh_objects, vertmap,
                                   armature, bone_poses, target_fps):
            return {'CANCELLED'}
        # SKL7 stores one physical bind frame while the header frame count
        # describes the logical pose frames used by gameplay frame ranges.
        mdl.flags |= 1 << 30
    if mdl.is_kmd and not collect_kmd_masks(operator, mdl, getattr(operator, "normal_map", None)):
        return {'CANCELLED'}
    mdl.write(filepath)
    return {'FINISHED'}
