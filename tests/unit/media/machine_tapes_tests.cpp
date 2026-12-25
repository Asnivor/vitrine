// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/tape/formats/ondra_tap/ondra_tap.h"
#include "media/filesystems/filing_system.h"
#include "media/medium/medium.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine {
namespace {

using Bytes = std::vector<std::uint8_t>;

void text(Bytes& to, std::string_view s, std::size_t width = 0, char fill = ' ') {
  std::string padded(s);
  padded.resize(std::max(width, s.size()), fill);
  to.insert(to.end(), padded.begin(), padded.end());
}

void word(Bytes& to, unsigned v) {
  to.push_back(static_cast<std::uint8_t>(v));
  to.push_back(static_cast<std::uint8_t>(v >> 8));
}

void zeros(Bytes& to, std::size_t count) { to.insert(to.end(), count, 0); }

Bytes numbers(std::size_t count) {
  Bytes b;
  for (std::size_t i = 0; i < count; ++i) {
    b.push_back(static_cast<std::uint8_t>(i * 37 + 5));
  }
  return b;
}

void add(Bytes& to, const Bytes& more) { to.insert(to.end(), more.begin(), more.end()); }

// The only file of a tape: its name, kind and bytes.
struct Found {
  std::string format, name, kind;
  Bytes bytes;
  std::string problem;
};

std::vector<Found> files_of(const Bytes& image, const std::string& name) {
  const auto medium = media::open_medium(image, name);
  std::vector<Found> all;
  for (const auto& volume : medium.volumes) {
    if (volume.files == nullptr) {
      continue;
    }
    for (const auto& entry : volume.files->list()) {
      auto data = volume.files->read(entry);
      all.push_back({std::string(medium.format()->id), entry.name, entry.kind, std::move(data.bytes), data.problem});
    }
  }
  return all;
}

void check_one(const Bytes& image, const std::string& file, const std::string& format, const std::string& name,
               const Bytes& bytes) {
  const auto found = files_of(image, file);
  REQUIRE(found.size() == 1);
  CHECK(found[0].format == format);
  CHECK(found[0].name == name);
  CHECK(found[0].bytes == bytes);
  CHECK(found[0].problem.empty());
}

} // namespace

TEST_CASE("Media: a T64 whose end address is wrong gives its whole program", "[media][tape]") {
  Bytes t;
  text(t, "C64S tape image file", 32, '\0');
  word(t, 0x0100);
  word(t, 30);
  word(t, 1);
  zeros(t, 2);
  text(t, "VITRINE", 24);
  t.push_back(1);
  t.push_back(0x82);
  word(t, 0x0801);
  word(t, 0xC3C6); // the end so many of these files have
  zeros(t, 2);
  word(t, 96);
  zeros(t, 6);
  text(t, "HELLO", 16);
  REQUIRE(t.size() == 96);
  add(t, numbers(500));
  Bytes expected{0x01, 0x08};
  add(expected, numbers(500));
  check_one(t, "a.t64", "t64", "HELLO", expected);
}

TEST_CASE("Media: a P00 gives its program under its own name", "[media][tape]") {
  Bytes t;
  text(t, std::string_view("C64File\0", 8));
  text(t, "LONG NAME", 17, '\0');
  t.push_back(0);
  Bytes program{0x01, 0x08};
  add(program, numbers(80));
  add(t, program);
  check_one(t, "a.p00", "p00", "LONG NAME", program);
}

TEST_CASE("Media: a KC 85 program gives the bytes its heading says", "[media][tape]") {
  Bytes t;
  text(t, "DEMO    COM");
  zeros(t, 5);
  t.push_back(3);
  word(t, 0x0300);
  word(t, 0x0300 + 200);
  word(t, 0x0310);
  zeros(t, 128 - t.size());
  add(t, numbers(200));
  zeros(t, 56);
  check_one(t, "a.kcc", "kcc", "DEMO.COM", numbers(200));
}

