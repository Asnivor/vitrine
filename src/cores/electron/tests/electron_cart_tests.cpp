// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Plus 1's banked cartridges and RAM devices (machine.h: CartKind, Socket) on built images, through the machine's
// own bus: paging a socket's ROM in through &FE05, their registers in page &FC, their RAM. No ROMs needed (the OS and
// BASIC are blank: nothing runs).

#include "cores/electron/machine.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <tuple>
#include <vector>

using namespace vitrine::cores::electron;

namespace {

std::unique_ptr<Machine> machine_with(Cartridge front, Socket rear = Socket::Cartridge) {
  Config c;
  c.os.assign(0x4000, 0);
  c.basic.assign(0x4000, 0);
  c.plus1 = true;
  c.plus1_rom.assign(0x1000, 0);
  c.carts[0] = std::move(front);
  c.rear = rear;
  return std::make_unique<Machine>(c);
}

// pages ROM `r` in (from BASIC's 10, ROM 12 first: ROMs 8-11 give way only to 8-15)
void page(Machine& m, int r) {
  m.write(0xFE05, 12);
  m.write(0xFE05, static_cast<std::uint8_t>(r));
}

} // namespace

TEST_CASE("Electron cartridges: the Mega Games Cartridge's pages and halves", "[electron][cart]") {
  std::vector<std::uint8_t> flash(0x400000, 0xFF);
  for (std::size_t p = 0; p < 128; ++p) {
    flash[p << 14] = static_cast<std::uint8_t>(p);                       // the first half
    flash[(p << 14) | (1u << 21)] = static_cast<std::uint8_t>(p | 0x80); // the second
  }
  auto m = machine_with({flash, CartKind::MegaGames});
  m->write(0xFC00, 5);
  page(*m, 2); // the front socket's even ROM: the second half
  CHECK(m->read(0x8000) == (5 | 0x80));
  page(*m, 3); // its odd ROM: the first
  CHECK(m->read(0x8000) == 5);
  m->write(0xFC08, 0x04 | 0x02); // the control latch picks the second half for both
  CHECK(m->read(0x8000) == (5 | 0x80));
  m->write(0x8001, 0x42); // (writes reach it)
  CHECK(m->read(0x8001) == 0x42);
}

TEST_CASE("Electron cartridges: Click's paged ROM and RAM, and its clock", "[electron][cart]") {
  std::vector<std::uint8_t> rom(0x8000, 0xEA);
  for (int p = 0; p < 4; ++p)
    rom[static_cast<std::size_t>(p) * 0x2000] = static_cast<std::uint8_t>(0xC0 + p);
  auto m = machine_with({rom, CartKind::Click});
  page(*m, 2);
  CHECK(m->read(0x8000) == 0xC0);
  m->write(0xFCFC, 0x02 | (0x01 << 2)); // ROM page 2, RAM page 1
  CHECK(m->read(0x8000) == 0xC2);
  CHECK(m->read(0xFCFC) == 0x06);
  m->write(0xA010, 0x5A);
  CHECK(m->read(0xA010) == 0x5A);
  m->write(0xFCFC, 0x02); // RAM page 0: another 8K
  CHECK(m->read(0xA010) != 0x5A);
  m->write(0xFCF8, 20); // the clock's RAM
  m->write(0xFCF9, 0x77);
  m->write(0xFCF8, 20);
  CHECK(m->read(0xFCF9) == 0x77);
}

TEST_CASE("Electron cartridges: Stop Press 64's ROM pages and RAM", "[electron][cart]") {
  std::vector<std::uint8_t> rom(0x8000, 0xEA);
  rom[0] = 0x11;
  rom[0x4000] = 0x22;
  auto m = machine_with({rom, CartKind::StopPress64});
  page(*m, 2);
  CHECK(m->read(0x8000) == 0x11);
  m->write(0xFCFA, 1);
  CHECK(m->read(0x8000) == 0x22);
  page(*m, 3); // the odd ROM is its 8K of RAM
  m->write(0x8100, 0x33);
  CHECK(m->read(0x8100) == 0x33);
}

TEST_CASE("Electron cartridges: ROMPlus-144's RAM chosen by a read then a write", "[electron][cart]") {
  std::vector<std::uint8_t> rom(0x2000, 0xEA);
  rom[0] = 0x99;
  auto m = machine_with({rom, CartKind::RomPlus144});
  page(*m, 2);
  CHECK(m->read(0x8000) == 0x99); // its ROM (8K, twice)
  CHECK(m->read(0xA000) == 0x99);
  (void)m->read(0xBF08); // the latch: 8 (the upper RAM)
  m->write(0xBF08, 0);   // ... matched: selected
  m->write(0x8000, 0x44);
  CHECK(m->read(0x8000) == 0x44);
  page(*m, 3); // the odd ROM: the lower RAM (its selection's low bits 0)
  m->write(0x8000, 0x55);
  CHECK(m->read(0x8000) == 0x55);
}

