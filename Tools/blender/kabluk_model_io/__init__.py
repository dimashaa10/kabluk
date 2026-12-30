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

# copied from io_scene_obj

# <pep8 compliant>

bl_info = {
    "name": "Kabluk model I/O",
    "author": "DimTenCorp",
    "version": (0, 0, 1),
    "blender": (5, 3, 0),
    "location": "File > Import-Export",
    "description": "Import and export Quake MDL and Kabluk KMD models",
    "warning": "KMD v3 stores per-frame vertex positions as floats",
    #"wiki_url": "https://bitbucket.org/khreathor/mdl-for-blender/wiki/Home",
    "tracker_url": "",
#   "support": 'OFFICIAL',
    "category": "Import-Export"}

# To support reload properly, try to access a package var, if it's there,
# reload everything
if "bpy" in locals():
    import importlib
    if "import_mdl" in locals():
        importlib.reload(import_mdl)
    if "export_mdl" in locals():
        importlib.reload(export_mdl)


import bpy
from bpy.props import BoolProperty, FloatProperty, StringProperty, EnumProperty
from bpy.props import FloatVectorProperty, PointerProperty
from bpy_extras.io_utils import ExportHelper, ImportHelper, path_reference_mode, axis_conversion

PALETTE=(
    ('PAL_QUAKE', "Quake", "Quake palette"),
    ('PAL_QUAKE_NF', "Quake no fullbrights", "Quake no fullbrights palette"),
    ('PAL_HEXEN2', "Hexen 2", "Hexen 2 palette"),
    #('PAL_CUSTOM', "Custom", "Custom palette from file"),
)

SYNCTYPE=(
    ('ST_SYNC', "Synchronized", "Automatic animations are all together"),
    ('ST_RAND', "Random", "Automatic animations have random offsets"),
)

EFFECTS=(
    ('EF_NONE', "None", "No effects"),
    ('EF_ROCKET', "Rocket", "Leave a rocket trail"),
    ('EF_GRENADE', "Grenade", "Leave a grenade trail"),
    ('EF_GIB', "Gib", "Leave a trail of blood"),
    ('EF_TRACER', "Tracer", "Green split trail"),
    ('EF_ZOMGIB', "Zombie Gib", "Leave a smaller blood trail"),
    ('EF_TRACER2', "Tracer 2", "Orange split trail + rotate"),
    ('EF_TRACER3', "Tracer 3", "Purple split trail"),
)

class QFMDLSettings(bpy.types.PropertyGroup):
    palette: EnumProperty(
        items=PALETTE,
        name="Palette",
        description="Palette")
    eyeposition: FloatVectorProperty(
        name="Eye Position",
        description="View possion relative to object origin")
    synctype: EnumProperty(
        items=SYNCTYPE,
        name="Sync Type",
        description="Add random time offset for automatic animations")
    rotate: BoolProperty(
        name="Rotate",
        description="Rotate automatically (for pickup items)")
    alpha: BoolProperty(
        name="Transparency",
        description="Enable transparency using color index 255",
        default=False)
    effects: EnumProperty(
        items=EFFECTS,
        name="Effects",
        description="Particle trail effects")

    #doesn't work :(
    #script = PointerProperty(
    #    type=bpy.types.Object,
    #    name="Script",
    #    description="Script for animating frames and skins")

    xform: BoolProperty(
        name="Auto transform",
        description="Auto-apply location/rotation/scale when exporting",
        default=True)
    md16: BoolProperty(
        name="16-bit",
        description="16 bit vertex coordinates: QuakeForge only")
    xform: BoolProperty(
        name="Auto transform",
        description="Auto-apply location/rotation/scale when exporting",
        default=True)
    md16: BoolProperty(
        name="16-bit",
        description="16 bit vertex coordinates: QuakeForge only")
    #script = StringProperty(
    #    name="Script",
    #    description="Script for animating frames and skins")

class KMDMaterialSettings(bpy.types.PropertyGroup):
    normal_map: PointerProperty(
        name="Normal Map",
        description="Tangent-space normal map for KMD skin export",
        type=bpy.types.Image)
    chrome_mask: PointerProperty(
        name="Chrome Mask",
        description="Optional UV-space mask image for the chrome overlay",
        type=bpy.types.Image)
    reflection_mask: PointerProperty(
        name="Reflection Mask",
        description="Optional UV-space mask image for reflections",
        type=bpy.types.Image)


