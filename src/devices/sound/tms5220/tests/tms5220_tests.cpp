// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/sound/tms5220/tms5220.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <vector>

using namespace vitrine::devices;

namespace {

constexpr std::uint8_t kTalk = 0x80, kBufferLow = 0x40, kBufferEmpty = 0x20;

// The host side as the BBC drives it: a line falls, /READY rises 16 chip clocks later, the line goes high.
void write_byte(Tms5220& chip, std::uint8_t b) {
  chip.set_lines(0x02);  // /WS low
  chip.data_w(b);
  for (int i = 0; i < 64 && chip.io_pending(); ++i) {
    chip.io_clock();
  }
  chip.set_lines(0x03);
}

std::uint8_t read_status(Tms5220& chip) {
  chip.set_lines(0x01);  // /RS low
  for (int i = 0; i < 64 && chip.io_pending(); ++i) {
    chip.io_clock();
  }
  const auto v = chip.status_r();
  chip.set_lines(0x03);
  return v;
}

// a speech ROM image: 256K of zeros, with `bytes` at `address`
std::vector<std::uint8_t> vsm_with(std::uint32_t address, const std::vector<std::uint8_t>& bytes) {
  std::vector<std::uint8_t> rom(0x40000, 0);
  for (std::size_t i = 0; i < bytes.size(); ++i) {
    rom[address + i] = bytes[i];
  }
  return rom;
}

// Load Address: five nibbles, least significant first (each command &4n)
void load_address(Tms5220& chip, std::uint32_t address) {
  for (int i = 0; i < 5; ++i) {
    write_byte(chip, static_cast<std::uint8_t>(0x40 | ((address >> (4 * i)) & 0xF)));
  }
}

} // namespace

TEST_CASE("TMS5220 after reset: buffer low and empty, not talking, /READY high", "[sound][tms5220]") {
  Tms5220 chip({});
  CHECK(read_status(chip) == (kBufferLow | kBufferEmpty));
  CHECK_FALSE(chip.ready_low());
}

TEST_CASE("TMS5220 /READY goes low with /WS and high 16 clocks later, when the byte is taken", "[sound][tms5220]") {
  Tms5220 chip({});
  chip.set_lines(0x02);
  chip.data_w(0x00);  // a no-op command
  CHECK(chip.ready_low());
  for (int i = 0; i < 15; ++i) {
    chip.io_clock();
  }
  CHECK(chip.ready_low());
  chip.io_clock();
  CHECK_FALSE(chip.ready_low());
  chip.set_lines(0x03);
}

TEST_CASE("TMS5220 Load Address and Read Byte read the speech ROM, bits least significant first",
          "[sound][tms5220]") {
  // PHROM-style: chip select 15's 16K at &3C000
  Tms5220 chip(vsm_with(0x3C123, {0x01, 0x12}));
  load_address(chip, 0x3C123);
  write_byte(chip, 0x10);  // Read Byte
  // the chip shifts bits in most significant first from the ROM's least significant: the byte reversed
  CHECK(read_status(chip) == 0x80);
  write_byte(chip, 0x10);
  CHECK(read_status(chip) == 0x48);
  // after the data register is read, a read is the status again
  CHECK((read_status(chip) & kTalk) == 0);
}

TEST_CASE("TMS5220 Speak External talks once the FIFO passes half full, and a stop frame ends it with an interrupt",
          "[sound][tms5220]") {
  Tms5220 chip({});
  (void)read_status(chip);  // clears the interrupt raised at reset
  write_byte(chip, 0x60);   // Speak External
  // frames: energy 9, voiced (repeat 0, pitch 20), ten k indices: 4+1+6+5+5+4+4+4+4+4+3+3+3 = 50 bits each;
  // some, then a stop frame (energy 15)
  std::vector<std::uint8_t> data(12, 0x99);
  data.push_back(0xFF);  // the stop code in the last bits
  data.push_back(0xFF);
  for (std::size_t i = 0; i < 8; ++i) {
    write_byte(chip, data[i]);
  }
  CHECK((read_status(chip) & kTalk) == 0);  // eight bytes: still buffer low
  write_byte(chip, data[8]);                // the ninth: SPEN
  CHECK((read_status(chip) & kTalk) == kTalk);
  for (std::size_t i = 9; i < data.size(); ++i) {
    write_byte(chip, data[i]);
  }
  bool sound = false;
  bool stopped = false;
  for (int n = 0; n < 8000 * 2; ++n) {
    const auto s = chip.sample();
    sound = sound || (s != -1 && s != 0);
    if (!chip.talking()) {
      stopped = true;
      break;
    }
  }
  CHECK(sound);
  CHECK(stopped);
  CHECK(chip.int_low());
  CHECK((read_status(chip) & kTalk) == 0);
  CHECK_FALSE(chip.int_low());  // the status read clears it
}

TEST_CASE("TMS5220 Speak from the speech ROM: a frame, then the stop code", "[sound][tms5220]") {
  // energy 15 (stop) in the first four bits read: bits are taken least significant first, so &0F
  Tms5220 chip(vsm_with(0x3C000, {0x0F}));
  (void)read_status(chip);
  load_address(chip, 0x3C000);
  write_byte(chip, 0x50);  // Speak
  CHECK((read_status(chip) & kTalk) == kTalk);
  bool stopped = false;
  for (int n = 0; n < 8000; ++n) {
    (void)chip.sample();
    if ((read_status(chip) & kTalk) == 0) {
      stopped = true;
      break;
    }
  }
  CHECK(stopped);
}

TEST_CASE("TMS5220 state round-trips", "[sound][tms5220]") {
  Tms5220 a({});
  write_byte(a, 0x60);
  for (int i = 0; i < 10; ++i) {
    write_byte(a, 0x99);
  }
  for (int n = 0; n < 500; ++n) {
    (void)a.sample();
  }
  std::vector<std::byte> state;
  auto w = vitrine::emu::StateArchive::writer(state);
  a.sync_state(w);
  Tms5220 b({});
  auto r = vitrine::emu::StateArchive::reader(state);
  b.sync_state(r);
  for (int n = 0; n < 2000; ++n) {
    REQUIRE(a.sample() == b.sample());
  }
}

