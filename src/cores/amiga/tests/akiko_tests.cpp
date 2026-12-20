// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/amiga/akiko.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <string>
#include <vector>

using namespace vitrine;
using cores::amiga::Akiko;

namespace {

struct Ram {
  std::vector<std::uint8_t> bytes = std::vector<std::uint8_t>(0x200000);
  static std::uint8_t read(void* c, std::uint32_t a) { return static_cast<Ram*>(c)->bytes[a & 0x1FFFFF]; }
  static void write(void* c, std::uint32_t a, std::uint8_t v) { static_cast<Ram*>(c)->bytes[a & 0x1FFFFF] = v; }
};

void write32(Akiko& akiko, std::uint32_t reg, std::uint32_t value) {
  akiko.write16(0xB80000 + reg, static_cast<std::uint16_t>(value >> 16));
  akiko.write16(0xB80000 + reg + 2, static_cast<std::uint16_t>(value));
}

std::uint32_t read32(Akiko& akiko, std::uint32_t reg) {
  const std::uint32_t high = akiko.read16(0xB80000 + reg);
  return (high << 16) | akiko.read16(0xB80000 + reg + 2);
}

// The I2C lines as the CD32's ROM drives them: both as outputs, SDA released (an input) to read.
void lines(Akiko& akiko, bool scl, bool sda, bool sda_out = true) {
  write32(akiko, 0x30, (std::uint32_t{scl} << 31) | (std::uint32_t{sda} << 30) | 0x8000u | (sda_out ? 0x4000u : 0));
}

bool sda_in(Akiko& akiko) { return (read32(akiko, 0x30) & 0x40000000u) != 0; }

void start(Akiko& a) {
  lines(a, true, true);
  lines(a, true, false);
  lines(a, false, false);
}

void stop(Akiko& a) {
  lines(a, false, false);
  lines(a, true, false);
  lines(a, true, true);
}

bool send(Akiko& a, std::uint8_t byte) {
  for (int bit = 7; bit >= 0; --bit) {
    const bool b = ((byte >> bit) & 1) != 0;
    lines(a, false, b);
    lines(a, true, b);
    lines(a, false, b);
  }
  lines(a, false, true, false); // release SDA for the acknowledge
  lines(a, true, true, false);
  const bool ack = !sda_in(a);
  lines(a, false, true, false);
  return ack;
}

std::uint8_t receive(Akiko& a, bool more) {
  std::uint8_t byte = 0;
  for (int bit = 0; bit < 8; ++bit) {
    lines(a, true, true, false);
    byte = static_cast<std::uint8_t>((byte << 1) | (sda_in(a) ? 1 : 0));
    lines(a, false, true, false);
  }
  lines(a, false, !more);
  lines(a, true, !more);
  lines(a, false, !more);
  return byte;
}

} // namespace

