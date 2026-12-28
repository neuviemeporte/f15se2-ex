"""Checks on edited world data, so that mistakes show up here and not in the game.

Each check returns a list of problems. Most are things the game refuses to load
(loadWorldFile(), stLoad3DT() and stLoad3DG()). The rest are worlds that load but
leave mission generation (generateMission()) searching forever or without a mission.
"""

from __future__ import annotations

from typing import Any, Dict, List, Optional

from .io import from_base64

MAX_WORLD_OBJECTS = 75
MAX_FLIGHT_UNITS = 19
MAX_SHAPES = 97
MAX_NAMES = 100
MAX_NAME_LENGTH = 30
MAX_NAME_BYTES = 749
MAX_TILES = 32
MAX_TILE_OBJECTS = 501
FIRST_REAL_ITEM = 3  # the ones before it are filled in by mission generation
PLANE_TYPE_COUNT = 19
TARGETKIND_COUNT = 13
# unitTypeRemapTable has 25 entries; these lead to a type that is not in it.
UNIT_TYPES = frozenset(range(25)) - {16, 23}

TARGETF_AIRFIELD = 0x01
TARGETF_NEUTRAL = 0x100
TARGETF_CARRIER = 0x200
TARGETF_FRIENDLY = 0x400
TARGETF_AIRSTRIP = 0x800
AIRCRAFTF_PATROL = 0x80

# Object types that missionTable has a mission for.
MISSION_OBJECT_TYPES = frozenset(range(1, 0x18)) - {0x08, 0x0B}

_U8 = (0, 0xFF)
_U16 = (0, 0xFFFF)
_S16 = (-0x8000, 0x7FFF)
_S32 = (-0x80000000, 0x7FFFFFFF)

_WORLD_OBJECT_FIELDS = {
    "unitRef": _U16,
    "x_coord": _U16,
    "y_coord": _U16,
    "unitType": _S16,
    "targetFlags": _S16,
    "occupantType": _S16,
    "patrolCount": _S16,
    "objectIdx": _S16,
}
_FLIGHT_UNIT_FIELDS = {
    "waypointIdx": _S16,
    "x": _U16,
    "y": _U16,
    "altitude": _U16,
    "xPrecise": _S32,
    "yPrecise": _S32,
    "heading": _S16,
    "pitch": _S16,
    "roll": _S16,
    "planeType": _S16,
    "flags": _S16,
    "maxSpeed": _S16,
    "fuel": _U16,
    "weaponType": _S16,
    "terrainColor": _S16,
    "damage": _S16,
}
_TILE_OBJECT_FIELDS = {"x": _S16, "y": _S16, "z": _S16, "shape_word": _U16}
_WLD_TABLES = {
    "shape_target_category_table": 100,
    "kill_tally_or_unit_flags": 100,
    "mission_object_type_table": 100,
    "terrain_grid": 256,
}


def _bad_numbers(where: str, record: Dict[str, Any], fields: Dict[str, tuple[int, int]]) -> List[str]:
    problems = []
    for name, (low, high) in fields.items():
        value = record.get(name)
        if type(value) is not int or not low <= value <= high:
            problems.append(f"{where}: {name} must be a whole number from {low} to {high}, not {value!r}")
    return problems


def _check_names(names: List[Any]) -> List[str]:
    problems = []
    for index, name in enumerate(names):
        if not isinstance(name, str) or "\0" in name or any(ord(ch) > 0xFF for ch in name):
            problems.append(f"name {index} has characters the game cannot store: {name!r}")
        elif len(name) > MAX_NAME_LENGTH:
            problems.append(f"name {index} is longer than {MAX_NAME_LENGTH} characters: {name!r}")
    if problems:
        return problems
    used = list(names)
    while used and not used[-1]:
        used.pop()
    if len(used) > MAX_NAMES:
        problems.append(f"{len(used)} names, but the game only has room for {MAX_NAMES}")
    size = sum(len(name) + 1 for name in used)
    if size > MAX_NAME_BYTES:
        problems.append(f"the names take {size} bytes, but the game only has room for {MAX_NAME_BYTES}")
    return problems


