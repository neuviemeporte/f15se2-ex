"""Standalone Blender import/export add-on for F-15 Strike Eagle II .3D3 models.

This is a SELF-CONTAINED single file: install it through Blender's
*Edit > Preferences > Add-ons > Install...* dialog and enable
"F-15 Strike Eagle II .3D3 models". It has no external dependencies (no numpy,
no Pillow, no repo packages) and needs no configuration.

The .3D3 container/display-list decode and encode are vendored below so the
add-on can be copied out of the repository and used on its own. The reference
implementation lives in the f15se2-ex repo (tools/f15assets/f15assets/model3d.py);
keep the two in rough sync if the format understanding changes.

Import creates one Blender object per .3D3 shape:

  * mesh polygons     <- filled faces (each face keeps its palette-index color)
  * mesh edges        <- wireframe line primitives
  * loose vertices    <- single-dot shapes / unreferenced points

The imported container stores the original file, so shapes that are not edited (or
that the decoder could not turn into geometry) export back byte-for-byte. Edited
meshes are re-encoded with the minimal display-list grammar the runtime accepts.

Re-encoding is best-effort by design: an edited shape loses its LOD chain, its
face normals (the game also uses these to collide with mountains) and the marker
that makes radar dishes spin. It loads and draws in-game.
"""

from __future__ import annotations

import base64
import bisect
import hashlib
from typing import Any, Dict, List, Optional, Sequence, Tuple

import bpy
from bpy.props import BoolProperty, FloatProperty, StringProperty
from bpy.types import Operator
from bpy_extras.io_utils import ExportHelper, ImportHelper

bl_info = {
    "name": "F-15 Strike Eagle II .3D3 models",
    "author": "f15se2-ex",
    "version": (1, 0, 0),
    "blender": (3, 0, 0),
    "location": "File > Import/Export > F-15 SE II Model (.3D3)",
    "description": "Import and export F-15 Strike Eagle II .3D3 display-list models",
    "category": "Import-Export",
}

# Custom-property keys used to round-trip shape identity through Blender.
PROP_SHAPE_INDEX = "f15_shape_index"
PROP_RENDER_MODE = "f15_render_mode"
PROP_GEOMETRY = "f15_geometry"  # digest of the mesh as imported
PROP_ORIGINAL_B64 = "f15_original_b64"  # container: the whole imported file
PROP_IS_CONTAINER = "f15_is_container"
PROP_LINE_COLOR = "f15_line_color"
PROP_MAT_COLOR = "f15_color_index"

SIGNATURE_3D3 = 0x3333


# ==========================================================================
# Little-endian readers/writers (stdlib only).
# ==========================================================================
def _read_u16(data: bytes, off: int) -> int:
    return int.from_bytes(data[off : off + 2], "little", signed=False)


def _read_s16(data: bytes, off: int) -> int:
    return int.from_bytes(data[off : off + 2], "little", signed=True)


def _w_u16(value: int) -> bytes:
    return int(value & 0xFFFF).to_bytes(2, "little", signed=False)


def _w_s16(value: int) -> bytes:
    return int(value).to_bytes(2, "little", signed=True)


# ==========================================================================
# Palette (vendored, no repo/src dependency).
#
# The 16-color EGA table is stored as VGA 6-bit DAC values, exactly matching
# the game's baked palette; higher indices fall back to a 6x6x6 color cube plus
# a grayscale ramp. Face color bytes pass through the day-render color LUT
# (identity for 0..15) before indexing.
# ==========================================================================
_EGA16_6BIT = [
    0x00, 0x00, 0x00,  0x00, 0x00, 0x2A,  0x00, 0x2A, 0x00,  0x00, 0x2A, 0x2A,
    0x2A, 0x00, 0x00,  0x2A, 0x00, 0x2A,  0x2A, 0x15, 0x00,  0x2A, 0x2A, 0x2A,
    0x15, 0x15, 0x15,  0x15, 0x15, 0x3F,  0x15, 0x3F, 0x15,  0x15, 0x3F, 0x3F,
    0x3F, 0x15, 0x15,  0x3F, 0x15, 0x3F,  0x3F, 0x3F, 0x15,  0x3F, 0x3F, 0x3F,
]

_FLIGHT_DAY_COLOR_LUT = [
    0x00, 0x01, 0x02, 0x03, 0x04, 0x00, 0x06, 0x07,
    0x08, 0x09, 0x0A, 0x0B, 0x0C, 0x0D, 0x0E, 0x0F,
]

_PALETTE_RGB8_CACHE: Optional[List[Tuple[float, float, float]]] = None


def _dac6_to_unit(value_6bit: int) -> float:
    v = int(value_6bit) & 0x3F
    return max(0, min(255, (v << 2) | (v >> 4))) / 255.0


def _palette_rgb() -> List[Tuple[float, float, float]]:
    global _PALETTE_RGB8_CACHE
    if _PALETTE_RGB8_CACHE is not None:
        return _PALETTE_RGB8_CACHE
    pal: List[Tuple[float, float, float]] = []
    for i in range(16):
        pal.append(
            (
                _dac6_to_unit(_EGA16_6BIT[i * 3]),
                _dac6_to_unit(_EGA16_6BIT[i * 3 + 1]),
                _dac6_to_unit(_EGA16_6BIT[i * 3 + 2]),
            )
        )
    levels = (0, 51, 102, 153, 204, 255)
    for r in levels:
        for g in levels:
            for b in levels:
                pal.append((r / 255.0, g / 255.0, b / 255.0))
    while len(pal) < 256:
        i = len(pal) - (16 + 216)
        v = int(round(i * 255 / 23)) / 255.0
        pal.append((v, v, v))
    _PALETTE_RGB8_CACHE = pal[:256]
    return _PALETTE_RGB8_CACHE


