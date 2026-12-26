from __future__ import annotations

import contextlib
import copy
import io
import json
import random
import tempfile
import unittest
from pathlib import Path

from PIL import Image

from f15assets import build_3dg, build_3dt, build_wld, check_3dg, check_3dt, check_wld
from f15assets import decode_pic_asset, encode_pic_asset, parse_3dg, parse_3dt, parse_wld
from f15assets.io import from_base64, to_base64
from f15assets.pic import to_png_data
from tools.f15assets import cli

SIZE = 320 * 200


def _record(pixels: bytes, mode: str, max_width: int = 11) -> dict:
    return {"bitstream_mode": mode, "max_lzw_width": max_width, "pixels_base64": to_base64(pixels)}


def _world() -> dict:
    """A small world that the game can make missions in."""

    def site(x: int, y: int, shape: int, flags: int = 0) -> dict:
        return {
            "unitRef": 1, "x_coord": x, "y_coord": y, "unitType": 0,
            "targetFlags": flags, "occupantType": 0, "patrolCount": 0, "objectIdx": shape,
        }

    objects = [site(0, 0, 0) for _ in range(3)]
    objects += [site(0x2000, 0x2000, 1), site(0x2800, 0x2000, 2), site(0x3000, 0x3000, 3, 0x401)]
    return {
        "format": "WLD",
        "terrain_target_ids": {"land": 0, "water": 0},
        "read_item_size": len(objects),
        "ground_unit_count": 5,
        "world_object_count": 5,
        "world_objects": objects,
        "flight_units": [],
        "shape_target_category_table": to_base64(bytes(100)),
        "kill_tally_or_unit_flags": to_base64(bytes(100)),
        "mission_object_type_table": to_base64(bytes([0, 1, 2]) + bytes(97)),
        "terrain_grid": to_base64(bytes(256)),
        "name_table": to_base64(b"\0Hanoi\0Haiphong\0\0\0"),
        "name_strings": ["", "Hanoi", "Haiphong", "", ""],
    }


def _tiles() -> dict:
    def tile(index: int, *shapes: int) -> dict:
        objects = [{"x": i * 64, "y": 0, "z": 0, "shape_word": s} for i, s in enumerate(shapes)]
        return {"tile_index": index, "objects": objects}

    levels = [{"level": n, "objects": [tile(0)]} for n in range(5)]
    levels[2]["objects"] = [tile(0, 1, 2)]
    return {"format": "3DT", "levels": levels}


def _grid() -> dict:
    return {
        "format": "3DG",
        "level4_top_grid": [0] * 16,
        "level3_grid": [0] * 256,
        "level2_subgrid": [0] * 512,
        "level1_subgrid": [0] * 512,
        "level0_subgrid": [0] * 512,
    }


