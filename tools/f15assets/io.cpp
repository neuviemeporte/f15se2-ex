#include "f15assets.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <fstream>
#include <iterator>

namespace f15assets {

uint16_t readU16(const Bytes &data, size_t offset) {
    if (offset + 2 > data.size()) throw std::runtime_error("unexpected end of the file");
    return static_cast<uint16_t>(data[offset] | (data[offset + 1] << 8));
}

int16_t readS16(const Bytes &data, size_t offset) {
    return static_cast<int16_t>(readU16(data, offset));
}

void writeU16(Bytes &out, int64_t value) {
    out.push_back(static_cast<uint8_t>(value & 0xFF));
    out.push_back(static_cast<uint8_t>((value >> 8) & 0xFF));
}

Bytes slice(const Bytes &data, size_t offset, size_t length) {
    const size_t start = std::min(offset, data.size());
    const size_t end = start + std::min(length, data.size() - start);
    return Bytes(data.begin() + static_cast<std::ptrdiff_t>(start), data.begin() + static_cast<std::ptrdiff_t>(end));
}

void append(Bytes &out, const Bytes &data) {
    out.insert(out.end(), data.begin(), data.end());
}

static const char kBase64Digits[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

std::string toBase64(const Bytes &data) {
    std::string out;
    out.reserve((data.size() + 2) / 3 * 4);
    for (size_t i = 0; i < data.size(); i += 3) {
        const size_t left = data.size() - i;
        const uint32_t bits = static_cast<uint32_t>(data[i] << 16) | static_cast<uint32_t>(left > 1 ? data[i + 1] << 8 : 0) |
                              static_cast<uint32_t>(left > 2 ? data[i + 2] : 0);
        out += kBase64Digits[bits >> 18];
        out += kBase64Digits[(bits >> 12) & 63];
        out += left > 1 ? kBase64Digits[(bits >> 6) & 63] : '=';
        out += left > 2 ? kBase64Digits[bits & 63] : '=';
    }
    return out;
}

Bytes fromBase64(const std::string &text) {
    std::array<int, 256> values;
    values.fill(-1);
    for (int i = 0; i < 64; i++) values[static_cast<unsigned char>(kBase64Digits[i])] = i;

    size_t length = text.size();
    while (length > 0 && text.size() - length < 2 && text[length - 1] == '=') length--;
    if (text.size() % 4 != 0 || length % 4 == 1) throw std::runtime_error("bad base64 data: wrong length");

    Bytes out;
    out.reserve(length * 3 / 4);
    uint32_t bits = 0;
    int bitCount = 0;
    for (size_t i = 0; i < length; i++) {
        const int value = values[static_cast<unsigned char>(text[i])];
        if (value < 0) throw std::runtime_error("bad base64 data: unexpected character");
        bits = (bits << 6) | static_cast<uint32_t>(value);
        bitCount += 6;
        if (bitCount >= 8) {
            bitCount -= 8;
            out.push_back(static_cast<uint8_t>((bits >> bitCount) & 0xFF));
        }
    }
    return out;
}

std::string sha256(const Bytes &data) {
    static const uint32_t k[64] = {
        0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
        0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
        0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
        0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
        0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
        0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
        0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
        0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};
    uint32_t state[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
    const auto rotate = [](uint32_t value, int by) { return (value >> by) | (value << (32 - by)); };

    Bytes message = data;
    message.push_back(0x80);
    while (message.size() % 64 != 56) message.push_back(0);
    for (int shift = 56; shift >= 0; shift -= 8) {
        message.push_back(static_cast<uint8_t>((static_cast<uint64_t>(data.size()) * 8) >> shift));
    }

    for (size_t block = 0; block < message.size(); block += 64) {
        uint32_t w[64];
        for (size_t i = 0; i < 16; i++) {
            const uint8_t *p = &message[block + i * 4];
            w[i] = static_cast<uint32_t>(p[0]) << 24 | static_cast<uint32_t>(p[1]) << 16 | static_cast<uint32_t>(p[2]) << 8 | p[3];
        }
        for (size_t i = 16; i < 64; i++) {
            const uint32_t s0 = rotate(w[i - 15], 7) ^ rotate(w[i - 15], 18) ^ (w[i - 15] >> 3);
            const uint32_t s1 = rotate(w[i - 2], 17) ^ rotate(w[i - 2], 19) ^ (w[i - 2] >> 10);
            w[i] = w[i - 16] + s0 + w[i - 7] + s1;
        }
        uint32_t v[8];
        std::copy(state, state + 8, v);
        for (size_t i = 0; i < 64; i++) {
            const uint32_t s1 = rotate(v[4], 6) ^ rotate(v[4], 11) ^ rotate(v[4], 25);
            const uint32_t s0 = rotate(v[0], 2) ^ rotate(v[0], 13) ^ rotate(v[0], 22);
            const uint32_t t1 = v[7] + s1 + ((v[4] & v[5]) ^ (~v[4] & v[6])) + k[i] + w[i];
            const uint32_t t2 = s0 + ((v[0] & v[1]) ^ (v[0] & v[2]) ^ (v[1] & v[2]));
            std::copy_backward(v, v + 7, v + 8);
            v[4] += t1;
            v[0] = t1 + t2;
        }
        for (int i = 0; i < 8; i++) state[i] += v[i];
    }

    std::string out;
    for (const uint32_t word : state) {
        char buf[16];
        snprintf(buf, sizeof(buf), "%08x", static_cast<unsigned>(word));
        out += buf;
    }
    return out;
}

std::string latin1ToUtf8(const Bytes &text) {
    std::string out;
    for (const uint8_t ch : text) {
        if (ch < 0x80) {
            out += static_cast<char>(ch);
        } else {
            out += static_cast<char>(0xC0 | (ch >> 6));
            out += static_cast<char>(0x80 | (ch & 0x3F));
        }
    }
    return out;
}

bool utf8ToLatin1(const std::string &text, Bytes &out) {
    out.clear();
    for (size_t i = 0; i < text.size(); i++) {
        const uint8_t ch = static_cast<uint8_t>(text[i]);
        if (ch < 0x80) {
            out.push_back(ch);
        } else if ((ch == 0xC2 || ch == 0xC3) && i + 1 < text.size() && (static_cast<uint8_t>(text[i + 1]) & 0xC0) == 0x80) {
            out.push_back(static_cast<uint8_t>(((ch & 3) << 6) | (static_cast<uint8_t>(text[++i]) & 0x3F)));
        } else {
            return false;
        }
    }
    return true;
}

fs::path pathFromUtf8(const std::string &text) {
#ifdef __cpp_char8_t
    return fs::path(std::u8string(text.begin(), text.end()));
#else
    return fs::u8path(text);
#endif
}

std::string pathToUtf8(const fs::path &path) {
    const auto text = path.u8string();
    return std::string(text.begin(), text.end());
}

std::string upperCase(std::string text) {
    for (char &ch : text) {
        if (ch >= 'a' && ch <= 'z') ch = static_cast<char>(ch - 'a' + 'A');
    }
    return text;
}

fs::path findFile(const fs::path &directory, const std::string &name) {
    const fs::path exact = directory / pathFromUtf8(name);
    if (fs::is_regular_file(exact)) return exact;
    const fs::path root = directory.empty() ? fs::path(".") : directory;
    if (!fs::is_directory(root)) return {};
    std::vector<fs::path> matches;
    for (const auto &entry : fs::directory_iterator(root)) {
        if (upperCase(pathToUtf8(entry.path().filename())) == upperCase(name) && entry.is_regular_file()) {
            matches.push_back(directory / entry.path().filename());
        }
    }
    return matches.empty() ? fs::path() : *std::min_element(matches.begin(), matches.end());
}

Bytes readFile(const fs::path &path) {
    std::ifstream file(path, std::ios::binary);
    if (!file || fs::is_directory(path)) throw std::runtime_error("cannot open " + pathToUtf8(path));
    Bytes data((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    if (file.bad()) throw std::runtime_error("cannot read " + pathToUtf8(path));
    return data;
}

static void writeRaw(const fs::path &path, const char *data, size_t size) {
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    file.write(data, static_cast<std::streamsize>(size));
    file.close();
    if (!file) throw std::runtime_error("cannot write " + pathToUtf8(path));
}

void writeFile(const fs::path &path, const Bytes &data) {
    writeRaw(path, reinterpret_cast<const char *>(data.data()), data.size());
}

void writeFile(const fs::path &path, const std::string &text) {
    writeRaw(path, text.data(), text.size());
}

void writeJson(const fs::path &path, const Json &value, bool pretty) {
    writeFile(path, pretty ? value.dump(Json::Style::Pretty) + "\n" : value.dump());
}

} // namespace f15assets
