#!/usr/bin/env python3
from __future__ import annotations

import argparse
import json
import sys
from pathlib import Path
from typing import Any, Dict, Optional

try:
    from tools.f15assets.f15assets import (
        decode_pic_asset,
        decode_title640_pic_asset,
        parse_3d3,
        export_3d3_to_gltf,
        export_3d3_to_glb,
        parse_3dg,
        parse_3dt,
        parse_wld,
        export_fonts,
        export_sounds,
        build_3dg,
        build_3dt,
        build_wld,
        check_3dg,
        check_3dt,
        check_theater,
        check_wld,
        encode_pic_asset,
        png_to_pic_record,
    )
    from tools.f15assets.f15assets.pic import to_png_data
    from tools.f15assets.f15assets.io import from_base64, to_base64
except ModuleNotFoundError:
    from f15assets import (
        decode_pic_asset,
        decode_title640_pic_asset,
        parse_3d3,
        export_3d3_to_gltf,
        export_3d3_to_glb,
        parse_3dg,
        parse_3dt,
        parse_wld,
        export_fonts,
        export_sounds,
        build_3dg,
        build_3dt,
        build_wld,
        check_3dg,
        check_3dt,
        check_theater,
        check_wld,
        encode_pic_asset,
        png_to_pic_record,
    )
    from f15assets.pic import to_png_data
    from f15assets.io import from_base64, to_base64

ASSET_EXT_FORMATS = {
    ".pic": "PIC",
    ".spr": "PIC",
    ".3d3": "3D3",
    ".3dt": "3DT",
    ".3dg": "3DG",
    ".wld": "WLD",
}

THEATER_WLD_STEM_ALIASES = {
    "LB": "LIBYA",
    "PG": "GULF",
}

# Images with a different layout inside, that the game would not show correctly.
UNWRITABLE_PICS = {"TITLE640.PIC", "1.PIC", "2.PIC", "3.PIC", "4.PIC"}

WORLD_WRITERS = {
    "WLD": (parse_wld, check_wld, build_wld),
    "3DT": (parse_3dt, check_3dt, build_3dt),
    "3DG": (parse_3dg, check_3dg, build_3dg),
}

F117_PIC_PALETTE_ALIASES = {
    "256LEFT": "FLIGHT.PAL",
    "256PIT": "FLIGHT.PAL",
    "256REAR": "FLIGHT.PAL",
    "256RIGHT": "FLIGHT.PAL",
    "CLIMBIN": "ADV.PAL",
}


def _iter_asset_paths(root: Path, recursive: bool):
    root = root
    if not root.exists():
        return []

    if recursive:
        return sorted(
            path
            for path in root.rglob("*")
            if path.is_file() and _detect_format(path)
        )

    return sorted(
        path for path in root.iterdir() if path.is_file() and _detect_format(path)
    )


def _read_binary(path: Path) -> bytes:
    with path.open("rb") as f:
        return f.read()


def _read_yaml(path: Path) -> Dict[str, Any]:
    try:
        import yaml
    except Exception as exc:  # pragma: no cover
        raise RuntimeError("PyYAML is required for YAML support") from exc

    with path.open("r", encoding="utf-8") as f:
        data = yaml.safe_load(f)
    if not isinstance(data, dict):
        raise ValueError("YAML payload must be a mapping")
    return data


def _write_json(path: Path, payload: Dict[str, Any], pretty: bool = True) -> None:
    with path.open("w", encoding="utf-8") as f:
        if pretty:
            json.dump(payload, f, indent=2, sort_keys=True)
            f.write("\n")
        else:
            json.dump(payload, f)


def _write_gltf(path: Path, payload: Dict[str, Any], pretty: bool = True) -> None:
    with path.open("w", encoding="utf-8") as f:
        if pretty:
            json.dump(payload, f, indent=2, sort_keys=True)
            f.write("\n")
        else:
            json.dump(payload, f)


