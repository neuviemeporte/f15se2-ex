#include "f15assets.h"

#include "egdata.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cstring>
#include <unordered_map>

namespace f15assets {

namespace {

const int kTitle640Width = 640;
const int kTitle640Height = 350;

const int kLzwMaxCodes = 2048;
const uint8_t kRleMarker = 0x90;
const size_t kRleMinRun = 4;
const size_t kRleMaxRun = 255;

const size_t kM0HeaderSize = 6;
const size_t kPaletteSize = 256 * 3;
const size_t kM0ImageHeaderSize = 8;

class BitReader {
  public:
    /* The first byte is the format mode; the codes start right after it. */
    explicit BitReader(const Bytes &data) : data_(data) {}

    int readCode(int width) {
        while (bitCount_ < width) {
            /* The game reads zeros past the end. */
            bits_ |= static_cast<uint32_t>(pos_ < data_.size() ? data_[pos_] : 0) << bitCount_;
            pos_++;
            bitCount_ += 8;
        }
        const int code = static_cast<int>(bits_ & ((1u << width) - 1));
        bits_ >>= width;
        bitCount_ -= width;
        return code;
    }

  private:
    const Bytes &data_;
    size_t pos_ = 1;
    uint32_t bits_ = 0;
    int bitCount_ = 0;
};

class LzwDecoder {
  public:
    LzwDecoder(const Bytes &data, int maxWidth)
        : reader_(data), maxWidth_(std::max(9, maxWidth)), parent_(kLzwMaxCodes, kNoParent), char_(kLzwMaxCodes, 0) {
        resetDictionary();
    }

    /* Decode bytes, undoing the run-length encoding under the LZW. */
    Bytes decodeRow(size_t count) {
        /* Only broken data has this many markers that give no output. */
        const int maxSteps = 50000;
        Bytes out;
        for (int steps = 0; out.size() < count && steps <= maxSteps;) {
            if (repeatCount_ > 0) {
                out.push_back(repeatChar_);
                repeatCount_--;
                continue;
            }
            const uint8_t ch = nextByte();
            if (ch != kRleMarker) {
                out.push_back(ch);
                repeatChar_ = ch;
            } else if (const uint8_t count2 = nextByte()) {
                repeatCount_ = count2 - 1;
            } else { /* an escaped literal */
                out.push_back(kRleMarker);
                repeatChar_ = kRleMarker;
            }
            steps++;
        }
        return out;
    }

  private:
    static constexpr int kNoParent = 0xFFFF;

    void resetDictionary() {
        for (int i = 0; i < 256; i++) {
            parent_[static_cast<size_t>(i)] = kNoParent;
            char_[static_cast<size_t>(i)] = static_cast<uint8_t>(i);
        }
        nextCode_ = 256;
        codeWidth_ = 9;
    }

    uint8_t nextByte() {
        if (stack_.empty()) decodeCode();
        const uint8_t ch = stack_.back();
        stack_.pop_back();
        return ch;
    }

    /* Put the string of the next code on the stack, with its first character on top. */
    void decodeCode() {
        const int fullCode = reader_.readCode(codeWidth_);
        int code = fullCode;
        if (code >= nextCode_) {
            /* The code that is being added right now: the previous string plus its
             * own first character. */
            stack_.push_back(firstChar_);
            code = prevCode_;
        }
        while (code < kLzwMaxCodes && parent_[static_cast<size_t>(code)] != kNoParent && stack_.size() < 4096) {
            stack_.push_back(char_[static_cast<size_t>(code)]);
            code = parent_[static_cast<size_t>(code)];
        }
        if (code < kLzwMaxCodes) stack_.push_back(char_[static_cast<size_t>(code)]);
        firstChar_ = stack_.back();

        if (nextCode_ < kLzwMaxCodes) {
            parent_[static_cast<size_t>(nextCode_)] = prevCode_;
            char_[static_cast<size_t>(nextCode_)] = firstChar_;
            nextCode_++;
        }
        if (nextCode_ >= 1 << codeWidth_) {
            codeWidth_++;
            if (codeWidth_ > maxWidth_) resetDictionary();
        }
        prevCode_ = fullCode;
    }

