#include "f15assets.h"

#include <algorithm>
#include <cstdlib>
#include <map>
#include <ostream>

namespace f15assets {

namespace {

const char kUsage[] =
    "Convert F-15 Strike Eagle II game files to editable files, and images and world data back.\n"
    "\n"
    "usage: f15assets [--pretty] <command> ...\n"
    "\n"
    "  convert-all <game dir> <output dir>\n"
    "      Convert all images, models, world data, fonts and sounds.\n"
    "  convert-tree <game dir> <output dir> [--recursive] [--models glb|gltf|none] [--no-png]\n"
    "               [--continue-on-error]\n"
    "      Convert all images, models and world data.\n"
    "  decode <game file> <output.json> [--format PIC|3D3|3DT|3DG|WLD] [--png <file>]\n"
    "         [--gltf <file.gltf|file.glb>]\n"
    "      Convert one file.\n"
    "  encode <edited.png|edited.json> <game file> [--format PIC|3DT|3DG|WLD] [--sidecar <file>]\n"
    "      Make a game file from an edited image or edited world data. The sidecar is the JSON\n"
    "      of the original image, for its palette and compression mode.\n"
    "  export-fonts <output dir> [--no-bdf]\n"
    "      Export the fonts, which are built into the game.\n"
    "  export-sounds <game dir> <output dir> [--sample-rate <Hz>]\n"
    "      Export the digitized sounds.\n"
    "\n"
    "  --pretty    Write JSON that is easier to read.\n";

struct UsageError : std::runtime_error {
    using std::runtime_error::runtime_error;
};

struct Args {
    std::vector<std::string> positional;
    std::map<std::string, std::string> options;