class MATERIAL_PT_KMDMasks(bpy.types.Panel):
    bl_label = "Kabluk KMD Effect Masks"
    bl_space_type = 'PROPERTIES'
    bl_region_type = 'WINDOW'
    bl_context = 'material'

    @classmethod
    def poll(cls, context):
        return context.material is not None

    def draw(self, context):
        settings = context.material.kmd_model_io
        layout = self.layout
        layout.label(text="Optional, per-skin UV masks (red channel)")
        layout.prop(settings, "chrome_mask")
        layout.prop(settings, "reflection_mask")
        layout.prop(settings, "normal_map")


class ImportMDL6(bpy.types.Operator, ImportHelper):
    '''Load a Quake MDL (v6) File'''
    bl_idname = "import_mesh.quake_mdl_v6"
    bl_label = "Import MDL"
    bl_options = {'PRESET'}

    filename_ext = ".mdl"
    filter_glob: StringProperty(default="*.mdl", options={'HIDDEN'})

    palette: EnumProperty(
        items=PALETTE,
        name="Palette",
        description="Palette")

    def execute(self, context):
        from . import import_mdl
        keywords = self.as_keywords (ignore=("filter_glob",))
        return import_mdl.import_mdl(self, context, **keywords)

class ExportMDL6(bpy.types.Operator, ExportHelper):
    '''Save a Quake MDL (v6) File'''

    bl_idname = "export_mesh.quake_mdl_v6"
    bl_label = "Export MDL"
    bl_options = {'PRESET'}

    filename_ext = ".mdl"
    filter_glob: StringProperty(default="*.mdl", options={'HIDDEN'})

    palette: EnumProperty(
        items=PALETTE,
        name="Palette",
        description="Palette")
    eyeposition: FloatVectorProperty(
        name="Eye Position",
        description="View possion relative to object origin")
        #default = bpy.context.active_object.qfmdl.eyeposition)
    synctype: EnumProperty(
        items=SYNCTYPE,
        name="Sync Type",
        description="Add random time offset for automatic animations")
    rotate: BoolProperty(
        name="Rotate",
        description="Rotate automatically (for pickup items)",
        default=False)
    alpha: BoolProperty(
        name="Transparency",
        description="Enable transparency using color index 255",
        default=False)
    effects: EnumProperty(
        items=EFFECTS,
        name="Effects",
        description="Particle trail effects")
    xform: BoolProperty(
        name="Auto transform",
        description="Auto-apply location/rotation/scale when exporting",
        default=True)
    md16: BoolProperty(
        name="16-bit",
        description="16 bit vertex coordinates: QuakeForge only")

    @classmethod
    def poll(cls, context):
        return (context.active_object != None
                and type(context.active_object.data) == bpy.types.Mesh)

    def execute(self, context):
        from . import export_mdl
        keywords = self.as_keywords (ignore=("check_existing", "filter_glob"))
        return export_mdl.export_mdl(self, context, **keywords)

    '''
    def invoke(self, context, event):
        self.eyeposition = bpy.context.active_object.qfmdl.eyeposition
        return {'FINISHED'}
    '''



class ImportKMD(bpy.types.Operator, ImportHelper):
    """Load a Kabluk Model (.kmd) file."""
    bl_idname = "import_mesh.kabluk_kmd"
    bl_label = "Import KMD"
    bl_options = {'PRESET'}
    filename_ext = ".kmd"
    filter_glob: StringProperty(default="*.kmd", options={'HIDDEN'})

    def execute(self, context):
        from . import import_mdl
        return import_mdl.import_mdl(self, context, self.filepath)