def _face_color_rgb(color_index: int) -> Tuple[float, float, float]:
    raw = int(color_index) & 0xFF
    idx = _FLIGHT_DAY_COLOR_LUT[raw] if raw < len(_FLIGHT_DAY_COLOR_LUT) else raw
    return _palette_rgb()[idx & 0xFF]


def _nearest_palette_index(rgb: Tuple[float, float, float]) -> int:
    r, g, b = rgb[0], rgb[1], rgb[2]
    palette = _palette_rgb()
    best_i, best_d = 15, 1e9
    for i, (pr, pg, pb) in enumerate(palette):
        d = (pr - r) ** 2 + (pg - g) ** 2 + (pb - b) ** 2
        if d < best_d:
            best_d, best_i = d, i
    return best_i


# ==========================================================================
# .3D3 container parse (bytes in -> shapes out).
# ==========================================================================
def parse_3d3(data: bytes) -> Dict[str, Any]:
    if len(data) < 6:
        raise ValueError(".3D3 data too short")
    if _read_u16(data, 0) != SIGNATURE_3D3:
        raise ValueError(f"bad .3D3 signature: 0x{_read_u16(data, 0):04x}")

    offset = 2
    shape_count = _read_u16(data, offset)
    offset += 2
    shape_offsets: List[int] = []
    for _ in range(shape_count):
        if offset + 2 > len(data):
            raise ValueError("truncated .3D3 shape table")
        shape_offsets.append(_read_u16(data, offset))
        offset += 2

    if offset + 2 > len(data):
        raise ValueError("truncated .3D3 model size")
    model_data_size = _read_u16(data, offset)
    offset += 2
    model_data_end = offset + model_data_size
    if model_data_end > len(data):
        raise ValueError("truncated .3D3 model payload")
    model_data = data[offset:model_data_end]
    tail = data[model_data_end:]
    offset = model_data_end

    shared_pool: Optional[Dict[str, Any]] = None
    if offset < len(data) and data[offset] != 0:
        ref_count = data[offset]
        offset += 1
        if offset + ref_count * 3 > len(data):
            raise ValueError("truncated .3D3 shared index arrays")
        x_idx = list(data[offset : offset + ref_count])
        y_idx = list(data[offset + ref_count : offset + 2 * ref_count])
        z_idx = list(data[offset + 2 * ref_count : offset + 3 * ref_count])
        offset += 3 * ref_count

        def read_values() -> List[int]:
            nonlocal offset
            if offset >= len(data):
                raise ValueError("truncated .3D3 coordinate count")
            count = data[offset]
            offset += 1
            end = offset + count * 2
            if end > len(data):
                raise ValueError("truncated .3D3 coordinate values")
            vals = [_read_s16(data, i) for i in range(offset, end, 2)]
            offset = end
            return vals

        x_values = read_values()
        y_values = read_values()
        z_values = read_values()
        shared_pool = {
            "x_indices": x_idx,
            "y_indices": y_idx,
            "z_indices": z_idx,
            "x_values": x_values,
            "y_values": y_values,
            "z_values": z_values,
        }

    return {
        "shape_offsets": shape_offsets,
        "model_data": model_data,
        "model_data_size": model_data_size,
        "shared_vertex_pool": shared_pool,
        "tail": tail,
    }


def shape_bounds(parsed: Dict[str, Any]) -> List[Tuple[int, int]]:
    """Start and end of every shape in the model data."""
    offsets = parsed["shape_offsets"]
    ends = offsets[1:] + [parsed["model_data_size"]]
    if any(end < start for start, end in zip(offsets, ends)):
        raise ValueError(".3D3 shape offsets are not ascending")
    return list(zip(offsets, ends))


def _find_lod_skips(model: bytes, starts: Sequence[int]) -> Dict[int, int]:
    """Map the position of every reachable LOD header to the position it skips to."""
    skips: Dict[int, int] = {}
    pending = [start + 1 for start in starts]  # the chain follows the render-mode byte
    while pending:
        pos = pending.pop()
        if pos in skips or not 0 <= pos < len(model) or not model[pos] & 0x80:
            continue
        if pos + 3 > len(model):
            raise ValueError("truncated LOD header")
        target = pos + _read_s16(model, pos + 1)
        if not 0 <= target < len(model):
            raise ValueError("LOD header points outside the model data")
        skips[pos] = target
        pending += [pos + 3, target]
    return skips


def build_container(original: Dict[str, Any], edited: Dict[int, bytes]) -> bytes:
    """Assemble a game-loadable .3D3: the original file with some shapes replaced.

    Shapes share coarse LODs: a LOD header may skip into another shape's bytes. The
    skips are adjusted when shapes move, and the original bytes of an edited shape
    are kept behind its new ones when another shape still skips into them.
    """
    model = original["model_data"]
    bounds = shape_bounds(original)
    starts = [start for start, _ in bounds]
    skips = _find_lod_skips(model, [start for start, end in bounds if end > start])

    def owner(pos: int) -> int:
        return bisect.bisect_right(starts, pos) - 1

    kept = {i for i in range(len(bounds)) if i not in edited}
    pending = list(kept)
    while pending:
        shape = pending.pop()
        for pos, target in skips.items():
            if owner(pos) == shape and owner(target) not in kept:
                kept.add(owner(target))
                pending.append(owner(target))

    out_model = bytearray()
    offsets: List[int] = []
    moved: Dict[int, int] = {}  # shape -> new position of its original bytes
    for i, (start, end) in enumerate(bounds):
        offsets.append(len(out_model))
        out_model.extend(edited.get(i, b""))
        if i in kept:
            moved[i] = len(out_model)
            out_model.extend(model[start:end])
    if len(out_model) > 0xFFFF:
        raise ValueError(f"{len(out_model)} bytes of model data do not fit a .3D3 file")

    def new_position(pos: int) -> int:
        return moved[owner(pos)] + pos - starts[owner(pos)]

    for pos, target in skips.items():
        if owner(pos) not in kept:
            continue
        new_pos = new_position(pos)
        skip = new_position(target) - new_pos
        if not -0x8000 <= skip <= 0x7FFF:
            raise ValueError("a shared LOD is too far from the shape that uses it")
        out_model[new_pos + 1 : new_pos + 3] = _w_s16(skip)

    out = bytearray()
    out.extend(_w_u16(SIGNATURE_3D3))
    out.extend(_w_u16(len(offsets)))
    for value in offsets:
        out.extend(_w_u16(value))
    out.extend(_w_u16(len(out_model)))
    out.extend(out_model)
    # The shared vertex pool. load3D3() always reads its count byte.
    out.extend(original["tail"] or b"\x00")
    return bytes(out)