    bool has(const std::string &name) const { return options.count(name) > 0; }
    std::string get(const std::string &name, const std::string &fallback = "") const {
        const auto it = options.find(name);
        return it == options.end() ? fallback : it->second;
    }
};

struct Command {
    const char *name;
    size_t positionalCount;
    std::vector<std::string> flags;
    std::vector<std::string> valueOptions;
    int (*run)(const Args &args, std::ostream &err);
};

std::string detectFormat(const fs::path &path) {
    const std::string extension = upperCase(pathToUtf8(path.extension()));
    if (extension == ".PIC" || extension == ".SPR") return "PIC";
    for (const char *format : {"3D3", "3DT", "3DG", "WLD"}) {
        if (extension == std::string(".") + format) return format;
    }
    return "";
}

std::string chooseFormat(const Args &args, const fs::path &path, const std::vector<std::string> &allowed) {
    const std::string format = args.has("--format") ? upperCase(args.get("--format")) : detectFormat(path);
    if (format.empty()) throw std::runtime_error("cannot detect the format from the extension; pass --format");
    if (args.has("--format") && std::find(allowed.begin(), allowed.end(), format) == allowed.end()) {
        throw UsageError("unsupported format: " + args.get("--format"));
    }
    return format;
}

fs::path requireDirectory(const std::string &name) {
    const fs::path path = pathFromUtf8(name);
    if (!fs::is_directory(path)) throw std::runtime_error("input must be an existing directory: " + name);
    return path;
}

/* Two theaters have other names for their world and tile files. */
std::string worldStem(const std::string &stem) {
    return stem == "LB" ? "LIBYA" : stem == "PG" ? "GULF"
                                                 : stem;
}

std::string tileStem(const std::string &stem) {
    return stem == "LIBYA" ? "LB" : stem == "GULF" ? "PG"
                                                   : stem;
}

std::string upperStem(const fs::path &path) {
    return upperCase(pathToUtf8(path.stem()));
}

/* ---- Decoding ---- */

/* The palette of F-117A images is in a separate file. */
void attachExternalPalette(Json &pic, const fs::path &source) {
    if (pic.at("palette_profile").at("status").asString() == "embedded") return;
    const std::string stem = upperStem(source);
    std::vector<std::pair<std::string, const char *>> candidates = {{stem + ".PAL", "same_stem_pal"}};
    if (stem == "256LEFT" || stem == "256PIT" || stem == "256REAR" || stem == "256RIGHT") {
        candidates.emplace_back("FLIGHT.PAL", "f117_known_pic_palette_alias");
    } else if (stem == "CLIMBIN") {
        candidates.emplace_back("ADV.PAL", "f117_known_pic_palette_alias");
    }
    candidates.emplace_back("PALETTES.PAL", "f117_palettes_pal_chunk0");

    const size_t paletteSize = 768;
    for (const auto &candidate : candidates) {
        const fs::path path = findFile(source.parent_path(), candidate.first);
        if (path.empty() || fs::file_size(path) < paletteSize) continue;
        const Bytes dac = slice(readFile(path), 0, paletteSize);
        pic.set("palette_dac6_base64", toBase64(dac));
        pic.set("palette_rgb8_base64", toBase64(dacToRgb(dac)));
        pic.set("palette_profile", Json::object()
                                       .set("source", candidate.second)
                                       .set("source_file", pathToUtf8(path))
                                       .set("status", "external")
                                       .set("index_mode", "indexed")
                                       .set("index_bit_depth", pic.at("palette_profile").at("index_bit_depth"))
                                       .set("color_mode", "palette_index")
                                       .set("palette_format", "vga_dac_6bit_rgb_triples")
                                       .set("notes", "External 768-byte VGA DAC palette applied during PNG export."));
        return;
    }
}

/* Shapes have no names, but the world objects that use them do. */
Json loadShapeNames(const fs::path &source) {
    Json shapeNames = Json::object();
    const fs::path path = findFile(source.parent_path(), worldStem(upperStem(source)) + ".WLD");
    if (path.empty()) return shapeNames;
    Json world;
    try {
        world = parseWld(readFile(path));
    } catch (const std::runtime_error &) {
        return shapeNames; /* the models are fine without */
    }
    const std::vector<Json> &names = world.at("name_strings").items();
    for (const Json &object : world.at("world_objects").items()) {
        const size_t index = static_cast<size_t>(object.at("objectIdx").asInt() & 0x7F);
        if (index >= names.size() || shapeNames.find(std::to_string(index))) continue;
        const std::string &name = names[index].asString();
        const char *space = " \t\r\n\v\f";
        const size_t first = name.find_first_not_of(space);
        if (first != std::string::npos) shapeNames.set(std::to_string(index), name.substr(first, name.find_last_not_of(space) - first + 1));
    }
    return shapeNames;
}

/* Convert a game file. The paths for the image and model are empty if not wanted. */
void decodeFile(const fs::path &source, const std::string &format, const fs::path &json, const fs::path &png, const fs::path &gltf, bool pretty) {
    if (!png.empty() && format != "PIC") throw std::runtime_error("--png is only supported for PIC/SPR inputs");
    if (!gltf.empty() && format != "3D3") throw std::runtime_error("--gltf is only supported for 3D3 inputs");

    const Bytes data = readFile(source);
    Json payload;
    if (format == "PIC") {
        payload = decodePic(data, pathToUtf8(source.filename()));
        attachExternalPalette(payload, source);
        if (!png.empty()) savePicPng(png, payload);
    } else if (format == "3D3") {
        payload = parse3d3(data);
        payload.set("shape_names", loadShapeNames(source));
        const std::string extension = upperCase(pathToUtf8(gltf.extension()));
        if (extension == ".GLB")
            writeFile(gltf, exportGlb(payload));
        else if (extension == ".GLTF")
            writeJson(gltf, exportGltf(payload), pretty);
        else if (!gltf.empty())
            throw std::runtime_error("--gltf expects a .gltf or .glb output path");
    } else if (format == "3DT") {
        payload = parse3dt(data);
    } else if (format == "3DG") {
        payload = parse3dg(data);
    } else {
        payload = parseWld(data);
    }
    writeJson(json, payload, pretty);
}

int runDecode(const Args &args, std::ostream &) {
    const fs::path source = pathFromUtf8(args.positional[0]);
    decodeFile(source, chooseFormat(args, source, {"PIC", "3D3", "3DT", "3DG", "WLD"}), pathFromUtf8(args.positional[1]),
               pathFromUtf8(args.get("--png")), pathFromUtf8(args.get("--gltf")), args.has("--pretty"));
    return 0;
}

int runConvertTree(const Args &args, std::ostream &err) {
    const fs::path input = requireDirectory(args.positional[0]);
    const fs::path output = pathFromUtf8(args.positional[1]);
    const std::string models = args.get("--models", "glb");
    if (models != "glb" && models != "gltf" && models != "none") throw UsageError("--models must be glb, gltf or none");

    std::vector<fs::path> sources;
    const auto add = [&sources](const fs::directory_entry &entry) {
        if (entry.is_regular_file() && !detectFormat(entry.path()).empty()) sources.push_back(entry.path());
    };
    if (args.has("--recursive")) {
        for (const auto &entry : fs::recursive_directory_iterator(input)) add(entry);
    } else {
        for (const auto &entry : fs::directory_iterator(input)) add(entry);
    }
    if (sources.empty()) throw std::runtime_error("no supported asset files found");
    std::sort(sources.begin(), sources.end());

    int result = 0;
    for (const fs::path &source : sources) {
        const std::string format = detectFormat(source);
        fs::path base = output / source.lexically_relative(input);
        fs::create_directories(base.parent_path());
        /* A theater has the same name in several formats, so only images lose their extension. */
        if (format == "PIC") base.replace_extension();
        const auto withSuffix = [&base](const std::string &suffix) {
            fs::path path = base;
            path += suffix;
            return path;
        };
        try {
            decodeFile(source, format, withSuffix(".json"), format == "PIC" && !args.has("--no-png") ? withSuffix(".png") : fs::path(),
                       format == "3D3" && models != "none" ? withSuffix("." + models) : fs::path(), args.has("--pretty"));
        } catch (const std::exception &error) {
            const std::string message = std::string(error.what()) + " (" + pathToUtf8(source) + ")";
            if (!args.has("--continue-on-error")) throw std::runtime_error(message);
            err << "error: " << message << '\n';
            result = 1;
        }
    }
    return result;
}

int runExportFonts(const Args &args, std::ostream &) {
    const fs::path output = pathFromUtf8(args.positional[0]);
    writeJson(output / "fonts.json", exportFonts(output, !args.has("--no-bdf")), args.has("--pretty"));
    return 0;
}

int runExportSounds(const Args &args, std::ostream &) {
    const fs::path input = requireDirectory(args.positional[0]);
    const fs::path output = pathFromUtf8(args.positional[1]);
    const std::string rateText = args.get("--sample-rate", std::to_string(kDefaultSampleRate));
    char *end = nullptr;
    const long rate = strtol(rateText.c_str(), &end, 10);
    if (*end != '\0' || rate <= 0 || rate > 1000000) throw UsageError("bad sample rate: " + rateText);
    writeJson(output / "sounds.json", exportSounds(input, output, static_cast<int>(rate)), args.has("--pretty"));
    return 0;
}

int runConvertAll(const Args &args, std::ostream &err) {
    runConvertTree(args, err);
    Args fonts = args;
    fonts.positional = {pathToUtf8(pathFromUtf8(args.positional[1]) / "fonts")};
    runExportFonts(fonts, err);
    Args sounds = args;
    sounds.positional[1] = pathToUtf8(pathFromUtf8(args.positional[1]) / "sounds");
    return runExportSounds(sounds, err);
}

/* ---- Encoding ---- */

struct WorldFormat {
    Json (*parse)(const Bytes &);
    Problems (*check)(const Json &);
    Bytes (*build)(const Json &);
};
const std::map<std::string, WorldFormat> kWorldFormats = {
    {"WLD", {parseWld, checkWld, buildWld}},
    {"3DT", {parse3dt, check3dt, build3dt}},
    {"3DG", {parse3dg, check3dg, build3dg}},
};

void refuseProblems(const std::string &source, const Problems &problems) {
    if (problems.empty()) return;
    std::string message = source + " would not work in the game:";
    for (const std::string &problem : problems) message += "\n  " + problem;
    throw std::runtime_error(message);
}

/* Run something on a sidecar, with a clear message if a field is missing. */
template <class Function>
auto withSidecar(const fs::path &path, Function function) {
    try {
        const Bytes text = readFile(path);
        const Json sidecar = Json::parse(std::string(text.begin(), text.end()));
        if (!sidecar.isObject()) throw std::runtime_error("not a sidecar");
        return function(sidecar);
    } catch (const MissingKey &key) {
        throw std::runtime_error(pathToUtf8(path) + " has no " + key.what());
    }
}

/* Check a world file together with the two others of its theater, next to the output. */
void checkWithTheater(const std::string &source, const std::string &format, const Json &payload, const fs::path &output, std::ostream &err) {
    const std::string stem = upperStem(output);
    std::map<std::string, Json> parts = {{format, payload}};
    for (const char *other : {"WLD", "3DT", "3DG"}) {
        if (other == format) continue;
        const std::string name = (std::string(other) == "WLD" ? worldStem(stem) : tileStem(stem)) + "." + other;
        const fs::path path = findFile(output.parent_path(), name);
        if (path.empty()) {
            err << "warning: no " << name << " next to " << pathToUtf8(output)
                << ", so it is not checked whether missions can find a target\n";
            return;
        }
        const WorldFormat &functions = kWorldFormats.at(other);
        parts[other] = functions.parse(readFile(path));
        refuseProblems(pathToUtf8(path), functions.check(parts[other]));
    }
    refuseProblems(source, checkTheater(parts["WLD"], parts["3DT"], parts["3DG"], worldStem(stem) == "JP"));
}

int runEncode(const Args &args, std::ostream &err) {
    const std::string sourceName = args.positional[0];
    const fs::path source = pathFromUtf8(sourceName);
    const fs::path output = pathFromUtf8(args.positional[1]);
    const std::string format = chooseFormat(args, output, {"PIC", "WLD", "3DT", "3DG"});

    if (format == "PIC") {
        if (upperCase(pathToUtf8(source.extension())) != ".PNG") throw std::runtime_error("PIC/SPR files are made from a PNG");
        /* These have a different layout inside, that the game would not show correctly. */
        const std::string name = upperCase(pathToUtf8(output.filename()));
        for (const char *special : {"TITLE640.PIC", "1.PIC", "2.PIC", "3.PIC", "4.PIC"}) {
            if (name == special) throw std::runtime_error("cannot write " + pathToUtf8(output.filename()) + ": it has its own image layout");
        }
        const PicImage image = args.has("--sidecar")
                                   ? withSidecar(pathFromUtf8(args.get("--sidecar")), [&](const Json &sidecar) { return loadPicPng(source, &sidecar); })
                                   : loadPicPng(source, nullptr);
        writeFile(output, encodePic(image));
        return 0;
    }

    if (args.has("--sidecar")) throw std::runtime_error("--sidecar is only supported for PIC/SPR outputs");
    const auto functions = kWorldFormats.find(format);
    if (functions == kWorldFormats.end()) {
        throw std::runtime_error("cannot write " + format + " files; use the Blender add-on (tools/f15se2_3d3_blender.py)");
    }
    const Bytes data = withSidecar(source, [&](const Json &payload) {
        const std::string &held = payload.at("format").asString();
        if (held != format) throw std::runtime_error(sourceName + " holds " + held + " data, not " + format);
        refuseProblems(sourceName, functions->second.check(payload));
        checkWithTheater(sourceName, format, payload, output, err);
        return functions->second.build(payload);
    });
    writeFile(output, data);
    return 0;
}

const std::vector<Command> kCommands = {
    {"convert-all", 2, {}, {}, runConvertAll},
    {"convert-tree", 2, {"--recursive", "--no-png", "--continue-on-error"}, {"--models"}, runConvertTree},
    {"decode", 2, {}, {"--format", "--png", "--gltf"}, runDecode},
    {"encode", 2, {}, {"--format", "--sidecar"}, runEncode},
    {"export-fonts", 1, {"--no-bdf"}, {}, runExportFonts},
    {"export-sounds", 2, {}, {"--sample-rate"}, runExportSounds},
};

bool contains(const std::vector<std::string> &list, const std::string &item) {
    return std::find(list.begin(), list.end(), item) != list.end();
}

} // namespace

int runCli(const std::vector<std::string> &words, std::ostream &out, std::ostream &err) {
    try {
        const Command *command = nullptr;
        Args args;
        for (size_t i = 0; i < words.size(); i++) {
            const std::string &word = words[i];
            const size_t equals = word.find('=');
            const std::string name = word.substr(0, equals);
            if (word == "--help" || word == "-h") {
                out << kUsage;
                return 0;
            }
            if (word == "--pretty") {
                args.options[word];
            } else if (!command) {
                const auto it = std::find_if(kCommands.begin(), kCommands.end(), [&word](const Command &c) { return c.name == word; });
                if (it == kCommands.end()) throw UsageError("unknown command: " + word);
                command = &*it;
            } else if (contains(command->flags, word)) {
                args.options[word];
            } else if (contains(command->valueOptions, name)) {
                if (equals == std::string::npos && ++i >= words.size()) throw UsageError(name + " needs a value");
                args.options[name] = equals == std::string::npos ? words[i] : word.substr(equals + 1);
                if (args.options[name].empty()) throw UsageError(name + " needs a value");
            } else if (word.size() > 1 && word[0] == '-') {
                throw UsageError(std::string(command->name) + " has no option " + word);
            } else {
                args.positional.push_back(word);
            }
        }
        if (!command) throw UsageError("no command given");
        if (args.positional.size() != command->positionalCount) {
            throw UsageError(std::string(command->name) + " needs " + std::to_string(command->positionalCount) + " paths, not " +
                             std::to_string(args.positional.size()));
        }
        return command->run(args, err);
    } catch (const UsageError &error) {
        err << "error: " << error.what() << "\n\n"
            << kUsage;
        return 2;
    } catch (const std::exception &error) {
        err << "error: " << error.what() << '\n';
        return 1;
    }
}

} // namespace f15assets