TEST_CASE("Media: a Thomson tape's blocks are joined, and a wrong sum is said", "[media][tape]") {
  Bytes t(16, 0x01);
  const auto block = [&](std::uint8_t type, const Bytes& body) {
    t.insert(t.end(), 16, 0x01);
    t.push_back(0x3C);
    t.push_back(0x5A);
    t.push_back(type);
    t.push_back(static_cast<std::uint8_t>(body.size() + 2));
    add(t, body);
    std::uint8_t sum = 0;
    for (const auto b : body) {
      sum = static_cast<std::uint8_t>(sum - b);
    }
    t.push_back(sum);
  };
  Bytes heading;
  text(heading, "JEU     BIN");
  heading.push_back(2);
  zeros(heading, 2);
  const auto all = numbers(300);
  block(0, heading);
  block(1, Bytes(all.begin(), all.begin() + 200));
  const auto last = t.size() + 20;
  block(1, Bytes(all.begin() + 200, all.end()));
  block(0xFF, {});
  check_one(t, "a.k7", "k7", "JEU.BIN", all);
  t[last] ^= 0x40;
  const auto damaged = files_of(t, "a.k7");
  REQUIRE(damaged.size() == 1);
  CHECK(damaged[0].problem == "a block's sum is wrong");
}

TEST_CASE("Media: a Sharp MZT gives each of its files", "[media][tape]") {
  Bytes t;
  for (const std::string name : {"FIRST", "SECOND"}) {
    const auto start = t.size();
    t.push_back(1);
    text(t, name + "\r", 17, '\r');
    word(t, 90);
    word(t, 0x1200);
    word(t, 0x1200);
    zeros(t, start + 128 - t.size());
    add(t, numbers(90));
  }
  const auto found = files_of(t, "a.mzt");
  REQUIRE(found.size() == 2);
  CHECK(found[0].name == "FIRST");
  CHECK(found[1].name == "SECOND");
  CHECK(found[1].bytes == numbers(90));
  CHECK(found[0].kind == "code &1200");
}

TEST_CASE("Media: a Radio-86RK program's addresses may have either byte first", "[media][tape]") {
  for (const bool low_first : {false, true}) {
    Bytes t;
    for (const unsigned address : {0x0100u, 0x0163u}) {
      t.push_back(static_cast<std::uint8_t>(low_first ? address : address >> 8));
      t.push_back(static_cast<std::uint8_t>(low_first ? address >> 8 : address));
    }
    add(t, numbers(100));
    word(t, 0);
    check_one(t, low_first ? "a.rks" : "a.rk", "rk", "program", numbers(100));
    if (!low_first) {
      t.insert(t.begin(), 0xE6); // the end of the leader, which the UT-88's files keep
      check_one(t, "a.pki", "rk", "program", numbers(100));
    }
  }
}

TEST_CASE("Media: a ZX81 program ends where its variables say", "[media][tape]") {
  Bytes program(300, 0x1B);
  program[11] = static_cast<std::uint8_t>(0x4009 + 300);
  program[12] = static_cast<std::uint8_t>((0x4009 + 300) >> 8);
  check_one(program, "a.p", "zx81p", "program", program);
  Bytes named{0x2E, 0x2F, 0xB0}; // I, J, and K with the bit that ends a name
  add(named, program);
  check_one(named, "a.p81", "zx81n", "IJK", program);
}

TEST_CASE("Media: PC-6001 machine code in hexadecimal lines", "[media][tape]") {
  Bytes t(6, 0x9C);
  text(t, "\r\n:04F89F00010203FA65\r\n:02F8A3000506 58\r\n:0000000000000000\x1A");
  const auto rest = numbers(40);
  add(t, rest);
  const auto files = files_of(t, "a.cas");
  REQUIRE(files.size() == 2);
  CHECK(files[0].format == "p6");
  CHECK(files[0].kind == "code &F89F");
  CHECK(files[0].bytes == Bytes{1, 2, 3, 0xFA});
  CHECK(files[0].problem == "a line of it is damaged"); // the second, with a space in it
  CHECK(files[1].bytes == rest);
}

TEST_CASE("Media: a Sharp tape whose name fills its place, and one with zeros after it", "[media][tape]") {
  for (const std::size_t padding : {0u, 48u}) {
    Bytes t{1};
    text(t, "BOMBER", 17);
    word(t, 100);
    word(t, 0x1200);
    word(t, 0x1300);
    zeros(t, 104);
    add(t, numbers(100));
    zeros(t, padding);
    const auto files = files_of(t, "a.mzt");
    REQUIRE(files.size() == 1);
    CHECK(files[0].name == "BOMBER");
    CHECK(files[0].bytes == numbers(100));
  }
}

TEST_CASE("Media: a Sanyo PHC-25 tape, whose last FF isn't on it", "[media][tape]") {
  Bytes image(10, 0xA5);
  text(image, "GAME", 6);
  const auto program = numbers(40);
  add(image, program);
  image.push_back(0xFF);
  check_one(image, "x.phc", "phc", "GAME", program);
}

