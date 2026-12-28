// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/snapshot/spg/spg.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <vector>

namespace vitrine::devices {

TEST_CASE("SPG plain block and header", "[spg]") {
  std::vector<std::uint8_t> image(1024 + 512);
  std::fill_n(image.begin(), 32, ' ');
  image[0] = 'T';
  image[1] = 'e';
  image[2] = 's';
  image[3] = 't';
  std::copy_n(std::string("SpectrumProg").begin(), 12, image.begin() + 0x20);
  image[0x2C] = 0x11; // V1.1
  image[0x2D] = 30;
  image[0x2E] = 8;
  image[0x2F] = 15;
  image[0x30] = 0x34;
  image[0x31] = 0x12;
  image[0x32] = 0xEF;
  image[0x33] = 0xBE;
  image[0x34] = 3;
  image[0x35] = 0x06; // 14 MHz, interrupts
  image[0x100] = 0x80;
  image[0x101] = 0;
  image[0x102] = 2;
  image[1024] = 0x11;
  image.back() = 0x99;

  REQUIRE(is_spg(image));
  const SpgProgram program = read_spg(image);
  CHECK(program.author == "Test");
  CHECK(program.version == "1.1");
  CHECK(program.made == "2015-08-30");
  CHECK(program.start == 0x1234);
  CHECK(program.stack == 0xBEEF);
  CHECK(program.page == 3);
  CHECK(program.speed == 2);
  CHECK(program.interrupts);
  REQUIRE(program.blocks.size() == 1);
  CHECK(program.blocks[0].page == 2);
  CHECK(program.blocks[0].offset == 0);
  CHECK(program.blocks[0].packed == 512);
  CHECK(program.blocks[0].data.front() == 0x11);
  CHECK(program.blocks[0].data.back() == 0x99);
}

TEST_CASE("SPG compression packing variants", "[spg]") {
  CHECK(unpack_megalz(std::vector<std::uint8_t>{0x42}, 1) == std::vector<std::uint8_t>{0x42});
  CHECK(unpack_megalz(std::vector<std::uint8_t>{0x42, 0x80, 0x99}, 2) == std::vector<std::uint8_t>{0x42, 0x99});
  // the first two bytes are bits
  CHECK(unpack_hrust(std::vector<std::uint8_t>{0, 0, 0x43}, 1) == std::vector<std::uint8_t>{0x43});
}

TEST_CASE("SPG damaged files are refused", "[spg]") {
  CHECK_FALSE(is_spg(std::vector<std::uint8_t>{}));
  CHECK_FALSE(is_spg(std::vector<std::uint8_t>(1024)));
  CHECK_THROWS_AS(read_spg(std::vector<std::uint8_t>{}), std::runtime_error);

  std::vector<std::uint8_t> image(1024);
  std::copy_n(std::string("SpectrumProg").begin(), 12, image.begin() + 0x20);
  image[0x2C] = 0x20;
  CHECK_THROWS_AS(read_spg(image), std::runtime_error);
  image[0x2C] = 0x10;
  image[0x100] = 0x80;
  image[0x101] = 0;
  image[0x102] = 0;
  image.resize(1024); // block's 512 bytes are missing
  CHECK_THROWS_AS(read_spg(image), std::runtime_error);
}

TEST_CASE("SPG block offset and packed size decode by 512-byte units", "[spg]") {
  std::vector<std::uint8_t> image(1024 + 512);
  std::fill_n(image.begin(), 32, ' ');
  std::copy_n(std::string("SpectrumProg").begin(), 12, image.begin() + 0x20);
  image[0x2C] = 0x10;
  image[0x100] = static_cast<std::uint8_t>(0x80 | 31); // end, offset 31 * 512
  image[0x101] = 31;                                   // plain, 32 * 512
  image[0x102] = 7;
  image.back() = 0xCD;

  const SpgProgram program = read_spg(image);
  REQUIRE(program.blocks.size() == 1);
  const SpgProgram::Block& block = program.blocks.front();
  CHECK(block.page == 7);
  CHECK(block.offset == 31 * 512);
  CHECK(block.packed == 32 * 512);
  REQUIRE(block.data.size() == 512); // The file supplies 512 bytes where the entry declares 16384
  CHECK(block.data.front() == 0);
  CHECK(block.data.back() == 0xCD);
}

TEST_CASE("SPG header date and speed fields use valid ranges", "[spg]") {
  std::vector<std::uint8_t> image(1024 + 512);
  std::copy_n(std::string("SpectrumProg").begin(), 12, image.begin() + 0x20);
  image[0x2C] = 0x10;
  image[0x2D] = 31;
  image[0x2E] = 13; // No month 13
  image[0x2F] = 99;
  image[0x35] = 0x07; // Speed 3 clamps to 14 MHz, and interrupts are set
  image[0x100] = 0x80;
  image[0x101] = 0;
  image[0x102] = 0;

  const SpgProgram program = read_spg(image);
  CHECK(program.made.empty());
  CHECK(program.speed == 2);
  CHECK(program.interrupts);
}

TEST_CASE("SPG rejects a header or block table cut short", "[spg]") {
  std::vector<std::uint8_t> image(1024);
  std::copy_n(std::string("SpectrumProg").begin(), 12, image.begin() + 0x20);
  image[0x2C] = 0x10;

  image.resize(1023);
  CHECK_FALSE(is_spg(image)); // The header itself has to contain 1024 bytes

  image.resize(1024);
  image[0x100] = 0x80;
  image[0x101] = 0;
  image[0x102] = 0;
  CHECK_THROWS_AS(read_spg(image), std::runtime_error);
}

TEST_CASE("SPG plain block data stop at end of file not beyond it", "[spg]") {
  std::vector<std::uint8_t> image(1024 + 7);
  std::copy_n(std::string("SpectrumProg").begin(), 12, image.begin() + 0x20);
  image[0x2C] = 0x10;
  image[0x100] = 0x80;
  image[0x101] = 0;
  image[0x102] = 0;
  image[1024] = 0x12;
  image.back() = 0x34;

  const SpgProgram program = read_spg(image);
  REQUIRE(program.blocks.size() == 1);
  CHECK(program.blocks[0].packed == 512);
  CHECK(program.blocks[0].data.size() == 7);
  CHECK(program.blocks[0].data.front() == 0x12);
  CHECK(program.blocks[0].data.back() == 0x34);
}

TEST_CASE("SPG cuts after every one of its first bytes", "[spg][damage]") {
  std::vector<std::uint8_t> image(1024 + 512);
  std::copy_n(std::string("SpectrumProg").begin(), 12, image.begin() + 0x20);
  image[0x2C] = 0x10;
  image[0x100] = 0x80;
  image[0x101] = 0;
  image[0x102] = 0;

  for (std::size_t length = 0; length <= 300; ++length) {
    try {
      (void)read_spg(std::span<const std::uint8_t>(image.data(), length));
    } catch (const std::runtime_error&) {
    } catch (...) {
      FAIL("SPG prefix " << length << " threw an exception other than std::runtime_error");
    }
  }

  for (std::size_t length = 1024; length < image.size(); ++length) {
    try {
      const SpgProgram program = read_spg(std::span<const std::uint8_t>(image.data(), length));
      CHECK(program.blocks.size() <= 1);
      if (!program.blocks.empty()) {
        CHECK(program.blocks.front().data.size() <= length - 1024);
      }
    } catch (const std::runtime_error&) {
    } catch (...) {
      FAIL("SPG block prefix " << length << " threw an exception other than std::runtime_error");
    }
  }
}

TEST_CASE("SPG block header uses zero and largest counts safely", "[spg][damage]") {
  std::vector<std::uint8_t> image(1024 + 512);
  std::copy_n(std::string("SpectrumProg").begin(), 12, image.begin() + 0x20);
  image[0x2C] = 0x10;
  image[0x100] = 0x80;
  image[0x101] = 0;
  image[0x102] = 0;

  const SpgProgram zero = read_spg(image);
  REQUIRE(zero.blocks.size() == 1);
  CHECK(zero.blocks.front().offset == 0);
  CHECK(zero.blocks.front().packed == 512);

  image[0x100] = 0x9F;
  image[0x101] = 31;
  image[0x102] = 255;
  const SpgProgram largest = read_spg(image);
  REQUIRE(largest.blocks.size() == 1);
  CHECK(largest.blocks.front().offset == 31 * 512);
  CHECK(largest.blocks.front().packed == 32 * 512);
  CHECK(largest.blocks.front().page == 255);
  CHECK(largest.blocks.front().data.size() == 512);
}

TEST_CASE("SPG empty and uniform bytes are not accepted", "[spg][damage]") {
  CHECK_FALSE(is_spg(std::vector<std::uint8_t>{}));
  CHECK_THROWS_AS(read_spg(std::vector<std::uint8_t>{}), std::runtime_error);
  CHECK_FALSE(is_spg(std::vector<std::uint8_t>(1024 + 512, 0)));
  CHECK_THROWS_AS(read_spg(std::vector<std::uint8_t>(1024 + 512, 0)), std::runtime_error);
  CHECK_FALSE(is_spg(std::vector<std::uint8_t>(1024 + 512, 0xFF)));
  CHECK_THROWS_AS(read_spg(std::vector<std::uint8_t>(1024 + 512, 0xFF)), std::runtime_error);
}

TEST_CASE("SPG compressed data cut in a run remains bounded", "[spg][damage]") {
  for (std::size_t length = 0; length < 32; ++length) {
    std::vector<std::uint8_t> megalz(length, 0);
    for (std::size_t at = 0; at < megalz.size(); ++at) {
      megalz[at] = static_cast<std::uint8_t>(at);
    }
    try {
      const std::vector<std::uint8_t> unpacked = unpack_megalz(megalz, 16);
      CHECK(unpacked.size() <= 16);
    } catch (const std::runtime_error&) {
    } catch (...) {
      FAIL("MegaLZ prefix " << length << " threw an exception other than std::runtime_error");
    }

    std::vector<std::uint8_t> hrust(length, 0);
    for (std::size_t at = 0; at < hrust.size(); ++at) {
      hrust[at] = static_cast<std::uint8_t>(at);
    }
    try {
      const std::vector<std::uint8_t> unpacked = unpack_hrust(hrust, 16);
      CHECK(unpacked.size() <= 16);
    } catch (const std::runtime_error&) {
    } catch (...) {
      FAIL("Hrust prefix " << length << " threw an exception other than std::runtime_error");
    }
  }
}

TEST_CASE("SPG block table and header cut short throw runtime errors", "[spg][damage]") {
  std::vector<std::uint8_t> image(1024);
  std::copy_n(std::string("SpectrumProg").begin(), 12, image.begin() + 0x20);
  image[0x2C] = 0x10;

  for (std::size_t length = 0; length < 1024; ++length) {
    if (length < 32 || (length >= 1023)) {
      CHECK_FALSE(is_spg(std::span<const std::uint8_t>(image.data(), length)));
    }
  }
  image[0x100] = 0x80;
  image[0x101] = 0;
  image[0x102] = 0;
  CHECK_THROWS_AS(read_spg(std::vector<std::uint8_t>{}), std::runtime_error);
  CHECK_THROWS_AS(read_spg(std::vector<std::uint8_t>(1023, 0)), std::runtime_error);
  CHECK_THROWS_AS(read_spg(std::span<const std::uint8_t>(image.data(), 1023)), std::runtime_error);
}

} // namespace vitrine::devices