def check_wld(world: Dict[str, Any]) -> List[str]:
    objects = world["world_objects"]
    units = world["flight_units"]
    count = len(objects)

    problems = _bad_numbers("terrain_target_ids", world["terrain_target_ids"], {"land": _U8, "water": _U8})
    problems += _bad_numbers(
        "world", world, {"read_item_size": _U16, "ground_unit_count": _U16, "world_object_count": _U16}
    )
    for i, obj in enumerate(objects):
        problems += _bad_numbers(f"world object {i}", obj, _WORLD_OBJECT_FIELDS)
    for i, unit in enumerate(units):
        problems += _bad_numbers(f"flight unit {i}", unit, _FLIGHT_UNIT_FIELDS)
    for key, size in _WLD_TABLES.items():
        length = len(from_base64(world[key]))
        if length != size:
            problems.append(f"{key} must be {size} bytes, not {length}")
    problems += _check_names(world.get("name_strings", []))
    if problems:
        return problems

    ground_count = world["ground_unit_count"]
    base_start = world["world_object_count"]
    if world["read_item_size"] != count:
        problems.append(f"read_item_size is {world['read_item_size']}, but there are {count} world objects")
    if count > MAX_WORLD_OBJECTS:
        problems.append(f"{count} world objects, but the game only has room for {MAX_WORLD_OBJECTS}")
    if ground_count > count:
        problems.append(f"ground_unit_count is {ground_count}, but there are {count} world objects")
    if not FIRST_REAL_ITEM < base_start < count:
        problems.append(
            f"world_object_count is {base_start}, but must be more than {FIRST_REAL_ITEM} "
            f"and less than the number of world objects ({count})"
        )
    if len(units) > MAX_FLIGHT_UNITS:
        problems.append(f"{len(units)} flight units, but the game only has room for {MAX_FLIGHT_UNITS}")

    for key, shape in world["terrain_target_ids"].items():
        if shape >= MAX_SHAPES:
            problems.append(f"terrain_target_ids: {key} is not a shape: {shape}")
    for i, obj in enumerate(objects):
        if obj["objectIdx"] & 0xFF >= MAX_SHAPES:
            problems.append(f"world object {i}: objectIdx is not a shape: {obj['objectIdx']}")
        if obj["unitRef"] >= MAX_NAMES:
            problems.append(f"world object {i}: unitRef is not a name: {obj['unitRef']}")
        if obj["unitType"] not in UNIT_TYPES:
            problems.append(f"world object {i}: unitType is not a site type: {obj['unitType']}")
    for i, unit in enumerate(units):
        if not 0 <= unit["planeType"] < PLANE_TYPE_COUNT:
            problems.append(f"flight unit {i}: planeType is not an aircraft: {unit['planeType']}")
        if not 0 <= unit["waypointIdx"] < count:
            problems.append(f"flight unit {i}: waypointIdx is not a world object: {unit['waypointIdx']}")
    for i, category in enumerate(from_base64(world["shape_target_category_table"])):
        if category & 0xF >= TARGETKIND_COUNT:
            problems.append(f"shape_target_category_table: shape {i} has a bad category: {category & 0xF}")
    if problems:
        return problems

    if not _free_cells(world):
        problems.append("terrain_grid has no free cell (low two bits 0) for a target, not counting the outer ones")
    if not any(
        obj["targetFlags"] & (TARGETF_NEUTRAL | TARGETF_FRIENDLY)
        and obj["targetFlags"] & (TARGETF_AIRFIELD | TARGETF_CARRIER)
        and not obj["targetFlags"] & TARGETF_AIRSTRIP
        for obj in objects[base_start:]
    ):
        problems.append(f"no base to start from among the world objects from {base_start} on")
    # The last four flight units do not get a place to start.
    if any(unit["flags"] & AIRCRAFTF_PATROL for unit in units[:-4]) and all(
        obj["targetFlags"] & TARGETF_NEUTRAL for obj in objects[FIRST_REAL_ITEM:base_start]
    ):
        problems.append(
            f"no place for patrols: world objects {FIRST_REAL_ITEM} to {base_start - 1} are all neutral"
        )
    return problems


