// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/tape/formats/spc1000_tape/spc1000_tape.h"
#include "devices/storage/tape/formats/tape_formats.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <exception>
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

TEST_CASE("SPC-1000: every short program prefix gives a bounded result", "[tape][spc1000][damage]") {
  const auto image = program();
  for (std::size_t length = 0; length <= 300; ++length) {
    const std::vector<std::uint8_t> cut(image.begin(), image.begin() + length);
    try {
      const auto form = devices::spc1000_tape_form(cut);
      if (form == devices::Spc1000TapeForm::None) {
        CHECK_THROWS_AS(devices::spc1000_tape_bits(cut), devices::TapeFormatError);
      } else {
        const auto bits = devices::spc1000_tape_bits(cut);
        const auto files = devices::spc1000_tape_files(bits);
        for (const auto& file : files) {
          CHECK(file.data.size() <= kSize);
        }
        CHECK(bits.size() < 1'000'000);
      }
    } catch (const devices::TapeFormatError&) {
    } catch (const std::exception& error) {
      FAIL("SPC-1000 short prefix threw std::exception: " << error.what());
    } catch (...) {
      FAIL("SPC-1000 short prefix threw an unexpected exception");
    }
  }
}

TEST_CASE("SPC-1000: zero and maximum program sizes are safe", "[tape][spc1000][damage]") {
  for (const std::uint16_t size : {std::uint16_t{0}, std::uint16_t{0xFFFF}}) {
    auto image = program();
    image[0x12] = static_cast<std::uint8_t>(size);
    image[0x13] = static_cast<std::uint8_t>(size >> 8);
    if (size == 0) {
      CHECK(devices::spc1000_tape_form(image) == devices::Spc1000TapeForm::None);
      CHECK_THROWS_AS(devices::spc1000_tape_bits(image), devices::TapeFormatError);
    } else {
      CHECK(devices::spc1000_tape_form(image) == devices::Spc1000TapeForm::None);
      CHECK_THROWS_AS(devices::spc1000_tape_bits(image), devices::TapeFormatError);
    }
  }

  auto zero_addresses = program();
  zero_addresses[0x14] = 0;
  zero_addresses[0x15] = 0;
  zero_addresses[0x16] = 0;
  zero_addresses[0x17] = 0;
  const auto files = devices::spc1000_tape_files(devices::spc1000_tape_bits(zero_addresses));
  REQUIRE(files.size() == 1);
  CHECK(files[0].load == 0);
  CHECK(files[0].start == 0);
}

TEST_CASE("SPC-1000: a cut heading or data record stays bounded", "[tape][spc1000][damage]") {
  const auto bits = devices::spc1000_tape_bits(program());
  for (std::size_t length : {1u, 127u, 128u, 129u, 23'252u, 23'253u, 30'000u}) {
    const std::vector<std::uint8_t> cut(bits.begin(), bits.begin() + std::min(length, bits.size()));
    const auto files = devices::spc1000_tape_files(cut);
    for (const auto& file : files) {
      CHECK(file.data.size() <= kSize);
    }
  }

  std::vector<std::uint8_t> no_mark(bits.begin(), bits.begin() + std::min<std::size_t>(bits.size(), 22000));
  CHECK(devices::spc1000_tape_files(no_mark).empty());
}

TEST_CASE("SPC-1000: hostile uniform and empty images are refused", "[tape][spc1000][damage]") {
  const std::vector<std::uint8_t> empty;
  const std::vector<std::uint8_t> zeros(300, 0);
  const std::vector<std::uint8_t> ones(300, 0xFF);
  for (const auto& image : {empty, zeros, ones}) {
    CHECK(devices::spc1000_tape_form(image) == devices::Spc1000TapeForm::None);
    CHECK_THROWS_AS(devices::spc1000_tape_bits(image), devices::TapeFormatError);
  }

  const std::vector<std::uint8_t> text(1000, '0');
  CHECK(devices::spc1000_tape_form(text) == devices::Spc1000TapeForm::Text);
  try {
    const auto bits = devices::spc1000_tape_bits(text);
    CHECK(devices::spc1000_tape_files(bits).empty());
  } catch (const std::exception& error) {
    FAIL("SPC-1000 text threw std::exception: " << error.what());
  } catch (...) {
    FAIL("SPC-1000 text threw an unexpected exception");
  }
}
