// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "media/medium/medium.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine {
namespace {

using Bytes = std::vector<std::uint8_t>;

std::string fact(const media::Medium& m, std::string_view name) {
  const auto it = std::ranges::find(m.facts, name, &media::Fact::name);
  return it != m.facts.end() ? it->value : "";
}

Bytes part(const media::Medium& m, std::string_view name) {
  if (m.volumes.empty() || m.volumes[0].files == nullptr) {
    return {};
  }
  for (const auto& e : m.volumes[0].files->list()) {
    if (e.name == name) {
      return m.volumes[0].files->read(e).bytes;
    }
  }
  return {};
}

media::Medium open(const Bytes& image, const std::string& name, std::string_view format,
                   media::Certainty least = media::Certainty::Contents) {
  auto m = media::open_medium(image, name);
  REQUIRE(m.format() != nullptr);
  CHECK(m.format()->id == format);
  CHECK(m.format()->kind == media::Kind::Program);
  CHECK(m.matches.front().certainty >= least);
  return m;
}

void add(Bytes& image, std::initializer_list<int> bytes) {
  for (const int b : bytes) {
    image.push_back(static_cast<std::uint8_t>(b));
  }
}
void add(Bytes& image, std::string_view text) { image.insert(image.end(), text.begin(), text.end()); }
void fill(Bytes& image, std::size_t count, std::uint8_t value) { image.insert(image.end(), count, value); }

} // namespace

TEST_CASE("Media: an Atari program shows its segments, joined where they meet", "[media][program]") {
  Bytes image;
  add(image, {0xFF, 0xFF, 0x00, 0x20, 0x03, 0x20, 1, 2, 3, 4});
  add(image, {0x04, 0x20, 0x05, 0x20, 5, 6});
  add(image, {0xFF, 0xFF, 0xE0, 0x02, 0xE1, 0x02, 0x00, 0x20});
  const auto m = open(image, "game.xex", "xex");
  CHECK(m.problem.empty());
  CHECK(fact(m, "starts at") == "&2000");
  CHECK(fact(m, "segments") == "3");
  CHECK(part(m, "memory-2000.bin") == Bytes{1, 2, 3, 4, 5, 6});
  image.pop_back();
  CHECK_FALSE(open(image, "game.xex", "xex").problem.empty());
}

