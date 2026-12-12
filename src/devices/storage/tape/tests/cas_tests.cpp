// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Dragon's CAS (devices/storage/tape/formats/cas): blocks found and named, each bit one cycle of its tone.

#include "devices/storage/tape/formats/tape_formats.h"

#include <catch2/catch_test_macros.hpp>

#include <string>
#include <vector>

using namespace vitrine::devices;

namespace {

// a ROM block: leader, sync, type, length, data, checksum, trailer
void rom_block(std::vector<std::uint8_t>& out, std::uint8_t type, const std::vector<std::uint8_t>& data) {
  out.insert(out.end(), 128, 0x55);
  out.push_back(0x3C);
  out.push_back(type);
  out.push_back(static_cast<std::uint8_t>(data.size()));
  unsigned sum = type + static_cast<unsigned>(data.size());
  for (auto v : data) {
    out.push_back(v);
    sum += v;
  }
  out.push_back(static_cast<std::uint8_t>(sum));
  out.push_back(0x55);
}

} // namespace

TEST_CASE("CAS: the ROM's blocks are found, named and checked", "[cas]") {
  std::vector<std::uint8_t> cas;
  std::vector<std::uint8_t> name = {'M', 'A', 'N', 'I', 'C', ' ', ' ', ' ', 2, 0, 0, 0x30, 0x00, 0x30, 0x00};
  rom_block(cas, 0, name);
  rom_block(cas, 1, std::vector<std::uint8_t>(255, 0xA5));
  rom_block(cas, 0xFF, {});
  REQUIRE(is_cas(cas));
  auto blocks = read_cas(cas);
  // the namefile block, the data block, the EOF block, the closing gap
  REQUIRE(blocks.size() == 4);
  bool named = false;
  for (const auto& [k, v] : blocks[0].info) {
    if (k == TapeInfo::Program) {
      named = v == "MANIC";
    }
  }
  CHECK(named);
  CHECK(blocks[0].type == TapeBlockType::CasData);
  // each byte is 8 bits of two half-cycles: low then high
  CHECK(blocks[0].periods.size() == (256 + 3 + 15 + 2) * 16);  // its leader made up to 256
  CHECK(blocks[0].levels[0] == 0);
  CHECK(blocks[0].levels[1] == 1);
  // &55 = 1,0,1,0...: a 1's half (2052 Hz) is shorter than a 0's (1102 Hz)
  CHECK(blocks[0].periods[0] < blocks[0].periods[2]);
  CHECK(blocks[0].periods[0] > 800);
  CHECK(blocks[0].periods[2] < 1650);
  for (const auto& b : blocks) {
    for (const auto& [k, v] : b.info) {
      if (k == TapeInfo::CustomInfo) CHECK(v == "Checksum OK");
    }
  }
}

TEST_CASE("CAS: a short leader before a namefile block is made up to 256 bytes", "[cas]") {
  std::vector<std::uint8_t> cas;
  std::vector<std::uint8_t> name = {'B', 'C', 'B', 'I', 'L', 'L', ' ', ' ', 2, 0, 0, 0x03, 0x00, 0x01, 0x6A};
  rom_block(cas, 0, name);
  cas.erase(cas.begin(), cas.begin() + 125);  // three leader bytes left, as B.C. Bill's CAS has
  const auto blocks = read_cas(cas);
  REQUIRE(blocks.size() >= 1);
  CHECK(blocks[0].periods.size() == (256 + 3 + 15 + 2) * 16);
}

TEST_CASE("CAS: a block with no leader after another is a block of its own (a loader's next file)", "[cas]") {
  // BASIC loader, its end-of-file block with no leader, the next file's namefile with none either (Brock's Kingdom)
  std::vector<std::uint8_t> cas;
  rom_block(cas, 0, {'B', 'R', 'O', 'C', 'K', ' ', ' ', ' ', 0, 0, 0, 0x17, 0xFF, 0x06, 0x00});
  rom_block(cas, 1, std::vector<std::uint8_t>(36, 0x20));
  std::vector<std::uint8_t> eof, name2;
  rom_block(eof, 0xFF, {});
  rom_block(name2, 0, {'B', 'R', 'O', 'C', 'K', '2', ' ', ' ', 2, 0, 0, 0x01, 0x67, 0x06, 0x00});
  cas.insert(cas.end(), eof.begin() + 128, eof.end());      // no leader
  cas.insert(cas.end(), name2.begin() + 128, name2.end());  // no leader
  const auto blocks = read_cas(cas);
  REQUIRE(blocks.size() == 5);  // name, data, EOF, name, the closing gap
  CHECK(blocks[2].data.size() == 5);  // 3C FF 00 FF 55: just the end-of-file block
  // the second namefile's leader made up to 256 bytes (it starts a file)
  CHECK(blocks[3].periods.size() == (256 + 3 + 15 + 2) * 16);
}