class ExportKMD(bpy.types.Operator, ExportHelper):
    """Save a Kabluk Model (.kmd) file with inline RGB/RGBA skins."""
    bl_idname = "export_mesh.kabluk_kmd"
    bl_label = "Export KMD"
    bl_options = {'PRESET'}
    filename_ext = ".kmd"
    filter_glob: StringProperty(default="*.kmd", options={'HIDDEN'})
    eyeposition: FloatVectorProperty(name="Eye Position", default=(0.0, 0.0, 0.0))
    synctype: EnumProperty(items=SYNCTYPE, name="Sync Type")
    rotate: BoolProperty(name="Rotate", default=False)
    alpha: BoolProperty(name="Transparency", default=False)
    effects: EnumProperty(items=EFFECTS, name="Effects")
    xform: BoolProperty(name="Auto transform", default=True)
    animation_type: EnumProperty(
        name="Animation Type",
        description="Choose vertex-frame or skeletal KMD animation",
        items=(("VERTEX", "Vertex Frames", "Per-frame vertex positions"),
               ("SKELETAL", "Skeletal", "Bone-based animation")),
        default="VERTEX")
    normal_map: PointerProperty(
        name="Normal Map",
        description="Optional tangent-space normal map for KMD; size must match the skin and use Non-Color data",
        type=bpy.types.Image)
    animation_fps: EnumProperty(
        name="Animation FPS",
        description="Resample the scene animation at this rate when exporting KMD",
        items=(("10", "10 FPS", "Traditional Quake animation sampling"),
               ("30", "30 FPS", "Sample animation at 30 frames per second"),
               ("60", "60 FPS", "Sample animation at 60 frames per second")),
        default="10")

    def draw(self, context):
        layout = self.layout
        layout.prop(self, "animation_type")
        layout.prop(self, "animation_fps", text="Animation FPS")
        layout.prop(self, "normal_map")
        layout.prop(self, "eyeposition")
        layout.prop(self, "synctype")
        layout.prop(self, "rotate")
        layout.prop(self, "alpha")
        layout.prop(self, "effects")
        layout.prop(self, "xform")

    @classmethod
    def poll(cls, context):
        # A rig may be active while its skinned mesh is also selected.
        # Export still requires at least one selected mesh; the armature is
        # accepted as the active object but is not serialized yet.
        return any(obj.type == 'MESH' for obj in context.selected_objects)

    def execute(self, context):
        from . import export_mdl
        keywords = self.as_keywords(ignore=("check_existing", "filter_glob"))
        keywords["kmd"] = True
        keywords["export_fps"] = keywords.pop("animation_fps", self.animation_fps)
        return export_mdl.export_mdl(self, context, **keywords)

class OBJECT_PT_MDLPanel(bpy.types.Panel):
    bl_label = "MDL Properties"
    bl_space_type = 'PROPERTIES'
    bl_region_type = 'WINDOW'
    bl_context = 'object'
    bl_options = {'DEFAULT_CLOSED'}

    @classmethod
    def poll(cls, context):
        obj = context.active_object
        return obj and obj.type == 'MESH'

    def draw_header(self, context):
        layout = self.layout
        obj = context.object
        layout.prop(obj, "select", text="")

    def draw(self, context):
        layout = self.layout
        obj = context.active_object
        layout.prop(obj.qfmdl, "palette")
        layout.prop(obj.qfmdl, "eyeposition")
        layout.prop(obj.qfmdl, "synctype")
        layout.prop(obj.qfmdl, "rotate")
        layout.prop(obj.qfmdl, "effects")
        layout.prop(obj.qfmdl, "script")
        layout.prop(obj.qfmdl, "xform")
        layout.prop(obj.qfmdl, "md16")


def menu_func_import(self, context):
    self.layout.operator(ImportMDL6.bl_idname, text="Quake MDL (.mdl)")


def menu_func_export(self, context):
    self.layout.operator(ExportMDL6.bl_idname, text="Quake MDL (.mdl)")
    self.layout.operator(ExportKMD.bl_idname, text="Kabluk Model (.kmd)")

def menu_func_import_kmd(self, context):
    self.layout.operator(ImportKMD.bl_idname, text="Kabluk Model (.kmd)")

classes = (
    QFMDLSettings,
    KMDMaterialSettings,
    MATERIAL_PT_KMDMasks,
    #OBJECT_PT_MDLPanel,
    ImportMDL6,
    ExportMDL6,
    ImportKMD,
    ExportKMD
)

def register():
    for cls in classes:
        bpy.utils.register_class(cls)

    bpy.types.Object.qfmdl = PointerProperty(type=QFMDLSettings)
    bpy.types.Material.kmd_model_io = PointerProperty(type=KMDMaterialSettings)

    bpy.types.TOPBAR_MT_file_import.append(menu_func_import)
    bpy.types.TOPBAR_MT_file_import.append(menu_func_import_kmd)
    bpy.types.TOPBAR_MT_file_export.append(menu_func_export)

def unregister():
    for cls in reversed(classes):
        bpy.utils.unregister_class(cls)

    bpy.types.TOPBAR_MT_file_import.remove(menu_func_import)
    bpy.types.TOPBAR_MT_file_import.remove(menu_func_import_kmd)
    bpy.types.TOPBAR_MT_file_export.remove(menu_func_export)
    del bpy.types.Material.kmd_model_io
    del bpy.types.Object.qfmdl

if __name__ == "__main__":
    register()
