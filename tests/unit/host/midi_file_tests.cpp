// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "host/midi/midi_file.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <vector>

using vitrine::emu::MidiOut;
using vitrine::host::MidiFileWriter;

namespace {

std::vector<std::uint8_t> track_of(const std::vector<std::uint8_t>& smf) {
  REQUIRE(smf.size() >= 22);
  const std::size_t length = (std::size_t{smf[18]} << 24) | (std::size_t{smf[19]} << 16) | (std::size_t{smf[20]} << 8) | smf[21];
  REQUIRE(smf.size() == 22 + length);
  return {smf.begin() + 22, smf.end()};
}

} // namespace

TEST_CASE("MIDI file: the header, the tempo and an empty track", "[host][midi]") {
  MidiFileWriter w;
  CHECK(w.empty());
  const auto smf = w.smf();
  const std::vector<std::uint8_t> header{'M', 'T', 'h', 'd', 0, 0, 0, 6, 0, 0, 0, 1, 0x07, 0xD0, 'M', 'T', 'r', 'k'};
  CHECK(std::vector<std::uint8_t>(smf.begin(), smf.begin() + 18) == header);
  CHECK(track_of(smf) == std::vector<std::uint8_t>{0x00, 0xFF, 0x51, 0x03, 0x07, 0xA1, 0x20, 0x00, 0xFF, 0x2F, 0x00});
}

TEST_CASE("MIDI file: notes with running status, timed from the first", "[host][midi]") {
  MidiFileWriter w;
  // note on C4 at 10 s; then, by running status, its note off (velocity 0) half a second later
  const std::vector<MidiOut::Byte> bytes{
      {10'000'000, 0x90}, {10'000'100, 0x3C}, {10'000'200, 0x64}, {10'500'200, 0x3C}, {10'500'300, 0x00},
      {10'600'000, 0xF8},  // a clock tick: dropped
  };
  w.add(bytes);
  CHECK(w.messages() == 2);
  // 500,100 us is 2000 ticks (250 us each): the VLQ &8F &50
  CHECK(track_of(w.smf()) == std::vector<std::uint8_t>{0x00, 0xFF, 0x51, 0x03, 0x07, 0xA1, 0x20,  //
                                                       0x00, 0x90, 0x3C, 0x64,                    //
                                                       0x8F, 0x50, 0x90, 0x3C, 0x00,              //
                                                       0x00, 0xFF, 0x2F, 0x00});
}

TEST_CASE("MIDI file: system exclusive, system common, and messages cut short", "[host][midi]") {
  MidiFileWriter w;
  const std::vector<MidiOut::Byte> bytes{
      {0, 0xF0}, {1, 0x7E}, {2, 0x7F}, {3, 0x09}, {4, 0x01}, {5, 0xF7},  // GM on
      {6, 0xB0}, {7, 0x07},                                              // cut short by...
      {8, 0xC1}, {9, 0x05},                                              // ...a program change
      {10, 0xF2}, {11, 0x10}, {12, 0x00},                                // song position
      {13, 0x06},                                                        // data with no status (after F2): dropped
  };
  w.add(bytes);
  CHECK(w.messages() == 3);
  const auto t = track_of(w.smf());
  const std::vector<std::uint8_t> body(t.begin() + 7, t.end() - 4);
  CHECK(body == std::vector<std::uint8_t>{0x00, 0xF0, 0x05, 0x7E, 0x7F, 0x09, 0x01, 0xF7,  //
                                          0x00, 0xC1, 0x05,                                //
                                          0x00, 0xF7, 0x03, 0xF2, 0x10, 0x00});
}
