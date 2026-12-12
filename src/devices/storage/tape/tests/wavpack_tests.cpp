// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/tape/formats/tape_formats.h"
#include "devices/storage/tape/formats/wavpack/wavpack_format.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <vector>
#include <wavpack/wavpack.h>

using namespace vitrine::devices;

namespace {

int append_block(void* id, void* data, int32_t bcount) {
  auto& out = *static_cast<std::vector<std::uint8_t>*>(id);
  const auto* p = static_cast<const std::uint8_t*>(data);
  out.insert(out.end(), p, p + bcount);
  return 1;
}

// A WavPack file of these 16-bit mono samples, made with libwavpack's own encoder.
std::vector<std::uint8_t> encode(const std::vector<std::int32_t>& samples, std::uint32_t rate) {
  std::vector<std::uint8_t> out;
  WavpackContext* wpc = WavpackOpenFileOutput(append_block, &out, nullptr);
  WavpackConfig config{};
  config.bytes_per_sample = 2;
  config.bits_per_sample = 16;
  config.channel_mask = 4;
  config.num_channels = 1;
  config.sample_rate = static_cast<int32_t>(rate);
  REQUIRE(WavpackSetConfiguration64(wpc, &config, static_cast<int64_t>(samples.size()), nullptr));
  REQUIRE(WavpackPackInit(wpc));
  auto copy = samples;
  REQUIRE(WavpackPackSamples(wpc, copy.data(), static_cast<uint32_t>(copy.size())));
  REQUIRE(WavpackFlushSamples(wpc));
  WavpackCloseFile(wpc);
  return out;
}

std::int16_t sample_at(const std::vector<std::uint8_t>& wav, std::size_t i) {
  std::int16_t s = 0;
  std::memcpy(&s, wav.data() + 44 + i * 2, 2);
  return s;
}

} // namespace

TEST_CASE("A WavPack recording decodes to the samples it was made from", "[tape][wavpack]") {
  // a square wave: 20 samples high, 20 low
  std::vector<std::int32_t> samples;
  for (int i = 0; i < 4000; ++i) {
    samples.push_back((i / 20) % 2 == 0 ? 12000 : -12000);
  }
  const auto wv = encode(samples, 44100);
  REQUIRE(is_wavpack(wv));
  const auto wav = wavpack_to_wav(wv);
  REQUIRE(is_wav(wav));
  REQUIRE(wav.size() == 44 + samples.size() * 2);
  for (std::size_t i = 0; i < samples.size(); i += 97) {
    CHECK(sample_at(wav, i) == samples[i]);
  }
  // and read_tape takes it as it would the WAV
  CHECK(read_tape(wv).size() == read_tape(wav).size());
}

TEST_CASE("Something that is not WavPack is not taken for it", "[tape][wavpack]") {
  std::vector<std::uint8_t> junk(64, 0);
  CHECK_FALSE(is_wavpack(junk));
  std::memcpy(junk.data(), "wvpk", 4);
  CHECK(is_wavpack(junk));
  CHECK_THROWS_AS(wavpack_to_wav(junk), TapeFormatError);
}
