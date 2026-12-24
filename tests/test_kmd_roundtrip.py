#!/usr/bin/env python3
"""Binary format round-trip tests for KMD v1/v2 (no Blender runtime needed)."""
import importlib.util
from pathlib import Path
import tempfile
import unittest


MODULE_PATH = Path(__file__).resolve().parents[1] / "Tools/blender/kabluk_model_io/mdl.py"
SPEC = importlib.util.spec_from_file_location("kabluk_mdl", MODULE_PATH)
mdl_module = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(mdl_module)
MDL = mdl_module.MDL


class KMDRoundTripTests(unittest.TestCase):
    def make_model(self, version, channels=4):
        model = MDL("roundtrip")
        model.ident = "KMD\0"
        model.is_kmd = True
        model.version = version
        model.scale = (1.0, 1.0, 1.0)
        model.scale_origin = (0.0, 0.0, 0.0)
        model.boundingradius = 1.0
        model.eyeposition = (0.0, 0.0, 0.0)
        model.skinwidth = model.skinheight = 2

        skin = MDL.Skin()
        skin.type = 0
        skin.channels = channels
        skin.pixels = bytes(range(2 * 2 * channels))
        model.skins = [skin]
        model.chrome_masks = [bytes([10, 20, 30, 255] * 4)] if version >= 2 else []
        model.reflection_masks = [bytes([90, 80, 70, 255] * 4)] if version >= 2 else []

        model.stverts = [MDL.STVert((0, 0)), MDL.STVert((1, 0)), MDL.STVert((0, 1))]
        model.tris = [MDL.Tri((0, 1, 2))]
        frame = MDL.Frame()
        frame.type = 0
        frame.name = "pose"
        frame.mins = (0, 0, 0)
        frame.maxs = (1, 1, 1)
        frame.verts = [MDL.Vert((0, 0, 0), 0), MDL.Vert((1, 0, 0), 0), MDL.Vert((0, 1, 0), 0)]
        model.frames = [frame]
        return model

    def roundtrip(self, source):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "roundtrip.kmd"
            source.write(str(path))
            result = MDL()
            self.assertIsNotNone(result.read(str(path)))
            return result

    def test_v1_rgba_remains_compatible_without_mask_section(self):
        source = self.make_model(1)
        result = self.roundtrip(source)
        self.assertEqual(result.version, 1)
        self.assertEqual(result.skins[0].pixels, source.skins[0].pixels)
        self.assertEqual(result.chrome_masks, [None])
        self.assertEqual(result.reflection_masks, [None])

    def test_v2_roundtrips_embedded_masks(self):
        source = self.make_model(2)
        result = self.roundtrip(source)
        self.assertEqual(result.version, 2)
        self.assertEqual(result.skins[0].pixels, source.skins[0].pixels)
        self.assertEqual(result.chrome_masks, source.chrome_masks)
        self.assertEqual(result.reflection_masks, source.reflection_masks)

    def test_v2_accepts_rgb_skin_and_rgba_masks(self):
        source = self.make_model(2, channels=3)
        result = self.roundtrip(source)
        self.assertEqual(result.skins[0].channels, 3)
        self.assertEqual(result.skins[0].pixels, source.skins[0].pixels)
        self.assertEqual(result.chrome_masks, source.chrome_masks)
        self.assertEqual(result.reflection_masks, source.reflection_masks)


if __name__ == "__main__":
    unittest.main()
