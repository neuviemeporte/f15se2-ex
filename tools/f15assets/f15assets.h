/* Conversion of the original game files to editable formats, and of images and world
 * data back. Problems are reported by throwing std::runtime_error. */
#ifndef F15ASSETS_H
#define F15ASSETS_H

#include "json.h"

#include <cstdint>
#include <filesystem>
#include <iosfwd>
#include <string>
#include <vector>

namespace f15assets {

namespace fs = std::filesystem;
using Bytes = std::vector<uint8_t>;

/* ---- io.cpp ---- */

uint16_t readU16(const Bytes &data, size_t offset);
int16_t readS16(const Bytes &data, size_t offset);
void writeU16(Bytes &out, int64_t value);
Bytes slice(const Bytes &data, size_t offset, size_t length);
void append(Bytes &out, const Bytes &data);

std::string toBase64(const Bytes &data);
Bytes fromBase64(const std::string &text);
std::string sha256(const Bytes &data);

/* The game stores names as single bytes, which are taken to be Latin-1. */
std::string latin1ToUtf8(const Bytes &text);
bool utf8ToLatin1(const std::string &text, Bytes &out); /* false if a character does not fit */

fs::path pathFromUtf8(const std::string &text);
std::string pathToUtf8(const fs::path &path);
std::string upperCase(std::string text);
/* The file in a directory with this name in any case; empty if there is none. */
fs::path findFile(const fs::path &directory, const std::string &name);
Bytes readFile(const fs::path &path);
void writeFile(const fs::path &path, const Bytes &data);
void writeFile(const fs::path &path, const std::string &text);
void writeJson(const fs::path &path, const Json &value, bool pretty);

/* ---- pic.cpp: PIC and SPR images ---- */

const int kPicWidth = 320;
const int kPicHeight = 200;
const int kPicMaxCodeWidth = 11; /* in every original file */

struct PicImage {
    Bytes pixels;         /* kPicWidth x kPicHeight palette indexes */
    bool byteMode = true; /* one byte per pixel instead of two pixels per byte */
    int maxCodeWidth = kPicMaxCodeWidth;
};

/* The name matters for a few files with another layout. */
Json decodePic(const Bytes &data, const std::string &fileName);
Bytes encodePic(const PicImage &image);

/* RGB triples of the first 16 colors, or of all 256 in flight by day. */
Bytes defaultPalette(int indexBits);
Bytes dacToRgb(const Bytes &dac); /* 6-bit VGA channels to 8-bit */

void savePng(const fs::path &path, const Bytes &pixels, int width, int height, const Bytes &palette);
void savePicPng(const fs::path &path, const Json &pic);

/* Read a PNG for encodePic(). The game has its own palette and only gets the palette
 * indexes, so the PNG must have the same colors at the same indexes. The sidecar of the
 * decoded original gives the palette and compression mode; without it (null) they follow
 * from the colors. */
PicImage loadPicPng(const fs::path &path, const Json *sidecar);

/* ---- world.cpp: WLD, 3DT and 3DG ---- */

enum class FieldType { U8,
                       U16,
                       S16,
                       S32 };
struct Field {
    const char *name;
    FieldType type;
};
extern const std::vector<Field> kWorldObjectFields;
extern const std::vector<Field> kFlightUnitFields;
extern const std::vector<Field> kTileObjectFields;

struct NamedSize {
    const char *name;
    size_t size;
};
extern const std::vector<NamedSize> kWorldTables; /* in file order */
extern const std::vector<NamedSize> kGridLevels;  /* in file order */

Json parseWld(const Bytes &data);
Bytes buildWld(const Json &world);
Json parse3dt(const Bytes &data);
Bytes build3dt(const Json &tiles);
Json parse3dg(const Bytes &data);
Bytes build3dg(const Json &grid);

/* ---- checks.cpp: what the game accepts in edited world data ---- */

/* Each returns a list of problems. Most are things the game refuses to load
 * (loadWorldFile(), stLoad3DT() and stLoad3DG()). The rest are worlds that load but
 * leave mission generation (generateMission()) searching forever or without a mission. */
using Problems = std::vector<std::string>;
Problems checkWld(const Json &world);
Problems check3dt(const Json &tiles);
Problems check3dg(const Json &grid);
/* Whether mission generation can find two targets. The files must be valid by themselves.
 * The preset Desert Storm missions look at fixed places, which are not checked. */
Problems checkTheater(const Json &world, const Json &tiles, const Json &grid, bool desertStorm);

/* ---- model3d.cpp: 3D3 models ---- */

Json parse3d3(const Bytes &data);
Json exportGltf(const Json &models); /* self-contained .gltf */
Bytes exportGlb(const Json &models);

/* ---- fonts.cpp, sounds.cpp ---- */

const int kDefaultSampleRate = 7850;

/* Both return an index of the files they wrote. */
Json exportFonts(const fs::path &output, bool writeBdf);
Json exportSounds(const fs::path &gameDir, const fs::path &output, int sampleRate);

/* ---- cli.cpp ---- */

/* Run a command. Returns the exit code. */
int runCli(const std::vector<std::string> &args, std::ostream &out, std::ostream &err);

} // namespace f15assets

#endif
