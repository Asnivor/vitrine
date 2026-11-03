// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The tape loading-scheme detector, on synthetic blocks carrying each scheme's signature: plaintext code,
// a flag byte and bit widths, a pilot's width or length. The rules were checked against real dumps when
// they were written; these pin them without the commercial images.

#include "devices/storage/tape/analysis/tape_protection.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <initializer_list>
#include <string_view>
#include <utility>
#include <vector>

using namespace vitrine::devices;
using P = TapeProtection;
using BT = TapeBlockType;

namespace {

P detect(std::initializer_list<TapeBlock> blocks) {
  const std::vector<TapeBlock> v(blocks);
  return detect_tape_protection(v);
}

TapeBlock make(BT type, std::vector<std::uint8_t> data = {}) {
  TapeBlock b;
  b.type = type;
  b.data = std::move(data);
  return b;
}

// a turbo block carrying a plaintext code signature amid RETs
TapeBlock code_block(std::initializer_list<std::uint8_t> core) {
  std::vector<std::uint8_t> d(96, 0xC9);
  std::size_t i = 24;
  for (const auto c : core) {
    d[i++] = c;
  }
  return make(BT::TurboSpeedData, std::move(d));
}

// a data block with a flag byte and its bit-0 and bit-1 pulses (past 64 bytes, so the flag scan sees it)
TapeBlock data_block(std::uint8_t flag, int bit0, int bit1, BT type = BT::TurboSpeedData) {
  std::vector<std::uint8_t> d(128);
  d[0] = flag;
  auto b = make(type, std::move(d));
  for (int i = 0; i < 400; ++i) {
    b.periods.push_back(bit0);
    b.periods.push_back(bit1);
  }
  return b;
}

TapeBlock tone(int width, int count) {
  auto b = make(BT::PureTone);
  b.periods.assign(static_cast<std::size_t>(count), width);
  return b;
}

TapeBlock pilot(int width, int count, std::size_t data_length = 128) {
  auto b = make(BT::TurboSpeedData, std::vector<std::uint8_t>(data_length));
  b.periods.assign(static_cast<std::size_t>(count), width);
  return b;
}

TapeBlock pilot_of(int count) {
  auto b = make(BT::TurboSpeedData, {0xFF, 1, 2, 3});
  b.periods.assign(static_cast<std::size_t>(count), 2168);
  return b;
}

TapeBlock ascii(std::string_view text) {
  std::vector<std::uint8_t> d(160, 0x20);
  for (std::size_t i = 0; i < text.size(); ++i) {
    d[16 + i] = static_cast<std::uint8_t>(text[i]);
  }
  return make(BT::TurboSpeedData, std::move(d));
}

TapeBlock lead_in(std::uint8_t value, std::size_t count) {
  std::vector<std::uint8_t> d(count + 512);
  std::fill_n(d.begin(), count, value);
  return make(BT::PureData, std::move(d));
}

} // namespace

TEST_CASE("Tape protection: plaintext code signatures", "[tape][protection]") {
  CHECK(detect({code_block({0xDB, 0xFE, 0xA9, 0xE6, 0x40})}) == P::SearchLoader);
  CHECK(detect({code_block({0x32, 0x15, 0xFF})}) == P::Bleepload);
  CHECK(detect({code_block({0xDD, 0x21, 0x03, 0xF8, 0xFD, 0x21, 0x00, 0x60})}) == P::Microprose);
  CHECK(detect({code_block({0x21, 0x00, 0x58, 0x11, 0x01, 0x58, 0x01, 0xFF, 0x02, 0xED, 0xB0})}) == P::Rqfl);
  CHECK(detect({code_block({0xD3, 0xFE, 0xDB, 0xFE, 0xE6, 0x20})}) == P::RollerCoaster);
  CHECK(detect({code_block({0xFB, 0xED, 0x4D, 0xFB, 0xE1, 0xC9})}) == P::Zydroload);
  CHECK(detect({code_block({0x10, 0xFF, 0x02, 0x00, 0x80})}) == P::ZetaLoad);
  CHECK(detect({code_block({0xCD, 0xE7, 0x05, 0x11, 0x00, 0xFF, 0x01, 0x00, 0x01, 0xED, 0xB0})}) == P::TheEdge);
  CHECK(detect({code_block({0xCD, 0xE7, 0x05, 0x31, 0x01, 0xFF})}) == P::SoftwareProjects);
  std::vector<std::uint8_t> d(64);
  constexpr std::string_view sig = "PSS NOVALOAD";
  std::copy(sig.begin(), sig.end(), d.begin() + 8);
  CHECK(detect({make(BT::TurboSpeedData, d)}) == P::Novaload);
}