def _write_gltf_binary(path: Path, payload: Dict[str, Any]) -> None:
    glb_data = export_3d3_to_glb(payload)
    path.write_bytes(glb_data)


def _write_yaml(path: Path, payload: Dict[str, Any]) -> None:
    try:
        import yaml
    except Exception as exc:  # pragma: no cover
        raise RuntimeError("PyYAML is required for --yaml output") from exc

    with path.open("w", encoding="utf-8") as f:
        yaml.safe_dump(payload, f, sort_keys=True)


def _detect_format(path: Path) -> str:
    return ASSET_EXT_FORMATS.get(path.suffix.lower(), "")


def _dac6_to_rgb8(data: bytes) -> bytes:
    return bytes(((value & 0x3F) << 2) | ((value & 0x3F) >> 4) for value in data[:768])


def _find_external_palette(source_path: Path) -> tuple[Path, bytes, str] | None:
    same_stem = source_path.with_suffix(".PAL")
    if same_stem.exists() and same_stem.stat().st_size >= 768:
        return same_stem, same_stem.read_bytes()[:768], "same_stem_pal"

    lower_stem = source_path.with_suffix(".pal")
    if lower_stem.exists() and lower_stem.stat().st_size >= 768:
        return lower_stem, lower_stem.read_bytes()[:768], "same_stem_pal"

    alias_name = F117_PIC_PALETTE_ALIASES.get(source_path.stem.upper())
    if alias_name:
        alias_path = source_path.with_name(alias_name)
        if alias_path.exists() and alias_path.stat().st_size >= 768:
            return alias_path, alias_path.read_bytes()[:768], "f117_known_pic_palette_alias"
        alias_path = source_path.with_name(alias_name.lower())
        if alias_path.exists() and alias_path.stat().st_size >= 768:
            return alias_path, alias_path.read_bytes()[:768], "f117_known_pic_palette_alias"

    palette_table = source_path.with_name("PALETTES.PAL")
    if palette_table.exists() and palette_table.stat().st_size >= 768:
        return palette_table, palette_table.read_bytes()[:768], "f117_palettes_pal_chunk0"

    palette_table = source_path.with_name("palettes.pal")
    if palette_table.exists() and palette_table.stat().st_size >= 768:
        return palette_table, palette_table.read_bytes()[:768], "f117_palettes_pal_chunk0"

    return None


def _attach_external_palette(payload: Dict[str, Any], source_path: Path | None) -> None:
    if source_path is None:
        return
    profile = payload.get("palette_profile")
    if isinstance(profile, dict) and profile.get("status") == "embedded":
        return

    found = _find_external_palette(source_path)
    if found is None:
        return

    palette_path, palette_dac6, source = found
    payload["palette_dac6_base64"] = to_base64(palette_dac6)
    payload["palette_rgb8_base64"] = to_base64(_dac6_to_rgb8(palette_dac6))
    payload["palette_profile"] = {
        "source": source,
        "source_file": str(palette_path),
        "status": "external",
        "index_mode": "indexed",
        "index_bit_depth": payload.get("palette_profile", {}).get("index_bit_depth", 8)
        if isinstance(payload.get("palette_profile"), dict)
        else 8,
        "color_mode": "palette_index",
        "palette_format": "vga_dac_6bit_rgb_triples",
        "notes": "External 768-byte VGA DAC palette applied during PNG export.",
    }