TEST_CASE("Media: the small machines' programs show where they go", "[media][program]") {
  Bytes image;
  SECTION("TRS-80") {
    add(image, {5, 4});
    add(image, "GAME");
    add(image, {1, 5, 0x00, 0x60, 1, 2, 3, 1, 4, 0x03, 0x60, 4, 5, 2, 2, 0x00, 0x60});
    const auto m = open(image, "game.cmd", "trs80cmd");
    CHECK(fact(m, "name") == "GAME");
    CHECK(fact(m, "starts at") == "&6000");
    CHECK(part(m, "memory-6000.bin") == Bytes{1, 2, 3, 4, 5});
  }
  SECTION("a ROM that happens to add up as a TRS-80 program") {
    add(image, {1, 3, 0x00, 0x60, 0xC9, 0xC3, 0xF0});
    fill(image, 0xF0, 0x21);
    add(image, {2, 2, 0x00, 0x60});
    CHECK(media::open_medium(image, "monitor.rom").format()->id == "rom");
    const auto named = media::open_medium(image, "program.cmd"); // nor by its name: no program has records of C3h
    CHECK((named.format() == nullptr || named.format()->id != "trs80cmd"));
    image[5] = 0x10; // one of the kinds that DOS passes over
    CHECK(media::open_medium(image, "program.cmd").format()->id == "trs80cmd");
  }
  SECTION("Z 1013") {
    add(image, {0x00, 0x01, 0x3F, 0x01, 0x10, 0x01});
    fill(image, 6, 0);
    add(image, {'C', 0xD3, 0xD3, 0xD3});
    add(image, "A GAME          ");
    fill(image, 0x40, 7);
    const auto m = open(image, "game.z80", "headersave");
    CHECK(fact(m, "name") == "A GAME");
    CHECK(fact(m, "type") == "machine code");
    CHECK(fact(m, "starts at") == "&0110");
    CHECK(part(m, "memory-0100.bin") == Bytes(0x40, 7));
    std::fill_n(image.begin() + 13, 3, std::uint8_t{'.'}); // as some have it
    CHECK(part(open(image, "game.z80", "headersave"), "memory-0100.bin") == Bytes(0x40, 7));
  }
  SECTION("Super-80") {
    add(image, {0xFD, 0, 0x80, 0, 0, 0xF9, 1});
    add(image, "GAME\x1A");
    add(image, {0, 0, 0, 0, 0x1F, 0});
    fill(image, 0x20, 3);
    const auto m = open(image, "game.ql", "super80ql");
    CHECK(fact(m, "name") == "GAME");
    CHECK(part(m, "memory-0000.bin") == Bytes(0x20, 3));
    image[8] = 0x03; // no name of a program's: another machine's file
    const auto other = media::open_medium(image, "game.bkp");
    CHECK((other.matches.empty() || other.matches.front().certainty < media::Certainty::Contents));
  }
  SECTION("Atom") {
    add(image, "GAME");
    fill(image, 12, 0);
    add(image, {0x00, 0x29, 0xB2, 0xC2, 0x10, 0x00});
    fill(image, 0x10, 5);
    const auto m = open(image, "game.atm", "atm");
    CHECK(fact(m, "name") == "GAME");
    CHECK(fact(m, "type") == "BASIC");
    CHECK(part(m, "memory-2900.bin") == Bytes(0x10, 5));
  }
  SECTION("MTX") {
    add(image, {0x00, 0x80, 0x08, 0x00});
    fill(image, 8, 9);
    const auto m = open(image, "game.run", "mtxrun", media::Certainty::Size);
    CHECK(fact(m, "loads at and starts at") == "&8000");
    CHECK(part(m, "memory-8000.bin") == Bytes(8, 9));
  }
  SECTION("Orion-128") {
    add(image, "GAME    ");
    add(image, {0x00, 0x01, 0x20, 0x00, 0, 0, 0, 0});
    fill(image, 0x20, 6);
    const auto m = open(image, "game.ord", "ordos", media::Certainty::Size);
    CHECK(fact(m, "name") == "GAME");
    CHECK(part(m, "memory-0100.bin") == Bytes(0x20, 6));
  }
  SECTION("Ohio Scientific") {
    add(image, ".0300/A9\r01\r8D\r.0300G");
    const auto m = open(image, "game.lod", "osilod");
    CHECK(fact(m, "starts at") == "&0300");
    CHECK(part(m, "memory-0300.bin") == Bytes{0xA9, 0x01, 0x8D});
  }
  SECTION("Microbee, which only the name tells") {
    fill(image, 100, 4);
    CHECK(part(open(image, "game.bee", "microbee", media::Certainty::Name), "memory-0900.bin") == image);
    CHECK(part(open(image, "game.mwb", "microbee", media::Certainty::Name), "memory-08C0.bin") == image);
    CHECK(part(open(image, "game.com", "microbee", media::Certainty::Name), "memory-0100.bin") == image);
  }
}

TEST_CASE("Media: a CPC's file shows its AMSDOS header", "[media][program]") {
  Bytes image(128);
  std::ranges::copy(std::string_view("GAME    BIN"), image.begin() + 1);
  image[18] = 2;
  image[22] = 0x40;
  image[24] = image[64] = 0x30;
  image[26] = 0x10;
  image[27] = 0x40;
  int sum = 0;
  for (std::size_t i = 0; i < 67; ++i) {
    sum += image[i];
  }
  image[67] = static_cast<std::uint8_t>(sum);
  image[68] = static_cast<std::uint8_t>(sum >> 8);
  fill(image, 0x30, 8);
  const auto m = open(image, "game.bin", "amsdos");
  CHECK(fact(m, "name") == "GAME.BIN");
  CHECK(fact(m, "type") == "machine code");
  CHECK(fact(m, "starts at") == "&4010");
  CHECK(part(m, "memory-4000.bin") == Bytes(0x30, 8));
}

TEST_CASE("Media: .prg is a Commodore's program or an Atari ST's", "[media][program]") {
  Bytes basic;
  add(basic, {0x01, 0x08, 0x07, 0x08, 10, 0, 0x99, 0, 0x0D, 0x08, 20, 0, 0x80, 0, 0, 0});
  const auto m = open(basic, "game.prg", "prg", media::Certainty::Name);
  CHECK(fact(m, "type") == "BASIC, 2 lines");
  CHECK(fact(m, "loads at") == "&0801");
  CHECK(part(m, "memory-0801.bin") == Bytes(basic.begin() + 2, basic.end()));

  Bytes st(28);
  st[0] = 0x60;
  st[1] = 0x1A;
  st[5] = 4;
  st[9] = 2;
  add(st, {1, 2, 3, 4, 5, 6});
  const auto n = open(st, "game.prg", "stprg");
  CHECK(part(n, "text.bin") == Bytes{1, 2, 3, 4});
  CHECK(part(n, "data.bin") == Bytes{5, 6});
  // a Commodore's, loaded at 1A60h: no lengths that the file has room for, or none at all
  st[5] = 100;
  open(st, "game.prg", "prg", media::Certainty::Name);
  st[5] = 0;
  open(st, "game.prg", "prg", media::Certainty::Name);
}