TEST_CASE("Media: a PMD 85's tape gives its programs' names, kinds and bytes", "[media][tape]") {
  Bytes t;
  const auto heading = [&](std::uint8_t number, char type, unsigned start, unsigned length, std::string_view name) {
    t.insert(t.end(), 16, 0xFF);
    zeros(t, 16);
    t.insert(t.end(), 16, 0x55);
    t.push_back(number);
    t.push_back(static_cast<std::uint8_t>(type));
    word(t, start);
    word(t, length - 1);
    text(t, name, 8);
    t.push_back(0);
  };
  heading(1, '>', 0x2400, 40, "LOADER");
  add(t, numbers(40));
  t.push_back(0);
  heading(2, '?', 0x1000, 100, "GAME");
  add(t, numbers(100));
  t.push_back(0);
  const auto files = files_of(t, "a.pmd");
  REQUIRE(files.size() == 2);
  CHECK(files[0].name == "LOADER");
  CHECK(files[0].kind == "BASIC, number 01");
  CHECK(files[0].bytes == numbers(40));
  CHECK(files[1].name == "GAME");
  CHECK(files[1].kind == "code &1000, number 02");
  CHECK(files[1].bytes == numbers(100));
}

TEST_CASE("Media: an IQ 151's machine code gives its addresses and bytes", "[media][tape]") {
  Bytes t;
  constexpr std::string_view kText = ":02100000AABB89\r:01100400CC1F\r:00100001EF\r";
  t.insert(t.end(), kText.begin(), kText.end());
  const auto files = files_of(t, "a.mon");
  REQUIRE(files.size() == 1);
  CHECK(files[0].name == "program");
  CHECK(files[0].bytes == Bytes{0xAA, 0xBB, 0, 0, 0xCC});
}

TEST_CASE("Media: an Ondra's programs give their addresses and bytes", "[media][tape]") {
  const Bytes program = {1, 0x00, 0x46, 3, 0, 0xAA, 0xBB, 0xCC, 2, 0x01, 0x46};
  auto files = files_of(program, "a.bin");
  REQUIRE(files.size() == 1);
  CHECK(files[0].name == "4600");
  CHECK(files[0].bytes == Bytes{0xAA, 0xBB, 0xCC});
  files = files_of(devices::ondra_tap_of_program(program, "game.bin"), "a.tap");
  REQUIRE(files.size() == 1);
  CHECK(files[0].name == "GAME.K");
  CHECK(files[0].bytes == program);
}

TEST_CASE("Media: an A 5105's program is one file", "[media][tape]") {
  // 10 END, then the end
  const Bytes program = {0xFF, 0x07, 0x80, 0x0A, 0x00, 0x81, 0x00, 0x00, 0x00};
  const auto files = files_of(program, "game.bas");
  REQUIRE(files.size() == 1);
  CHECK(files[0].format == "a5105bas");
  CHECK(files[0].bytes == program);
}

TEST_CASE("Media: a Basic Master's tape gives its files, put together from their records", "[media][tape]") {
  const auto record = [](Bytes& t, bool more, std::uint8_t number, unsigned address, const Bytes& data) {
    const auto sum = [](const Bytes& of) {
      int all = 0;
      for (const auto b : of) {
        all += b;
      }
      return static_cast<std::uint8_t>(-all & 0xFF);
    };
    Bytes header = {static_cast<std::uint8_t>(more ? 1 : 0), 1};
    text(header, "GAME", 6);
    text(header, ".B");
    header.push_back(number);
    header.push_back(static_cast<std::uint8_t>(data.size() & 0xFF));
    header.push_back(static_cast<std::uint8_t>(address >> 8));
    header.push_back(static_cast<std::uint8_t>(address));
    t.insert(t.end(), 65, 0xFF);
    t.push_back(1);
    add(t, header);
    t.push_back(sum(header));
    add(t, data);
    t.push_back(sum(data));
  };
  const auto all = numbers(300);
  Bytes t;
  record(t, true, 1, 0x1000, {all.begin(), all.begin() + 256});
  record(t, true, 2, 0x1100, {all.begin() + 256, all.end()});
  record(t, false, 3, 0x1010, {0});
  auto files = files_of(t, "a.bin");
  REQUIRE(files.size() == 1);
  CHECK(files[0].format == "bmjrtape");
  CHECK(files[0].name == "GAME");
  CHECK(files[0].kind == "code &1000, entry &1010");
  CHECK(files[0].bytes == all);
  CHECK(files[0].problem.empty());
  t[100] ^= 1; // in the first record's data
  files = files_of(t, "a.bin");
  REQUIRE(files.size() == 1);
  CHECK(files[0].problem == "a record's sum is wrong");
}