# ==========================================================================
# Display-list DECODER (vendored from model3d.py; operates on shape bytes).
# ==========================================================================
def _skip_visibility_mask(data: bytes, offset: int, wide: bool) -> int:
    return offset + (4 if wide else 2)


def _read_visibility_mask(data: bytes, offset: int, wide: bool) -> Tuple[int, int]:
    end = _skip_visibility_mask(data, offset, wide)
    if end > len(data):
        raise ValueError("truncated visibility mask")
    return end, int.from_bytes(data[offset:end], "little", signed=False)


def _decode_rle_primitive_order(src: bytes, edge_count: int, visible_edge_mask: int) -> List[int]:
    if edge_count <= 0 or not src:
        return [0xFF]

    row_base = [0xFF] * 256
    for edge_idx in range(min(edge_count, 256)):
        if (visible_edge_mask >> edge_idx) & 1:
            row_base[edge_idx] = 0x00

    order: List[int] = []
    cx = src[0] & 0xFF
    stack: List[Tuple[int, int]] = []
    while True:
        dx = 0 if row_base[cx] != 0xFF else 2
        bx = cx << 1
        while True:
            if dx == 0:
                dx = 1
                if bx >= len(src):
                    order.append(0xFF)
                    return order
                al = src[bx]
                if al == 0xFF:
                    continue
            elif dx == 1:
                order.append(cx)
                dx = 4
                if bx + 1 >= len(src):
                    order.append(0xFF)
                    return order
                al = src[bx + 1]
                if al == 0xFF:
                    continue
            elif dx == 2:
                dx = 3
                if bx >= len(src):
                    order.append(0xFF)
                    return order
                al = src[bx]
                if al == 0xFF:
                    continue
            elif dx == 3:
                order.append(cx)
                dx = 4
                if bx + 1 >= len(src):
                    order.append(0xFF)
                    return order
                al = src[bx + 1]
                if al == 0xFF:
                    continue
            else:
                if not stack:
                    order.append(0xFF)
                    return order
                dx, cx = stack.pop()
                bx = cx << 1
                continue

            if len(stack) >= 256:
                order.append(0xFF)
                return order
            stack.append((dx, cx))
            cx = al
            bx = cx << 1
            break


def _edge_loop_from_edges(edge_indices: Sequence[int], edges: Sequence[Tuple[int, int]]) -> List[int]:
    if len(edge_indices) < 3:
        return []

    edge_lookup: Dict[int, Tuple[int, int]] = {}
    for edge_idx in edge_indices:
        if 0 <= edge_idx < len(edges):
            edge_lookup[int(edge_idx)] = edges[edge_idx]
    if not edge_lookup:
        return []

    ordered_edges = list(edge_lookup.keys())
    first = ordered_edges[0]
    a, b = edge_lookup[first]
    output = [a, b]
    used = {first}
    current = b
    previous = a

    while len(used) < len(edge_lookup):
        next_idx = None
        next_vertex = None
        for idx, (u, v) in edge_lookup.items():
            if idx in used:
                continue
            if u == current and v != previous:
                next_idx, next_vertex = idx, v
                break
            if v == current and u != previous:
                next_idx, next_vertex = idx, u
                break
        if next_idx is None:
            break
        used.add(next_idx)
        output.append(next_vertex)
        previous, current = current, next_vertex
        if current == output[0]:
            break

    if len(output) < 3:
        uniq: List[int] = []
        for idx in edge_indices:
            if idx not in edge_lookup:
                continue
            for vertex in edge_lookup[idx]:
                if vertex not in uniq:
                    uniq.append(vertex)
        output = uniq
    return output


def _canonical_polygon_signature(vertices: Sequence[int]) -> Tuple[int, ...]:
    if len(vertices) < 3:
        return ()
    reduced: List[int] = []
    for vertex in vertices:
        if not reduced or reduced[-1] != vertex:
            reduced.append(vertex)
    if reduced and reduced[0] == reduced[-1]:
        reduced = reduced[:-1]
    if len(reduced) < 3:
        return ()

    cycle = list(reduced)
    n = len(cycle)
    doubled = cycle * 2
    forward: Optional[Tuple[int, ...]] = None
    for i in range(n):
        candidate = tuple(doubled[i : i + n])
        if forward is None or candidate < forward:
            forward = candidate
    reverse = list(reversed(cycle))
    doubled_rev = reverse * 2
    backward: Optional[Tuple[int, ...]] = None
    for i in range(n):
        candidate = tuple(doubled_rev[i : i + n])
        if backward is None or candidate < backward:
            backward = candidate
    if forward is None or backward is None:
        return tuple(cycle)
    return backward if backward < forward else forward


