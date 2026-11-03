// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// Paul Farrow's banked Interface 2 cartridges (hardware/zxc_cartridge): the ZXC2's paging and lock, the ZXC3's flash
// programmed through its latch's /WE, the ZXC4's control area moved down and its Interface 1 and cassette traps; and
// on a 48K, Paul Farrow's ZXC3 and ZXC4 unit test cartridges (local: tests/data/local/zx/if2/zxc), which erase,
// program and page every bank and report each check.

#include "cores/registry.h"
#include "cores/zxspectrum/hardware/zxc_cartridge.h"
#include "emu/services.h"
#include "host/firmware/firmware_manager.h"
#include "host/runner.h"
#include "host/session.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

using namespace vitrine;
using cores::zx::ZxcCartridge;

namespace {

const std::filesystem::path kLocal = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local";

// banks of 16K, each filled with its number
std::vector<std::uint8_t> banks(int n) {
  std::vector<std::uint8_t> image;
  for (int b = 0; b < n; ++b) {
    image.insert(image.end(), 0x4000, static_cast<std::uint8_t>(b));
  }
  return image;
}

constexpr std::uint32_t kHz = 3'500'000;

const emu::CoreFactory& zx() {
  const auto* f = cores::find_core("zxspectrum");
  REQUIRE(f != nullptr);
  return *f;
}

std::vector<std::uint8_t> file(const std::filesystem::path& p) {
  std::ifstream in(p, std::ios::binary);
  return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

host::FirmwareManager& firmware() {
  static host::FirmwareManager fw(kLocal / "firmware/zxspectrum", std::filesystem::path(VITRINE_SOURCE_DIR) / "firmware");
  return fw;
}

std::unique_ptr<host::Session> boot(const char* board) {
  auto& fw = firmware();
  emu::SettingsValues sync(zx().sync_schema());
  sync.set("machine", std::string("ZXSpectrum48"));
  sync.set("if2_cartridge", std::string(board));
  host::SessionOptions o;
  o.firmware = fw.provider(zx().firmware());
  return std::make_unique<host::Session>(zx(), sync, emu::SettingsValues(zx().settings_schema()), o);
}

std::size_t cart_slot(host::Session& s) {
  const auto* bay = s.core().service<emu::MediaBay>();
  REQUIRE(bay != nullptr);
  std::size_t i = 0;
  while (i < bay->slots().size() && bay->slots()[i].id != "cartridge") {
    ++i;
  }
  REQUIRE(i < bay->slots().size());
  return i;
}

void run(host::Session& s, int frames) {
  const auto idle = s.make_input();
  for (int i = 0; i < frames; ++i) {
    s.run_frame(idle);
  }
}

} // namespace

// The ZXC2: its top 64 bytes choose the bank (A0-A3), page it out (A4) and lock the latch (A5) until a reset; each
// change after the access that made it.
TEST_CASE("ZXC2: banks, page out and lock", "[zx][zxc]") {
  ZxcCartridge c(ZxcCartridge::Board::Zxc2, banks(4), kHz);
  CHECK(c.paged());
  CHECK(c.read(0x0000, 0) == 0);
  CHECK(c.read(0x3FC2, 0) == 0);  // the access reads bank 0 ...
  c.access(0x3FC2, 0);
  CHECK(c.read(0x1234, 0) == 2);  // ... then bank 2 is in
  c.access(0x3FC5, 0);
  CHECK(c.read(0x0000, 0) == 1);  // (5 of a 64K EPROM: its fourth bank's mirror)
  c.access(0x3FD3, 0);
  CHECK(!c.paged());
  c.access(0x3FE3, 0);  // bank 3, in, locked
  CHECK(c.paged());
  CHECK(c.read(0x0000, 0) == 3);
  c.access(0x3FD0, 0);  // ignored
  CHECK(c.paged());
  CHECK(c.read(0x0000, 0) == 3);
  c.reset();
  CHECK(c.read(0x0000, 0) == 0);
  c.access(0x3FC1, 0);
  CHECK(c.read(0x0000, 0) == 1);
}

// The ZXC3's flash, written through the cartridge: with the latch's write bit set (A3), writes to the cartridge reach
// the 29F010's command interface. Its unlock cycles are at 5555 and 2AAA (only A0-A10 decoded): banks 1 and 0.
TEST_CASE("ZXC3: programs and erases its flash", "[zx][zxc]") {
  ZxcCartridge c(ZxcCartridge::Board::Zxc3, banks(2), kHz);
  std::int64_t t = 0;
  const auto command = [&](std::uint32_t at, std::uint8_t v) {
    c.access(static_cast<std::uint16_t>(0x3FC8 | (at >> 14)), t);  // the bank, with /WE
    c.write(static_cast<std::uint16_t>(at & 0x3FFF), v, t);
    t += 10;
  };
  // autoselect: AMD, Am29F010B
  command(0x5555, 0xAA);
  command(0x2AAA, 0x55);
  command(0x5555, 0x90);
  c.access(0x3FC0, t);
  CHECK(c.read(0x0000, t) == 0x01);
  CHECK(c.read(0x0001, t) == 0x20);
  command(0x0000, 0xF0);
  // program bank 1's &0123 (it holds 1) to 0
  command(0x5555, 0xAA);
  command(0x2AAA, 0x55);
  command(0x5555, 0xA0);
  command(0x4123, 0x00);
  c.access(0x3FC1, t);  // bank 1, /WE off
  CHECK(c.read(0x0123, t) != 0x00);  // busy: its status (DQ7 the complement)
  t += kHz / 1000;
  CHECK(c.read(0x0123, t) == 0x00);
  CHECK(c.read(0x0124, t) == 0x01);
  CHECK(c.written());
  // a write without /WE does nothing
  c.write(0x0124, 0x00, t);
  CHECK(c.read(0x0124, t) == 0x01);
  // erase bank 1's sector (16K)
  command(0x5555, 0xAA);
  command(0x2AAA, 0x55);
  command(0x5555, 0x80);
  command(0x5555, 0xAA);
  command(0x2AAA, 0x55);
  command(0x4000, 0x30);
  c.access(0x3FC1, t);
  t += 2 * kHz;
  CHECK(c.read(0x0123, t) == 0xFF);
  c.access(0x3FC0, t);
  CHECK(c.read(0x0123, t) == 0x00);  // bank 0 kept
  // the control area can't be programmed: a write there is an access to the latch
  CHECK(c.contents().size() == 128 * 1024);
}

// The ZXC4: &3FD8 moves the control area to &0000-&1FFF (nothing else changes), where A6-A10 choose the bank set and
// A11, A12 enable the traps; &0028 moves it back.
TEST_CASE("ZXC4: its lower control area and bank sets", "[zx][zxc]") {
  ZxcCartridge c(ZxcCartridge::Board::Zxc4, banks(24), kHz);
  c.access(0x3FC2, 0);
  CHECK(c.read(0x0000, 0) == 2);
  c.access(0x3FD8, 0);  // to the lower area
  CHECK(c.paged());
  CHECK(c.read(0x0000, 0) == 2);
  c.access(0x3FC0, 0);  // no longer the control area
  CHECK(c.read(0x0000, 0) == 2);
  c.access(0x0000 | (2 << 6) | 5, 0);  // bank set 2, bank 5: bank 21
  CHECK(c.read(0x2000, 0) == 21);
  c.access(0x0028, 0);  // back to the top; still bank 21
  CHECK(c.read(0x2000, 0) == 21);
  c.access(0x0001, 0);  // (not the control area now)
  CHECK(c.read(0x2000, 0) == 21);
  c.access(0x3FC1, 0);  // bank 1 of set 2
  CHECK(c.read(0x2000, 0) == 17);
  c.reset();
  CHECK(c.read(0x0000, 0) == 0);
}

// The ZXC4's Interface 1 traps: set up from the lower area (A12), then locked and paged out from the top as the
// shadow ROM's start-up code does; RST 8 lays bank 2 over the latch (after its own fetch) and &0700 takes it off, the
// latch as it was. While the trap is in the lock gives way: the shadow ROM switches the traps off to reach another
// bank, and back on (paged out and locked again) to return. (As Paul Farrow's ZXC4 unit test has it.)
TEST_CASE("ZXC4: Interface 1 and cassette traps", "[zx][zxc]") {
  ZxcCartridge c(ZxcCartridge::Board::Zxc4, banks(16), kHz);
  c.access(0x3FD8, 0);
  c.access(0x1000 | (1 << 6), 0);  // the Interface 1 traps, bank set 1
  c.access(0x0028, 0);
  c.access(0x3FF0, 0);  // paged out and locked
  CHECK(!c.paged());
  c.access(0x3FC0, 0);  // locked
  CHECK(!c.paged());
  c.access(0x0008, 0);  // RST 8
  CHECK(c.paged());
  CHECK(c.read(0x0009, 0) == 10);  // bank 2 of set 1
  c.access(0x3FC3, 0);  // the lock gives way, but the trap's bank stays over the latch's
  CHECK(c.read(0x0009, 0) == 10);
  c.access(0x3FD8, 0);
  c.access(0x0036 | (1 << 6), 0);  // the traps off (paged out and locked): the latch's bank 6 shows, still paged in
  c.access(0x0028, 0);
  CHECK(c.paged());
  CHECK(c.read(0x0009, 0) == 14);
  c.access(0x0700, 0);  // (the traps are off)
  CHECK(c.read(0x0009, 0) == 14);
  c.access(0x3FD8, 0);
  c.access(0x1036 | (1 << 6), 0);  // the traps on again: bank 2
  c.access(0x0028, 0);
  CHECK(c.read(0x0009, 0) == 10);
  c.access(0x04C2, 0);  // (the cassette traps are off)
  CHECK(c.read(0x0009, 0) == 10);
  c.access(0x0700, 0);  // its RET: the latch's paged out and locked
  CHECK(!c.paged());
  c.access(0x3FC0, 0);
  CHECK(!c.paged());
  c.access(0x1708, 0);  // CLOSE #
  CHECK(c.paged());
  c.access(0x0700, 0);
  CHECK(!c.paged());

  // unlocked and paged in: the trap's return gives back the latch's bank
  ZxcCartridge u(ZxcCartridge::Board::Zxc4, banks(8), kHz);
  u.access(0x3FD8, 0);
  u.access(0x1000, 0);
  u.access(0x0028, 0);
  u.access(0x3FC5, 0);
  u.access(0x0008, 0);
  CHECK(u.read(0x0009, 0) == 2);
  u.access(0x0700, 0);
  CHECK(u.paged());
  CHECK(u.read(0x0009, 0) == 5);

  // the cassette traps: LD-BYTES at &0556 pages in bank 3; once in, &0555 (its RET) pages out
  ZxcCartridge t(ZxcCartridge::Board::Zxc4, banks(12), kHz);
  t.access(0x3FD8, 0);
  t.access(0x0800 | (1 << 6), 0);
  t.access(0x0028, 0);
  t.access(0x3FF0, 0);
  CHECK(!t.paged());
  t.access(0x0556, 0);
  CHECK(t.paged());
  CHECK(t.read(0x0557, 0) == 11);
  t.access(0x0008, 0);  // (the Interface 1 traps are off)
  CHECK(t.read(0x0557, 0) == 11);
  t.access(0x0555, 0);
  CHECK(!t.paged());
  t.access(0x04C2, 0);  // SA-BYTES
  CHECK(t.paged());
  t.access(0x04C2, 0);  // and back
  CHECK(!t.paged());
}

// A ZXC cartridge in a 48K: its bank 0 starts the machine; it pages itself out and the machine's ROM runs (every ZXC
// program's start-up code can). Here the 48K ROM's own first instructions, then LD A,(&3FF0) at &11C8, whose access
// pages the cartridge out (and locks it) so that the next fetch, at &11CB, is the ROM's START.
TEST_CASE("ZXC2: a cartridge that pages itself out starts BASIC", "[zx][zxc]") {
  auto s = boot("ZXC2");
  std::vector<std::uint8_t> image(0x8000, 0xFF);
  const std::uint8_t code[] = {0xF3, 0xAF, 0x11, 0xFF, 0xFF, 0xC3, 0xC8, 0x11};  // DI; XOR A; LD DE,&FFFF; JP &11C8
  std::copy(std::begin(code), std::end(code), image.begin());
  image[0x11C8] = 0x3A;  // LD A,(&3FF0)
  image[0x11C9] = 0xF0;
  image[0x11CA] = 0x3F;
  image[0x3FF0] = 0x00;  // (what it loads: START takes A = 0 as a power on, not NEW)
  s->insert_media(cart_slot(*s), image, "pageout.bin");
  run(*s, 200);
  auto* bus = s->core().service<emu::MemoryDomains>()->find("System Bus");
  CHECK(bus->peek(0x0010) == 0xC3);  // the 48K ROM's (RST 10's JP), not the cartridge's &FF
  // RAMTOP: START has set the system variables up (the copyright message shows)
  CHECK((bus->peek(0x5CB2) | bus->peek(0x5CB3) << 8) == 0xFF57);
  // a determinism check with it in
  emu::SettingsValues sync(zx().sync_schema());
  sync.set("machine", std::string("ZXSpectrum48"));
  sync.set("if2_cartridge", std::string("ZXC3"));
  host::SessionOptions o;
  o.firmware = firmware().provider(zx().firmware());
  const auto report = host::verify_determinism(zx(), sync, 100, 1, o);
  CHECK(report.passed);
}

// Paul Farrow's unit tests for his ZXC3 and ZXC4 (fruitcake.plus.com), run on a 48K: each erases the flash, checks it,
// programs and reads back every bank, pages and locks (and the ZXC4's lower area, bank sets and traps), listing each
// check as it goes with a tick or a cross in the right-hand column. The first failure stops it; a pass ends with a
// blank line and "PRESS RESET TO UNLOCK ...". So: every right-hand mark is a tick, and the ticks end in that prompt.
std::array<std::uint8_t, 8> screen_cell(emu::MemoryDomain& bus, int row, int col) {
  std::array<std::uint8_t, 8> cell{};
  for (int y = 0; y < 8; ++y) {
    cell[y] = bus.peek(static_cast<std::uint64_t>(0x4000 + ((row & 0x18) << 8) + (y << 8) + ((row & 7) << 5) + col));
  }
  return cell;
}

TEST_CASE("ZXC3 and ZXC4: Paul Farrow's unit tests pass (local)", "[zx][zxc][local]") {
  constexpr std::array<std::uint8_t, 8> kTick = {0x00, 0x00, 0x02, 0x04, 0x08, 0x90, 0x60, 0x00};
  constexpr std::array<std::uint8_t, 8> kBlank{};
  struct Run {
    const char* board;
    const char* name;
    int frames;  // (the chip erase alone takes 8 s on the ZXC3's 29F010 and 64 s on the ZXC4's 29F032B)
    int ticks;   // those left on the screen (the ZXC4's list scrolls)
  };
  for (const auto& r : {Run{"ZXC3", "ZXC3_UnitTest_ROM.bin", 3000, 6}, Run{"ZXC4", "ZXC4_UnitTest_ROM.bin", 6000, 14}}) {
    const auto path = kLocal / "zx/if2/zxc" / r.name;
    if (!std::filesystem::exists(path)) {
      SKIP("the unit test cartridges are local only (tests/data/local/zx/if2/zxc)");
    }
    INFO(r.name);
    auto s = boot(r.board);
    s->insert_media(cart_slot(*s), file(path), r.name);
    run(*s, r.frames);
    auto& bus = *s->core().service<emu::MemoryDomains>()->find("System Bus");
    const auto row_blank = [&](int row) {
      for (int col = 0; col < 32; ++col) {
        if (screen_cell(bus, row, col) != kBlank) {
          return false;
        }
      }
      return true;
    };
    int ticks = 0;
    int last = -1;
    for (int row = 0; row < 21; ++row) {
      const auto mark = screen_cell(bus, row, 31);
      if (mark == kTick) {
        ++ticks;
        last = row;
      } else {
        CHECK(mark == kBlank);  // (a cross)
      }
    }
    CHECK(ticks == r.ticks);
    REQUIRE(last >= 0);
    REQUIRE(last + 2 < 24);
    CHECK(row_blank(last + 1));
    CHECK_FALSE(row_blank(last + 2));  // the prompt
  }
}