TEST_CASE("Tape protection: flag bytes and bit widths", "[tape][protection]") {
  CHECK(detect({data_block(0x99, 820, 1660)}) == P::Ftl);
  CHECK(detect({data_block(0x99, 860, 1720, BT::StandardSpeedData)}) == P::Ftl);  // (at standard speed on some dumps)
  CHECK(detect({data_block(0x98, 760, 1520)}) == P::PaulOwens);
  CHECK(detect({code_block({0xCD, 0xE7, 0x05}), data_block(0xFF, 465, 930)}) == P::Gremlin);
  CHECK(detect({data_block(0x00, 625, 1250)}) == P::Gremlin2);
  CHECK(detect({data_block(0xFD, 480, 960, BT::PureData)}) == P::DigitalIntegration);
  CHECK(detect({data_block(0x07, 680, 1340)}) == P::Novaload);
  CHECK(detect({data_block(0x00, 680, 1340, BT::PureData)}) == P::SoftLock);  // (Novaload's are turbo blocks)
  CHECK(detect({data_block(0x84, 420, 860), data_block(0x21, 420, 860)}) == P::PowerLoad);
  CHECK(detect({data_block(0x84, 420, 860)}) != P::PowerLoad);  // (the pair, not one)
  CHECK(detect({data_block(0x80, 860, 1720, BT::StandardSpeedData), data_block(0x81, 860, 1720, BT::StandardSpeedData),
                data_block(0x82, 860, 1720, BT::StandardSpeedData)}) == P::EliteUniLoader);
  // Players' and Alkatraz's bits are the same; the flag tells them apart
  CHECK(detect({data_block(0x00, 580, 1160)}) == P::Players);
  CHECK(detect({data_block(0x00, 560, 1120)}) == P::Players);
  CHECK(detect({data_block(0x9B, 560, 1120)}) == P::Alkatraz);
  CHECK(detect({data_block(0xFF, 620, 1220)}) != P::Gremlin2);  // Haxpoc (Star Wars): flag &FF
}

TEST_CASE("Tape protection: pilots and sync tones", "[tape][protection]") {
  CHECK(detect({tone(1739, 512)}) == P::Micromega);
  CHECK(detect({tone(2100, 244)}) == P::Speedlock);
  // Speedlock's many small blocks, with the bits Alkatraz has too
  std::vector<TapeBlock> many(70, make(BT::PauseOrStop));
  many.push_back(data_block(0x93, 560, 1120));
  CHECK(detect_tape_protection(many) == P::Speedlock);
  CHECK(detect({pilot_of(8193)}) == P::Edos);
  CHECK(detect({pilot_of(6912)}) == P::Moonlighter);
}

TEST_CASE("Tape protection: plain tapes", "[tape][protection]") {
  CHECK(detect({pilot_of(3223)}) == P::None);
  CHECK(detect({make(BT::StandardSpeedData, {0x00, 0xFF, 0x11})}) == P::StandardRom);
  CHECK(detect_tape_protection({}) == P::None);
  CHECK(std::string_view(tape_protection_name(P::None)) == "None (or unknown)");
  CHECK(std::string_view(tape_protection_name(P::PaulOwens)) == "Paul Owens Protection System");
}

TEST_CASE("Tape protection: the CPC's schemes", "[tape][protection]") {
  CHECK(detect({ascii("CASSYS CASSETTE PROTECTION SYSTEM ")}) == P::Cassys);
  CHECK(detect({ascii("Laser Load Cassette Version 1.1")}) == P::LaserLoad);
  CHECK(detect({ascii("COPYRIGHT SEARCH 1986>")}) == P::SearchLoader);
  CHECK(detect({ascii("Copyright Jarry et Loriciels 1985")}) == P::Loriciels);
  CHECK(detect({ascii("1987 F.Sol - Tous droits reserves")}) == P::MbcK7);
  CHECK(detect({make(BT::TurboSpeedData, {0xAA, 0xB8, 0x5B, 0x3B, 0x2F, 0xAE, 0xFD, 0x74, 0xE4, 0x7D, 0xAF, 0xDD,
                                          0xB9})}) == P::HexagonK7);
  CHECK(detect({pilot(2309, 142, 49619)}) == P::Alkatraz);  // its pilot of 142 pulses
  CHECK(detect({pilot(2290, 8400)}) == P::Ricochet);
  CHECK(detect({pilot(1416, 7000)}) == P::Flashload);
  CHECK(detect({lead_in(0xAA, 64)}) == P::OperaSoft);
  CHECK(detect({tone(1120, 1018), lead_in(0xAA, 424)}) == P::MbcK7);  // (its key tone first)
  CHECK(detect({lead_in(0x20, 256)}) == P::Unilode);
  CHECK(detect({lead_in(0x10, 256)}) == P::Unilode);
  CHECK(detect({pilot(2380, 4095), data_block(0x16, 1250, 2430)}) == P::None);  // an ordinary CPC tape
}