class EncodeTest(unittest.TestCase):
    def setUp(self) -> None:
        workdir = tempfile.TemporaryDirectory()
        self.addCleanup(workdir.cleanup)
        self.dir = Path(workdir.name)

    def _run(self, *args: object) -> tuple[int, str]:
        stderr = io.StringIO()
        with contextlib.redirect_stderr(stderr):
            result = cli.main([str(arg) for arg in args])
        return result, stderr.getvalue()

    def _json(self, name: str, payload: dict) -> Path:
        path = self.dir / name
        path.write_text(json.dumps(payload), encoding="utf-8")
        return path

    def _png(self, pixels: bytes, depth: int) -> Path:
        path = self.dir / "image.png"
        to_png_data(pixels, index_bit_depth=depth).save(path)
        return path

    def test_compression_roundtrip(self) -> None:
        rng = random.Random(1)
        images = {
            "noise": rng.randbytes(SIZE),  # fills the dictionary many times
            "one color": bytes(SIZE),
            "marker": bytes([0x90]) * SIZE,
            "short runs": b"".join(bytes([rng.choice(b"\x00\x09\x90")]) * rng.randint(1, 6) for _ in range(SIZE))[:SIZE],
            "long runs": b"".join(bytes([n % 256]) * (253 + n % 6) for n in range(260))[:SIZE],
        }
        for name, pixels in images.items():
            for max_width in (9, 10, 11, 12):
                with self.subTest(image=name, mode="byte", max_width=max_width):
                    decoded = decode_pic_asset(encode_pic_asset(_record(pixels, "byte", max_width)))
                    self.assertEqual(decoded["bitstream_mode"], "byte")
                    self.assertTrue(from_base64(decoded["pixels_base64"]) == pixels)
            nibbles = bytes(value & 0xF for value in pixels)
            with self.subTest(image=name, mode="nibble"):
                decoded = decode_pic_asset(encode_pic_asset(_record(nibbles, "nibble")))
                self.assertEqual(decoded["bitstream_mode"], "nibble")
                self.assertTrue(from_base64(decoded["pixels_base64"]) == nibbles)

    def test_png(self) -> None:
        out = self.dir / "NEW.PIC"
        for mode, colors in (("nibble", 16), ("byte", 256)):
            with self.subTest(mode=mode):
                pixels = bytes(i // 7 % colors for i in range(SIZE))
                self.assertEqual(self._run("encode", self._png(pixels, 4 if colors == 16 else 8), out), (0, ""))
                decoded = decode_pic_asset(out.read_bytes())
                self.assertEqual(decoded["bitstream_mode"], mode)
                self.assertTrue(from_base64(decoded["pixels_base64"]) == pixels)

    def test_png_uses_the_palette_of_the_sidecar(self) -> None:
        palette = bytes(255 - i // 3 for i in range(768))
        pixels = bytes(i % 256 for i in range(SIZE))
        sidecar = self._json(
            "a.json",
            {"format": "PIC", "bitstream_mode": "byte", "max_lzw_width": 12, "palette_rgb8_base64": to_base64(palette)},
        )
        png = self.dir / "a.png"
        to_png_data(pixels, palette=list(palette)).save(png)
        out = self.dir / "A.PIC"
        self.assertEqual(self._run("encode", png, out)[0], 1)
        self.assertEqual(self._run("encode", png, out, "--sidecar", sidecar), (0, ""))
        self.assertEqual(decode_pic_asset(out.read_bytes())["max_lzw_width"], 12)

    def test_unsuitable_png_is_refused(self) -> None:
        image = to_png_data(bytes(i % 16 for i in range(SIZE)), index_bit_depth=4)
        recolored = image.copy()
        recolored.putpalette([1, 2, 3] * 256)
        out = self.dir / "NEW.PIC"
        for name, bad, message in (
            ("size", image.crop((0, 0, 320, 199)), "must be 320x200"),
            ("true color", image.convert("RGB"), "must be an indexed"),
            ("palette", recolored, "does not have the game's palette"),
        ):
            with self.subTest(problem=name):
                bad.save(self.dir / "bad.png")
                result, error = self._run("encode", self.dir / "bad.png", out)
                self.assertEqual(result, 1)
                self.assertIn(message, error)
                self.assertFalse(out.exists())

    def test_other_image_layouts_are_refused(self) -> None:
        png = self._png(bytes(SIZE), 4)
        for name in ("title640.pic", "1.PIC"):
            with self.subTest(name=name):
                self.assertIn("own image layout", self._run("encode", png, self.dir / name)[1])

    def test_world_files(self) -> None:
        for name, payload, parse, build in (
            ("LIBYA.WLD", _world(), parse_wld, build_wld),
            ("lb.3dt", _tiles(), parse_3dt, build_3dt),
            ("LB.3DG", _grid(), parse_3dg, build_3dg),
        ):
            out = self.dir / name
            result, error = self._run("encode", self._json("in.json", payload), out)
            self.assertEqual(result, 0, error)
            self.assertEqual(out.read_bytes(), build(payload))
            self.assertEqual(build(parse(out.read_bytes())), out.read_bytes())
            # Only the last one has the other two files next to it.
            self.assertEqual("warning" in error, name != "LB.3DG")

        world = _world()
        world["mission_object_type_table"] = to_base64(bytes(100))
        before = (self.dir / "LIBYA.WLD").read_bytes()
        result, error = self._run("encode", self._json("in.json", world), self.dir / "LIBYA.WLD")
        self.assertEqual(result, 1)
        self.assertIn("none of the shapes", error)
        self.assertEqual((self.dir / "LIBYA.WLD").read_bytes(), before)

    def test_wrong_format_is_refused(self) -> None:
        source = self._json("in.json", _world())
        self.assertIn("holds WLD data", self._run("encode", source, self.dir / "LB.3DT")[1])
        self.assertIn("Blender", self._run("encode", source, self.dir / "LB.3D3")[1])
        self.assertIn("from a PNG", self._run("encode", source, self.dir / "A.PIC")[1])

    def test_edited_names(self) -> None:
        world = _world()
        size = len(build_wld(world))
        world["name_strings"][1] = "Hue"
        self.assertEqual(check_wld(world), [])
        data = build_wld(world)
        self.assertEqual(len(data), size)
        self.assertEqual(parse_wld(data)["name_strings"][:3], ["", "Hue", "Haiphong"])

        world["name_strings"][1] = "A longer name than before"
        self.assertEqual(parse_wld(build_wld(world))["name_strings"][:3], ["", "A longer name than before", "Haiphong"])

    def test_bad_world_is_refused(self) -> None:
        self.assertEqual(check_wld(_world()), [])

        def set_object(index: int, **fields: int):
            return lambda world: world["world_objects"][index].update(fields)

        for message, edit in (
            ("read_item_size", lambda world: world["world_objects"].pop()),
            ("objectIdx is not a shape", set_object(3, objectIdx=97)),
            ("unitRef is not a name", set_object(3, unitRef=100)),
            ("unitType is not a site type", set_object(3, unitType=16)),
            ("x_coord must be a whole number", set_object(3, x_coord=70000)),
            ("no base", set_object(5, targetFlags=0)),
            ("no free cell", lambda world: world.update(terrain_grid=to_base64(bytes([1]) * 256))),
            ("terrain_grid must be 256 bytes", lambda world: world.update(terrain_grid=to_base64(bytes(255)))),
            ("longer than 30", lambda world: world["name_strings"].__setitem__(1, "x" * 31)),
            ("room for 749", lambda world: world.update(name_strings=["x" * 30] * 25)),
        ):
            with self.subTest(problem=message):
                world = copy.deepcopy(_world())
                edit(world)
                self.assertIn(message, "\n".join(check_wld(world)))

    def test_patrols_need_a_place(self) -> None:
        world = _world()
        fields = ("waypointIdx", "x", "y", "altitude", "xPrecise", "yPrecise", "heading", "pitch", "roll",
                  "planeType", "flags", "maxSpeed", "fuel", "weaponType", "terrainColor", "damage")
        world["flight_units"] = [dict.fromkeys(fields, 0) for _ in range(5)]
        world["flight_units"][0]["flags"] = 0x80
        self.assertEqual(check_wld(world), [])
        for obj in world["world_objects"][3:5]:
            obj["targetFlags"] = 0x100
        self.assertIn("no place for patrols", check_wld(world)[0])

    def test_bad_tiles_and_grid_are_refused(self) -> None:
        self.assertEqual(check_3dt(_tiles()), [])
        self.assertEqual(check_3dg(_grid()), [])

        tiles = _tiles()
        tiles["levels"][2]["objects"][0]["objects"][0]["shape_word"] = 97
        self.assertIn("not a shape", check_3dt(tiles)[0])
        tiles = _tiles()
        tiles["levels"][2]["objects"][0]["objects"] *= 251
        self.assertIn("room for 501", check_3dt(tiles)[0])
        tiles = _tiles()
        tiles["levels"][0]["objects"][0]["tile_index"] = 1
        self.assertIn("cannot be moved", check_3dt(tiles)[0])

        grid = _grid()
        grid["level3_grid"][5] = 32
        self.assertIn("level3_grid cell 5", check_3dg(grid)[0])


if __name__ == "__main__":
    unittest.main()