    BitReader reader_;
    int maxWidth_;
    std::vector<int> parent_;
    Bytes char_;
    Bytes stack_;
    int nextCode_ = 256;
    int codeWidth_ = 9;
    int prevCode_ = 0;
    uint8_t firstChar_ = 0;
    uint8_t repeatChar_ = 0;
    int repeatCount_ = 0;
};

/* Compresses in the same way as the original files, down to the last byte. */
class LzwEncoder {
  public:
    explicit LzwEncoder(int maxWidth) : maxWidth_(maxWidth) {}

    Bytes encode(const Bytes &payload) {
        if (!payload.empty()) {
            int code = payload[0];
            for (size_t i = 1; i < payload.size(); i++) {
                const int key = code << 8 | payload[i];
                const auto longer = strings_.find(key);
                if (longer != strings_.end()) {
                    code = longer->second;
                    continue;
                }
                if (emit(code)) strings_[key] = nextCode_;
                code = payload[i];
            }
            emit(code);
        }
        if (bitCount_ > 0) packed_.push_back(static_cast<uint8_t>(bits_));
        return packed_;
    }

  private:
    /* Write a code. Returns whether the string after it can get nextCode_. */
    bool emit(int code) {
        bits_ |= static_cast<uint32_t>(code) << bitCount_;
        bitCount_ += codeWidth_;
        for (; bitCount_ >= 8; bitCount_ -= 8, bits_ >>= 8) packed_.push_back(static_cast<uint8_t>(bits_ & 0xFF));

        /* Count along with the decoder. It adds an entry for every code it reads, also
         * for the first one after the start or a reset. That makes entry 256 junk, so it
         * is counted here but never used. */
        if (nextCode_ < kLzwMaxCodes) nextCode_++;
        if (nextCode_ >= 1 << codeWidth_) {
            codeWidth_++;
            if (codeWidth_ > maxWidth_) {
                strings_.clear();
                nextCode_ = 256;
                codeWidth_ = 9;
                return false;
            }
        }
        return nextCode_ < kLzwMaxCodes;
    }

