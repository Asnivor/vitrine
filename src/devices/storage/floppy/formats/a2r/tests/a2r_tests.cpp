// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/formats/a2r/a2r.h"

#include <catch2/catch_test_macros.hpp>

#include <string_view>

namespace vitrine::devices {
namespace {

struct Builder {
  std::vector<std::uint8_t> bytes;

  void text(std::string_view letters) { bytes.insert(bytes.end(), letters.begin(), letters.end()); }
  void number(std::uint32_t value, int count) {
    for (int i = 0; i < count; ++i) {
      bytes.push_back(static_cast<std::uint8_t>(value >> (8 * i)));
    }
  }
  void chunk(std::string_view tag, const Builder& data) {
    text(tag);
    number(static_cast<std::uint32_t>(data.bytes.size()), 4);
    bytes.insert(bytes.end(), data.bytes.begin(), data.bytes.end());
  }
};

Builder start(char version) {
  Builder file;
  file.text("A2R");
  file.bytes.push_back(static_cast<std::uint8_t>(version));
  file.number(0x0a0d0aff, 4);
  Builder info;
  info.number(1, 1);
  info.text("Vitrine                         ");
  info.number(A2rImage::kDriveApple35, 1);
  info.number(1, 1);
  info.number(0, 1);
  file.chunk("INFO", info);
  return file;
}

} // namespace

TEST_CASE("A2R: version 2's captures", "[a2r]") {
  Builder file = start('2');
  Builder stream;
  stream.number(5, 1);
  stream.number(3, 1);
  stream.number(4, 4);
  stream.number(1000, 4);
  stream.number(0x20ff1020, 4);
  stream.number(0xff, 1);
  file.chunk("STRM", stream);
  file.chunk("META", {});
  const A2rImage image = parse_a2r(file.bytes);
  CHECK(image.drive == A2rImage::kDriveApple35);
  CHECK(image.write_protected);
  REQUIRE(image.captures.size() == 1);
  const A2rCapture& capture = image.captures[0];
  CHECK(capture.location == 5);
  CHECK(capture.kind == A2rCapture::Kind::kExtended);
  CHECK(capture.tick_picoseconds == 125000);
  CHECK(capture.loop_ticks == 1000);
  REQUIRE(capture.flux.size() == 4);
  CHECK(capture.flux[2] == 0xff);
}

TEST_CASE("A2R: version 3's captures and solved tracks", "[a2r]") {
  Builder file = start('3');
  Builder raw;
  raw.number(1, 1);
  raw.number(62500, 4);
  raw.number(0, 4);
  raw.number(0, 4);
  raw.number(0, 3);
  raw.text("C");
  raw.number(1, 1);
  raw.number(159, 2);
  raw.number(2, 1);
  raw.number(2000, 4);
  raw.number(4000, 4);
  raw.number(2, 4);
  raw.number(0x4040, 2);
  raw.text("X");
  file.chunk("RWCP", raw);
  Builder solved;
  solved.number(2, 1);
  solved.number(62500, 4);
  solved.number(0, 4);
  solved.number(0, 4);
  solved.number(0, 3);
  solved.text("T");
  solved.number(7, 2);
  solved.number(0, 4);
  solved.number(0, 4);
  solved.number(0, 1);
  solved.number(1, 4);
  solved.number(0x40, 1);
  solved.text("X");
  file.chunk("SLVD", solved);
  const A2rImage image = parse_a2r(file.bytes);
  REQUIRE(image.captures.size() == 2);
  CHECK(image.captures[0].location == 159);
  CHECK(image.captures[0].loop_ticks == 2000);
  CHECK(image.captures[0].tick_picoseconds == 62500);
  CHECK(image.captures[1].kind == A2rCapture::Kind::kSolved);
  CHECK(image.captures[1].location == 7);
  CHECK(image.captures[1].flux.size() == 1);
}

TEST_CASE("A2R: a damaged image is refused", "[a2r]") {
  CHECK_FALSE(is_a2r(std::vector<std::uint8_t>(100)));
  CHECK_THROWS_AS(parse_a2r(std::vector<std::uint8_t>(100)), A2rError);
  Builder file = start('2');
  Builder stream;
  stream.number(5, 1);
  stream.number(1, 1);
  stream.number(400, 4); // more than there is
  stream.number(1000, 4);
  file.chunk("STRM", stream);
  CHECK_THROWS_AS(parse_a2r(file.bytes), A2rError);
}

TEST_CASE("A2R: a chunk that lies about its size is refused", "[a2r]") {
  Builder file = start('2');
  file.text("META");
  file.number(0xFFFFFFFFu, 4);
  file.text("x");
  CHECK_THROWS_AS(parse_a2r(file.bytes), A2rError);
}

} // namespace vitrine::devices
