/* Tests of the asset converter (tools/f15assets) on made-up data. */
#include "f15assets.h"

#include <SDL3/SDL.h>

#include <cstdlib>
#include <functional>
#include <iostream>
#include <random>
#include <sstream>

using namespace f15assets;

namespace {

const size_t kPixelCount = kPicWidth * kPicHeight;

fs::path g_dir;

void require(bool condition, const std::string &message) {
    if (!condition) {
        std::cerr << "failed: " << message << '\n';
        std::exit(1);
    }
}

void requireContains(const std::string &text, const std::string &part) {
    require(text.find(part) != std::string::npos, "expected \"" + part + "\" in \"" + text + "\"");
}

std::string joined(const Problems &problems) {
    std::string text;
    for (const std::string &problem : problems) text += problem + "\n";
    return text;
}

struct Result {
    int code;
    std::string err;
};

Result run(const std::vector<std::string> &args) {
    std::ostringstream out;
    std::ostringstream err;
    const int code = runCli(args, out, err);
    return {code, err.str()};
}

std::string file(const std::string &name) {
    return pathToUtf8(g_dir / name);
}

std::string writeSidecar(const Json &payload) {
    writeJson(g_dir / "in.json", payload, false);
    return file("in.json");
}

Bytes makePixels(const std::function<int(size_t)> &pixel) {
    Bytes pixels(kPixelCount);
    for (size_t i = 0; i < kPixelCount; i++) pixels[i] = static_cast<uint8_t>(pixel(i));
    return pixels;
}

Bytes pixelsOf(const Json &pic) {
    return fromBase64(pic.at("pixels_base64").asString());
}

std::string zeros(size_t size) {
    return toBase64(Bytes(size, 0));
}

/* A small world that the game can make missions in. */
Json makeWorld() {
    const auto site = [](int x, int y, int shape, int flags) {
        return Json::object()
            .set("unitRef", 1)
            .set("x_coord", x)
            .set("y_coord", y)
            .set("unitType", 0)
            .set("targetFlags", flags)
            .set("occupantType", 0)
            .set("patrolCount", 0)
            .set("objectIdx", shape);
    };
    Json objects = Json::array();
    for (int i = 0; i < 3; i++) objects.push(site(0, 0, 0, 0));
    objects.push(site(0x2000, 0x2000, 1, 0));
    objects.push(site(0x2800, 0x2000, 2, 0));
    objects.push(site(0x3000, 0x3000, 3, 0x401));

    Bytes types(100, 0);
    types[1] = 1;
    types[2] = 2;
    const std::string names("\0Hanoi\0Haiphong\0\0\0", 18);
    return Json::object()
        .set("format", "WLD")
        .set("terrain_target_ids", Json::object().set("land", 0).set("water", 0))
        .set("read_item_size", objects.size())
        .set("ground_unit_count", 5)
        .set("world_object_count", 5)
        .set("world_objects", objects)
        .set("flight_units", Json::array())
        .set("shape_target_category_table", zeros(100))
        .set("kill_tally_or_unit_flags", zeros(100))
        .set("mission_object_type_table", toBase64(types))
        .set("terrain_grid", zeros(256))
        .set("name_table", toBase64(Bytes(names.begin(), names.end())))
        .set("name_strings", Json::array().push("").push("Hanoi").push("Haiphong").push("").push(""));
}

Json makeTile(int index, const std::vector<int> &shapes) {
    Json objects = Json::array();
    for (const int shape : shapes) objects.push(Json::object().set("x", objects.size() * 64).set("y", 0).set("z", 0).set("shape_word", shape));
    return Json::object().set("tile_index", index).set("objects", objects);
}

Json makeTiles() {
    Json levels = Json::array();
    for (int level = 0; level < 5; level++) {
        levels.push(Json::object().set("level", level).set("objects", Json::array().push(makeTile(0, level == 2 ? std::vector<int>{1, 2} : std::vector<int>{}))));
    }
    return Json::object().set("format", "3DT").set("levels", levels);
}

Json makeGrid() {
    Json grid = Json::object().set("format", "3DG");
    for (const NamedSize &level : kGridLevels) grid.set(level.name, Json::arrayOf(std::vector<int>(level.size, 0)));
    return grid;
}

Json &objectsOfTile(Json &tiles, size_t level) {
    return tiles.at("levels").items()[level].at("objects").items()[0].at("objects");
}

Bytes make3d3(const Bytes &shape) {
    Bytes data = {0x33, 0x33, 1, 0, 0, 0};
    writeU16(data, static_cast<int64_t>(shape.size()));
    append(data, shape);
    return data;
}

/* One triangle on four face normals. */
Bytes triangleShape() {
    Bytes shape = {0x00, 0x04};
    shape.resize(shape.size() + 32);
    append(shape, {0x03,
                   0xFF, 0xFF, 0, 0, 0, 0, 0, 0,
                   0xFF, 0xFF, 1, 0, 0, 0, 0, 0,
                   0xFF, 0xFF, 0, 0, 1, 0, 0, 0});
    append(shape, {0x03, 0xFF, 0xFF, 0, 1, 0xFF, 0xFF, 1, 2, 0xFF, 0xFF, 2, 0});
    append(shape, {0x01, 0x05, 0x03, 0, 1, 2, 0x01});
    return shape;
}

void testJson() {
    const std::string text = "{\"b\": [1, -2, 0.5, 1.0, 1e-05], \"a\": {\"x\": null, \"y\": true}, \"c\": \"\\u00e9\\ud83d\\ude00\\n\\\"\", \"d\": [], \"e\": {}}";
    require(Json::parse(text).dump() == text, "JSON is written as it was read");
    require(Json::parse("{\"b\":1,\"a\":[2]}").dump(Json::Style::Pretty) == "{\n  \"a\": [\n    2\n  ],\n  \"b\": 1\n}", "pretty JSON has sorted fields");
    require(Json::parse("\"\\u00e9\"").asString() == "\xC3\xA9", "text is UTF-8");
    require(!Json::parse("99999999999999999999").isInt(), "a number that does not fit is not a whole number");
    for (const char *bad : {"", "{", "[1,]", "{\"a\" 1}", "\"a", "[1] 2", "01x", "nul", "{'a': 1}", "\"\\x\""}) {
        bool refused = false;
        try {
            Json::parse(bad);
        } catch (const std::runtime_error &) {
            refused = true;
        }
        require(refused, std::string("bad JSON is refused: ") + bad);
    }
    std::string deep(100000, '[');
    bool refused = false;
    try {
        Json::parse(deep);
    } catch (const std::runtime_error &) {
        refused = true;
    }
    require(refused, "very deep JSON is refused");
}

void testHelpers() {
    require(toBase64({'a'}) == "YQ==" && toBase64({'a', 'b'}) == "YWI=" && toBase64({'a', 'b', 'c'}) == "YWJj", "base64 is written with padding");
    require(fromBase64("YWI=") == Bytes({'a', 'b'}) && fromBase64("").empty(), "base64 is read");
    require(sha256({'a', 'b', 'c'}) == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad", "SHA-256 of the standard example");
    require(sha256({}) == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855", "SHA-256 of nothing");
}

void testCompressionRoundtrip() {
    std::mt19937 random(1);
    std::vector<std::pair<std::string, Bytes>> images;
    images.emplace_back("noise", makePixels([&](size_t) { return static_cast<int>(random() & 0xFF); })); /* fills the dictionary many times */
    images.emplace_back("one color", Bytes(kPixelCount, 0));
    images.emplace_back("marker", Bytes(kPixelCount, 0x90));
    int left = 0;
    uint8_t value = 0;
    images.emplace_back("short runs", makePixels([&](size_t) {
                            if (left-- == 0) {
                                left = static_cast<int>(random() % 6);
                                value = Bytes{0x00, 0x09, 0x90}[random() % 3];
                            }
                            return value;
                        }));
    images.emplace_back("long runs", makePixels([](size_t i) { return static_cast<int>(i / 256); }));

    for (const auto &entry : images) {
        for (int width = 9; width <= 12; width++) {
            const Json decoded = decodePic(encodePic({entry.second, true, width}), "A.PIC");
            require(decoded.at("bitstream_mode").asString() == "byte" && decoded.at("max_lzw_width").asInt() == width, entry.first + " keeps its mode");
            require(pixelsOf(decoded) == entry.second, entry.first + " survives compression");
        }
        Bytes nibbles = entry.second;
        for (uint8_t &pixel : nibbles) pixel &= 0x0F;
        const Json decoded = decodePic(encodePic({nibbles, false, kPicMaxCodeWidth}), "A.PIC");
        require(decoded.at("bitstream_mode").asString() == "nibble", entry.first + " keeps nibble mode");
        require(pixelsOf(decoded) == nibbles, entry.first + " survives compression in nibble mode");
    }
}

void testPng() {
    for (const int colors : {16, 256}) {
        const Bytes pixels = makePixels([colors](size_t i) { return static_cast<int>(i / 7) % colors; });
        savePng(g_dir / "image.png", pixels, kPicWidth, kPicHeight, defaultPalette(colors == 16 ? 4 : 8));
        const Result result = run({"encode", file("image.png"), file("NEW.PIC")});
        require(result.code == 0 && result.err.empty(), "a PNG is encoded: " + result.err);
        const Json decoded = decodePic(readFile(g_dir / "NEW.PIC"), "NEW.PIC");
        require(decoded.at("bitstream_mode").asString() == (colors == 16 ? "nibble" : "byte"), "the mode follows from the colors");
        require(pixelsOf(decoded) == pixels, "the pixels survive the PNG");
    }
}

void testPngWithSidecar() {
    Bytes palette;
    for (int i = 0; i < 768; i++) palette.push_back(static_cast<uint8_t>(255 - i / 3));
    savePng(g_dir / "a.png", makePixels([](size_t i) { return static_cast<int>(i % 256); }), kPicWidth, kPicHeight, palette);
    const std::string sidecar = writeSidecar(
        Json::object().set("format", "PIC").set("bitstream_mode", "byte").set("max_lzw_width", 12).set("palette_rgb8_base64", toBase64(palette)));
    require(run({"encode", file("a.png"), file("A.PIC")}).code == 1, "an unknown palette needs the sidecar");
    require(run({"encode", file("a.png"), file("A.PIC"), "--sidecar", sidecar}).code == 0, "the palette comes from the sidecar");
    require(readFile(g_dir / "A.PIC")[0] == 256 - 12, "the compression mode comes from the sidecar");
    requireContains(run({"encode", file("a.png"), file("A.PIC"), "--sidecar", writeSidecar(Json::object().set("format", "PIC"))}).err, "has no bitstream_mode");
}

void testUnsuitablePngIsRefused() {
    const Bytes pixels = makePixels([](size_t i) { return static_cast<int>(i % 16); });
    const auto refusal = [](const std::string &png) {
        const Result result = run({"encode", png, file("REFUSED.PIC")});
        require(result.code == 1 && !fs::exists(g_dir / "REFUSED.PIC"), "nothing is written for an unsuitable PNG");
        return result.err;
    };

    savePng(g_dir / "bad.png", pixels, kPicWidth, kPicHeight - 1, defaultPalette(4));
    requireContains(refusal(file("bad.png")), "must be 320x200");
    savePng(g_dir / "bad.png", pixels, kPicWidth, kPicHeight, Bytes(768, 1));
    requireContains(refusal(file("bad.png")), "does not have the game's palette");

    SDL_Surface *surface = SDL_CreateSurface(kPicWidth, kPicHeight, SDL_PIXELFORMAT_RGB24);
    require(surface && SDL_SavePNG(surface, file("bad.png").c_str()), "write a true color PNG");
    SDL_DestroySurface(surface);
    requireContains(refusal(file("bad.png")), "must be an indexed");

    writeFile(g_dir / "bad.png", std::string("not an image"));
    requireContains(refusal(file("bad.png")), "is not a PNG");

    savePng(g_dir / "image.png", pixels, kPicWidth, kPicHeight, defaultPalette(4));
    for (const char *name : {"title640.pic", "1.PIC"}) requireContains(run({"encode", file("image.png"), file(name)}).err, "own image layout");
}

void testExternalPalette() {
    writeFile(g_dir / "PAL.PIC", encodePic({makePixels([](size_t i) { return static_cast<int>(i % 256); }), true, 11}));
    writeFile(g_dir / "pal.pal", Bytes(768, 0x3F));
    require(run({"decode", file("PAL.PIC"), file("pal.json")}).code == 0, "decode an image with a palette file");
    const Bytes text = readFile(g_dir / "pal.json");
    const Json pic = Json::parse(std::string(text.begin(), text.end()));
    require(pic.at("palette_profile").at("source").asString() == "same_stem_pal", "the palette file is found in any case");
    require(fromBase64(pic.at("palette_rgb8_base64").asString()) == Bytes(768, 0xFF), "the palette has 8-bit channels");
}

void testWorldFiles() {
    struct Case {
        const char *name;
        Json payload;
        Json (*parse)(const Bytes &);
        Bytes (*build)(const Json &);
    };
    for (const Case &c : {Case{"LIBYA.WLD", makeWorld(), parseWld, buildWld}, Case{"lb.3dt", makeTiles(), parse3dt, build3dt}, Case{"LB.3DG", makeGrid(), parse3dg, build3dg}}) {
        const Result result = run({"encode", writeSidecar(c.payload), file(c.name)});
        require(result.code == 0, std::string(c.name) + " is encoded: " + result.err);
        const Bytes data = readFile(g_dir / c.name);
        require(data == c.build(c.payload) && c.build(c.parse(data)) == data, std::string(c.name) + " survives a round trip");
        /* Only the last one has the other two files next to it. */
        require((result.err.find("warning") != std::string::npos) == (std::string(c.name) != "LB.3DG"), "warn if the theater is not complete");
    }

    const Bytes before = readFile(g_dir / "LIBYA.WLD");
    const Result result = run({"encode", writeSidecar(makeWorld().set("mission_object_type_table", zeros(100))), file("LIBYA.WLD")});
    require(result.code == 1 && readFile(g_dir / "LIBYA.WLD") == before, "a world without targets is not written");
    requireContains(result.err, "none of the shapes");
}

void testWrongInputIsRefused() {
    const std::string source = writeSidecar(makeWorld());
    requireContains(run({"encode", source, file("LB.3DT")}).err, "holds WLD data");
    requireContains(run({"encode", source, file("LB.3D3")}).err, "Blender");
    requireContains(run({"encode", source, file("A.PIC")}).err, "from a PNG");
    requireContains(run({"encode", writeSidecar(Json::object().set("format", "WLD")), file("X.WLD")}).err, "has no world_objects");
    require(run({}).code == 2 && run({"nonsense"}).code == 2 && run({"decode", "a"}).code == 2, "bad usage has its own exit code");
    requireContains(run({"decode", "a", "b", "--nonsense"}).err, "no option --nonsense");
    requireContains(run({"decode", "a", "b", "--png"}).err, "needs a value");

    writeFile(g_dir / "A.WLD", buildWld(makeWorld()));
    requireContains(run({"decode", file("A.WLD"), file("a.json"), "--png", file("a.png")}).err, "only supported for PIC");
    requireContains(run({"decode", file("A.WLD"), file("a.json"), "--gltf", file("a.glb")}).err, "only supported for 3D3");
    writeFile(g_dir / "A.WLD", Bytes(5, 0));
    requireContains(run({"decode", file("A.WLD"), file("a.json")}).err, "too short");
}

void testEditedNames() {
    Json world = makeWorld();
    const size_t size = buildWld(world).size();
    const auto rename = [&world](const char *name) {
        world.at("name_strings").items()[1] = Json(name);
        require(checkWld(world).empty(), "the new name is fine");
        const Bytes data = buildWld(world);
        const Json names = parseWld(data).at("name_strings");
        require(names.items()[1].asString() == name && names.items()[2].asString() == "Haiphong", "the name is changed");
        return data.size();
    };
    require(rename("Hue") == size, "a shorter name leaves the size as it is");
    require(rename("S\xC3\xA3o") == size, "a name can have accents");
    rename("A longer name than before");
    world.at("name_strings").items()[1] = Json("\xE4\xBD\xA0");
    requireContains(joined(checkWld(world)), "characters the game cannot store");
}

void testBadWorldIsRefused() {
    require(checkWld(makeWorld()).empty(), "the made-up world is fine");
    const auto expect = [](const std::string &message, const std::function<void(Json &)> &edit) {
        Json world = makeWorld();
        edit(world);
        requireContains(joined(checkWld(world)), message);
    };
    const auto setObject = [](size_t index, const char *field, int value) {
        return [=](Json &world) { world.at("world_objects").items()[index].set(field, value); };
    };
    expect("read_item_size", [](Json &world) { world.at("world_objects").items().pop_back(); });
    expect("objectIdx is not a shape", setObject(3, "objectIdx", 97));
    expect("unitRef is not a name", setObject(3, "unitRef", 100));
    expect("unitType is not a site type", setObject(3, "unitType", 16));
    expect("x_coord must be a whole number", setObject(3, "x_coord", 70000));
    expect("x_coord must be a whole number", [](Json &world) { world.at("world_objects").items()[3].set("x_coord", 1.5); });
    expect("no base", setObject(5, "targetFlags", 0));
    expect("no free cell", [](Json &world) { world.set("terrain_grid", toBase64(Bytes(256, 1))); });
    expect("terrain_grid must be 256 bytes", [](Json &world) { world.set("terrain_grid", zeros(255)); });
    expect("longer than 30", [](Json &world) { world.at("name_strings").items()[1] = Json(std::string(31, 'x')); });
    expect("room for 749", [](Json &world) { world.set("name_strings", Json::arrayOf(std::vector<std::string>(25, std::string(30, 'x')))); });
}

void testPatrolsNeedAPlace() {
    Json world = makeWorld();
    for (int i = 0; i < 5; i++) {
        Json unit = Json::object();
        for (const Field &field : kFlightUnitFields) unit.set(field.name, 0);
        world.at("flight_units").push(unit);
    }
    world.at("flight_units").items()[0].set("flags", 0x80);
    require(checkWld(world).empty(), "the patrol has a place");
    for (size_t i = 3; i < 5; i++) world.at("world_objects").items()[i].set("targetFlags", 0x100);
    requireContains(joined(checkWld(world)), "no place for patrols");
}

void testBadTilesAndGridAreRefused() {
    require(check3dt(makeTiles()).empty() && check3dg(makeGrid()).empty(), "the made-up tiles and grid are fine");
    Json tiles = makeTiles();
    objectsOfTile(tiles, 2).items()[0].set("shape_word", 97);
    requireContains(joined(check3dt(tiles)), "not a shape");
    tiles = makeTiles();
    for (int i = 0; i < 500; i++) objectsOfTile(tiles, 2).push(Json(objectsOfTile(tiles, 2).items()[0]));
    requireContains(joined(check3dt(tiles)), "room for 501");
    tiles = makeTiles();
    tiles.at("levels").items()[0].at("objects").items()[0].set("tile_index", 1);
    requireContains(joined(check3dt(tiles)), "cannot be moved");
    Json grid = makeGrid();
    grid.at("level3_grid").items()[5] = Json(32);
    requireContains(joined(check3dg(grid)), "level3_grid cell 5");
}

void testModels() {
    const Json gltf = exportGltf(parse3d3(make3d3(triangleShape())));
    require(gltf.at("meshes").size() == 1 && gltf.at("nodes").size() == 1, "the shape becomes a mesh");
    const Json &primitives = gltf.at("meshes").items()[0].at("primitives");
    require(primitives.size() == 2 && primitives.items()[0].at("mode").asInt() == 4, "it has a triangle and its edges");
    require(gltf.at("accessors").items()[1].at("count").asInt() == 3, "the triangle has three corners");

    const Bytes glb = exportGlb(parse3d3(make3d3(triangleShape())));
    require(std::string(glb.begin(), glb.begin() + 4) == "glTF" && readU16(glb, 4) == 2, "the GLB has its header");
    require(readU16(glb, 8) == glb.size() && std::string(glb.begin() + 16, glb.begin() + 20) == "JSON", "the GLB has the right size");

    /* One vertex from the shared coordinates and nothing to draw. */
    Bytes shared = make3d3({0x00, 0x00, 0x81, 0xFF, 0xFF, 0x00, 0x00, 0x00});
    append(shared, {1, 0, 0, 0, 1, 7, 0, 1, 8, 0, 1, 9, 0});
    const Json extras = exportGltf(parse3d3(shared)).at("extras");
    require(extras.at("shared_vertex_pool").at("index_count").asInt() == 1, "the shared coordinates are described");
    require(extras.at("skipped_shapes").items()[0].at("shape_payload").at("unresolved_vertex_count").asInt() == 0, "the shared vertex is found");

    const Json broken = exportGltf(parse3d3(make3d3({7, 62, 7, 7, 16, 61, 62, 63, 64, 34, 65})));
    require(broken.at("meshes").size() == 0, "a broken shape is left out");
    require(broken.at("extras").at("skipped_shapes").items()[0].at("shape_payload").at("render_error").asString() == "truncated 3D3 face-normal block",
            "the reason is given");

    /* Broken shapes must not read outside their data. */
    std::mt19937 random(1);
    for (int i = 0; i < 3000; i++) {
        Bytes shape = triangleShape();
        shape.resize(1 + random() % shape.size());
        for (int n = 0; n < 3; n++) shape[random() % shape.size()] = static_cast<uint8_t>(random());
        exportGlb(parse3d3(make3d3(shape)));
    }
}

void testConvertAll() {
    const fs::path game = g_dir / "game";
    fs::create_directories(game / "nested");
    writeFile(game / "TITLE.PIC", encodePic({Bytes(kPixelCount, 1), true, 12}));
    writeFile(game / "SCENERY.3D3", make3d3(triangleShape()));
    writeFile(game / "SCENERY.WLD", buildWld(makeWorld()));
    writeFile(game / "nested" / "TACTICS.3DT", build3dt(makeTiles()));
    writeFile(game / "F15DGTL.BIN", Bytes(0x3300, 0x80));

    require(run({"convert-tree", file("game"), file("tree"), "--recursive", "--models=gltf", "--no-png"}).code == 0, "convert a tree");
    for (const char *name : {"TITLE.json", "SCENERY.3D3.json", "SCENERY.3D3.gltf", "SCENERY.WLD.json", "nested/TACTICS.3DT.json"}) {
        require(fs::exists(g_dir / "tree" / name), std::string("convert-tree writes ") + name);
    }
    require(!fs::exists(g_dir / "tree" / "TITLE.png"), "--no-png leaves the images out");

    require(run({"--pretty", "convert-all", file("game"), file("all")}).code == 0, "convert everything");
    for (const char *name : {"TITLE.png", "SCENERY.3D3.glb", "fonts/font_0.bdf", "fonts/font_5.png", "fonts/fonts.json", "sounds/f15dgtl_raw.wav",
                             "sounds/voice_cue_001_sample4.json", "sounds/sounds.json"}) {
        require(fs::exists(g_dir / "all" / name), std::string("convert-all writes ") + name);
    }
    require(!fs::exists(g_dir / "all" / "nested"), "convert-all only looks in the game folder itself");
    require(!fs::exists(g_dir / "all" / "sounds" / "voice_cue_002_sample2_variant0.wav"), "a sample that is not in the file is left out");
    require(fs::file_size(g_dir / "all" / "sounds" / "f15dgtl_raw.wav") == 44 + 0x3300, "the WAV has a header and the samples");

    writeFile(game / "BAD.3DG", Bytes(3, 0));
    const Result result = run({"convert-tree", file("game"), file("tree"), "--continue-on-error"});
    require(result.code == 1, "a file that fails sets the exit code");
    requireContains(result.err, "BAD.3DG");
}

} // namespace

int main() {
    g_dir = fs::temp_directory_path() / "f15se2-ex-asset-tools-tests";
    fs::remove_all(g_dir);
    fs::create_directories(g_dir);

    testJson();
    testHelpers();
    testCompressionRoundtrip();
    testPng();
    testPngWithSidecar();
    testUnsuitablePngIsRefused();
    testExternalPalette();
    testWorldFiles();
    testWrongInputIsRefused();
    testEditedNames();
    testBadWorldIsRefused();
    testPatrolsNeedAPlace();
    testBadTilesAndGridAreRefused();
    testModels();
    testConvertAll();

    fs::remove_all(g_dir);
    std::cout << "asset tools behavior tests passed\n";
    return 0;
}