def _decode_primitive_command_stream(
    stream, command_budget, vertices, edges, wide_mask, seen_faces=None
):
    polygons: List[Tuple[int, ...]] = []
    polygon_colors: List[int] = []
    lines: List[Tuple[int, int, Optional[int]]] = []
    face_edge_colors: Dict[int, int] = {}
    if seen_faces is None:
        seen_faces = set()

    cursor = 0
    while cursor < len(stream) and (command_budget is None or command_budget > 0):
        opcode = stream[cursor]
        cursor += 1
        if (opcode & 3) == 1:
            if cursor >= len(stream):
                break
            edge_ref_count = int(stream[cursor])
            cursor += 1
            if cursor + edge_ref_count + 1 > len(stream):
                break
            edge_indices = [int(v) for v in stream[cursor : cursor + edge_ref_count]]
            color = stream[cursor + edge_ref_count]
            cursor += edge_ref_count + 1
            if color == 0xFF:
                if command_budget is not None:
                    command_budget -= 1
                continue
            for edge_idx in edge_indices:
                face_edge_colors.setdefault(int(edge_idx), int(color))
            polygon_vertices = _edge_loop_from_edges(edge_indices, edges)
            polygon_vertices = [v for v in polygon_vertices if 0 <= v < len(vertices)]
            if len(polygon_vertices) < 3:
                if command_budget is not None:
                    command_budget -= 1
                continue
            if polygon_vertices[0] == polygon_vertices[-1]:
                polygon_vertices.pop()
            signature = _canonical_polygon_signature(polygon_vertices)
            if signature and signature in seen_faces:
                if command_budget is not None:
                    command_budget -= 1
                continue
            # Kept whole: triangulating adds edges, which the renderer has few of.
            if signature:
                seen_faces.add(signature)
                polygons.append(tuple(polygon_vertices))
                polygon_colors.append(color)
        else:
            cursor, _ = _read_visibility_mask(stream, cursor, wide_mask)
            if cursor + 2 > len(stream):
                break
            edge_idx = stream[cursor]
            color = stream[cursor + 1]
            cursor += 2
            if color != 0xFF and edge_idx < len(edges):
                a, b = edges[edge_idx]
                lines.append((a, b, int(color)))
        if command_budget is not None:
            command_budget -= 1

    return polygons, polygon_colors, lines, face_edge_colors


def _decode_edge_record_candidates(data, edge_count, wide_mask, vertex_count):
    if edge_count <= 0:
        return [([], 0)]
    mask_width = 4 if wide_mask else 2
    states = [(0, [], 0)]
    for edge_idx in range(edge_count):
        rem_edges = edge_count - edge_idx - 1
        min_tail = rem_edges * mask_width + 1
        next_states: Dict[int, Tuple[List[Tuple[int, int]], int]] = {}
        for cursor, edges, score in states:
            try:
                cursor_after_mask, _ = _read_visibility_mask(data, cursor, wide_mask)
            except ValueError:
                continue
            if cursor_after_mask > len(data) or len(data) - cursor_after_mask < min_tail:
                continue
            hidden_entry = (0, 0)
            current = next_states.get(cursor_after_mask)
            if current is None or current[1] <= score:
                next_states[cursor_after_mask] = (edges + [hidden_entry], score)
            if cursor_after_mask + 2 <= len(data) and len(data) - (cursor_after_mask + 2) >= min_tail:
                v1 = data[cursor_after_mask]
                v2 = data[cursor_after_mask + 1]
                endpoint_score = (1 if v1 < vertex_count else 0) + (1 if v2 < vertex_count else 0)
                visible_score = score + endpoint_score
                visible_cursor = cursor_after_mask + 2
                current = next_states.get(visible_cursor)
                if current is None or current[1] < visible_score:
                    next_states[visible_cursor] = (edges + [(v1, v2)], visible_score)
        states = [
            (cursor, list(edge_list), edge_score)
            for cursor, (edge_list, edge_score) in next_states.items()
        ]
        if not states:
            break
    candidates = []
    for cursor, edges, _ in states:
        if cursor < len(data):
            candidates.append((edges, cursor))
    return candidates


def _decode_fixed_edge_records(data, edge_count, wide_mask):
    edges: List[Tuple[int, int]] = []
    cursor = 0
    for _ in range(edge_count):
        try:
            cursor, _ = _read_visibility_mask(data, cursor, wide_mask)
        except ValueError:
            return edges, cursor, "truncated_visibility_mask"
        if cursor + 2 > len(data):
            return edges, cursor, "truncated_edge_endpoints"
        v1 = data[cursor]
        v2 = data[cursor + 1]
        cursor += 2
        edges.append((v1, v2))
    return edges, cursor, None


def _decode_primitive_payload(stream, cursor, vertices, edges, wide_mask, rle_entry_count):
    if cursor >= len(stream):
        return [], [], [], {}, "missing_primitive_payload"
    polygons: List[Tuple[int, ...]] = []
    polygon_colors: List[int] = []
    lines: List[Tuple[int, int, Optional[int]]] = []
    face_edge_colors: Dict[int, int] = {}
    try:
        command_budget = stream[cursor]
        cursor += 1
        if command_budget == 0xFF:
            shared_faces: set = set()
            rle_stream = stream[cursor:]
            if not rle_stream:
                return polygons, polygon_colors, lines, face_edge_colors, "empty_rle_stream"
            rle_row_stream = rle_stream[1:]
            coord_offset = (rle_entry_count * 2) + 1
            count_offset = coord_offset + (rle_entry_count * 2)
            data_offset = count_offset + rle_entry_count
            if coord_offset <= len(rle_stream) and count_offset <= len(rle_stream) and data_offset <= len(rle_stream):
                coord = rle_stream[coord_offset : coord_offset + (rle_entry_count * 2)]
                run_counts = rle_stream[count_offset:data_offset]
                visible_mask = (1 << rle_entry_count) - 1 if rle_entry_count < 257 else 0xFFFFFFFFFFFFFFFF
                order = _decode_rle_primitive_order(rle_row_stream, rle_entry_count, visible_mask)
                ordered_runs: List[int] = []
                for run_edge in order:
                    if run_edge == 0xFF:
                        break
                    if run_edge < rle_entry_count and run_edge not in ordered_runs:
                        ordered_runs.append(run_edge)
                for run_edge in range(rle_entry_count):
                    if run_edge not in ordered_runs:
                        ordered_runs.append(run_edge)
                for run_edge in ordered_runs:
                    if run_edge * 2 + 1 >= len(coord):
                        continue
                    run_offset = int.from_bytes(coord[(run_edge * 2) : (run_edge * 2) + 2], "little", signed=True)
                    if run_offset < 0 or run_offset >= len(rle_stream[data_offset:]):
                        continue
                    run_ptr = rle_stream[data_offset + run_offset :]
                    run_count = run_counts[run_edge]
                    rt, rc, rl, rf = _decode_primitive_command_stream(
                        run_ptr, run_count, vertices, edges, wide_mask, shared_faces
                    )
                    polygons.extend(rt)
                    polygon_colors.extend(rc)
                    lines.extend(rl)
                    face_edge_colors.update(rf)
            else:
                return polygons, polygon_colors, lines, face_edge_colors, "truncated_rle_payload"
        elif command_budget != 0:
            tb, cb, lb, ecb = _decode_primitive_command_stream(
                stream[cursor:], command_budget, vertices, edges, wide_mask
            )
            polygons.extend(tb)
            polygon_colors.extend(cb)
            lines.extend(lb)
            face_edge_colors.update(ecb)
    except Exception as exc:  # keep partial geometry on a malformed shape
        return polygons, polygon_colors, lines, face_edge_colors, f"decode_exception:{exc}"
    return polygons, polygon_colors, lines, face_edge_colors, None