def _decode_asset(
    data: bytes,
    fmt: str,
    args: argparse.Namespace,
    source_path: Path | None = None,
) -> Dict[str, Any]:
    if args.png and fmt != "PIC":
        raise ValueError("--png is only supported for PIC/SPR inputs")

    if args.gltf and fmt != "3D3":
        raise ValueError("--gltf is only supported for 3D3 inputs")

    if fmt == "PIC":
        is_title640 = source_path is not None and source_path.name.upper() == "TITLE640.PIC"
        if is_title640:
            payload = decode_title640_pic_asset(
                data, source_name=source_path.name if source_path is not None else None
            )
        else:
            payload = decode_pic_asset(
                data, source_name=source_path.name if source_path is not None else None
            )
        _attach_external_palette(payload, source_path)
        if args.png:
            pixels = from_base64(payload["pixels_base64"])
            index_bit_depth = 8
            try:
                index_bit_depth = int(payload.get("palette_profile", {}).get("index_bit_depth", 8))
            except (TypeError, ValueError):
                index_bit_depth = 8
            palette = None
            palette_rgb8 = payload.get("palette_rgb8_base64")
            if isinstance(palette_rgb8, str):
                palette = list(from_base64(palette_rgb8))
            image = to_png_data(
                pixels,
                width=int(payload.get("decoded_width", 320)),
                height=int(payload.get("decoded_height", 200)),
                index_bit_depth=index_bit_depth,
                palette=palette,
            )
            image.save(args.png)
        return payload

    if fmt == "3D3":
        payload = parse_3d3(data)
        if source_path is not None:
            payload["shape_names"] = _load_shape_names_for_3d3(source_path)
        if getattr(args, "gltf", None):
            gltf_path = Path(args.gltf)
            if gltf_path.suffix.lower() not in {".gltf", ".glb"}:
                raise ValueError("--gltf expects a .gltf or .glb output path")
            if gltf_path.suffix.lower() == ".glb":
                _write_gltf_binary(gltf_path, payload)
            else:
                _write_gltf(gltf_path, export_3d3_to_gltf(payload), pretty=args.pretty)
        return payload

    if fmt == "3DT":
        return parse_3dt(data)

    if fmt == "3DG":
        return parse_3dg(data)

    if fmt == "WLD":
        return parse_wld(data)

    raise ValueError(f"unsupported format: {fmt}")


def _load_shape_names_for_3d3(source_path: Path) -> Dict[str, str]:
    stem = source_path.stem.upper()
    wld_stem = THEATER_WLD_STEM_ALIASES.get(stem, stem)
    wld_path = source_path.with_name(f"{wld_stem}.WLD")
    if not wld_path.exists():
        wld_path = source_path.with_name(f"{wld_stem}.wld")
    if not wld_path.exists():
        return {}

    try:
        wld = parse_wld(_read_binary(wld_path))
    except Exception:
        return {}

    names = wld.get("name_strings", [])
    if not isinstance(names, list):
        return {}

    shape_names: Dict[str, str] = {}
    for obj in wld.get("world_objects", []):
        try:
            object_name_index = int(obj.get("objectIdx", 0)) & 0x7F
        except (AttributeError, TypeError, ValueError):
            continue
        if object_name_index >= len(names):
            continue
        name = str(names[object_name_index] or "").strip()
        if name:
            shape_names.setdefault(str(object_name_index), name)
    return shape_names


def _decode_args(png: str | None = None, gltf: str | None = None, pretty: bool = False) -> argparse.Namespace:
    return argparse.Namespace(png=png, gltf=gltf, pretty=pretty)


def cmd_decode(args: argparse.Namespace) -> int:
    fmt = args.format.upper() if args.format else _detect_format(Path(args.input))
    if not fmt:
        raise ValueError("cannot detect format from extension; pass --format")

    data = _read_binary(Path(args.input))
    payload = _decode_asset(data, fmt, args, source_path=Path(args.input))
    _write_json(Path(args.json), payload, pretty=args.pretty)
    if args.yaml:
        _write_yaml(Path(args.yaml), payload)
    return 0


def _read_sidecar(path: Path) -> Dict[str, Any]:
    if path.suffix.lower() in {".yaml", ".yml"}:
        return _read_yaml(path)
    with path.open("r", encoding="utf-8") as f:
        payload = json.load(f)
    if not isinstance(payload, dict):
        raise ValueError(f"{path} is not a sidecar")
    return payload


