// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "common/sha256.h"
#include "host/avdump/dump_settings.h"
#include "host/avdump/wav_file.h"
#include "support/temp_path.h"

#include <catch2/catch_test_macros.hpp>
#include <miniz.h>

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <random>
#include <string>
#include <vector>

using namespace vitrine;

namespace {

using Bytes = std::vector<std::uint8_t>;
using Pixels = std::vector<std::uint32_t>;

constexpr std::size_t kSamplesPerFrame = 960; // 48,000 Hz at 50 frames a second

// A folder of its own for each test, removed after it.
struct Folder {
  std::filesystem::path path;
  explicit Folder(const std::string& name) : path(test::temp_path(name)) { std::filesystem::create_directories(path); }
  Folder(const Folder&) = delete;
  Folder& operator=(const Folder&) = delete;
  ~Folder() {
    std::error_code error;
    std::filesystem::remove_all(path, error);
  }
};

Bytes read(const std::filesystem::path& path) {
  std::ifstream in(path, std::ios::binary);
  return Bytes(std::istreambuf_iterator<char>(in), {});
}

// Sixteen colours in a pattern that moves with the frame.
Pixels pattern(int width, int height, int frame) {
  Pixels pixels;
  for (int y = 0; y < height; ++y) {
    for (int x = 0; x < width; ++x) {
      const auto c = static_cast<std::uint32_t>((x / 3 + y / 5 + frame) % 16);
      pixels.push_back(0xFF000000u | c * 0x11u << 16 | (15 - c) * 0x11u << 8 | c * 0x0Bu);
    }
  }
  return pixels;
}

Pixels noise(int width, int height, std::uint32_t mask) {
  std::mt19937 random(7);
  Pixels pixels(static_cast<std::size_t>(width) * static_cast<std::size_t>(height));
  for (auto& pixel : pixels) {
    pixel = 0xFF000000u | (random() & mask);
  }
  return pixels;
}

std::vector<std::int16_t> tone(int frame) {
  std::vector<std::int16_t> samples;
  for (std::size_t i = 0; i < kSamplesPerFrame; ++i) {
    const auto value = static_cast<std::int16_t>((static_cast<int>(i) * 37 + frame * 101) % 8000 - 4000);
    samples.push_back(value);
    samples.push_back(static_cast<std::int16_t>(-value));
  }
  return samples;
}

void add(host::AvDumper& dumper, const Pixels& pixels, int width, int height, int frame) {
  const auto samples = tone(frame);
  dumper.add({pixels.data(), width, height, width, width, height}, emu::AudioView{samples}, Rational{50, 1},
             static_cast<std::uint64_t>(frame));
}

void dump(const host::DumpSettings& settings, const std::filesystem::path& path, int frames, int width = 64,
          int height = 48) {
  host::AvDumper dumper(host::make_dump_writer(settings, path, host::find_ffmpeg()), settings.dumper_options());
  for (int i = 0; i < frames; ++i) {
    add(dumper, pattern(width, height, i), width, height, i);
  }
  dumper.finish();
}

// What ffmpeg decodes of a file, as raw data.
Bytes decode(const std::filesystem::path& file, const std::string& options) {
  const auto out = test::temp_path("vitrine_decoded.raw");
  std::string command = "\"" + host::find_ffmpeg() + "\" -hide_banner -loglevel error -y -i \"" + file.string() +
                        "\" " + options + " \"" + out.string() + "\"";
#ifdef _WIN32
  command = "\"" + command + "\"";
#endif
  REQUIRE(std::system(command.c_str()) == 0);
  auto data = read(out);
  std::filesystem::remove(out);
  return data;
}

Pixels decode_video(const std::filesystem::path& file) {
  const auto data = decode(file, "-fps_mode passthrough -f rawvideo -pix_fmt bgra");
  Pixels pixels(data.size() / 4);
  std::memcpy(pixels.data(), data.data(), pixels.size() * 4);
  for (auto& pixel : pixels) {
    pixel |= 0xFF000000u;
  }
  return pixels;
}

std::vector<std::int16_t> decode_audio(const std::filesystem::path& file) {
  const auto data = decode(file, "-vn -f s16le -c:a pcm_s16le");
  std::vector<std::int16_t> samples(data.size() / 2);
  std::memcpy(samples.data(), data.data(), samples.size() * 2);
  return samples;
}

Pixels patterns(int frames, int width = 64, int height = 48) {
  Pixels all;
  for (int i = 0; i < frames; ++i) {
    const auto one = pattern(width, height, i);
    all.insert(all.end(), one.begin(), one.end());
  }
  return all;
}

std::vector<std::int16_t> tones(int frames) {
  std::vector<std::int16_t> all;
  for (int i = 0; i < frames; ++i) {
    const auto one = tone(i);
    all.insert(all.end(), one.begin(), one.end());
  }
  return all;
}

host::DumpSettings writer(const std::string& id) {
  host::DumpSettings settings;
  settings.writer = id;
  return settings;
}

// Keeps what it is given.
struct Kept {
  std::vector<Pixels> frames;
  std::vector<std::int16_t> samples;
  host::AvFormat format;
};
class KeepingWriter final : public host::AvWriter {
public:
  explicit KeepingWriter(Kept& kept) : kept_(kept) {}
  void begin(const host::AvFormat& format) override { kept_.format = format; }
  void frame(std::span<const std::uint32_t> pixels) override {
    kept_.frames.emplace_back(pixels.begin(), pixels.end());
  }
  void audio(std::span<const std::int16_t> samples) override {
    kept_.samples.insert(kept_.samples.end(), samples.begin(), samples.end());
  }
  void finish() override {}

private:
  Kept& kept_;
};

} // namespace

