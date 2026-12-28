// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/sound/xa_adpcm/xa_adpcm.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

using vitrine::devices::XaAdpcm;

namespace {

using Sector = std::array<std::uint8_t, XaAdpcm::kSectorBytes>;

// Every group with the same parameter for all its units and the same byte for all its samples.
Sector sector_of(std::uint8_t parameter, std::uint8_t value) {
  Sector sector{};
  for (std::size_t at = 0; at < sector.size(); ++at) {
    sector[at] = at % 128 < 16 ? parameter : value;
  }
  return sector;
}

} // namespace

TEST_CASE("XA ADPCM knows how long a sector plays", "[xa_adpcm]") {
  CHECK(XaAdpcm::Coding(0x01).sectors() == 4);  // level B, stereo
  CHECK(XaAdpcm::Coding(0x00).sectors() == 8);  // level B, mono
  CHECK(XaAdpcm::Coding(0x05).sectors() == 8);  // level C, stereo
  CHECK(XaAdpcm::Coding(0x04).sectors() == 16); // level C, mono
  CHECK(XaAdpcm::Coding(0x11).sectors() == 2);  // level A, stereo
  CHECK_FALSE(XaAdpcm::Coding(0x02).is_known());
}

TEST_CASE("XA ADPCM gives as many samples as the time needs", "[xa_adpcm]") {
  const Sector sector = sector_of(0, 0);
  for (const std::uint8_t value : {0x00, 0x01, 0x04, 0x05, 0x10, 0x11, 0x14, 0x15}) {
    const XaAdpcm::Coding coding(value);
    XaAdpcm decoder;
    std::vector<XaAdpcm::Sample> samples;
    decoder.decode(coding, sector, samples);
    CHECK(samples.size() == static_cast<std::size_t>(coding.sectors()) * XaAdpcm::kRate / 75);
  }
}

TEST_CASE("XA ADPCM shifts by the range and adds what the filter foretells", "[xa_adpcm]") {
  XaAdpcm decoder;
  std::vector<XaAdpcm::Sample> samples;
  decoder.decode(XaAdpcm::Coding(0x01), sector_of(0x04, 0x71), samples); // left the lower digit, right the upper
  CHECK(samples.front() == XaAdpcm::Sample{0x100, 0x700});
  CHECK(samples.back() == XaAdpcm::Sample{0x100, 0x700});

  samples.clear();
  decoder.reset();
  decoder.decode(XaAdpcm::Coding(0x01), sector_of(0x14, 0x11), samples); // 240/256 of the last one stay
  CHECK(samples[0][0] == 0x100);
  CHECK(samples[1][0] == 0x1F0);
  CHECK(samples[2][0] == 0x2D1);
}

TEST_CASE("XA ADPCM takes the emphasis away and leaves a steady level alone", "[xa_adpcm]") {
  XaAdpcm decoder;
  std::vector<XaAdpcm::Sample> samples;
  decoder.decode(XaAdpcm::Coding(0x41), sector_of(0x01, 0x33), samples);
  CHECK(samples.front()[0] < 0x1800);
  CHECK(samples.back()[0] >= 0x17FC);
  CHECK(samples.back()[0] <= 0x1802);
}