    int maxWidth_;
    std::unordered_map<int, int> strings_; /* (code, next character) to longer code */
    Bytes packed_;
    int nextCode_ = 256;
    int codeWidth_ = 9;
    uint32_t bits_ = 0;
    int bitCount_ = 0;
};

Bytes rleEncode(const Bytes &payload) {
    Bytes out;
    for (size_t i = 0; i < payload.size();) {
        const uint8_t value = payload[i];
        size_t run = 1;
        while (run < kRleMaxRun && i + run < payload.size() && payload[i + run] == value) run++;
        for (size_t n = run >= kRleMinRun ? 1 : run; n > 0; n--) {
            out.push_back(value);
            if (value == kRleMarker) out.push_back(0);
        }
        if (run >= kRleMinRun) {
            out.push_back(kRleMarker);
            out.push_back(static_cast<uint8_t>(run));
        }
        i += run;
    }
    return out;
}

Json decodeStream(const Bytes &data, int rows, bool forceByteMode) {
    if (data.size() < 2) throw std::runtime_error("PIC payload is too short");
    const int mode = data[0];
    const bool byteMode = forceByteMode || (mode & 0x80) != 0;
    int maxWidth = mode & 0x80 ? 256 - mode : mode;
    if (maxWidth == 0) maxWidth = forceByteMode ? 12 : 9;

    const size_t size = static_cast<size_t>(kPicWidth) * static_cast<size_t>(rows);
    LzwDecoder decoder(data, maxWidth);
    Bytes pixels;
    pixels.reserve(size);
    for (int y = 0; y < rows; y++) {
        if (byteMode) {
            append(pixels, decoder.decodeRow(kPicWidth));
        } else {
            for (const uint8_t pair : decoder.decodeRow(kPicWidth / 2)) {
                pixels.push_back(pair & 0x0F);
                pixels.push_back(pair >> 4);
            }
        }
    }
    pixels.resize(size);

    return Json::object()
        .set("format", "PIC")
        .set("version", 1)
        .set("decoded_width", kPicWidth)
        .set("decoded_height", rows)
        .set("max_lzw_width", maxWidth)
        .set("bitstream_mode", byteMode ? "byte" : "nibble")
        .set("palette_profile",
             Json::object()
                 .set("source", "embedded_payload_unknown")
                 .set("status", "not_embedded")
                 .set("index_mode", "indexed")
                 .set("index_bit_depth", byteMode ? 8 : 4)
                 .set("color_mode", "palette_index")
                 .set("notes", "PIC/SPR streams are palette-indexed only; palette tables are loaded externally in-game."))
        .set("pixels_base64", toBase64(pixels))
        .set("pixels_format", "row-major-indexed")
        .set("lzw_payload_size", data.size() - 2)
        .set("compressed_payload_base64", toBase64(data));
}

/* M0 is a small header, a 256-entry VGA DAC palette, and then an inner PIC image. The
 * game still names these files *.PIC. */
bool isM0(const Bytes &data) {
    const size_t imageHeader = kM0HeaderSize + kPaletteSize;
    return data.size() >= imageHeader + kM0ImageHeaderSize + 2 && data[0] == 'M' && data[1] == '0' &&
           readU16(data, imageHeader + 4) > 0 && readU16(data, imageHeader + 6) > 0;
}

Json decodeM0(const Bytes &data) {
    const size_t imageHeader = kM0HeaderSize + kPaletteSize;
    const size_t innerOffset = imageHeader + kM0ImageHeaderSize;
    const Bytes palette = slice(data, kM0HeaderSize, kPaletteSize);
    const int width = readU16(data, imageHeader + 4);
    const int height = readU16(data, imageHeader + 6);
    const Bytes inner = slice(data, innerOffset, data.size());

    Json pic = decodeStream(inner, height, true);
    pic.set("decoded_width", width);
    pic.set("container", Json::object()
                             .set("format", "M0")
                             .set("header_base64", toBase64(slice(data, 0, kM0HeaderSize)))
                             .set("image_header_base64", toBase64(slice(data, imageHeader, kM0ImageHeaderSize)))
                             .set("inner_pic_offset", innerOffset)
                             .set("inner_payload_size", inner.size()));
    pic.set("palette_profile", Json::object()
                                   .set("source", "m0_embedded_dac_palette")
                                   .set("status", "embedded")
                                   .set("index_mode", "indexed")
                                   .set("index_bit_depth", 8)
                                   .set("color_mode", "palette_index")
                                   .set("palette_format", "vga_dac_6bit_rgb_triples")
                                   .set("notes", "M0-wrapped demo PIC stores a 256-color DAC palette before the inner PIC stream."));
    pic.set("palette_dac6_base64", toBase64(palette));
    pic.set("palette_rgb8_base64", toBase64(dacToRgb(palette)));
    pic.set("inner_compressed_payload_base64", toBase64(inner));
    pic.set("compressed_payload_base64", toBase64(data));
    return pic;
}

/* showPic640() uses a 640x350 mode with 16 colors. The decompressor still gives 320 bytes
 * per row; each two rows are the left and right half of a line. */
Json decodeTitle640(const Bytes &data) {
    Json pic = decodeStream(data, kTitle640Height * 2, true);
    pic.set("decoded_width", kTitle640Width);
    pic.set("decoded_height", kTitle640Height);
    pic.set("title640_layout",
            Json::object()
                .set("video_mode", "BIOS 0x10 640x350 16-color")
                .set("decoded_storage_width", kPicWidth)
                .set("decoded_storage_rows", kTitle640Height * 2)
                .set("output_width", kTitle640Width)
                .set("output_height", kTitle640Height)
                .set("row_mapping", "even decoded rows are left halves; odd decoded rows are right halves"));
    pic.set("palette_profile", Json::object()
                                   .set("source", "default_ega16")
                                   .set("status", "not_embedded")
                                   .set("index_mode", "indexed")
                                   .set("index_bit_depth", 4)
                                   .set("color_mode", "palette_index")
                                   .set("notes", "TITLE640.PIC is shown through the 640x350 16-color title-screen path."));
    return pic;
}

/* The first palette index the image uses that is not the game's color, or -1. */
int wrongColor(const Bytes &pixels, const Bytes &colors, const Bytes &palette) {
    std::vector<bool> used(256);
    for (const uint8_t pixel : pixels) used[pixel] = true;
    for (size_t index = 0; index < 256; index++) {
        if (used[index] && (index * 3 + 3 > palette.size() || memcmp(&colors[index * 3], &palette[index * 3], 3) != 0)) {
            return static_cast<int>(index);
        }
    }
    return -1;
}

std::string describeColor(const Bytes &palette, int index) {
    const size_t base = static_cast<size_t>(index) * 3;
    if (base + 3 > palette.size()) return "unused";
    return "(" + std::to_string(palette[base]) + ", " + std::to_string(palette[base + 1]) + ", " + std::to_string(palette[base + 2]) + ")";
}

[[noreturn]] void failSdl(const std::string &what) {
    throw std::runtime_error(what + ": " + SDL_GetError());
}

} // namespace

Json decodePic(const Bytes &data, const std::string &fileName) {
    const std::string name = upperCase(fileName);
    if (isM0(data)) return decodeM0(data);
    if (name == "TITLE640.PIC") return decodeTitle640(data);
    /* The demo images have one byte per pixel, whatever their mode byte says. */
    return decodeStream(data, kPicHeight, name == "1.PIC" || name == "2.PIC" || name == "3.PIC" || name == "4.PIC");
}

Bytes encodePic(const PicImage &image) {
    if (image.maxCodeWidth < 9 || image.maxCodeWidth > 12) {
        throw std::runtime_error("max_lzw_width must be 9 to 12, not " + std::to_string(image.maxCodeWidth));
    }
    if (image.pixels.size() != static_cast<size_t>(kPicWidth * kPicHeight)) {
        throw std::runtime_error("PIC pixel payload has unexpected size");
    }

    Bytes packed = image.pixels;
    if (!image.byteMode) {
        if (std::any_of(packed.begin(), packed.end(), [](uint8_t pixel) { return pixel > 0x0F; })) {
            throw std::runtime_error("the image uses colors above 15, but only has room for 16 colors");
        }
        for (size_t i = 0; i < packed.size() / 2; i++) {
            packed[i] = static_cast<uint8_t>(packed[i * 2 + 1] << 4 | packed[i * 2]);
        }
        packed.resize(packed.size() / 2);
    }

    Bytes out(1, static_cast<uint8_t>(image.byteMode ? 256 - image.maxCodeWidth : image.maxCodeWidth));
    append(out, LzwEncoder(image.maxCodeWidth).encode(rleEncode(packed)));
    return out;
}

Bytes dacToRgb(const Bytes &dac) {
    Bytes rgb;
    for (const uint8_t value : dac) rgb.push_back(static_cast<uint8_t>((value & 0x3F) << 2 | (value & 0x3F) >> 4));
    return rgb;
}

Bytes defaultPalette(int indexBits) {
    static const Bytes ega16 = {
        0x00, 0x00, 0x00, 0x00, 0x00, 0x2A, 0x00, 0x2A, 0x00, 0x00, 0x2A, 0x2A,
        0x2A, 0x00, 0x00, 0x2A, 0x00, 0x2A, 0x2A, 0x15, 0x00, 0x2A, 0x2A, 0x2A,
        0x15, 0x15, 0x15, 0x15, 0x15, 0x3F, 0x15, 0x3F, 0x15, 0x15, 0x3F, 0x3F,
        0x3F, 0x15, 0x15, 0x3F, 0x15, 0x3F, 0x3F, 0x3F, 0x15, 0x3F, 0x3F, 0x3F};
    Bytes dac = ega16;
    if (indexBits > 4) {
        /* As setupDac() loads them. */
        dac.insert(dac.end(), dacValues1, dacValues1 + 240);
        dac.insert(dac.end(), dacValues, dacValues + 480);
    }
    return dacToRgb(dac);
}

void savePng(const fs::path &path, const Bytes &pixels, int width, int height, const Bytes &palette) {
    if (width <= 0 || height <= 0 || pixels.size() < static_cast<size_t>(width) * static_cast<size_t>(height)) {
        throw std::runtime_error("pixel payload shorter than requested image size");
    }
    /* SDL only reads from the pixels here. */
    SDL_Surface *surface = SDL_CreateSurfaceFrom(width, height, SDL_PIXELFORMAT_INDEX8, const_cast<uint8_t *>(pixels.data()), width);
    if (!surface) failSdl("cannot make an image");
    SDL_Palette *colors = SDL_CreateSurfacePalette(surface);
    bool saved = false;
    if (colors) {
        for (size_t i = 0; i < 256; i++) {
            SDL_Color &color = colors->colors[i];
            const bool known = i * 3 + 3 <= palette.size();
            color.r = known ? palette[i * 3] : 0;
            color.g = known ? palette[i * 3 + 1] : 0;
            color.b = known ? palette[i * 3 + 2] : 0;
            color.a = SDL_ALPHA_OPAQUE;
        }
        saved = SDL_SavePNG(surface, pathToUtf8(path).c_str());
    }
    SDL_DestroySurface(surface);
    if (!saved) failSdl("cannot write " + pathToUtf8(path));
}

void savePicPng(const fs::path &path, const Json &pic) {
    const Json *stored = pic.find("palette_rgb8_base64");
    const int indexBits = static_cast<int>(pic.at("palette_profile").at("index_bit_depth").asInt());
    savePng(path, fromBase64(pic.at("pixels_base64").asString()), static_cast<int>(pic.at("decoded_width").asInt()),
            static_cast<int>(pic.at("decoded_height").asInt()),
            stored ? fromBase64(stored->asString()) : defaultPalette(indexBits));
}

PicImage loadPicPng(const fs::path &path, const Json *sidecar) {
    const std::string name = pathToUtf8(path);
    const Bytes file = readFile(path);
    static const uint8_t signature[] = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n'};
    if (file.size() < 33 || memcmp(file.data(), signature, sizeof(signature)) != 0) {
        throw std::runtime_error(name + " is not a PNG");
    }
    const auto bigEndian = [&file](size_t at) {
        return static_cast<uint32_t>(file[at]) << 24 | static_cast<uint32_t>(file[at + 1]) << 16 | static_cast<uint32_t>(file[at + 2]) << 8 | file[at + 3];
    };
    const uint32_t width = bigEndian(16);
    const uint32_t height = bigEndian(20);
    if (width != kPicWidth || height != kPicHeight) {
        throw std::runtime_error(name + " is " + std::to_string(width) + "x" + std::to_string(height) + ", but must be " +
                                 std::to_string(kPicWidth) + "x" + std::to_string(kPicHeight));
    }
    /* SDL also gives grayscale images a palette, so look at the color type in the file. */
    if (file[25] != 3) throw std::runtime_error(name + " must be an indexed (palette) PNG");

    SDL_Surface *surface = SDL_LoadPNG_IO(SDL_IOFromConstMem(file.data(), file.size()), true);
    if (!surface) failSdl("cannot read " + name);
    const SDL_Palette *loaded = SDL_GetSurfacePalette(surface);
    if (surface->format != SDL_PIXELFORMAT_INDEX8 || !loaded || loaded->ncolors != 256) {
        SDL_DestroySurface(surface);
        throw std::runtime_error("cannot read the palette of " + name);
    }
    PicImage image;
    Bytes colors;
    for (int i = 0; i < 256; i++) {
        colors.push_back(loaded->colors[i].r);
        colors.push_back(loaded->colors[i].g);
        colors.push_back(loaded->colors[i].b);
    }
    for (int y = 0; y < kPicHeight; y++) {
        const uint8_t *row = static_cast<const uint8_t *>(surface->pixels) + y * surface->pitch;
        image.pixels.insert(image.pixels.end(), row, row + kPicWidth);
    }
    SDL_DestroySurface(surface);

    Bytes palette;
    if (sidecar) {
        const Json *format = sidecar->find("format");
        if (!format || !format->isString() || format->asString() != "PIC") {
            throw std::runtime_error("the sidecar is not from a PIC/SPR image");
        }
        if (sidecar->find("container") || sidecar->find("title640_layout")) {
            throw std::runtime_error("cannot write the TITLE640.PIC and demo (1.PIC-4.PIC) image layouts");
        }
        const std::string &mode = sidecar->at("bitstream_mode").asString();
        if (mode != "byte" && mode != "nibble") throw std::runtime_error("unsupported bitstream_mode: " + mode);
        image.byteMode = mode == "byte";
        image.maxCodeWidth = static_cast<int>(sidecar->at("max_lzw_width").asInt());
        const Json *stored = sidecar->find("palette_rgb8_base64");
        palette = stored ? fromBase64(stored->asString()) : defaultPalette(image.byteMode ? 8 : 4);
    } else {
        image.byteMode = false;
        palette = defaultPalette(4);
        if (wrongColor(image.pixels, colors, palette) >= 0) {
            image.byteMode = true;
            palette = defaultPalette(8);
        }
    }

    const int wrong = wrongColor(image.pixels, colors, palette);
    if (wrong >= 0) {
        throw std::runtime_error(name + " does not have the game's palette: color " + std::to_string(wrong) + " is " +
                                 describeColor(colors, wrong) + ", but must be " + describeColor(palette, wrong));
    }
    return image;
}

} // namespace f15assets
