// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/snapshot/microtan/microtan_snapshot.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <string>
#include <vector>

namespace vitrine::devices {

TEST_CASE("Microtan DMP snapshot bytes and registers", "[microtan]") {
  std::vector<std::uint8_t> image(kMicrotanDump);
  image[0] = 0x11;
  image[8191] = 0x99;
  image[8192] = 0x22;
  image[8255] = 0x88;
  image[8256] = 0x34;
  image[8257] = 0x12;
  image[8262] = 0xA5;

  CHECK(is_microtan_snapshot(image));
  const MicrotanSnapshot snapshot = read_microtan_snapshot(image);
  CHECK_FALSE(snapshot.whole);
  REQUIRE(snapshot.memory.size() == 8192);
  CHECK(snapshot.memory.front() == 0x11);
  CHECK(snapshot.memory.back() == 0x99);
  REQUIRE(snapshot.chunky.size() == 64);
  CHECK(snapshot.chunky.front() == 0x22);
  CHECK(snapshot.chunky.back() == 0x88);
  REQUIRE(snapshot.registers.size() == 7);
  CHECK(snapshot.registers[0] == 0x34);
  CHECK(snapshot.registers[1] == 0x12);
  CHECK(snapshot.registers[6] == 0xA5);
}

TEST_CASE("Microtan M65 whole snapshot sections", "[microtan]") {
  std::vector<std::uint8_t> image(169);
  image[2] = 1; // memory ends at &0001
  image[3] = 0;
  image[4] = 0x11;
  image[5] = 0x22;
  image[6] = 0x31;
  image[22] = 0x32; // VIA1, 16 bytes after VIA0
  image[38] = 0x33;
  image[39] = 0x44;
  image[54] = 0x55; // sound control
  image[55] = 0;    // chunky blocks off

  CHECK(is_microtan_snapshot(image));
  const MicrotanSnapshot snapshot = read_microtan_snapshot(image);
  CHECK(snapshot.whole);
  REQUIRE(snapshot.memory.size() == 2);
  CHECK(snapshot.memory[0] == 0x11);
  CHECK(snapshot.memory[1] == 0x22);
  REQUIRE(snapshot.via0.size() == 16);
  CHECK(snapshot.via0.front() == 0x31);
  REQUIRE(snapshot.via1.size() == 16);
  CHECK(snapshot.via1.front() == 0x32);
  REQUIRE(snapshot.latches.size() == 4);
  CHECK(snapshot.latches[0] == 0x33);
  CHECK(snapshot.latches[1] == 0x44);
  CHECK(snapshot.sound_control == 0x55);
  CHECK_FALSE(snapshot.chunky_on);
  CHECK(snapshot.chunky.size() == 64);
  CHECK(snapshot.registers.size() == 7);
}

TEST_CASE("Microtan Intel and Zillion hex dumps", "[microtan]") {
  const std::string intel = ":020000001234CC\n"
                            ":0702000001A5F0F1122345\n";
  std::vector<std::uint8_t> bytes(intel.begin(), intel.end());
  const MicrotanDump intel_dump = read_microtan_hex(bytes);
  CHECK(intel_dump[0] == 0x12);
  CHECK(intel_dump[1] == 0x34);
  CHECK(intel_dump[8192 + 64] == 0x01);
  CHECK(intel_dump[8192 + 64 + 6] == 0x45);

  const std::string zillion = "G1234\n{\n2000 11 22 33\n}";
  bytes.assign(zillion.begin(), zillion.end());
  const MicrotanDump zillion_dump = read_microtan_hex(bytes);
  CHECK(zillion_dump[0x2000] == 0x11);
  CHECK(zillion_dump[0x2001] == 0x22);
  CHECK(zillion_dump[0x2002] == 0x33);
  CHECK(zillion_dump[8192 + 64] == 0x34);
  CHECK(zillion_dump[8192 + 64 + 1] == 0x12);
}

TEST_CASE("Microtan snapshot damage is refused or gives a zero dump", "[microtan]") {
  CHECK_FALSE(is_microtan_snapshot(std::vector<std::uint8_t>{}));
  CHECK_FALSE(is_microtan_snapshot(std::vector<std::uint8_t>(8262)));
  CHECK_FALSE(is_microtan_snapshot(std::vector<std::uint8_t>(66000)));
  std::vector<std::uint8_t> cut(169);
  cut[2] = 0x40;
  cut[3] = 0x00;
  CHECK_FALSE(is_microtan_snapshot(cut)); // RAM end 0x0040 needs 64 more bytes

  const auto malformed = read_microtan_hex(std::vector<std::uint8_t>{});
  CHECK(malformed.front() == 0);
  CHECK(malformed.back() == 0);
}

} // namespace vitrine::devices