TEST_CASE("Media: a JR-200's tape gives its files, put together from their blocks", "[media][tape]") {
  const auto block = [](Bytes& t, std::uint8_t number, unsigned address, const Bytes& data) {
    Bytes b = {0x02, 0x2A, number, static_cast<std::uint8_t>(data.size() & 0xFF),
               static_cast<std::uint8_t>(address >> 8), static_cast<std::uint8_t>(address & 0xFF)};
    b.insert(b.end(), data.begin(), data.end());
    int sum = 0;
    for (const auto value : b) {
      sum += value;
    }
    b.push_back(static_cast<std::uint8_t>(sum));
    t.insert(t.end(), b.begin(), b.end());
  };
  Bytes header(26, 0xFF);
  std::fill_n(header.begin(), 18, std::uint8_t{0});
  std::copy_n("GAME", 4, header.begin());
  header[16] = 1;
  const auto all = numbers(300);
  Bytes t;
  block(t, 0, 0xFFFF, header);
  block(t, 1, 0x0900, {all.begin(), all.begin() + 256});
  block(t, 2, 0x0A00, {all.begin() + 256, all.end()});
  add(t, {0x02, 0x2A, 0xFF, 0xFF, 0x0A, 0x2C});
  const auto files = files_of(t, "a.cjr");
  REQUIRE(files.size() == 1);
  CHECK(files[0].format == "cjr");
  CHECK(files[0].name == "GAME");
  CHECK(files[0].kind.starts_with("code &0900"));
  CHECK(files[0].bytes == all);
  CHECK(files[0].problem.empty());
}

TEST_CASE("Media: S-records give their bytes and where they start", "[media][tape]") {
  Bytes t;
  text(t, "S1051000010 2E7\r\nS9031001EB\r\n");
  std::erase(t, static_cast<std::uint8_t>(' '));
  const auto files = files_of(t, "a.s");
  REQUIRE(files.size() == 1);
  CHECK(files[0].kind == "code &1000, entry &1001");
  CHECK(files[0].bytes == Bytes{1, 2});
}

TEST_CASE("Media: a Basic Master Level 3's tape gives its files without their framing", "[media][tape]") {
  const auto record = [](Bytes& t, std::uint8_t type, const Bytes& data) {
    int sum = type + static_cast<int>(data.size());
    for (const auto b : data) {
      sum += b;
    }
    t.insert(t.end(), 90, 0xFF);
    add(t, {0x01, 0x3C, type, static_cast<std::uint8_t>(data.size())});
    add(t, data);
    t.push_back(static_cast<std::uint8_t>(sum));
    zeros(t, 3);
  };
  Bytes heading;
  text(heading, "MAZY", 8);
  heading.push_back(2);
  zeros(heading, 11);
  Bytes body = {0, 0, 200, 0x30, 0x00};
  add(body, numbers(200));
  add(body, {0xFF, 0, 0, 0x30, 0x10});
  Bytes t;
  record(t, 0, heading);
  record(t, 1, body);
  record(t, 0xFF, {});
  auto files = files_of(t, "a.l3");
  REQUIRE(files.size() == 1);
  CHECK(files[0].name == "MAZY");
  CHECK(files[0].kind == "code &3000, entry &3010");
  CHECK(files[0].bytes == numbers(200));
  CHECK(files[0].problem.empty());
  t.resize(t.size() - 60);
  files = files_of(t, "a.l3");
  REQUIRE(files.size() == 1);
  CHECK(files[0].problem == "its last record is missing");
}

TEST_CASE("Media: a small machine's tape cut anywhere is never read past its end", "[media][tape]") {
  for (const std::string_view format : {"t64", "p00", "kcc", "kctap", "sss", "k7",  "mzf",   "ptp",   "pri",   "gtp",
                                        "cmt", "t88", "p6",  "rk",    "rko", "mtx", "zx81p", "zx81n", "zx80o", "lvt",
                                        "phc", "pmdtape", "jr100prg", "bmjrtape", "bmjrsrec", "l3", "cjr", "iq151hex",
                                        "ondratap", "ondrabin", "a5105bas", "htp", "oraotap", "ct2"}) {
    for (const int fill : {0x00, 0x01, 0x10, 0x3A, 0x80, 0xD1, 0xD3, 0xFF}) {
      for (std::size_t size = 0; size < 200; ++size) {
        const Bytes image(size, static_cast<std::uint8_t>(fill));
        CHECK_NOTHROW(media::open_tape(format, image));
      }
    }
  }
}

} // namespace vitrine