def decode_shape(stream: bytes, shared_pool: Optional[Dict[str, Any]]) -> Dict[str, Any]:
    if not stream:
        return {"render_mode": 0, "vertices": [], "edges": [], "polygons": [], "polygon_colors": [], "lines": []}

    cursor = 0
    render_mode = stream[cursor]
    cursor += 1

    while cursor + 2 < len(stream) and (stream[cursor] & 0x80):  # LOD records
        cursor += 3
        if cursor > len(stream):
            cursor = len(stream)
            break
    while cursor < len(stream) and (stream[cursor] & 0x60) == 0x60:  # transform records
        cursor += 1

    if cursor >= len(stream):
        return {"render_mode": render_mode, "vertices": [], "edges": [], "polygons": [], "polygon_colors": [], "lines": []}

    face_info = stream[cursor]
    cursor += 1
    face_count = face_info & 0x1F
    cursor += face_count * 8
    if cursor > len(stream):
        raise ValueError("truncated 3D3 face-normal block")
    rle_entry_count = face_count
    wide_mask = rle_entry_count > 0x10

    if cursor >= len(stream):
        return {"render_mode": render_mode, "vertices": [], "edges": [], "polygons": [], "polygon_colors": [], "lines": []}

    vertex_header = stream[cursor]
    cursor += 1
    vertex_count = vertex_header & 0x7F
    vertices: List[Tuple[int, int, int]] = []

    if vertex_header & 0x80:
        for _ in range(vertex_count):
            if cursor >= len(stream):
                break
            cursor, _ = _read_visibility_mask(stream, cursor, wide_mask)
            if cursor >= len(stream):
                break
            ref = stream[cursor]
            cursor += 1
            x = y = z = 0
            if shared_pool:
                xi_t = shared_pool.get("x_indices", [])
                yi_t = shared_pool.get("y_indices", [])
                zi_t = shared_pool.get("z_indices", [])
                xv = shared_pool.get("x_values", [])
                yv = shared_pool.get("y_values", [])
                zv = shared_pool.get("z_values", [])
                if ref < len(xi_t) and ref < len(yi_t) and ref < len(zi_t):
                    xi, yi, zi = xi_t[ref], yi_t[ref], zi_t[ref]
                    x = xv[xi] if xi < len(xv) else 0
                    y = yv[yi] if yi < len(yv) else 0
                    z = zv[zi] if zi < len(zv) else 0
            vertices.append((x, y, z))
    else:
        for _ in range(vertex_count):
            if cursor >= len(stream):
                break
            cursor, _ = _read_visibility_mask(stream, cursor, wide_mask)
            if cursor + 6 > len(stream):
                break
            x = _read_s16(stream, cursor)
            y = _read_s16(stream, cursor + 2)
            z = _read_s16(stream, cursor + 4)
            cursor += 6
            vertices.append((x, y, z))

    if cursor >= len(stream):
        return {"render_mode": render_mode, "vertices": vertices, "edges": [], "polygons": [], "polygon_colors": [], "lines": []}

    edge_count = stream[cursor]
    cursor += 1
    edge_payload = stream[cursor:]
    edge_candidates = _decode_edge_record_candidates(edge_payload, edge_count, wide_mask, len(vertices))

    fixed_edges, fixed_cursor, fixed_edge_err = _decode_fixed_edge_records(edge_payload, edge_count, wide_mask)
    ft, fc, fl, ffec, fixed_err = _decode_primitive_payload(
        edge_payload, fixed_cursor, vertices, fixed_edges, wide_mask, rle_entry_count
    )
    edges = fixed_edges
    polygons = ft
    polygon_colors = fc
    lines = fl
    face_edge_colors_by_index = ffec

    needs_adaptive = fixed_edge_err is not None or fixed_err is not None or (
        fixed_edge_err is None and fixed_err is None and not polygons
    )
    if needs_adaptive and edge_candidates:
        best_score = (-1, -1, -1, -1, 0x7FFFFFFF)
        chosen = None
        for cand_edges, cand_cursor in edge_candidates:
            if cand_cursor >= len(edge_payload):
                continue
            visible_edge_count = sum(
                1 for a, b in cand_edges if a < len(vertices) and b < len(vertices) and a != b
            )
            tb, cb, lb, fecb, err = _decode_primitive_payload(
                edge_payload, cand_cursor, vertices, cand_edges, wide_mask, rle_entry_count
            )
            score = (0 if err else 1, visible_edge_count, len(tb), len(lb), -cand_cursor)
            if score > best_score:
                best_score = score
                chosen = (cand_edges, tb, cb, lb, fecb, err)
        if chosen and chosen[5] is None and chosen[1]:
            edges, polygons, polygon_colors, lines, face_edge_colors_by_index = chosen[:5]

    # Add structural (wireframe) edges not already emitted as colored lines.
    face_edge_colors: Dict[Tuple[int, int], int] = {}
    face_color_counts: Dict[int, int] = {}
    for polygon, color in zip(polygons, polygon_colors):
        face_color_counts[color] = face_color_counts.get(color, 0) + 1
        for a, b in zip(polygon, polygon[1:] + polygon[:1]):
            face_edge_colors.setdefault(tuple(sorted((a, b))), color)
    dominant_face_color = None
    if face_color_counts:
        dominant_face_color = sorted(face_color_counts.items(), key=lambda kv: (-kv[1], kv[0]))[0][0]

    colored_line_edges = {
        tuple(sorted((int(l[0]), int(l[1]))))
        for l in lines
        if len(l) >= 3 and l[2] is not None and l[0] != l[1]
    }
    for edge_idx, (a, b) in enumerate(edges):
        if a == b or not (a < len(vertices) and b < len(vertices)):
            continue
        edge_key = tuple(sorted((a, b)))
        if edge_key in colored_line_edges:
            continue
        lines.append(
            (a, b, face_edge_colors_by_index.get(edge_idx, face_edge_colors.get(edge_key, dominant_face_color)))
        )

    return {
        "render_mode": render_mode,
        "vertices": vertices,
        "edges": edges,
        "polygons": polygons,
        "polygon_colors": polygon_colors,
        "lines": lines,
    }