def _refuse_problems(source: str, problems: list[str]) -> None:
    if problems:
        raise ValueError(f"{source} would not work in the game:\n" + "\n".join(f"  {p}" for p in problems))


def _find_sibling(path: Path, name: str) -> Path | None:
    if not path.parent.is_dir():
        return None
    for candidate in sorted(path.parent.iterdir()):
        if candidate.name.upper() == name and candidate.is_file():
            return candidate
    return None


def _check_with_theater(source: str, fmt: str, payload: Dict[str, Any], output: Path) -> None:
    """Check a world file together with the two others of its theater, next to the output."""
    stem = output.stem.upper()
    wld_stem = THEATER_WLD_STEM_ALIASES.get(stem, stem)
    tile_stem = {wld: tile for tile, wld in THEATER_WLD_STEM_ALIASES.items()}.get(stem, stem)
    parts = {fmt: payload}
    for other, name in (("WLD", wld_stem), ("3DT", tile_stem), ("3DG", tile_stem)):
        if other == fmt:
            continue
        path = _find_sibling(output, f"{name}.{other}")
        if path is None:
            print(
                f"warning: no {name}.{other} next to {output}, so it is not checked"
                " whether missions can find a target",
                file=sys.stderr,
            )
            return
        parse, check, _ = WORLD_WRITERS[other]
        parts[other] = parse(_read_binary(path))
        _refuse_problems(str(path), check(parts[other]))
    _refuse_problems(
        source,
        check_theater(parts["WLD"], parts["3DT"], parts["3DG"], desert_storm=wld_stem == "JP"),
    )


def cmd_encode(args: argparse.Namespace) -> int:
    source = Path(args.input)
    output = Path(args.output)
    fmt = args.format.upper() if args.format else _detect_format(output)
    if not fmt:
        raise ValueError("cannot detect format from the output extension; pass --format")

    if fmt == "PIC":
        if source.suffix.lower() != ".png":
            raise ValueError("PIC/SPR files are made from a PNG")
        if output.name.upper() in UNWRITABLE_PICS:
            raise ValueError(f"cannot write {output.name}: it has its own image layout")
        sidecar = _read_sidecar(Path(args.sidecar)) if args.sidecar else None
        output.write_bytes(encode_pic_asset(png_to_pic_record(str(source), sidecar)))
        return 0

    if args.sidecar:
        raise ValueError("--sidecar is only supported for PIC/SPR outputs")
    if fmt not in WORLD_WRITERS:
        raise ValueError(f"cannot write {fmt} files; use the Blender add-on (tools/f15se2_3d3_blender.py)")

    payload = _read_sidecar(source)
    if payload.get("format") != fmt:
        raise ValueError(f"{source} holds {payload.get('format')} data, not {fmt}")
    _, check, build = WORLD_WRITERS[fmt]
    try:
        _refuse_problems(str(source), check(payload))
        _check_with_theater(str(source), fmt, payload, output)
        data = build(payload)
    except KeyError as exc:
        raise ValueError(f"{source} has no {exc.args[0]}") from exc
    output.write_bytes(data)
    return 0