def check_3dt(tiles: Dict[str, Any]) -> List[str]:
    levels = tiles["levels"]
    if len(levels) != 5:
        return [f"there must be 5 levels, not {len(levels)}"]
    problems = []
    total = 0
    for number, level in enumerate(levels):
        if len(level["objects"]) > MAX_TILES:
            problems.append(f"level {number} has more than {MAX_TILES} tiles")
        for index, tile in enumerate(level["objects"]):
            where = f"level {number} tile {index}"
            # The grid refers to tiles by their position in the file.
            if tile.get("tile_index", index) != index:
                problems.append(f"{where}: tile_index is {tile['tile_index']}; tiles cannot be moved or left out")
            for i, obj in enumerate(tile["objects"]):
                bad = _bad_numbers(f"{where} object {i}", obj, _TILE_OBJECT_FIELDS)
                if not bad and obj["shape_word"] >= MAX_SHAPES:
                    bad = [f"{where} object {i}: shape_word is not a shape: {obj['shape_word']}"]
                problems += bad
            total += len(tile["objects"])
    if total > MAX_TILE_OBJECTS:
        problems.append(f"{total} objects, but the game only has room for {MAX_TILE_OBJECTS}")
    return problems


def check_3dg(grid: Dict[str, Any]) -> List[str]:
    problems = []
    for key, size, limit in (
        ("level4_top_grid", 16, 256),
        ("level3_grid", 256, MAX_TILES),
        ("level2_subgrid", 512, MAX_TILES),
        ("level1_subgrid", 512, MAX_TILES),
        ("level0_subgrid", 512, MAX_TILES),
    ):
        cells = grid[key]
        if len(cells) != size:
            problems.append(f"{key} must have {size} cells, not {len(cells)}")
        for i, cell in enumerate(cells):
            if type(cell) is not int or not 0 <= cell < limit:
                problems.append(f"{key} cell {i} must be a whole number from 0 to {limit - 1}, not {cell!r}")
    return problems


def _free_cells(world: Dict[str, Any]) -> List[tuple[int, int]]:
    """Terrain cells where generateMission() looks for targets."""
    grid = from_base64(world["terrain_grid"])
    return [(x, y) for y in range(1, 15) for x in range(1, 15) if not grid[x + y * 16] & 3]


def _s16(value: int) -> int:
    return ((value + 0x8000) & 0xFFFF) - 0x8000


