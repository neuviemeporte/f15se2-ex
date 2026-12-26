#include "f15assets.h"

#include <algorithm>

namespace f15assets {

namespace {

const char *const kSoundDrivers[] = {"NSOUND.EXE", "ASOUND.EXE", "ISOUND.EXE", "RSOUND.EXE", "TSOUND.EXE"};
const char kSampleFile[] = "F15DGTL.BIN";

/* ASOUND.EXE has no table with the samples. audio_playSample() only knows the values 0, 2
 * and 4, and 2 goes round three variants. The last byte belongs to the sample. */
struct Cue {
    const char *id;
    int playSampleArg;
    int variant; /* -1 if there is only one */
    size_t first;
    size_t last;
    const char *driverCase;
};
const Cue kCues[] = {
    {"voice_cue_000_sample0", 0, -1, 0x0000, 0x31F3, "sample_play_case0"},
    {"voice_cue_001_sample4", 4, -1, 0x31F4, 0x4796, "sample_play_case2"},
    {"voice_cue_002_sample2_variant0", 2, 0, 0x4797, 0x5C92, "sample_play_case1"},
    {"voice_cue_003_sample2_variant1", 2, 1, 0x5C93, 0x6A1A, "sample_play_case1"},
    {"voice_cue_004_sample2_variant2", 2, 2, 0x6A1B, 0x7D9D, "sample_play_case1"},
};
const char kBoundaryStatus[] = "driver_recovered";
const char kBoundarySource[] = "ASOUND.EXE sample_play_case0/1/2 ranges";

/* The samples are unsigned 8-bit, just like in an 8-bit WAV. */
void writeWav(const fs::path &path, const Bytes &samples, int sampleRate) {
    Bytes out;
    const auto text = [&out](const char *tag) { out.insert(out.end(), tag, tag + 4); };
    const auto u32 = [&out](size_t value) {
        writeU16(out, static_cast<int64_t>(value & 0xFFFF));
        writeU16(out, static_cast<int64_t>(value >> 16));
    };
    text("RIFF");
    u32(36 + samples.size());
    text("WAVE");
    text("fmt ");
    u32(16);
    writeU16(out, 1); /* PCM */
    writeU16(out, 1); /* channels */
    u32(static_cast<size_t>(sampleRate));
    u32(static_cast<size_t>(sampleRate)); /* bytes per second */
    writeU16(out, 1);                     /* bytes per frame */
    writeU16(out, 8);                     /* bits per sample */
    text("data");
    u32(samples.size());
    append(out, samples);
    writeFile(path, out);
}

/* The fields that all samples have. */
void setSampleFormat(Json &record, const Bytes &samples, int sampleRate) {
    record.set("source_length", samples.size());
    record.set("source_bytes_sha256", sha256(samples));
    record.set("source_bytes_base64", toBase64(samples));
    record.set("codec", "unsigned_pcm_u8");
    record.set("sample_rate", sampleRate);
    record.set("sample_rate_status", "driver_recovered");
    record.set("channels", 1);
    record.set("bits_per_sample", 8);
    record.set("sample_count", samples.size());
    record.set("duration_seconds", static_cast<double>(samples.size()) / sampleRate);
}

Json exportSamples(const fs::path &source, const fs::path &output, int sampleRate) {
    const Bytes data = readFile(source);
    const std::string sourceName = pathToUtf8(source);
    const fs::path rawWav = output / "f15dgtl_raw.wav";
    const fs::path rawJson = output / "f15dgtl_raw.json";
    writeWav(rawWav, data, sampleRate);

    Json segments = Json::array();
    Json segmentIndex = Json::array();
    int index = 0;
    for (const Cue &cue : kCues) {
        const int cueIndex = index++;
        const size_t end = std::min(cue.last + 1, data.size());
        if (end <= cue.first) continue;
        const Bytes samples = slice(data, cue.first, end - cue.first);
        const std::string wav = pathToUtf8(output / (std::string(cue.id) + ".wav"));
        const std::string json = pathToUtf8(output / (std::string(cue.id) + ".json"));
        writeWav(pathFromUtf8(wav), samples, sampleRate);

        Json common = Json::object()
                          .set("id", cue.id)
                          .set("play_sample_arg", cue.playSampleArg)
                          .set("variant", cue.variant < 0 ? Json() : Json(cue.variant))
                          .set("driver_case", cue.driverCase)
                          .set("source_offset", cue.first)
                          .set("source_length", samples.size())
                          .set("source_end_inclusive", end - 1)
                          .set("boundary_status", kBoundaryStatus)
                          .set("boundary_source", kBoundarySource)
                          .set("codec", "unsigned_pcm_u8")
                          .set("wav_file", wav);
        Json record = common;
        record.set("format", "F15_SOUND_SEGMENT");
        record.set("version", 1);
        record.set("status", "decoded_driver_recovered_cue");
        record.set("source_file", sourceName);
        record.set("parent_blob", kSampleFile);
        setSampleFormat(record, samples, sampleRate);
        writeJson(pathFromUtf8(json), record, true);

        segments.push(common.set("index", cueIndex).set("json_file", json));
        segmentIndex.push(Json::object().set("id", cue.id).set("wav", wav).set("json", json).set("boundary_status", kBoundaryStatus));
    }

    const char status[] = "decoded_raw_pcm_blob";
    Json record = Json::object();
    record.set("format", "F15_SOUND");
    record.set("version", 1);
    record.set("id", kSampleFile);
    record.set("status", status);
    record.set("source_file", sourceName);
    record.set("source_offset", 0);
    record.set("container", "raw");
    record.set("wav_file", pathToUtf8(rawWav));
    record.set("segments", std::move(segments));
    record.set("notes", "F15DGTL.BIN is exported as a single raw unsigned 8-bit PCM stream. "
                        "Enumerated cue WAV files are emitted from ASOUND.EXE playback ranges. "
                        "voiceCueThresholds in egdata.c are availability guards, not the full "
                        "sample split table.");
    setSampleFormat(record, data, sampleRate);
    writeJson(rawJson, record, true);

    return Json::object()
        .set("id", kSampleFile)
        .set("status", status)
        .set("wav", pathToUtf8(rawWav))
        .set("json", pathToUtf8(rawJson))
        .set("segments", std::move(segmentIndex));
}

/* The drivers hold the synthesized effects, which are not decoded. Keep all their bytes. */
Json exportDriver(const char *name, const fs::path &source, const fs::path &output) {
    const Bytes data = readFile(source);
    std::string stem = pathToUtf8(source.stem());
    for (char &ch : stem) {
        if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch - 'A' + 'a');
    }
    const fs::path json = output / pathFromUtf8(stem + "_driver.json");
    writeJson(json,
              Json::object()
                  .set("format", "F15_SOUND_DRIVER")
                  .set("version", 1)
                  .set("id", name)
                  .set("status", "unresolved")
                  .set("source_file", pathToUtf8(source))
                  .set("source_offset", 0)
                  .set("source_length", data.size())
                  .set("source_bytes_sha256", sha256(data))
                  .set("codec", "driver_executable_unknown_tables")
                  .set("notes", "Sound-driver executable preserved for future reverse engineering. "
                                "Effect mapping, synthesis parameters, and sample split tables are "
                                "not decoded by this exporter yet.")
                  .set("source_bytes_base64", toBase64(data)),
              true);
    return Json::object().set("id", name).set("status", "unresolved").set("json", pathToUtf8(json));
}

} // namespace

Json exportSounds(const fs::path &gameDir, const fs::path &output, int sampleRate) {
    fs::create_directories(output);
    Json exported = Json::array();
    const fs::path samples = findFile(gameDir, kSampleFile);
    if (!samples.empty()) exported.push(exportSamples(samples, output, sampleRate));
    for (const char *name : kSoundDrivers) {
        const fs::path driver = findFile(gameDir, name);
        if (!driver.empty()) exported.push(exportDriver(name, driver, output));
    }
    return Json::object()
        .set("format", "F15_SOUND_EXPORT_INDEX")
        .set("version", 1)
        .set("source", pathToUtf8(gameDir))
        .set("sample_rate", sampleRate)
        .set("exported", std::move(exported));
}

} // namespace f15assets
