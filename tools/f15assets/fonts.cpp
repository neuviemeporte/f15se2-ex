#include "f15assets.h"

#include "inttype.h"
#include "fontdata.h"

#include <algorithm>
#include <cstdio>

namespace f15assets {

namespace {

const int kFirstCodepoint = 0x20;
const int kGlyphCount = 96;
const int kAtlasColumns = 16;
const int kAtlasPadding = 1;

struct Font {
    int id;
    int height;
    const uint8 *rows; /* kGlyphCount x height, one byte per row, leftmost pixel in the high bit */
    const uint8 *widths;

    int cellWidth() const { return *std::max_element(widths, widths + kGlyphCount); }
    const uint8 *glyph(int index) const { return rows + index * height; }
};

const Font kFonts[] = {
    {0, 5, g_font0_bitmaps[0], g_font0_widths},
    {1, 8, g_font1_bitmaps[0], g_font1_widths},
    {3, 6, g_font3_bitmaps[0], g_font3_widths},
    {4, 7, g_font4_bitmaps[0], g_font4_widths},
    {5, 6, g_font5_bitmaps[0], g_font5_widths},
};

std::string unicodeName(int codepoint) {
    char buf[16];
    snprintf(buf, sizeof(buf), "U+%04X", static_cast<unsigned>(codepoint));
    return buf;
}

/* Write the glyphs as an image, and return the description of it. */
Json writeAtlas(const Font &font, const fs::path &path) {
    const int cellWidth = font.cellWidth();
    const int strideX = cellWidth + kAtlasPadding;
    const int strideY = font.height + kAtlasPadding;
    const int width = kAtlasColumns * strideX - kAtlasPadding;
    const int height = kGlyphCount / kAtlasColumns * strideY - kAtlasPadding;
    Bytes pixels(static_cast<size_t>(width * height), 0);

    Json glyphs = Json::array();
    for (int i = 0; i < kGlyphCount; i++) {
        const int codepoint = kFirstCodepoint + i;
        const int x0 = i % kAtlasColumns * strideX;
        const int y0 = i / kAtlasColumns * strideY;
        for (int y = 0; y < font.height; y++) {
            for (int x = 0; x < cellWidth; x++) {
                if (font.glyph(i)[y] >> (7 - x) & 1) pixels[static_cast<size_t>((y0 + y) * width + x0 + x)] = 1;
            }
        }
        glyphs.push(Json::object()
                        .set("codepoint", codepoint)
                        .set("unicode", unicodeName(codepoint))
                        .set("char", std::string(1, static_cast<char>(codepoint)))
                        .set("source_encoding", "cp437")
                        .set("source_byte", codepoint)
                        .set("atlas_x", x0)
                        .set("atlas_y", y0)
                        .set("bitmap_width", cellWidth)
                        .set("bitmap_height", font.height)
                        .set("advance_width", font.widths[i])
                        .set("bitmap_rows_base64", toBase64(Bytes(font.glyph(i), font.glyph(i) + font.height))));
    }
    savePng(path, pixels, width, height, {0, 0, 0, 255, 255, 255});

    return Json::object()
        .set("format", "F15_FONT")
        .set("version", 1)
        .set("font_id", font.id)
        .set("encoding", "unicode")
        .set("source_encoding", "cp437_ascii_subset")
        .set("unicode_extensible", true)
        .set("codepoint_start", kFirstCodepoint)
        .set("glyph_count", kGlyphCount)
        .set("cell_width", cellWidth)
        .set("height", font.height)
        .set("atlas_columns", kAtlasColumns)
        .set("atlas_padding", kAtlasPadding)
        .set("atlas_mode", "indexed_1bit_black_white")
        .set("authoring_formats", Json::array().push("bdf").push("png_atlas_json"))
        .set("notes", "Glyphs are exported with Unicode codepoints. Original game bytes "
                      "are preserved as source_byte/source_encoding so additional language "
                      "glyphs can be added without losing legacy mapping.")
        .set("glyphs", std::move(glyphs));
}

std::string buildBdf(const Font &font) {
    const std::string width = std::to_string(font.cellWidth());
    const std::string height = std::to_string(font.height);
    std::string out = "STARTFONT 2.1\n"
                      "FONT -MicroProse-F15SE2-Font" +
                      std::to_string(font.id) + "-Medium-R-Normal--" + height + "0-100-75-75-C-" + width + "0-CP437\n" +
                      "SIZE " + height + " 75 75\n" +
                      "FONTBOUNDINGBOX " + width + " " + height + " 0 0\n" +
                      "STARTPROPERTIES 2\n"
                      "FONT_ASCENT " +
                      height + "\n" +
                      "FONT_DESCENT 0\n"
                      "ENDPROPERTIES\n"
                      "CHARS " +
                      std::to_string(kGlyphCount) + "\n";
    for (int i = 0; i < kGlyphCount; i++) {
        const std::string advance = std::to_string(font.widths[i]);
        out += "STARTCHAR " + unicodeName(kFirstCodepoint + i) + "\n";
        out += "ENCODING " + std::to_string(kFirstCodepoint + i) + "\n";
        out += "SWIDTH " + std::to_string(font.widths[i] * 100) + " 0\n";
        out += "DWIDTH " + advance + " 0\n";
        out += "BBX " + width + " " + height + " 0 0\n";
        out += "BITMAP\n";
        for (int y = 0; y < font.height; y++) {
            char buf[8];
            snprintf(buf, sizeof(buf), "%02X\n", static_cast<unsigned>(font.glyph(i)[y]));
            out += buf;
        }
        out += "ENDCHAR\n";
    }
    return out + "ENDFONT\n";
}

} // namespace

Json exportFonts(const fs::path &output, bool writeBdf) {
    fs::create_directories(output);
    Json exported = Json::array();
    for (const Font &font : kFonts) {
        const std::string stem = "font_" + std::to_string(font.id);
        const fs::path png = output / (stem + ".png");
        const fs::path json = output / (stem + ".json");
        const fs::path bdf = output / (stem + ".bdf");
        writeJson(json, writeAtlas(font, png), true);
        if (writeBdf) writeFile(bdf, buildBdf(font));
        exported.push(Json::object()
                          .set("font_id", font.id)
                          .set("png", pathToUtf8(png))
                          .set("json", pathToUtf8(json))
                          .set("bdf", writeBdf ? Json(pathToUtf8(bdf)) : Json()));
    }
    return Json::object().set("format", "F15_FONT_EXPORT_INDEX").set("version", 1).set("exported", std::move(exported));
}

} // namespace f15assets
