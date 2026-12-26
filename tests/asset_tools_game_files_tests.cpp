/* Tests of the asset converter (tools/f15assets) on the original game files, which are not
 * in the repository. They are read from F15SE2_DIR, or else from the build directory where
 * the game looks for them too. */
#include "f15assets.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cstdlib>
#include <iostream>
#include <set>

using namespace f15assets;

namespace {

const int kSkipped = 77;
const size_t kRegularImageCount = 27;

fs::path g_game;
fs::path g_dir;

void require(bool condition, const std::string &message) {
    if (!condition) {
        std::cerr << "failed: " << message << '\n';
        std::exit(1);
    }
}

std::vector<fs::path> filesWith(const std::set<std::string> &extensions) {
    std::vector<fs::path> files;
    for (const auto &entry : fs::directory_iterator(g_game)) {
        if (extensions.count(upperCase(pathToUtf8(entry.path().extension())))) files.push_back(entry.path());
    }
    std::sort(files.begin(), files.end());
    return files;
}

std::string nameOf(const fs::path &path) {
    return upperCase(pathToUtf8(path.filename()));
}

bool isSpecialImage(const fs::path &path) {
    const std::string name = nameOf(path);
    return name == "TITLE640.PIC" || name == "1.PIC" || name == "2.PIC" || name == "3.PIC" || name == "4.PIC";
}

int run(const std::vector<std::string> &args) {
    return runCli(args, std::cout, std::cerr);
}

void testImages() {
    const std::string png = pathToUtf8(g_dir / "a.png");
    const std::string json = pathToUtf8(g_dir / "a.json");
    const std::string out = pathToUtf8(g_dir / "a.pic");
    size_t count = 0;
    for (const fs::path &path : filesWith({".PIC", ".SPR"})) {
        const std::string name = nameOf(path);
        require(run({"decode", pathToUtf8(path), json, "--png", png}) == 0, name + " is decoded");
        if (isSpecialImage(path)) continue;
        count++;
        require(run({"encode", png, out}) == 0 && readFile(out) == readFile(path), name + " is made again from its PNG");
        require(run({"encode", png, out, "--sidecar", json}) == 0 && readFile(out) == readFile(path), name + " is made again with its sidecar");
    }
    require(count == kRegularImageCount, "all images are there");
}

void testModels() {
    size_t count = 0;
    for (const fs::path &path : filesWith({".3D3"})) {
        const Json gltf = exportGltf(parse3d3(readFile(path)));
        require(gltf.at("meshes").size() > 0, nameOf(path) + " has models");
        count++;
    }
    require(count > 0, "there are model files");
}

template <class Parse, class Check, class Build>
void testWorldFormat(const char *extension, Parse parse, Check check, Build build) {
    const std::vector<fs::path> files = filesWith({extension});
    require(files.size() == 7, std::string("all theaters have a ") + extension);
    for (const fs::path &path : files) {
        const Json payload = parse(readFile(path));
        require(check(payload).empty(), nameOf(path) + " has no problems");
        require(build(Json::parse(payload.dump())) == readFile(path), nameOf(path) + " is made again from its JSON");
    }
}

struct Theater {
    Json world;
    Json tiles;
    Json grid;

    Theater(const std::string &worldName, const std::string &tileName)
        : world(parseWld(readFile(findFile(g_game, worldName + ".WLD")))),
          tiles(parse3dt(readFile(findFile(g_game, tileName + ".3DT")))),
          grid(parse3dg(readFile(findFile(g_game, tileName + ".3DG")))) {}

    Problems check(bool desertStorm = false) const { return checkTheater(world, tiles, grid, desertStorm); }
};

void testTheaters() {
    const std::vector<std::pair<std::string, std::string>> names = {
        {"LIBYA", "LB"}, {"GULF", "PG"}, {"VN", "VN"}, {"ME", "ME"}, {"NC", "NC"}, {"CE", "CE"}, {"JP", "JP"}};
    for (const auto &name : names) {
        require(Theater(name.first, name.second).check(name.first == "JP").empty(), name.first + " has targets");
    }

    Theater theater("VN", "VN");
    const Bytes types = fromBase64(theater.world.at("mission_object_type_table").asString());
    theater.world.set("mission_object_type_table", toBase64(Bytes(100, 0)));
    Problems problems = theater.check();
    require(problems.size() == 1 && problems[0].find("none of the shapes") == 0, "a theater without targets is refused");

    /* Objects of one shape only: a second target is never different enough. */
    std::set<int64_t> shapes;
    for (size_t level = 1; level <= 2; level++) {
        for (const Json &tile : theater.tiles.at("levels").items()[level].at("objects").items()) {
            for (const Json &object : tile.at("objects").items()) shapes.insert(object.at("shape_word").asInt());
        }
    }
    const auto shape = std::find_if(shapes.begin(), shapes.end(), [&types](int64_t s) { return types[static_cast<size_t>(s)] >= 1 && types[static_cast<size_t>(s)] <= 7; });
    require(shape != shapes.end(), "there is a shape that can be a target");
    Bytes oneType(100, 0);
    oneType[static_cast<size_t>(*shape)] = types[static_cast<size_t>(*shape)];
    theater.world.set("mission_object_type_table", toBase64(oneType));
    for (Json &object : theater.world.at("world_objects").items()) object.set("x_coord", 0).set("y_coord", 0);
    problems = theater.check();
    require(problems.size() == 1 && problems[0].find("two targets") != std::string::npos, "a theater with one kind of target is refused");
}

} // namespace

int main() {
    const char *dir = SDL_getenv("F15SE2_DIR");
    g_game = pathFromUtf8(dir && *dir ? dir : F15_BUILD_DIR);
    if (findFile(g_game, "15FLT.3D3").empty()) {
        std::cout << "skipped: no game files in " << pathToUtf8(g_game) << '\n';
        return kSkipped;
    }
    g_dir = fs::temp_directory_path() / "f15se2-ex-asset-tools-game-files-tests";
    fs::remove_all(g_dir);
    fs::create_directories(g_dir);

    testImages();
    testModels();
    testWorldFormat(".WLD", parseWld, checkWld, buildWld);
    testWorldFormat(".3DT", parse3dt, check3dt, build3dt);
    testWorldFormat(".3DG", parse3dg, check3dg, build3dg);
    testTheaters();

    fs::remove_all(g_dir);
    std::cout << "asset tools game files tests passed\n";
    return 0;
}
