// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "emu/state_archive.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <array>
#include <cstdint>
#include <string>
#include <vector>

using vitrine::emu::StateArchive;
using vitrine::emu::StateError;
using Catch::Matchers::ContainsSubstring;

namespace {

enum class Colour : std::uint8_t { Red = 1, Green = 2 };

struct Sample {
  std::uint8_t u8 = 0;
  std::int16_t i16 = 0;
  std::uint32_t u32 = 0;
  std::int64_t i64 = 0;
  bool flag = false;
  Colour colour = Colour::Red;
  std::string text;
  std::array<std::uint16_t, 3> words{};
  std::vector<std::uint8_t> bytes;

  void sync(StateArchive& ar) {
    ar.section("sample", 1, [&] {
      ar.sync("u8", u8);
      ar.sync("i16", i16);
      ar.sync("u32", u32);
      ar.sync("i64", i64);
      ar.sync("flag", flag);
      ar.sync("colour", colour);
      ar.sync("text", text);
      ar.sync_array("words", std::span(words));
      ar.section("inner", 2, [&] { ar.sync_vector("bytes", bytes); });
    });
  }

  friend bool operator==(const Sample&, const Sample&) = default;
};

Sample populated() {
  Sample s;
  s.u8 = 0xAB;
  s.i16 = -1234;
  s.u32 = 0xDEADBEEF;
  s.i64 = -9'000'000'000'000;
  s.flag = true;
  s.colour = Colour::Green;
  s.text = "hello";
  s.words = {1, 0xFFFF, 42};
  s.bytes = {9, 8, 7, 6};
  return s;
}

std::vector<std::byte> save(Sample s) {
  std::vector<std::byte> out;
  auto ar = StateArchive::writer(out);
  s.sync(ar);
  return out;
}

} // namespace

TEST_CASE("StateArchive round-trips every supported type", "[emu][state]") {
  const Sample original = populated();
  const auto bytes = save(original);

  Sample loaded;
  auto ar = StateArchive::reader(bytes);
  loaded.sync(ar);
  ar.finish();
  CHECK(loaded == original);
}

TEST_CASE("StateArchive binary layout is little-endian and sectioned", "[emu][state]") {
  std::vector<std::byte> out;
  auto ar = StateArchive::writer(out);
  std::uint16_t v = 0x1234;
  ar.section("ab", 7, [&] { ar.sync("v", v); });

  const std::vector<std::byte> expected = {
      std::byte{2},    std::byte{'a'},  std::byte{'b'},                                  // tag
      std::byte{7},    std::byte{0},                                                    // version
      std::byte{2},    std::byte{0},    std::byte{0},    std::byte{0},                  // payload length
      std::byte{0x34}, std::byte{0x12},                                                 // payload
  };
  CHECK(out == expected);
}

TEST_CASE("StateArchive arrays are little-endian", "[emu][state]") {
  std::vector<std::byte> bytes;
  std::array<std::uint16_t, 2> words{0x1234, 0xABCD};
  std::array<std::int32_t, 1> longs{-2};
  auto out = StateArchive::writer(bytes);
  out.sync_array("words", std::span(words));
  out.sync_array("longs", std::span(longs));
  const std::vector<unsigned> expected{2, 0, 0, 0, 0x34, 0x12, 0xCD, 0xAB, 1, 0, 0, 0, 0xFE, 0xFF, 0xFF, 0xFF};
  REQUIRE(bytes.size() == expected.size());
  for (std::size_t i = 0; i < expected.size(); ++i) {
    CHECK(std::to_integer<unsigned>(bytes[i]) == expected[i]);
  }
}

TEST_CASE("StateArchive rejects a different section tag", "[emu][state]") {
  std::vector<std::byte> out;
  auto w = StateArchive::writer(out);
  int x = 1;
  w.section("alpha", 1, [&] { w.sync("x", x); });

  auto r = StateArchive::reader(out);
  CHECK_THROWS_WITH(r.section("beta", 1, [&] { r.sync("x", x); }), ContainsSubstring("expected section 'beta'"));
}

