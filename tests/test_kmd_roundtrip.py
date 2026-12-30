#!/usr/bin/env python3
"""Binary round-trip tests for the current Blender-side KMD format."""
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
    def make_model(self, channels=4):
        model = MDL("roundtrip")
        model.ident = "KMD\0"
        model.is_kmd = True
        model.version = 3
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
        model.chrome_masks = [bytes([10, 20, 30, 255] * 4)]
        model.reflection_masks = [bytes([90, 80, 70, 255] * 4)]

        model.stverts = [MDL.STVert((0, 0)), MDL.STVert((1, 0)), MDL.STVert((0, 1))]
        model.tris = [MDL.Tri((0, 1, 2))]
        frame = MDL.Frame()
        frame.type = 0
        frame.name = "pose"
        frame.mins = (0, 0, 0)
        frame.maxs = (1, 1, 1)
        frame.verts = [
            MDL.Vert((0.125, -2.375, 0.0), 0),
            MDL.Vert((1.0625, 0.0, 0.0), 12),
            MDL.Vert((0.0, 0.0, 0.33333334), 24),
        ]
        model.frames = [frame]
        return model

    def roundtrip(self, source):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "roundtrip.kmd"
            source.write(str(path))
            result = MDL()
            self.assertIsNotNone(result.read(str(path)))
            return result

    def test_v3_roundtrips_fractional_geometry_and_masks(self):
        source = self.make_model()
        result = self.roundtrip(source)
        self.assertEqual(result.version, 3)
        self.assertEqual(result.skins[0].pixels, source.skins[0].pixels)
        self.assertEqual(result.chrome_masks, source.chrome_masks)
        self.assertEqual(result.reflection_masks, source.reflection_masks)
        for actual, expected in zip(result.frames[0].verts, source.frames[0].verts):
            for actual_coord, expected_coord in zip(actual.r, expected.r):
                self.assertAlmostEqual(actual_coord, expected_coord, places=6)
            self.assertEqual(actual.ni, expected.ni)
        self.assertNotEqual(result.frames[0].verts[0].r[0], int(result.frames[0].verts[0].r[0]))

    def test_v3_roundtrips_rgb_skin(self):
        source = self.make_model(channels=3)
        result = self.roundtrip(source)
        self.assertEqual(result.skins[0].channels, 3)
        self.assertEqual(result.skins[0].pixels, source.skins[0].pixels)

    def test_v3_roundtrips_multiple_alternate_skins(self):
        source = self.make_model()
        second = MDL.Skin()
        second.type = 0
        second.channels = 4
        second.pixels = bytes(reversed(range(16)))
        source.skins.append(second)
        source.chrome_masks.append(None)
        source.reflection_masks.append(None)
        source.normal_maps = [None, None]
        result = self.roundtrip(source)
        self.assertEqual(len(result.skins), 2)
        self.assertEqual(result.skins[0].pixels, source.skins[0].pixels)
        self.assertEqual(result.skins[1].pixels, source.skins[1].pixels)

    def test_legacy_versions_are_rejected(self):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "old.kmd"
            path.write_bytes(b"KMD\0" + (1).to_bytes(4, "little", signed=True))
            self.assertIsNone(MDL().read(str(path)))


if __name__ == "__main__":
    unittest.main()
