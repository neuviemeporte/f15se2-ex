"""Tests on the original game files, which are not in the repository.

They are read from F15SE2_DIR, or else from build/ where the game looks for them too.
"""

from __future__ import annotations

import copy
import os
import tempfile
import unittest
from pathlib import Path

from f15assets import build_3dg, build_3dt, build_wld, check_3dg, check_3dt, check_theater, check_wld
from f15assets import decode_pic_asset, encode_pic_asset, parse_3d3, parse_3dg, parse_3dt, parse_wld
from f15assets.io import from_base64, to_base64
from tools.f15assets import cli

ASSET_ROOT = Path(os.environ.get("F15SE2_DIR") or Path(__file__).resolve().parents[3] / "build")
HAS_ASSETS = ASSET_ROOT.is_dir() and any(path.name.upper() == "15FLT.3D3" for path in ASSET_ROOT.iterdir())

THEATERS = {"LIBYA": "LB", "GULF": "PG", "VN": "VN", "ME": "ME", "NC": "NC", "CE": "CE", "JP": "JP"}


def _assets(*suffixes: str) -> list[Path]:
    return sorted(path for path in ASSET_ROOT.iterdir() if path.suffix.upper() in suffixes)


def _read(name: str) -> bytes:
    return next(path for path in ASSET_ROOT.iterdir() if path.name.upper() == name).read_bytes()


def _theater(wld: str) -> tuple[dict, dict, dict]:
    tile = THEATERS[wld]
    return parse_wld(_read(f"{wld}.WLD")), parse_3dt(_read(f"{tile}.3DT")), parse_3dg(_read(f"{tile}.3DG"))


@unittest.skipIf(not HAS_ASSETS, f"no game files in {ASSET_ROOT}")
class FullAssetRoundTripTest(unittest.TestCase):
    def _regular_images(self) -> list[Path]:
        paths = [path for path in _assets(".PIC", ".SPR") if path.name.upper() not in cli.UNWRITABLE_PICS]
        self.assertEqual(len(paths), 27)
        return paths

    def test_images_reencode_to_the_original(self) -> None:
        for path in self._regular_images():
            with self.subTest(path=path.name):
                record = decode_pic_asset(path.read_bytes())
                del record["compressed_payload_base64"]
                self.assertEqual(encode_pic_asset(record), path.read_bytes())

    def test_images_through_png(self) -> None:
        with tempfile.TemporaryDirectory() as workdir:
            png, json_path, out = (Path(workdir) / name for name in ("a.png", "a.json", "a.pic"))
            for path in self._regular_images():
                with self.subTest(path=path.name):
                    self.assertEqual(cli.main(["decode", str(path), str(json_path), "--png", str(png)]), 0)
                    for extra in ([], ["--sidecar", str(json_path)]):
                        self.assertEqual(cli.main(["encode", str(png), str(out), *extra]), 0)
                        self.assertEqual(out.read_bytes(), path.read_bytes())

    def test_special_images_decode(self) -> None:
        for path in _assets(".PIC", ".SPR"):
            if path.name.upper() in cli.UNWRITABLE_PICS:
                with self.subTest(path=path.name):
                    payload = decode_pic_asset(path.read_bytes(), source_name=path.name)
                    self.assertEqual(payload["format"], "PIC")

    def test_3d3_decode(self) -> None:
        paths = _assets(".3D3")
        self.assertTrue(paths)
        for path in paths:
            with self.subTest(path=path.name):
                self.assertEqual(parse_3d3(path.read_bytes())["format"], "3D3")

    def test_world_files_rebuild_to_the_original(self) -> None:
        formats = {
            ".WLD": (parse_wld, check_wld, build_wld),
            ".3DT": (parse_3dt, check_3dt, build_3dt),
            ".3DG": (parse_3dg, check_3dg, build_3dg),
        }
        paths = _assets(*formats)
        self.assertEqual(len(paths), 21)
        for path in paths:
            with self.subTest(path=path.name):
                parse, check, build = formats[path.suffix.upper()]
                payload = parse(path.read_bytes())
                self.assertEqual(check(payload), [])
                self.assertEqual(build(payload), path.read_bytes())

    def test_original_theaters_have_targets(self) -> None:
        for name in THEATERS:
            with self.subTest(theater=name):
                self.assertEqual(check_theater(*_theater(name), desert_storm=name == "JP"), [])

    def test_theater_without_usable_targets(self) -> None:
        world, tiles, grid = _theater("VN")

        no_types = dict(world, mission_object_type_table=to_base64(bytes(100)))
        self.assertIn("none of the shapes", check_theater(no_types, tiles, grid)[0])

        # Objects of one shape only: a second target is never different enough.
        types = from_base64(world["mission_object_type_table"])
        used = {o["shape_word"] for lvl in (1, 2) for t in tiles["levels"][lvl]["objects"] for o in t["objects"]}
        shape = next(s for s in sorted(used) if types[s] in (1, 2, 3, 4, 5, 6, 7))
        one_type = bytes(value if index == shape else 0 for index, value in enumerate(types))
        empty = copy.deepcopy(world)
        for obj in empty["world_objects"]:
            obj["x_coord"] = obj["y_coord"] = 0
        empty["mission_object_type_table"] = to_base64(one_type)
        self.assertIn("two targets", check_theater(empty, tiles, grid)[0])


if __name__ == "__main__":
    unittest.main()