class _Terrain:
    """stFindNearestTileObject() and the lookups it needs."""

    # Same order as stNeighborX/stNeighborY: of two equally near objects the first one counts.
    _NEIGHBOURS = ((-1, 1), (1, 1), (1, -1), (-1, -1), (0, 1), (1, 0), (0, -1), (-1, 0), (0, 0))

    def __init__(self, world: Dict[str, Any], tiles: Dict[str, Any], grid: Dict[str, Any]):
        types = from_base64(world["mission_object_type_table"])
        self._level3 = grid["level3_grid"]
        self._level2 = grid["level2_subgrid"]
        self._level1 = grid["level1_subgrid"]
        self._targets = {
            level: [
                [
                    (obj["x"], obj["y"], obj["shape_word"])
                    for obj in tile["objects"]
                    if types[obj["shape_word"]] != 0
                ]
                for tile in tiles["levels"][level]["objects"]
            ]
            for level in (1, 2)
        }

    def _cell_targets(self, level: int, col: int, row: int) -> List[tuple[int, int, int]]:
        size = 0x100 if level == 1 else 0x40
        if not (0 <= col < size and 0 <= row < size):
            return []
        shift = 4 if level == 1 else 2
        cell = self._level3[(col >> shift) + ((row >> shift) << 4)]
        if level == 1:
            cell = self._subcell(self._level2, cell, col >> 2, row >> 2)
            cell = self._subcell(self._level1, cell, col, row)
        else:
            cell = self._subcell(self._level2, cell, col, row)
        tiles = self._targets[level]
        return tiles[cell] if cell < len(tiles) else []

    @staticmethod
    def _subcell(subgrid: List[int], parent: int, col: int, row: int) -> int:
        return subgrid[(col & 3) + ((row & 3) << 2) + (parent << 4)]

    def nearest(self, x: int, y: int) -> Optional[tuple[int, int, int]]:
        """World position and shape of the target nearest to a world position."""
        world_x = x << 5
        world_y = (0x8000 - y) << 5
        best = 0x7FFF
        found = None
        for level in (1, 2):
            down = 0 if level == 1 else 2
            col, in_x = divmod(world_x >> down, 0x1000)
            row, in_y = divmod(world_y >> down, 0x1000)
            for step_x, step_y in self._NEIGHBOURS:
                for obj_x, obj_y, shape in self._cell_targets(level, col + step_x, row + step_y):
                    dx = _s16(obj_x + step_x * 0x1000 - in_x + 0x800)
                    dy = _s16(obj_y + step_y * 0x1000 - in_y + 0x800)
                    dist = _s16(abs(dx) + abs(dy))
                    if level == 1:
                        dist >>= 2
                    else:
                        dx = _s16(dx << 2)
                        dy = _s16(dy << 2)
                    if dist < best:
                        best = dist
                        found = (_s16((world_x + dx) >> 5), _s16(0x8000 - ((world_y + dy) >> 5)), shape)
        return found


def _distance(a: tuple[int, int], b: tuple[int, int]) -> int:
    dx = abs(_s16(a[0] - b[0]))
    dy = abs(_s16(a[1] - b[1]))
    return min(max(dx, dy) + (min(dx, dy) >> 1), 0x7FFF)


def check_theater(
    world: Dict[str, Any], tiles: Dict[str, Any], grid: Dict[str, Any], *, desert_storm: bool = False
) -> List[str]:
    """Whether mission generation can find two targets. The files must be valid by themselves.

    The preset Desert Storm missions look at fixed places, which are not checked.
    """
    types = from_base64(world["mission_object_type_table"])
    terrain = _Terrain(world, tiles, grid)
    placed = {
        (_s16(obj["x_coord"]), _s16(obj["y_coord"])): obj["objectIdx"]
        for obj in reversed(world["world_objects"][FIRST_REAL_ITEM:])
    }
    sites: Dict[tuple[int, int], int] = {}
    cells = _free_cells(world)
    # One position per cell at a time, so that two suitable targets turn up early.
    for offset in range(256):
        for cell_x, cell_y in cells:
            x = cell_x * 0x800 + (offset & 15) * 0x80
            y = cell_y * 0x800 + (offset >> 4) * 0x80
            # The game draws from 0x840 up, in steps of 0x80.
            found = terrain.nearest(x + 0x40, y + 0x40)
            if found is None or found[:2] in sites:
                continue
            site = found[:2]
            shape = placed.get(site, found[2] + 0x100)
            if types[shape & 0x7F] not in MISSION_OBJECT_TYPES:
                continue
            for other, other_shape in sites.items():
                if (desert_storm or shape != other_shape) and _distance(site, other) >> 6 <= 200:
                    return []
            sites[site] = shape
    if not sites:
        return ["none of the shapes that missions can have as a target are near a free terrain cell"]
    return ["missions need two targets of different shapes that are not too far apart"]