def cmd_convert_tree(args: argparse.Namespace) -> int:
    input_root = Path(args.input)
    output_root = Path(args.output)
    if not input_root.exists() or not input_root.is_dir():
        raise ValueError(f"input must be an existing directory: {args.input}")

    output_root.mkdir(parents=True, exist_ok=True)

    sources = _iter_asset_paths(input_root, recursive=args.recursive)
    if not sources:
        raise ValueError("no supported asset files found")

    failed = 0
    for src in sources:
        fmt = _detect_format(src)
        if not fmt:
            continue

        relative = src.relative_to(input_root)
        dst_base = output_root / relative.with_suffix("")
        dst_base.parent.mkdir(parents=True, exist_ok=True)
        output_base = dst_base
        if fmt != "PIC":
            # Keep the original extension in the basename, e.g. VN.WLD.json, as
            # a theater has the same name in several formats.
            output_base = dst_base.with_name(src.name)

        if fmt != "PIC":
            json_path = output_base.with_name(output_base.name + ".json")
            yaml_path = output_base.with_name(output_base.name + ".yaml")
        else:
            json_path = output_base.with_suffix(".json")
            yaml_path = output_base.with_suffix(".yaml")
        png_path = None
        if fmt == "PIC" and not args.no_png:
            png_path = str(output_base.with_suffix(".png"))

        gltf_path = None
        if fmt == "3D3":
            if args.models == "gltf":
                gltf_path = str(output_base.with_name(output_base.name + ".gltf"))
            elif args.models == "glb":
                gltf_path = str(output_base.with_name(output_base.name + ".glb"))

        decode_args = _decode_args(
            png=png_path,
            gltf=gltf_path,
            pretty=args.pretty,
        )

        try:
            payload = _decode_asset(_read_binary(src), fmt, decode_args, source_path=src)
        except Exception as exc:
            failed += 1
            if not args.continue_on_error:
                raise
            print(f"error: {exc} ({src})", file=sys.stderr)
            continue

        _write_json(json_path, payload, pretty=args.pretty)
        if args.yaml:
            _write_yaml(yaml_path, payload)

        if fmt == "3D3":
            legacy_exts = [".json", ".yaml", ".gltf", ".glb"]
            for legacy_ext in legacy_exts:
                legacy_path = dst_base.with_suffix(legacy_ext)
                if legacy_path.exists():
                    try:
                        legacy_path.unlink()
                    except OSError:
                        pass

    return 0 if failed == 0 else 1


def cmd_export_fonts(args: argparse.Namespace) -> int:
    repo_root = Path(args.repo_root)
    output_root = Path(args.output)
    if not (repo_root / "src" / "fontdata.h").exists():
        raise ValueError(f"repo root does not contain src/fontdata.h: {repo_root}")
    index = export_fonts(repo_root, output_root, write_bdf=not args.no_bdf)
    _write_json(output_root / "fonts.json", index, pretty=args.pretty)
    return 0


def cmd_export_sounds(args: argparse.Namespace) -> int:
    input_root = Path(args.input)
    output_root = Path(args.output)
    if not input_root.exists() or not input_root.is_dir():
        raise ValueError(f"input must be an existing directory: {args.input}")
    index = export_sounds(input_root, output_root, sample_rate=args.sample_rate)
    _write_json(output_root / "sounds.json", index, pretty=args.pretty)
    return 0


def _repo_root_from_tool() -> Path:
    return Path(__file__).resolve().parents[2]


def cmd_convert_all(args: argparse.Namespace) -> int:
    input_root = Path(args.input)
    output_root = Path(args.output)
    if not input_root.exists() or not input_root.is_dir():
        raise ValueError(f"input must be an existing directory: {args.input}")

    output_root.mkdir(parents=True, exist_ok=True)

    convert_args = argparse.Namespace(
        input=str(input_root),
        output=str(output_root),
        recursive=False,
        models="glb",
        no_png=False,
        yaml=False,
        continue_on_error=False,
        pretty=args.pretty,
    )
    result = cmd_convert_tree(convert_args)
    if result != 0:
        return result

    repo_root = _repo_root_from_tool()
    font_args = argparse.Namespace(
        repo_root=str(repo_root),
        output=str(output_root / "fonts"),
        no_bdf=False,
        pretty=args.pretty,
    )
    result = cmd_export_fonts(font_args)
    if result != 0:
        return result

    sound_args = argparse.Namespace(
        input=str(input_root),
        output=str(output_root / "sounds"),
        sample_rate=7850,
        pretty=args.pretty,
    )
    return cmd_export_sounds(sound_args)