TEST_CASE("Akiko: its ID, and the chunky-to-planar converter", "[amiga][akiko]") {
  Ram ram;
  Akiko akiko({&ram, &Ram::read, &Ram::write}, 64'000);
  CHECK(read32(akiko, 0x00) == 0x0000CAFE);
  // eight longs of chunky pixels: pixel n (of 32) has colour n
  for (int l = 0; l < 8; ++l) {
    std::uint32_t chunky = 0;
    for (int p = 0; p < 4; ++p) {
      chunky |= static_cast<std::uint32_t>(l * 4 + p) << (24 - 8 * p);
    }
    write32(akiko, 0x38, chunky);
  }
  std::array<std::uint32_t, 8> planes{};
  for (auto& plane : planes) {
    plane = read32(akiko, 0x38);
  }
  // plane b holds bit b of each pixel's colour, pixel 0 in the top bit
  for (int b = 0; b < 8; ++b) {
    std::uint32_t expected = 0;
    for (int pixel = 0; pixel < 32; ++pixel) {
      if (((pixel >> b) & 1) != 0) {
        expected |= 1u << (31 - pixel);
      }
    }
    INFO("plane " << b);
    CHECK(planes[static_cast<std::size_t>(b)] == expected);
  }
}

TEST_CASE("Akiko: the NVRAM (a 24C08) is written and read back over I2C", "[amiga][akiko]") {
  Ram ram;
  Akiko akiko({&ram, &Ram::read, &Ram::write}, 64'000);
  // write three bytes at 0x234 (block 2, word 0x34)
  start(akiko);
  REQUIRE(send(akiko, 0xA0 | (2 << 1)));
  REQUIRE(send(akiko, 0x34));
  REQUIRE(send(akiko, 0x11));
  REQUIRE(send(akiko, 0x22));
  REQUIRE(send(akiko, 0x33));
  stop(akiko);
  // set the address, then read them back
  start(akiko);
  REQUIRE(send(akiko, 0xA0 | (2 << 1)));
  REQUIRE(send(akiko, 0x34));
  start(akiko);
  REQUIRE(send(akiko, 0xA1 | (2 << 1)));
  CHECK(receive(akiko, true) == 0x11);
  CHECK(receive(akiko, true) == 0x22);
  CHECK(receive(akiko, false) == 0x33);
  stop(akiko);
  // another device's address is not acknowledged
  start(akiko);
  CHECK_FALSE(send(akiko, 0x50));
  stop(akiko);
}

TEST_CASE("Akiko: the drive's answers, its TOC after spinning up, and sectors at its own pace", "[amiga][akiko]") {
  Ram ram;
  Akiko akiko({&ram, &Ram::read, &Ram::write}, 64'000);
  std::vector<std::uint8_t> iso(2048 * 400);
  for (std::size_t s = 0; s < 400; ++s) {
    iso[s * 2048] = static_cast<std::uint8_t>(s);
  }
  akiko.insert(std::make_shared<const devices::optical::CdImage>(devices::optical::CdImage::from_iso(std::move(iso))));
  constexpr std::uint32_t kRings = 0x10000;   // answers at +0, commands at +0x200
  constexpr std::uint32_t kSectors = 0x20000; // sixteen 4 KB buffers
  write32(akiko, 0x14, kRings);
  write32(akiko, 0x10, kSectors);
  write32(akiko, 0x08, 0xFE000000);              // every interrupt enabled
  write32(akiko, 0x24, (1u << 30) | (1u << 29)); // commands and answers by DMA
  akiko.write8(0xB8001F, 0xFF);                  // the receive ring's compare index: far ahead
  std::uint8_t tx = 0;
  const auto send = [&](std::vector<std::uint8_t> bytes) {
    std::uint8_t sum = 0;
    for (auto b : bytes) {
      sum = static_cast<std::uint8_t>(sum + b);
    }
    bytes.push_back(static_cast<std::uint8_t>(0xFF - sum));
    for (auto b : bytes) {
      ram.bytes[kRings + 0x200 + tx++] = b;
    }
    akiko.write8(0xB8001D, tx); // send up to here
    akiko.write8(0xB8001D, tx); // seen: the transmit-done interrupt acknowledged
  };
  const auto run = [&](int lines) {
    for (int i = 0; i < lines; ++i) {
      akiko.tick_line();
    }
  };
  // first the drive says a disc is in (0x0A 0x83), then it answers the identity request with its firmware string
  send({0x07});
  run(100);
  CHECK(ram.bytes[kRings + 0] == 0x0A);
  CHECK(ram.bytes[kRings + 1] == 0x83);
  CHECK(ram.bytes[kRings + 3] == 0x07);
  CHECK(std::string(ram.bytes.begin() + kRings + 5, ram.bytes.begin() + kRings + 5 + 18) == "CHINON  O-658-2 24");
  std::size_t rx = 3 + 21;
  // a read from the lead-in asks for the TOC: answered at once, its packets only after the 8.8 s spin-up
  send({0x14, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00});
  run(100);
  CHECK(ram.bytes[kRings + rx] == 0x14);
  rx += 3;
  int lines = 0;
  while (ram.bytes[kRings + rx] != 0x06 && lines < 200'000) {
    akiko.tick_line();
    ++lines;
  }
  CHECK(lines > 130'000); // 8.8 s at 64 us a line
  CHECK(ram.bytes[kRings + rx + 1] == 0x0A);
  CHECK(ram.bytes[kRings + rx + 2 + 1] == 0x41); // the data track's control and ADR
  CHECK(ram.bytes[kRings + rx + 2 + 3] == 0x01); // track 1 comes first
  run(2000);                                     // the rest of the TOC
  // read sectors 100 to 103 at double speed into the four lowest buffers
  write32(akiko, 0x24, (1u << 30) | (1u << 29) | (1u << 27));
  send({0x24, 0x00, 0x03, 0x25, 0x00, 0x03, 0x29, 0x80, 0x40, 0x00, 0x00, 0x00});
  run(100);
  write32(akiko, 0x24, (1u << 29) | (1u << 27) | (1u << 26)); // the transfer on
  akiko.write16(0xB80020, 0x000F);
  lines = 0;
  while (akiko.read16(0xB80020) != 0 && lines < 200'000) {
    akiko.tick_line();
    ++lines;
  }
  CHECK(akiko.read16(0xB80020) == 0);
  // each buffer: the counter in byte 3, then the raw sector (its header at 12, its data at 16)
  CHECK(ram.bytes[kSectors + 3 * 4096 + 16] == 100); // the highest buffer asked for is filled first
  CHECK(ram.bytes[kSectors + 0 * 4096 + 16] == 103);
  CHECK(ram.bytes[kSectors + 0 * 4096 + 3] == 3);
  // a seek and four sectors at 150 a second: a fraction of a second, not instant
  CHECK(lines > 4 * 104);
  CHECK(lines < 20'000);
}