# ==========================================================================
# Display-list ENCODER (Blender geometry -> shape bytes).
#
# Minimal grammar the runtime (eg3drast.c processSceneObject) accepts:
#   render_mode u8; header u8 (0x40 = depth-sorted, 0 face-normals so every
#   primitive is visible); inline vertices (u16 mask 0xffff + 3*s16); edge table
#   (u16 mask + va + vb); primitive list (face op 0x01 referencing EDGE indices +
#   color; line op 0x00 + u16 mask + edge + color). Faces bound the fill by edges.
# ==========================================================================
_MAX_EDGE_RECORDS = 0x1040 // 0x1A   # flt15_buf2 EdgeRec slots
_MAX_INLINE_VERTICES = 120           # g_vtxCamX, less the near-clip slot
_MAX_FACE_EDGES = 32                 # R3DMESH_MAX_FACE_EDGES
_VIS_MASK_ALWAYS = 0xFFFF


def encode_point_shape(render_mode: int, color: int) -> bytes:
    return bytes([int(render_mode) & 0xFF, 0x3F, int(color) & 0xFF])


def encode_shape_stream(render_mode, vertices, faces, lines, *, depth_sorted=True) -> bytes:
    verts = [(int(x), int(y), int(z)) for (x, y, z) in vertices]
    vcount = len(verts)
    if vcount > _MAX_INLINE_VERTICES:
        raise ValueError(f"{vcount} vertices exceed the {_MAX_INLINE_VERTICES}-vertex limit; split the mesh")
    for x, y, z in verts:
        for axis in (x, y, z):
            if not (-0x8000 <= axis <= 0x7FFF):
                raise ValueError(f"vertex coordinate {axis} does not fit a signed 16-bit word")

    edge_index: Dict[Tuple[int, int], int] = {}
    edges: List[Tuple[int, int]] = []

    def edge_id(a: int, b: int) -> int:
        a, b = int(a), int(b)
        if not (0 <= a < vcount and 0 <= b < vcount):
            raise ValueError(f"edge references out-of-range vertex ({a},{b}) of {vcount}")
        if a == b:
            raise ValueError("degenerate edge with identical endpoints")
        key = (a, b) if a <= b else (b, a)
        idx = edge_index.get(key)
        if idx is None:
            idx = len(edges)
            edge_index[key] = idx
            edges.append((a, b))
        return idx

    face_cmds: List[Tuple[List[int], int]] = []
    for loop, color in faces:
        loop = [int(v) for v in loop]
        if len(loop) >= 2 and loop[0] == loop[-1]:
            loop = loop[:-1]
        if len(loop) < 3:
            raise ValueError(f"face needs at least 3 distinct vertices, got {loop}")
        if len(loop) > _MAX_FACE_EDGES:
            raise ValueError(f"a face with {len(loop)} edges exceeds the {_MAX_FACE_EDGES}-edge limit; split the face")
        color = int(color) & 0xFF
        if color == 0xFF:
            raise ValueError("face color 0xff is the renderer's no-draw sentinel")
        loop_edges = [edge_id(loop[i], loop[(i + 1) % len(loop)]) for i in range(len(loop))]
        face_cmds.append((loop_edges, color))

    line_cmds: List[Tuple[int, int]] = []
    for a, b, color in lines:
        line_cmds.append((edge_id(a, b), int(color) & 0xFF))

    if len(edges) >= _MAX_EDGE_RECORDS:
        raise ValueError(f"{len(edges)} edges exceed the {_MAX_EDGE_RECORDS - 1}-edge limit; split the mesh")
    command_count = len(face_cmds) + len(line_cmds)
    if command_count >= 0xFF:
        raise ValueError(f"{command_count} primitives exceed the 254 limit; split the mesh")

    out = bytearray()
    out.append(int(render_mode) & 0xFF)
    out.append(0x40 if depth_sorted else 0x00)
    out.append(vcount)
    for x, y, z in verts:
        out.extend(_w_u16(_VIS_MASK_ALWAYS))
        out.extend(_w_s16(x))
        out.extend(_w_s16(y))
        out.extend(_w_s16(z))
    out.append(len(edges))
    for a, b in edges:
        out.extend(_w_u16(_VIS_MASK_ALWAYS))
        out.append(a & 0xFF)
        out.append(b & 0xFF)
    out.append(command_count)
    for loop_edges, color in face_cmds:
        out.append(0x01)
        out.append(len(loop_edges))
        out.extend(bytes(e & 0xFF for e in loop_edges))
        out.append(color)
    for edge_idx, color in line_cmds:
        out.append(0x00)
        out.extend(_w_u16(_VIS_MASK_ALWAYS))
        out.append(edge_idx & 0xFF)
        out.append(color)
    return bytes(out)