TEST_CASE("Media: an Amiga's program shows its hunks", "[media][program]") {
  Bytes image;
  const auto longs = [&](std::initializer_list<std::uint32_t> values) {
    for (const auto v : values) {
      add(image, {static_cast<int>(v >> 24), static_cast<int>(v >> 16 & 0xFF), static_cast<int>(v >> 8 & 0xFF),
                  static_cast<int>(v & 0xFF)});
    }
  };
  longs({0x3F3, 0, 2, 0, 1, 1, 0x40000002});
  longs({0x3E9, 1, 0x4E754E75, 0x3EC, 1, 1, 0, 0, 0x3F2});
  longs({0x3EB, 0x40000002, 0x3F2});
  const auto m = open(image, "game.exe", "hunk");
  CHECK(m.problem.empty());
  CHECK(fact(m, "hunks") == "2");
  CHECK(part(m, "hunk-00-code.bin") == Bytes{0x4E, 0x75, 0x4E, 0x75});
  REQUIRE(m.volumes[0].files->list().size() == 2);
  CHECK(m.volumes[0].files->list()[1].kind == "8 bytes of empty memory, chip memory");
  image.resize(40);
  CHECK_FALSE(open(image, "game.exe", "hunk").problem.empty());
}

TEST_CASE("Media: a text is an Apple 1's when it is addresses and bytes, else a Z88's", "[media][program]") {
  Bytes image;
  add(image, "0300: A9 2A 8D 00 04 4C 1F FF\n0308: 01\n300R\n");
  const auto text = open(image, "a.txt", "apple1hex");
  CHECK(fact(text, "starts at") == "&0300");
  CHECK(part(text, "memory-0300.bin") == Bytes{0xA9, 0x2A, 0x8D, 0x00, 0x04, 0x4C, 0x1F, 0xFF, 0x01});

  image.clear();
  add(image, "Dear Bea: a bad cafe, 3 days ago.\n");
  open(image, "a.txt", "z88file", media::Certainty::Name);

  image.clear();
  add(image, "LOAD:");
  add(image, {0x02, 0x80});
  add(image, "DATA:");
  add(image, {1, 2, 3});
  CHECK(part(open(image, "a.snp", "apple1snp"), "memory-0280.bin") == Bytes{1, 2, 3});
}

TEST_CASE("Media: a BK's program and a NewBrain's tape are known by their first bytes", "[media][program]") {
  const auto format_of = [](const Bytes& image, const std::string& name) {
    const auto m = media::open_medium(image, name);
    return m.format() != nullptr ? std::string(m.format()->id) : std::string();
  };
  // the address 1000 (octal), the length, and that many bytes
  Bytes program = {0x00, 0x02, 0x10, 0x00};
  program.resize(4 + 16);
  CHECK(format_of(program, "game.bin") == "bkbin");
  program[2] = 0x20;
  CHECK(format_of(program, "game.bin") != "bkbin");
  // a block of the name "hi", with its sum
  constexpr int kSum = 0x3B + 2 + 'h' + 'i' + 0x81;
  Bytes tape = {0, 2, 0, 'h', 'i', 0x81, kSum & 0xFF, kSum >> 8};
  tape.resize(tape.size() + 9);
  CHECK(format_of(tape, "game.bas") == "newbraintape");
  // a Basic Master's S-records and a JR-100's program
  const std::string_view records = "S107100001020304DE\r\n";
  CHECK(format_of(Bytes(records.begin(), records.end()), "game.s") == "bmjrsrec");
  Bytes prg = {'P', 'R', 'O', 'G', 1, 0, 0, 0, 0, 0, 0, 0, 0, 3, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 0x39};
  CHECK(format_of(prg, "game.prg") == "jr100prg");
  // a HomeLab's tape, with its sum, and an Orao's
  CHECK(format_of(Bytes{0, 0xA5, 'A', 0, 0x16, 0x40, 1, 0, 7, 7, 0}, "game.htp") == "htp");
  Bytes orao(400, 0xFF);
  orao[0] = 0x4F;
  CHECK(format_of(orao, "game.tap") == "oraotap");
}

} // namespace vitrine