def build_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(
        description="F-15 asset converter (game files to modern editable files, and images and world data back)"
    )
    parser.add_argument("--pretty", action="store_true", help="Pretty-print JSON output")
    sub = parser.add_subparsers(dest="command", required=True)

    convert_all = sub.add_parser(
        "convert-all",
        help="convert game assets, in-repo fonts, and digitized sounds with default settings",
    )
    convert_all.add_argument("input", help="Installed game folder containing original assets")
    convert_all.add_argument("output", help="Output folder for all converted assets")
    convert_all.set_defaults(func=cmd_convert_all)

    decode = sub.add_parser(
        "decode",
        help="decode game asset to modern editable sidecar files",
    )
    decode.add_argument("input", help="Input binary asset")
    decode.add_argument("json", help="Output JSON sidecar")
    decode.add_argument(
        "--format",
        choices=["PIC", "PIC".lower(), "3D3", "3d3", "3DT", "3dt", "3DG", "3dg", "WLD", "wld"],
        help="Force input format",
    )
    decode.add_argument(
        "--png",
        help="Optional indexed PNG output for PIC/SPR (unsupported for other formats)",
    )
    decode.add_argument("--yaml", help="Optional YAML output sidecar path")
    decode.add_argument(
        "--gltf",
        help="Optional .gltf or .glb output for 3D3 models",
    )
    decode.set_defaults(func=cmd_decode)

    encode = sub.add_parser(
        "encode",
        help="make a game file from an edited PNG (PIC/SPR) or JSON/YAML (WLD/3DT/3DG)",
    )
    encode.add_argument("input", help="Edited PNG, or JSON/YAML sidecar")
    encode.add_argument("output", help="Output game file")
    encode.add_argument(
        "--format",
        type=str.upper,
        choices=["PIC", "WLD", "3DT", "3DG"],
        help="Force output format",
    )
    encode.add_argument(
        "--sidecar",
        help="Sidecar of the decoded original, for the palette and compression mode of a PIC/SPR",
    )
    encode.set_defaults(func=cmd_encode)

    convert = sub.add_parser(
        "convert-tree",
        help="convert all supported assets in a folder to modern editable targets",
    )
    convert.add_argument("input", help="Input folder containing game assets")
    convert.add_argument("output", help="Output folder for converted assets")
    convert.add_argument("--recursive", action="store_true", help="Recurse into subdirectories")
    convert.add_argument(
        "--models",
        choices=["gltf", "glb", "none"],
        default="glb",
        help="Output format for 3D3 models (`glb` is self-contained by default)",
    )
    convert.add_argument("--no-png", action="store_true", help="Skip PNG output for PIC/SPR")
    convert.add_argument("--yaml", action="store_true", help="Also write YAML sidecar files")
    convert.add_argument(
        "--continue-on-error",
        action="store_true",
        help="Continue conversion when a file fails",
    )
    convert.set_defaults(func=cmd_convert_tree)

    fonts = sub.add_parser(
        "export-fonts",
        help="export extracted in-repo font tables to atlas PNG and JSON metadata",
    )
    fonts.add_argument("repo_root", help="Repository root containing src/fontdata.h and src/gfx_impl.c")
    fonts.add_argument("output", help="Output folder for font atlas assets")
    fonts.add_argument("--no-bdf", action="store_true", help="Skip BDF font files")
    fonts.set_defaults(func=cmd_export_fonts)

    sounds = sub.add_parser(
        "export-sounds",
        help="export digitized sample blob and sound-driver sidecars",
    )
    sounds.add_argument("input", help="Installed game folder containing F15DGTL.BIN and sound drivers")
    sounds.add_argument("output", help="Output folder for sound assets")
    sounds.add_argument(
        "--sample-rate",
        type=int,
        default=7850,
        help="Sample rate for raw unsigned 8-bit PCM WAV export",
    )
    sounds.set_defaults(func=cmd_export_sounds)

    return parser


def main(argv: list[str] | None = None) -> int:
    parser = build_parser()
    args = parser.parse_args(argv)
    try:
        return int(args.func(args))
    except Exception as exc:  # pragma: no cover
        print(f"error: {exc}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