# ==========================================================================
# Blender IMPORT
# ==========================================================================
def _material_for_color(color_index: int, cache: dict):
    mat = cache.get(color_index)
    if mat is not None:
        return mat
    name = f"f15_color_0x{color_index & 0xFF:02x}"
    mat = bpy.data.materials.get(name)
    if mat is None:
        mat = bpy.data.materials.new(name)
        mat.use_nodes = False
        r, g, b = _face_color_rgb(color_index)
        mat.diffuse_color = (r, g, b, 1.0)
    mat[PROP_MAT_COLOR] = int(color_index) & 0xFF
    cache[color_index] = mat
    return mat


def _import_3d3(filepath: str, scale: float, import_lines: bool) -> Tuple[int, int]:
    with open(filepath, "rb") as fh:
        data = fh.read()
    parsed_file = parse_3d3(data)
    model_data = parsed_file["model_data"]
    pool = parsed_file["shared_vertex_pool"]

    base_name = bpy.path.basename(filepath) or "model.3D3"
    collection = bpy.data.collections.new(base_name)
    bpy.context.scene.collection.children.link(collection)

    container = bpy.data.objects.new(base_name, None)
    container[PROP_IS_CONTAINER] = 1
    container[PROP_RENDER_MODE] = 0
    container[PROP_ORIGINAL_B64] = base64.b64encode(data).decode("ascii")
    collection.objects.link(container)

    mat_cache: dict = {}
    built = skipped = 0

    for shape_index, (shape_offset, shape_end) in enumerate(shape_bounds(parsed_file)):
        raw = model_data[shape_offset:shape_end]
        obj_name = f"shape_{shape_index:03d}"

        parsed = None
        if raw:
            try:
                parsed = decode_shape(raw, pool)
            except Exception:
                parsed = None

        verts = parsed["vertices"] if parsed else []
        polygons = parsed["polygons"] if parsed else []
        face_colors = parsed.get("polygon_colors", []) if parsed else []
        lines = parsed["lines"] if (parsed and import_lines) else []

        if not verts:
            obj = bpy.data.objects.new(obj_name, None)
            skipped += 1
        else:
            mesh = bpy.data.meshes.new(obj_name)
            mverts = [(v[0] * scale, v[1] * scale, v[2] * scale) for v in verts]
            faces = [tuple(int(i) for i in t) for t in polygons]
            edges = [(int(a), int(b)) for (a, b, *_c) in lines if int(a) != int(b)]
            mesh.from_pydata(mverts, edges, faces)
            mesh.validate(verbose=False)

            slot_for_color: dict = {}
            for color in dict.fromkeys(
                (face_colors[j] if j < len(face_colors) else 15) for j in range(len(faces))
            ):
                mat = _material_for_color(int(color), mat_cache)
                if mat.name not in mesh.materials:
                    mesh.materials.append(mat)
                slot_for_color[int(color)] = mesh.materials.find(mat.name)
            for j, poly in enumerate(mesh.polygons):
                color = int(face_colors[j]) if j < len(face_colors) else 15
                poly.material_index = slot_for_color.get(color, 0)

            obj = bpy.data.objects.new(obj_name, mesh)
            built += 1

        obj[PROP_SHAPE_INDEX] = shape_index
        obj[PROP_RENDER_MODE] = int(parsed["render_mode"]) if parsed else 0
        if obj.type == "MESH":
            obj[PROP_GEOMETRY] = _geometry_digest(_mesh_to_geometry(obj, scale))
        obj.parent = container
        collection.objects.link(obj)

    return built, skipped


class ImportF15SE23D3(Operator, ImportHelper):
    bl_idname = "import_scene.f15se2_3d3"
    bl_label = "Import F-15 SE II Model"
    bl_description = "Import an F-15 Strike Eagle II .3D3 model file"
    bl_options = {"REGISTER", "UNDO"}

    filename_ext = ".3D3"
    filter_glob: StringProperty(default="*.3D3;*.3d3", options={"HIDDEN"})

    scale: FloatProperty(
        name="Scale",
        description="Multiply model units by this factor on import "
        "(use 1.0 to keep raw units and guarantee an exact export round-trip)",
        default=1.0,
        min=1e-6,
    )
    import_lines: BoolProperty(
        name="Import wireframe lines",
        description="Create mesh edges for line primitives and face borders",
        default=True,
    )

    def execute(self, context):
        try:
            built, skipped = _import_3d3(self.filepath, self.scale, self.import_lines)
        except Exception as exc:
            self.report({"ERROR"}, f"3D3 import failed: {exc}")
            return {"CANCELLED"}
        self.report({"INFO"}, f"Imported {built} shapes ({skipped} empty/placeholder)")
        return {"FINISHED"}


