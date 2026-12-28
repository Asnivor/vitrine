// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/tape/formats/spc1000_tape/spc1000_tape.h"

#include "devices/storage/tape/formats/tape_formats.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

using namespace vitrine;

namespace {

constexpr std::size_t kSize = 300;

std::vector<std::uint8_t> program() {
  std::vector<std::uint8_t> image(128 + kSize);
  image[0] = devices::Spc1000TapeFile::kBasic;
  const std::string_view name = "HELLO";
  std::copy(name.begin(), name.end(), image.begin() + 1);
  image[0x12] = kSize & 0xFF;
  image[0x13] = kSize >> 8;
  image[0x14] = 0xDD;
  image[0x15] = 0x7C;
  for (std::size_t index = 0; index < kSize; ++index) {
    image[128 + index] = static_cast<std::uint8_t>(index * 7);
  }
  return image;
}

} // namespace

TEST_CASE("SPC-1000 tapes: a program goes onto tape and comes back", "[tape][spc1000]") {
  const auto image = program();
  const auto bits = devices::spc1000_tape_bits(image);
  std::vector<std::uint8_t> text;
  for (const std::uint8_t bit : bits) {
    text.push_back(static_cast<std::uint8_t>('0' + bit));
  }
  const std::string_view mark = "SPC-1000.CASfmt ";
  std::vector<std::uint8_t> packed(mark.begin(), mark.end());
  for (std::size_t at = 0; at < bits.size(); at += 8) {
    unsigned value = 0;
    for (std::size_t bit = 0; bit < 8; ++bit) {
      value = (value << 1) | (at + bit < bits.size() ? bits[at + bit] : 0u);
    }
    packed.push_back(static_cast<std::uint8_t>(value));
  }
  CHECK(devices::spc1000_tape_form(image) == devices::Spc1000TapeForm::Program);
  CHECK(devices::spc1000_tape_form(text) == devices::Spc1000TapeForm::Text);
  CHECK(devices::spc1000_tape_form(packed) == devices::Spc1000TapeForm::Packed);

  for (const auto& form : {image, text, packed}) {
    const auto files = devices::spc1000_tape_files(devices::spc1000_tape_bits(form));
    REQUIRE(files.size() == 1);
    CHECK(files[0].name == "HELLO");
    CHECK(files[0].type == devices::Spc1000TapeFile::kBasic);
    CHECK(files[0].load == 0x7CDD);
    CHECK(files[0].sum_right);
    CHECK(files[0].data == std::vector<std::uint8_t>(image.begin() + 128, image.end()));
    const auto blocks = devices::read_spc1000_tape(form);
    REQUIRE(blocks.size() == 2);
    CHECK(blocks[0].info[0].second == "Heading: HELLO");
    CHECK(blocks[1].info[0].second == "Data");
  }

  // a zero is a short wave and a one a long one, low first
  const auto blocks = devices::read_spc1000_tape(image);
  CHECK(blocks[0].periods[0] + blocks[0].periods[1] == 1628);
  CHECK(blocks[0].levels[0] == 0);
  CHECK(blocks[0].periods[2 * 22000] + blocks[0].periods[2 * 22000 + 1] == 3102);
}

TEST_CASE("SPC-1000 tapes: damaged files", "[tape][spc1000]") {
  auto image = program();
  auto bits = devices::spc1000_tape_bits(image);
  bits[bits.size() - 5600] ^= 1; // in the data's first copy
  bits.resize(bits.size() - 5000);
  const auto files = devices::spc1000_tape_files(bits);
  REQUIRE(files.size() == 1);
  CHECK_FALSE(files[0].data.empty());

  image.resize(200);
  CHECK(devices::spc1000_tape_form(image) == devices::Spc1000TapeForm::None);
  CHECK_THROWS_AS(devices::spc1000_tape_bits(image), devices::TapeFormatError);
}

TEST_CASE("SPC-1000 program headings expose their load and start addresses", "[tape][spc1000]") {
  auto image = program();
  image[0x16] = 0x34;
  image[0x17] = 0x12;

  const auto files = devices::spc1000_tape_files(devices::spc1000_tape_bits(image));
  REQUIRE(files.size() == 1);
  CHECK(files[0].name == "HELLO");
  CHECK(files[0].type == devices::Spc1000TapeFile::kBasic);
  CHECK(files[0].size == kSize);
  CHECK(files[0].load == 0x7CDD);
  CHECK(files[0].start == 0x1234);
  CHECK(files[0].sum_right);
  REQUIRE(files[0].data.size() == kSize);
  CHECK(files[0].data.back() == static_cast<std::uint8_t>((kSize - 1) * 7));
}

TEST_CASE("SPC-1000 text with a bad tail still yields the file records before it", "[tape][spc1000]") {
  auto bits = devices::spc1000_tape_bits(program());
  // 22000 tone zeros, 40 one marks, 40 zero marks, one start, 130 nine-bit fields,
  // and the heading copy's stop one end after 23252 bits.
  bits.resize(std::min<std::size_t>(bits.size(), 23'252));
  const auto files = devices::spc1000_tape_files(bits);
  REQUIRE(files.size() == 1);
  CHECK(files[0].name == "HELLO");
  CHECK(files[0].data.empty());
  CHECK(files[0].sum_right);
}
