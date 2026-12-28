// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/pcengine/arcade_card.h"
#include "cores/pcengine/cd_unit.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>

namespace vitrine::cores::pcengine {
namespace {
TEST_CASE("Arcade Card data ports, signed displacement and ALU", "[pcengine][pcecd]") {
  ArcadeCard card;
  card.reset();
  REQUIRE(card.read(0x1aff) == 0x51);
  for (int i = 0; i < 4; ++i) {
    const auto port = 0x1a00 + 16 * i;
    card.write(port + 4, static_cast<std::uint8_t>(i));
    card.write(port + 7, 1);
    card.write(port + 9, 0x11);
    card.write(port, 0xab);
    card.write(port + 1, 0xcd);
    REQUIRE(card.read(port + 2) == 2);
    card.write(port + 5, 0xfe);
    card.write(port + 6, 0xff);
    card.write(port + 9, 0x0b);
    REQUIRE(card.peek(i) == 0xab);
    REQUIRE(card.read(port) == 0xab);
    REQUIRE(card.read(port) == 0xcd);
    REQUIRE(card.read(port + 6) == 0);
    card.write(port + 9, 0x68);
    card.write(port + 10, 0);
    REQUIRE(card.read(port + 4) == ((i - 1) & 255));
  }
  card.write(0x1ae0, 1);
  card.write(0x1ae5, 15);
  REQUIRE(card.read(0x1ae3) == 128);
  card.write(0x1ae4, 8);
  REQUIRE(card.read(0x1ae2) == 128);
  card.write(0x1ae4, 1);
  REQUIRE(card.read(0x1ae3) == 1);
}

struct Interface {
  CdUnit cd;
  devices::StereoSynth synth;
  int time = 0;
  Interface() { synth.set_rates(21477270, 48000); }
  void run(int clocks) {
    while (clocks > 0) {
      int step = std::min(3, clocks);
      time += step;
      cd.advance(step, time, synth);
      clocks -= step;
    }
  }
  void send(std::array<std::uint8_t, 6> bytes) {
    cd.write(0, 0);
    for (auto byte : bytes) {
      REQUIRE(cd.read(0) == 0xd0);
      cd.write(1, byte);
      cd.write(2, 128);
      cd.write(2, 0);
    }
  }
};

TEST_CASE("CD-ROM² lock, empty drive and ADPCM latches", "[pcengine][pcecd]") {
  Interface host;
  auto& cd = host.cd;
  cd.reset(nullptr);
  REQUIRE_FALSE(cd.unlocked());
  cd.write(7, 128);
  REQUIRE(cd.unlocked());
  REQUIRE((cd.read(3) & 2) == 0);
  REQUIRE_FALSE(cd.unlocked());
  REQUIRE((cd.read(3) & 2) == 2);
  host.send({});
  REQUIRE(cd.read(0) == 0xd8);
  REQUIRE(cd.read(1) == 2);
  cd.write(4, 2);
  REQUIRE(cd.read(0) == 0);
  cd.write(4, 0);
  cd.write(8, 0x34);
  cd.write(9, 0x12);
  cd.write(13, 2);
  cd.write(10, 0x76);
  REQUIRE(cd.read(12) & 4);
  host.run(48);
  REQUIRE(cd.adpcm_[0x1233] == 0x76);
  cd.write(13, 8);
  cd.read(10);
  REQUIRE(cd.read(12) & 128);
  host.run(48);
  REQUIRE(cd.read(10) == 0x76);
  cd.write(13, 128);
  cd.write(8, 2);
  cd.write(13, 16);
  cd.write(2, 8);
  cd.write(13, 0x60);
  host.run(1400);
  REQUIRE(cd.read(3) & 4);
  REQUIRE_FALSE(cd.irq());
  host.run(1400);
  REQUIRE(cd.irq());
  REQUIRE(cd.read(12) == 1);
}

TEST_CASE("CD-ROM² ADPCM DMA resumes with a pending byte and wraps at 64K", "[pcengine][pcecd]") {
  std::vector<std::uint8_t> sector(2048);
  sector[0] = 1;
  sector[1] = 2;
  sector.back() = 3;
  const auto disc = devices::optical::CdImage::from_iso(std::move(sector));
  Interface host;
  auto& cd = host.cd;
  cd.reset(&disc);
  cd.write(13, 2);
  host.send({8, 0, 0, 0, 1, 0});
  cd.write(2, 0x60);
  REQUIRE(cd.irq());
  cd.write(11, 1);
  host.run(286380);
  REQUIRE(cd.read(12) & 4);
  std::vector<std::byte> state;
  auto writer = emu::StateArchive::writer(state);
  cd.sync_state(writer);
  for (int i = 0; i < 2; ++i) {
    host.run(100000);
    REQUIRE(cd.read(11) == 0);
    REQUIRE(cd.adpcm_[65535] == 1);
    REQUIRE(cd.adpcm_[0] == 2);
    REQUIRE(cd.adpcm_[2046] == 3);
    REQUIRE((cd.read(3) & 0x60) == 0x20);
    REQUIRE(cd.irq());
    REQUIRE(cd.read(0) == 0xd8);
    REQUIRE_FALSE(cd.irq());
    auto reader = emu::StateArchive::reader(state);
    cd.sync_state(reader);
    reader.finish();
    REQUIRE(cd.adpcm_[65535] == 0);
  }
}
} // namespace
} // namespace vitrine::cores::pcengine
