// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/amiga/cdtv.h"

#include <catch2/catch_test_macros.hpp>

#include <memory>
#include <string>
#include <string_view>
#include <vector>

using namespace vitrine;
using cores::amiga::Cdtv;

namespace {

struct Ram {
  std::vector<std::uint8_t> bytes = std::vector<std::uint8_t>(0x100000);
  static void write(void* c, std::uint32_t a, std::uint8_t v) { static_cast<Ram*>(c)->bytes[a & 0xFFFFF] = v; }
};

constexpr std::int64_t kLineNs = 64'000;

void send(Cdtv& cdtv, std::initializer_list<std::uint8_t> command) {
  for (const std::uint8_t byte : command) {
    cdtv.write8(0xA1, byte);
  }
}

// The drive's answer bytes waiting in the FIFO (port C's bits 3 and 4 say it is empty).
std::vector<std::uint8_t> answers(Cdtv& cdtv) {
  std::vector<std::uint8_t> bytes;
  while ((cdtv.read8(0xB5) & 0x18) == 0) {
    bytes.push_back(cdtv.read8(0xA1));
  }
  return bytes;
}

void lines(Cdtv& cdtv, int count) {
  for (int i = 0; i < count; ++i) {
    cdtv.tick_line();
  }
}

} // namespace

TEST_CASE("CDTV: the DMAC shows its autoconfig identity in its own window", "[amiga][cdtv]") {
  Ram ram;
  Cdtv cdtv({&ram, &Ram::write}, kLineNs);
  CHECK(cdtv.read8(0x00) == 0xC0); // Zorro II, 64 KB
  CHECK(cdtv.read8(0x02) == 0x10);
  CHECK(cdtv.read8(0x06) == 0xC0); // product 3, inverted
  CHECK(cdtv.read8(0x01) == 0xFF);
}

TEST_CASE("CDTV: the drive answers its identity and reads a sector into memory through the DMA", "[amiga][cdtv]") {
  Ram ram;
  Cdtv cdtv({&ram, &Ram::write}, kLineNs);
  std::vector<std::uint8_t> iso(2048 * 20);
  for (std::size_t sector = 0; sector < 20; ++sector) {
    for (std::size_t i = 0; i < 2048; ++i) {
      iso[sector * 2048 + i] = static_cast<std::uint8_t>(sector * 7 + i);
    }
  }
  cdtv.insert(std::make_shared<devices::optical::CdImage>(devices::optical::CdImage::from_iso(iso)));

  send(cdtv, {0x83, 0, 0, 0, 0, 0, 0});
  lines(cdtv, 2);
  const auto identity = answers(cdtv);
  CHECK(std::string(identity.begin(), identity.end()) == "MATSHITA0.96");

  // status: a disc, its read finished
  send(cdtv, {0x81});
  lines(cdtv, 2);
  const auto status = answers(cdtv);
  REQUIRE(status.size() == 1);
  CHECK((status[0] & 0x40) != 0);

  // the DMA: 1024 words to 0x40000, with the end interrupt enabled
  cdtv.write8(0x43, 0x90); // INTEN, TCEN
  cdtv.write16(0x80, 0);
  cdtv.write16(0x82, 1024);
  cdtv.write16(0x84, 0x0004);
  cdtv.write16(0x86, 0x0000);
  cdtv.write8(0xE1, 0);
  // read 1 sector at LBA 5: it comes after a sector's time (1/75 s, about 209 lines)
  send(cdtv, {0x02, 0, 0, 5, 0, 1, 0});
  lines(cdtv, 100);
  CHECK(ram.bytes[0x40000] == 0);
  lines(cdtv, 200);
  CHECK(ram.bytes[0x40000] == static_cast<std::uint8_t>(5 * 7));
  CHECK(ram.bytes[0x40000 + 2047] == static_cast<std::uint8_t>(5 * 7 + 2047));
  CHECK(cdtv.irq());
  CHECK((cdtv.read8(0x41) & 0x20) != 0); // E_INT
}

TEST_CASE("CDTV: the front panel's keys work the drive once a program has given them to it", "[amiga][cdtv]") {
  Ram ram;
  Cdtv cdtv({&ram, &Ram::write}, kLineNs);
  constexpr std::size_t kTrack = 2352 * 75 * 4; // four seconds each
  const auto source = [](std::string_view) { return std::vector<std::uint8_t>(kTrack * 2, 1); };
  cdtv.insert(std::make_shared<devices::optical::CdImage>(devices::optical::CdImage::from_cue(
      "FILE \"a.bin\" BINARY\n  TRACK 01 AUDIO\n    INDEX 01 00:00:00\n  TRACK 02 AUDIO\n    INDEX 01 00:04:00\n",
      source)));
  // the status: 4 while it plays
  const auto playing = [&] {
    send(cdtv, {0x81});
    lines(cdtv, 2);
    const auto status = answers(cdtv);
    return !status.empty() && (status.back() & 0x04) != 0;
  };
  CHECK_FALSE(cdtv.panel_on());
  send(cdtv, {0xA3, 0x20, 0, 0, 0, 0, 0});
  lines(cdtv, 2);
  CHECK(cdtv.panel_on());

  cdtv.press_panel(Cdtv::PanelKey::Play, false);
  CHECK(playing());
  constexpr int kSecond = 15'625;                // lines
  cdtv.press_panel(Cdtv::PanelKey::Play, false); // paused: the end never comes
  lines(cdtv, 10 * kSecond);
  CHECK(playing());
  cdtv.press_panel(Cdtv::PanelKey::Play, false);
  cdtv.press_panel(Cdtv::PanelKey::Forward, false); // the second track, of four seconds
  lines(cdtv, 3 * kSecond);
  CHECK(playing());
  lines(cdtv, 2 * kSecond);
  CHECK_FALSE(playing());
  cdtv.press_panel(Cdtv::PanelKey::Play, false);
  CHECK(playing());
  cdtv.press_panel(Cdtv::PanelKey::Stop, false);
  CHECK_FALSE(playing());

  send(cdtv, {0xA3, 0, 0, 0, 0, 0, 0});
  lines(cdtv, 2);
  CHECK_FALSE(cdtv.panel_on());
}