# ==========================================================================
# Blender EXPORT
# ==========================================================================
def _mesh_to_geometry(obj, scale: float):
    mesh = obj.data
    inv = 1.0 / scale if scale else 1.0
    verts = [
        (round(v.co.x * inv), round(v.co.y * inv), round(v.co.z * inv)) for v in mesh.vertices
    ]

    slot_color: List[int] = []
    for mat in mesh.materials:
        if mat is None:
            slot_color.append(15)
        elif PROP_MAT_COLOR in mat:
            slot_color.append(int(mat[PROP_MAT_COLOR]) & 0xFF)
        else:
            slot_color.append(_nearest_palette_index(tuple(mat.diffuse_color[:3])))

    faces = []
    face_edge_keys = set()
    for poly in mesh.polygons:
        loop = [int(i) for i in poly.vertices]
        color = slot_color[poly.material_index] if poly.material_index < len(slot_color) else 15
        faces.append((loop, color))
        for k in range(len(loop)):
            a, b = loop[k], loop[(k + 1) % len(loop)]
            face_edge_keys.add((a, b) if a <= b else (b, a))

    line_color = int(obj.get(PROP_LINE_COLOR, 15)) & 0xFF
    lines = []
    for edge in mesh.edges:
        a, b = int(edge.vertices[0]), int(edge.vertices[1])
        if a == b:
            continue
        key = (a, b) if a <= b else (b, a)
        if key in face_edge_keys:
            continue
        lines.append((a, b, line_color))

    render_mode = int(obj.get(PROP_RENDER_MODE, 2))
    return render_mode, verts, faces, lines


def _geometry_digest(geometry) -> str:
    return hashlib.sha1(repr(geometry).encode("ascii")).hexdigest()


def _find_container(context):
    """The imported file to export: the selected one, or the only one in the scene."""
    for objs in (context.selected_objects, context.scene.objects):
        containers = {o if o.get(PROP_IS_CONTAINER) else o.parent for o in objs}
        containers = [c for c in containers if c is not None and c.get(PROP_IS_CONTAINER)]
        if len(containers) > 1:
            raise RuntimeError("Several .3D3 files are imported. Select one of them.")
        if containers:
            return containers[0]
    raise RuntimeError("No imported .3D3 file found.")


def _export_3d3(context, filepath: str, scale: float, reencode: bool):
    container = _find_container(context)
    if PROP_ORIGINAL_B64 not in container:
        raise RuntimeError("This scene was imported by an older version of the add-on. Import the file again.")
    original = parse_3d3(base64.b64decode(container[PROP_ORIGINAL_B64]))
    shape_count = len(original["shape_offsets"])

    edited: Dict[int, bytes] = {}
    seen: Dict[int, str] = {}
    warnings: List[str] = []
    for obj in container.children:
        if PROP_SHAPE_INDEX not in obj:
            continue
        index = int(obj[PROP_SHAPE_INDEX])
        if not 0 <= index < shape_count:
            raise RuntimeError(f"{obj.name}: the file has no shape {index}")
        if index in seen:
            raise RuntimeError(f"{seen[index]} and {obj.name} are both shape {index}")
        seen[index] = obj.name
        if not reencode or obj.type != "MESH" or not obj.data.vertices:
            continue
        geometry = _mesh_to_geometry(obj, scale)
        if _geometry_digest(geometry) == obj.get(PROP_GEOMETRY):
            continue
        render_mode, verts, faces, lines = geometry
        try:
            if not faces and not lines and len(verts) <= 1:
                edited[index] = encode_point_shape(render_mode, 15)
            else:
                edited[index] = encode_shape_stream(render_mode, verts, faces, lines)
        except Exception as exc:
            warnings.append(f"{obj.name}: {exc}; kept original bytes")

    data = build_container(original, edited)
    with open(filepath, "wb") as fh:
        fh.write(data)
    return len(edited), shape_count - len(edited), warnings


class ExportF15SE23D3(Operator, ExportHelper):
    bl_idname = "export_scene.f15se2_3d3"
    bl_label = "Export F-15 SE II Model"
    bl_description = "Export shapes to an F-15 Strike Eagle II .3D3 model file"
    bl_options = {"REGISTER"}

    filename_ext = ".3D3"
    filter_glob: StringProperty(default="*.3D3;*.3d3", options={"HIDDEN"})

    scale: FloatProperty(
        name="Scale",
        description="Divide Blender units by this factor on export "
        "(match the value used at import; 1.0 keeps raw model units)",
        default=1.0,
        min=1e-6,
    )
    reencode: BoolProperty(
        name="Re-encode edited meshes",
        description="Rebuild the display list from mesh geometry. Disable to "
        "write every shape's original bytes verbatim",
        default=True,
    )

    def execute(self, context):
        try:
            reencoded, verbatim, warnings = _export_3d3(
                context, self.filepath, self.scale, self.reencode
            )
        except Exception as exc:
            self.report({"ERROR"}, f"3D3 export failed: {exc}")
            return {"CANCELLED"}
        for msg in warnings:
            self.report({"WARNING"}, msg)
        self.report(
            {"INFO"},
            f"Exported {reencoded + verbatim} shapes "
            f"({reencoded} re-encoded, {verbatim} verbatim)",
        )
        return {"FINISHED"}


# ==========================================================================
# registration
# ==========================================================================
def _menu_import(self, context):
    self.layout.operator(ImportF15SE23D3.bl_idname, text="F-15 SE II Model (.3D3)")


def _menu_export(self, context):
    self.layout.operator(ExportF15SE23D3.bl_idname, text="F-15 SE II Model (.3D3)")


_CLASSES = (ImportF15SE23D3, ExportF15SE23D3)


def register():
    for cls in _CLASSES:
        bpy.utils.register_class(cls)
    bpy.types.TOPBAR_MT_file_import.append(_menu_import)
    bpy.types.TOPBAR_MT_file_export.append(_menu_export)


def unregister():
    bpy.types.TOPBAR_MT_file_export.remove(_menu_export)
    bpy.types.TOPBAR_MT_file_import.remove(_menu_import)
    for cls in reversed(_CLASSES):
        bpy.utils.unregister_class(cls)


if __name__ == "__main__":
    register()