TEST_CASE("StateArchive rejects a section newer than the code", "[emu][state]") {
  std::vector<std::byte> out;
  auto w = StateArchive::writer(out);
  int x = 1;
  w.section("s", 3, [&] { w.sync("x", x); });

  auto r = StateArchive::reader(out);
  CHECK_THROWS_WITH(r.section("s", 2, [&] { r.sync("x", x); }), ContainsSubstring("newer than this build"));
}

TEST_CASE("StateArchive exposes the stored section version for migration", "[emu][state]") {
  std::vector<std::byte> out;
  auto w = StateArchive::writer(out);
  int x = 5;
  w.section("s", 1, [&] { w.sync("x", x); });

  auto r = StateArchive::reader(out);
  std::uint16_t seen = 0;
  int y = 0;
  r.section("s", 2, [&] {
    seen = r.section_version();
    r.sync("x", y);
  });
  CHECK(seen == 1);
  CHECK(y == 5);
}

TEST_CASE("StateArchive detects truncated, overrun and leftover data", "[emu][state]") {
  auto bytes = save(populated());

  SECTION("truncated") {
    bytes.resize(bytes.size() - 3);
    Sample s;
    auto r = StateArchive::reader(bytes);
    CHECK_THROWS_AS(s.sync(r), StateError);
  }
  SECTION("a field read past its section") {
    std::vector<std::byte> out;
    auto w = StateArchive::writer(out);
    std::uint8_t small = 1;
    w.section("s", 1, [&] { w.sync("small", small); });
    w.section("t", 1, [] {});

    auto r = StateArchive::reader(out);
    std::uint32_t big = 0;
    CHECK_THROWS_WITH(r.section("s", 1, [&] { r.sync("big", big); }), ContainsSubstring("past the end of the section"));
  }
  SECTION("unread data in a section") {
    std::vector<std::byte> out;
    auto w = StateArchive::writer(out);
    std::uint32_t a = 1;
    std::uint32_t b = 2;
    w.section("s", 1, [&] {
      w.sync("a", a);
      w.sync("b", b);
    });
    auto r = StateArchive::reader(out);
    CHECK_THROWS_WITH(r.section("s", 1, [&] { r.sync("a", a); }), ContainsSubstring("unread bytes"));
  }
  SECTION("trailing data") {
    bytes.push_back(std::byte{0});
    Sample s;
    auto r = StateArchive::reader(bytes);
    s.sync(r);
    CHECK_THROWS_AS(r.finish(), StateError);
  }
}

TEST_CASE("StateArchive rejects a fixed array of the wrong length", "[emu][state]") {
  std::vector<std::byte> out;
  auto w = StateArchive::writer(out);
  std::array<std::uint8_t, 4> four{};
  w.sync_array("a", std::span(four));

  auto r = StateArchive::reader(out);
  std::array<std::uint8_t, 5> five{};
  CHECK_THROWS_WITH(r.sync_array("a", std::span(five)), ContainsSubstring("array length 4"));
}

TEST_CASE("StateArchive error messages name the field path", "[emu][state]") {
  std::vector<std::byte> out;
  auto w = StateArchive::writer(out);
  w.section("outer", 1, [&] { w.section("inner", 1, [] {}); });

  auto r = StateArchive::reader(out);
  std::uint8_t v = 0;
  CHECK_THROWS_WITH(r.section("outer", 1, [&] { r.section("inner", 1, [&] { r.sync("field", v); }); }),
                    ContainsSubstring("outer/inner/field"));
}

TEST_CASE("StateArchive text mode writes a readable dump", "[emu][state]") {
  std::string text;
  auto ar = StateArchive::text(text);
  Sample s = populated();
  s.sync(ar);

  CHECK_THAT(text, ContainsSubstring("[sample v1]\n"));
  CHECK_THAT(text, ContainsSubstring("  i16 -1234\n"));
  CHECK_THAT(text, ContainsSubstring("  flag true\n"));
  CHECK_THAT(text, ContainsSubstring("  colour 2\n"));
  CHECK_THAT(text, ContainsSubstring("  text \"hello\"\n"));
  CHECK_THAT(text, ContainsSubstring("    bytes 9 8 7 6\n"));
  CHECK_THAT(text, ContainsSubstring("[/sample]\n"));
}