TEST_CASE("SHA-256 matches FIPS 180-4's examples", "[sha256]") {
  const auto hash = [](std::string_view text) { return sha256_hex(std::as_bytes(std::span(text))); };
  CHECK(hash("") == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
  CHECK(hash("abc") == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
  CHECK(hash("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq") ==
        "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1");
}

TEST_CASE("Dump settings: the schema's defaults and extensions", "[avdump]") {
  emu::SettingsValues values(host::dump_schema());
  const auto defaults = host::dump_settings(values);
  CHECK(defaults.writer == "ffmpeg");
  CHECK(defaults.gif_frameskip == 3);
  CHECK(defaults.gif_delay == -1);
  CHECK(defaults.jmd_compression == 3);
  CHECK(defaults.jmd_threads == 3);
  CHECK(defaults.audio_sync);
  CHECK(host::dump_extension(defaults) == "mkv");
  values.set_assignment("ffmpeg_format=QuickTime");
  CHECK(host::dump_extension(host::dump_settings(values)) == "mov");
  values.set_assignment("ffmpeg_format=[Custom]");
  CHECK(host::dump_extension(host::dump_settings(values)) == "baz"); // BizHawk's placeholder command
  values.set_assignment("ffmpeg_custom_command=-c:v ffv1 -f matroska");
  CHECK(host::ffmpeg_command(host::dump_settings(values)) == "-c:v ffv1 -f matroska");
  CHECK(host::dump_extension(host::dump_settings(values)) == "mkv");
  for (const auto& w : host::video_writers()) {
    CHECK_FALSE(host::dump_extension(writer(std::string(w.id))).empty());
  }
  CHECK(host::numbered_file("a/b.mkv", 0) == std::filesystem::path("a/b.mkv"));
  CHECK(host::numbered_file("a/b.mkv", 2) == std::filesystem::path("a/b_2.mkv"));
}

TEST_CASE("AvDumper resizes, pads and fits sound to the picture", "[avdump]") {
  const Pixels pixels{0xFF000001u, 0xFF000002u, 0xFF000003u, 0xFF000004u};
  const std::vector<std::int16_t> sound(kSamplesPerFrame * 2, 100);
  const auto run = [&](host::AvDumper::Options options, int frames, std::span<const std::int16_t> samples) {
    Kept kept;
    host::AvDumper dumper(std::make_unique<KeepingWriter>(kept), options);
    for (int i = 0; i < frames; ++i) {
      dumper.add({pixels.data(), 2, 2, 2, 4, 2}, emu::AudioView{samples}, Rational{50, 1});
    }
    dumper.finish();
    return kept;
  };
  const auto resized = run({4, 2, false, true}, 1, sound);
  CHECK(resized.frames.at(0) ==
        Pixels{0xFF000001u, 0xFF000001u, 0xFF000002u, 0xFF000002u, 0xFF000003u, 0xFF000003u, 0xFF000004u, 0xFF000004u});
  CHECK(resized.format.virtual_width == 4);
  constexpr auto kBlack = 0xFF000000u;
  const auto padded = run({4, 3, true, true}, 1, sound);
  CHECK(padded.frames.at(0) == Pixels{kBlack, 0xFF000001u, 0xFF000002u, kBlack, kBlack, 0xFF000003u, 0xFF000004u,
                                      kBlack, kBlack, kBlack, kBlack, kBlack});
  CHECK(padded.format.virtual_width == 8); // the pixels are still twice as wide as they are high
  CHECK(run({1, 1, true, true}, 1, sound).frames.at(0).size() == 1);

  // One picture a frame, whatever the sound; and the sound the length of the pictures.
  const std::vector<std::int16_t> twice(kSamplesPerFrame * 4, 100);
  const std::vector<std::int16_t> half(kSamplesPerFrame, 100);
  for (const auto& samples : {sound, twice, half}) {
    const auto kept = run({0, 0, false, false}, 50, samples);
    CHECK(kept.frames.size() == 50);
    CHECK(kept.samples.size() == 50 * kSamplesPerFrame * 2);
    CHECK(std::all_of(kept.samples.begin(), kept.samples.end(), [](std::int16_t s) { return s == 100; }));
  }
}

TEST_CASE("Every ffmpeg format records, and the lossless ones exactly", "[avdump]") {
  if (host::find_ffmpeg().empty()) {
    SKIP("ffmpeg not found");
  }
  const Folder folder("vitrine_dump_formats");
  constexpr int kFrames = 6;
  for (const auto& preset : host::ffmpeg_presets()) {
    if (preset.name == host::kCustomFfmpegPreset) {
      continue;
    }
    INFO(preset.name);
    host::DumpSettings settings;
    settings.ffmpeg_format = preset.name;
    const auto file = folder.path / ("dump." + host::dump_extension(settings));
    dump(settings, file, kFrames);
    REQUIRE(std::filesystem::exists(file));
    CHECK_FALSE(std::filesystem::exists(file.string() + ".ffmpeg.log"));
    const auto pictures = decode_video(file);
    if (preset.name.find("Lossless") != std::string_view::npos || preset.name == "AVI Uncompressed") {
      CHECK(pictures == patterns(kFrames));
      CHECK(decode_audio(file) == tones(kFrames));
    } else {
      CHECK(pictures.size() >= 64u * 48u);
    }
  }
}

TEST_CASE("The ffmpeg writer says what ffmpeg said when it fails, and splits at a new size", "[avdump]") {
  if (host::find_ffmpeg().empty()) {
    SKIP("ffmpeg not found");
  }
  const Folder folder("vitrine_dump_ffmpeg");
  host::DumpSettings settings;
  settings.ffmpeg_format = host::kCustomFfmpegPreset;
  settings.ffmpeg_custom_command = "-c:v nosuchcodec -f matroska";
  std::string message;
  try {
    dump(settings, folder.path / "bad.mkv", 3);
  } catch (const std::runtime_error& e) {
    message = e.what();
  }
  CHECK(message.find("nosuchcodec") != std::string::npos);

  const auto file = folder.path / "split.mkv";
  host::AvDumper dumper(host::make_dump_writer({}, file, host::find_ffmpeg()));
  add(dumper, pattern(64, 48, 0), 64, 48, 0);
  add(dumper, pattern(65, 33, 1), 65, 33, 1); // an odd size too
  dumper.finish();
  CHECK(decode_video(file) == pattern(64, 48, 0));
  CHECK(decode_video(folder.path / "split_1.mkv") == pattern(65, 33, 1));
}

TEST_CASE("NUT files hold the pictures and sound as they are", "[avdump]") {
  const Folder folder("vitrine_dump_nut");
  dump(writer("nut"), folder.path / "dump.nut", 5);
  const auto file = folder.path / "dump_0000.nut";
  REQUIRE(std::filesystem::exists(file));
  if (host::find_ffmpeg().empty()) {
    SKIP("ffmpeg not found");
  }
  CHECK(decode_video(file) == patterns(5));
  CHECK(decode_audio(file) == tones(5));
}

TEST_CASE("GIFs keep their colours and skip the frames asked", "[avdump]") {
  const Folder folder("vitrine_dump_gif");
  auto settings = writer("gif");
  settings.gif_frameskip = 1;
  const auto file = folder.path / "dump.gif";
  dump(settings, file, 5);
  const auto data = read(file);
  REQUIRE(data.size() > 800);
  CHECK(std::string(data.begin(), data.begin() + 6) == "GIF89a");
  CHECK(data[36] == 4); // two frames at 50 Hz: four hundredths of a second
  CHECK(data.back() == 0x3B);
  if (host::find_ffmpeg().empty()) {
    SKIP("ffmpeg not found");
  }
  Pixels expected;
  for (const int frame : {0, 2, 4}) {
    const auto one = pattern(64, 48, frame);
    expected.insert(expected.end(), one.begin(), one.end());
  }
  CHECK(decode_video(file) == expected);

  // Noise in 256 colours fills the code table over and over; every size of end is tried.
  settings.gif_frameskip = 0;
  for (int height = 100; height < 108; ++height) {
    const auto picture = noise(97, height, 0x0000FFu);
    host::AvDumper dumper(host::make_dump_writer(settings, file, {}));
    add(dumper, picture, 97, height, 0);
    dumper.finish();
    CHECK(decode_video(file) == picture);
  }
  // More colours than a GIF has: each pixel becomes one near it.
  const auto picture = noise(96, 96, 0x0F0F0Fu);
  host::AvDumper dumper(host::make_dump_writer(settings, file, {}));
  add(dumper, picture, 96, 96, 0);
  dumper.finish();
  const auto shown = decode_video(file);
  REQUIRE(shown.size() == picture.size());
  int worst = 0;
  for (std::size_t i = 0; i < picture.size(); ++i) {
    for (const int shift : {0, 8, 16}) {
      worst = std::max(
          worst, std::abs(static_cast<int>(picture[i] >> shift & 0xFF) - static_cast<int>(shown[i] >> shift & 0xFF)));
    }
  }
  CHECK(worst <= 4);
}

TEST_CASE("JMD files hold each frame and sample in time order", "[avdump]") {
  const Folder folder("vitrine_dump_jmd");
  for (const int level : {0, 3, 9}) {
    INFO("level " << level);
    const auto file = folder.path / "dump.jmd";
    auto settings = writer("jmd");
    settings.jmd_compression = level;
    {
      host::AvDumper dumper(host::make_dump_writer(settings, file, {}, host::DumpMovie{"A game", "Someone", 80, 12}));
      for (int i = 0; i < 4; ++i) {
        add(dumper, pattern(64, 48, i), 64, 48, i);
      }
      dumper.finish();
    }
    const auto data = read(file);
    std::size_t at = 0;
    const auto number = [&](int size) {
      std::uint64_t value = 0;
      for (; size > 0; --size) {
        value = value << 8 | data.at(at++);
      }
      return value;
    };
    CHECK(number(2) == 0xFFFF);
    CHECK(std::string(data.begin() + 2, data.begin() + 16) == "JPCRRMULTIDUMP");
    at = 16;
    REQUIRE(number(2) == 3);
    at += 3 * 6;
    int frames = 0;
    std::vector<std::int16_t> samples;
    std::string game;
    std::uint64_t time = 0;
    while (at < data.size()) {
      const auto stream = number(2);
      time += number(4);
      const auto kind = number(1);
      std::size_t size = 0;
      std::uint8_t digit = 0;
      do {
        digit = data.at(at++);
        size = size << 7 | (digit & 127u);
      } while ((digit & 128) != 0);
      REQUIRE(at + size <= data.size());
      const auto* packet = data.data() + at;
      if (stream == 0) {
        CHECK(time == static_cast<std::uint64_t>(frames) * 20'000'000);
        CHECK((packet[0] << 8 | packet[1]) == 64);
        CHECK((packet[2] << 8 | packet[3]) == 48);
        CHECK((packet[4] == 0x1F && packet[5] == 0x8B));
        std::vector<std::uint8_t> raw(64 * 48 * 4);
        const auto unpacked = tinfl_decompress_mem_to_mem(raw.data(), raw.size(), packet + 14, size - 14 - 8, 0);
        REQUIRE(unpacked == raw.size());
        Pixels pixels;
        for (std::size_t i = 0; i < raw.size(); i += 4) {
          pixels.push_back(0xFF000000u | static_cast<std::uint32_t>(raw[i]) << 16 |
                           static_cast<std::uint32_t>(raw[i + 1]) << 8 | raw[i + 2]);
        }
        CHECK(pixels == pattern(64, 48, frames));
        ++frames;
      } else if (stream == 1) {
        samples.push_back(static_cast<std::int16_t>(packet[0] << 8 | packet[1]));
        samples.push_back(static_cast<std::int16_t>(packet[2] << 8 | packet[3]));
      } else if (kind == 'G') {
        game.assign(packet, packet + size);
      }
      at += size;
    }
    CHECK(frames == 4);
    CHECK(samples == tones(4));
    CHECK(game == "A game");
  }
}

TEST_CASE("Image sequences are numbered PNG or JPG files", "[avdump]") {
  const Folder folder("vitrine_dump_images");
  dump(writer("imagesequence"), folder.path / "shot.png", 3);
  dump(writer("imagesequence"), folder.path / "shot.jpg", 3);
  for (int i = 0; i < 3; ++i) {
    const auto png = read(folder.path / ("shot_" + std::to_string(i) + ".png"));
    const auto jpg = read(folder.path / ("shot_" + std::to_string(i) + ".jpg"));
    REQUIRE((png.size() > 8 && jpg.size() > 4));
    CHECK((png[0] == 0x89 && png[1] == 'P'));
    CHECK((jpg[0] == 0xFF && jpg[1] == 0xD8 && jpg[jpg.size() - 1] == 0xD9));
  }
  CHECK_FALSE(std::filesystem::exists(folder.path / "shot_3.png"));
  CHECK_THROWS(host::make_dump_writer(writer("imagesequence"), folder.path / "shot.bmp", {}));
}

TEST_CASE("A syncless recording becomes one video again", "[avdump]") {
  const Folder folder("vitrine_dump_syncless");
  const auto project = folder.path / "play.syncless.txt";
  {
    host::AvDumper dumper(host::make_dump_writer(writer("syncless"), project, {}));
    for (int i = 0; i < 4; ++i) {
      add(dumper, pattern(64, 48, i), 64, 48, 120 + i); // a recording begun later in the run
    }
    dumper.finish();
  }
  CHECK(std::filesystem::exists(folder.path / "play_frames" / "120.png"));
  CHECK(std::filesystem::exists(folder.path / "play_frames" / "123.wav"));
  CHECK(host::export_syncless(project, writer("nut"), folder.path / "whole.nut", {}) == 4);
  CHECK_THROWS(host::export_syncless(folder.path / "none.syncless.txt", writer("nut"), folder.path / "x.nut", {}));
  if (host::find_ffmpeg().empty()) {
    SKIP("ffmpeg not found");
  }
  const auto pictures = decode_video(folder.path / "whole_0000.nut");
  CHECK(pictures == patterns(4));
  auto sound = tone(120);
  CHECK(decode_audio(folder.path / "whole_0000.nut").size() == sound.size() * 4);
}

#ifdef _WIN32
TEST_CASE("Windows' AVI writer keeps uncompressed pictures and sound, and splits at a new size", "[avdump]") {
  if (host::find_ffmpeg().empty()) {
    SKIP("ffmpeg not found");
  }
  const Folder folder("vitrine_dump_avi");
  const auto file = folder.path / "dump.avi";
  {
    host::AvDumper dumper(host::make_dump_writer(writer("vfwavi"), file, {}));
    for (int i = 0; i < 4; ++i) {
      add(dumper, pattern(62, 48, i), 62, 48, i); // rows padded to four bytes
    }
    add(dumper, pattern(64, 40, 4), 64, 40, 4);
    dumper.finish();
  }
  CHECK(decode_video(file) == patterns(4, 62, 48));
  CHECK(decode_audio(file) == tones(4));
  CHECK(decode_video(folder.path / "dump_1.avi") == pattern(64, 40, 4));
}
#endif