TEST_CASE("Electron cartridges: ABR's write protection and AQR's pages", "[electron][cart]") {
  auto abr = machine_with({}, Socket::Abr);
  page(*abr, 0);
  abr->write(0x8000, 0x12);
  CHECK(abr->read(0x8000) == 0x12);
  abr->write(0xFCDD, 0); // bank 0 protected
  abr->write(0x8000, 0x34);
  CHECK(abr->read(0x8000) == 0x12);
  abr->write(0xFCDC, 0);
  abr->write(0x8000, 0x34);
  CHECK(abr->read(0x8000) == 0x34);
  CHECK(abr->battery_ram()[0] == 0x34);

  auto aqr = machine_with({}, Socket::Aqr);
  page(*aqr, 1);
  aqr->write(0xFCFC, 3);
  aqr->write(0x8000, 0x56);
  aqr->write(0xFCFC, 4);
  CHECK(aqr->read(0x8000) != 0x56);
  aqr->write(0xFCFC, 3);
  CHECK(aqr->read(0x8000) == 0x56);
}

TEST_CASE("Electron: the sideways ROM/RAM board's sockets", "[electron][cart]") {
  Config c;
  c.os.assign(0x4000, 0);
  c.basic.assign(0x4000, 0);
  c.plus1 = true;
  c.plus1_rom.assign(0x1000, 0);
  c.sideways = true;
  c.sideways_roms[1].assign(0x4000, 0xEA);
  c.sideways_roms[1][0] = 0x77; // ROM 5
  Machine m(c);
  page(m, 5);
  CHECK(m.read(0x8000) == 0x77);
  m.write(0x8000, 0x11); // (a ROM: unchanged)
  CHECK(m.read(0x8000) == 0x77);
  page(m, 4); // an empty socket: 16K of RAM
  m.write(0x8000, 0x22);
  m.write(0xBFFF, 0x33);
  CHECK(m.read(0x8000) == 0x22);
  CHECK(m.read(0xBFFF) == 0x33);
  page(m, 6);
  CHECK(m.read(0x8000) != 0x22); // (another socket's RAM)
}

TEST_CASE("Electron: the ULA's interrupts where ElectronFpga's captures of real ULAs put them", "[electron]") {
  // the captures (github.com/hoglet67/ElectronFpga timings/{ferranti,synertek}_ula/run_mode4.log, run_mode6.log), in
  // sixteenths of a microsecond from the picture's first pixel: the RTC at 101,361 (and a field later at 421,361),
  // display end at 261,887 in mode 4 and 255,743 in mode 6. The machine's resolution is a 2 MHz tick (8 of them).
  for (const int mode : {4, 6}) {
    INFO("mode " << mode);
    Config c;
    c.os.assign(0x4000, 0);
    c.basic.assign(0x4000, 0);
    Machine m(c);
    m.write(0xFE07, static_cast<std::uint8_t>(mode << 3));
    std::vector<std::tuple<std::uint8_t, int, int, int>> seen;
    m.interrupt_hook = [&](std::uint8_t bit, int line, int tick, int field) {
      seen.emplace_back(bit, line, tick, field);
    };
    for (int f = 0; f < 4; ++f)
      m.execute_frame(false);
    // field 0's picture starts at 0; field 1's 312 lines later (field 0 is 312 lines, 319,488 sixteenths)
    const auto at = [](int line, int tick, int field) {
      return (field == 0 ? 0 : 312 * 1024) + line * 1024 + tick * 8;
    };
    int rtc0 = 0, rtc1 = 0, end0 = 0;
    for (const auto& [bit, line, tick, field] : seen) {
      if (bit == 0x08)
        (field == 0 ? rtc0 : rtc1) = at(line, tick, field);
      if (bit == 0x04 && field == 0)
        end0 = at(line, tick, field);
    }
    CHECK(std::abs(rtc0 - 101361) <= 8);
    CHECK(std::abs(rtc1 - 421361) <= 8);
    CHECK(std::abs(end0 - (mode == 4 ? 261887 : 255743)) <= 8);
  }
}

TEST_CASE("Electron: the Voxbox speaks an allophone (local)", "[electron]") {
  const auto dir = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests" / "data" / "local" / "firmware";
  std::filesystem::path rom;
  if (std::filesystem::exists(dir)) {
    for (const auto& e : std::filesystem::recursive_directory_iterator(dir)) {
      if (e.path().filename() == "sp0256-al2.bin")
        rom = e.path();
    }
  }
  if (rom.empty()) {
    SKIP("The SP0256-AL2's ROM is not in tests/data/local/firmware");
  }
  std::ifstream in(rom, std::ios::binary);
  Config c;
  c.os.assign(0x4000, 0);
  c.basic.assign(0x4000, 0);
  c.voxbox_rom.assign(std::istreambuf_iterator<char>(in), {});
  Machine m(c);
  m.write(0xFE07, 0); // (the ULA's own sound off: its comms in cassette input)
  const auto loudness = [&] {
    m.execute_frame(false);
    double sum = 0;
    for (const auto v : m.end_audio_frame())
      sum += static_cast<double>(v) * v;
    return sum;
  };
  (void)loudness();
  CHECK(loudness() == 0);    // (silent until spoken to)
  m.write(0xC000 + 0x18, 0); // allophone &18 (AA)
  double heard = 0;
  for (int f = 0; f < 10; ++f)
    heard += loudness();
  CHECK(heard > 0);
}
