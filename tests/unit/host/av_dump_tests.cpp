// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "host/avdump/av_dump.h"

#include "support/temp_path.h"

#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <fstream>
#include <iterator>
#include <vector>

using namespace vitrine;

namespace {

struct Counts {
  int begun = 0, frames = 0, finished = 0;
  std::size_t samples = 0;
  host::AvFormat format;
};

class CountingWriter final : public host::AvWriter {
public:
  explicit CountingWriter(Counts& c) : c_(c) {}
  void begin(const host::AvFormat& f) override { ++c_.begun; c_.format = f; }
  void frame(std::span<const std::uint32_t> pixels) override {
    REQUIRE(pixels.size() == static_cast<std::size_t>(c_.format.width) * c_.format.height);
    ++c_.frames;
  }
  void audio(std::span<const std::int16_t> s) override { c_.samples += s.size(); }
  void finish() override { ++c_.finished; }

private:
  Counts& c_;
};

// Feeds `frames` frames of `samples_per_frame` stereo samples each, at 50 fps.
Counts feed(int frames, std::size_t samples_per_frame) {
  Counts c;
  host::AvDumper dumper(std::make_unique<CountingWriter>(c));
  std::vector<std::uint32_t> pixels(8 * 4, 0xFF000000u);
  std::vector<std::int16_t> audio(samples_per_frame * 2);
  const emu::VideoView video{pixels.data(), 8, 4, 8, 8, 4};
  for (int i = 0; i < frames; ++i) {
    dumper.add(video, emu::AudioView{audio}, Rational{50, 1});
  }
  dumper.finish();
  return c;
}

} // namespace

TEST_CASE("AvDumper keeps every frame when audio matches the frame rate", "[avdump]") {
  const auto c = feed(100, 960);  // 48000 / 50
  CHECK(c.begun == 1);
  CHECK(c.finished == 1);
  CHECK(c.frames == 100);
  CHECK(c.samples == 100 * 960 * 2);
}

TEST_CASE("AvDumper duplicates and drops video to follow the audio", "[avdump]") {
  CHECK(feed(100, 1920).frames == 200);  // twice the audio: every frame doubled
  CHECK(feed(100, 480).frames == 50);    // half the audio: every other frame dropped
}

TEST_CASE("PNG rows are scaled to the display aspect, averaging the rows each covers", "[avdump]") {
  const std::vector<std::uint32_t> pixels{
      0xFFFF0000u, 0xFFFF0000u, 0xFFFF0000u, 0xFFFF0000u, 0xFF0000FFu, 0xFF0000FFu, 0xFF0000FFu, 0xFF0000FFu,
      0xFF00FF00u, 0xFF00FF00u, 0xFF00FF00u, 0xFF00FF00u, 0xFFFFFF00u, 0xFFFFFF00u, 0xFFFFFF00u, 0xFFFFFF00u,
  };
  const auto merged = host::scale_png_rows(pixels, 4, 4, 4, 2);
  REQUIRE(merged.size() == 8);
  CHECK(merged[0] == 0xFF7F007Fu);
  CHECK(merged[1] == 0xFF7F007Fu);
  CHECK(merged[2] == 0xFF7F007Fu);
  CHECK(merged[3] == 0xFF7F007Fu);
  CHECK(merged[4] == 0xFF7FFF00u);
  CHECK(merged[5] == 0xFF7FFF00u);
  CHECK(merged[6] == 0xFF7FFF00u);
  CHECK(merged[7] == 0xFF7FFF00u);
  // a 4x4 buffer showing a 4:3 picture (two rows a scanline) is 3 rows tall at its own width
  CHECK(host::png_height({Rational{50, 1}, 4, 4, 4, 3, emu::kAudioSampleRate, 2}) == 3);
  CHECK(host::png_height({Rational{50, 1}, 320, 625, 320, 240, emu::kAudioSampleRate, 2}) == 240);
}

TEST_CASE("WAV writer produces a valid header", "[avdump]") {
  const auto path = vitrine::test::temp_path("vitrine_av_dump_test.wav");
  {
    host::AvDumper dumper(host::make_wav_writer(path));
    std::vector<std::uint32_t> pixels(4, 0xFF000000u);
    std::vector<std::int16_t> audio(960 * 2, 1);
    for (int i = 0; i < 10; ++i) {
      dumper.add({pixels.data(), 2, 2, 2, 2, 2}, emu::AudioView{audio}, Rational{50, 1});
    }
    dumper.finish();
  }
  std::ifstream in(path, std::ios::binary);
  const std::vector<unsigned char> bytes((std::istreambuf_iterator<char>(in)), {});
  in.close();
  std::filesystem::remove(path);
  REQUIRE(bytes.size() == 44 + 10 * 960 * 4);
  const auto u32 = [&](std::size_t at) {
    return bytes[at] | (bytes[at + 1] << 8) | (bytes[at + 2] << 16) | (static_cast<std::uint32_t>(bytes[at + 3]) << 24);
  };
  CHECK(std::string(bytes.begin(), bytes.begin() + 4) == "RIFF");
  CHECK(u32(4) == bytes.size() - 8);
  CHECK(u32(24) == 48000);
  CHECK(u32(40) == 10 * 960 * 4);
}

TEST_CASE("ffmpeg writer encodes an odd-sized frame (the C64's 385 x 541) with x264", "[avdump]") {
  const auto ffmpeg = host::find_ffmpeg();
  if (ffmpeg.empty()) {
    SKIP("ffmpeg not found");
  }
  const auto path = vitrine::test::temp_path("vitrine_av_dump_odd.mkv");
  std::filesystem::remove(path);
  {
    host::AvDumper dumper(
        host::make_ffmpeg_writer(path, ffmpeg, std::string(host::kHighQualityVideo) + " " + host::kLosslessSound));
    std::vector<std::uint32_t> pixels(5 * 3, 0xFF336699u);
    std::vector<std::int16_t> audio(960 * 2, 0);
    for (int i = 0; i < 10; ++i) {
      dumper.add({pixels.data(), 5, 3, 5, 5, 3}, emu::AudioView{audio}, Rational{50, 1});
    }
    dumper.finish();
  }
  CHECK(std::filesystem::exists(path));
  CHECK(std::filesystem::file_size(path) > 0);
  std::filesystem::remove(path);
}

TEST_CASE("ffmpeg writer puts the chapters into the video", "[avdump][chapters]") {
  const auto ffmpeg = host::find_ffmpeg();
  if (ffmpeg.empty()) {
    SKIP("ffmpeg not found");
  }
  const auto path = vitrine::test::temp_path("vitrine_av_dump_chapters.mkv");
  std::filesystem::remove(path);
  {
    host::AvDumper dumper(
        host::make_ffmpeg_writer(path, ffmpeg, std::string(host::kHighQualityVideo) + " " + host::kLosslessSound,
                                 {{0, 1000, "Start"}, {1000, 2000, "The cave; level=2"}}));
    std::vector<std::uint32_t> pixels(16 * 16, 0xFF336699u);
    std::vector<std::int16_t> audio(960 * 2, 0);
    for (int i = 0; i < 100; ++i) {
      dumper.add({pixels.data(), 16, 16, 16, 16, 16}, emu::AudioView{audio}, Rational{50, 1});
    }
    dumper.finish();
  }
  std::ifstream in(path, std::ios::binary);
  const std::string bytes((std::istreambuf_iterator<char>(in)), {});
  in.close();
  CHECK(bytes.find("The cave; level=2") != std::string::npos);
  auto metadata = path;
  metadata += ".ffmpeg.txt";
  CHECK_FALSE(std::filesystem::exists(metadata));
  std::filesystem::remove(path);
}
