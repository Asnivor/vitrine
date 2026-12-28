// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// Tandy's VIS with its own ROM and discs (local). Its test ROM is in tests/roms/vis.

#include "cores/shared/tests/test_machine.h"
#include "cores/vis/pcm.h"

#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <string>
#include <vector>

using namespace vitrine;
using cores::testing::TestMachine;

namespace {

const std::filesystem::path kDiscs = cores::testing::kLocalData / "consoles/vis";

} // namespace

TEST_CASE("VIS: samples come by DMA and go through the mixer", "[vis]") {
  cores::vis::Pcm pcm(100);
  pcm.write(0x5, 4, 0); // the second mixer's first two channels, at the most
  pcm.write(0x4, 0x3F, 0);
  pcm.write(0x5, 5, 0);
  pcm.write(0x4, 0x33, 0);
  pcm.write(0xC, 4, 0); // an interrupt after four words
  pcm.write(0xE, 0, 0);
  pcm.write(0x9, 2, 0);
  pcm.write(0x0, 0x18, 0); // 16 bits in stereo
  REQUIRE(pcm.data_request());
  pcm.dma_write(10'000);
  pcm.dma_write(10'000);
  CHECK_FALSE(pcm.data_request());
  CHECK(pcm.next_event() == 100);
  pcm.step();
  CHECK(pcm.output()[0] == 10'000);
  CHECK(pcm.output()[1] > 5'000); // 12 steps of half a decibel: half
  CHECK(pcm.output()[1] < 5'025);
  CHECK(pcm.data_request());
  CHECK_FALSE(pcm.interrupt());
  pcm.dma_write(0);
  pcm.dma_write(0);
  pcm.step();
  CHECK(pcm.interrupt());
  CHECK((pcm.read(0x9) & 4) != 0);
  CHECK_FALSE(pcm.interrupt());
  pcm.write(0x5, 0, 0); // and off
  CHECK(pcm.output()[0] == 0);
}

TEST_CASE("VIS: its own screen comes without a disc", "[vis]") {
  TestMachine machine("vis", "");
  machine.run(1500);
  CHECK(machine.lit_pixels() > 1000);
}

TEST_CASE("VIS: a disc that the host leaves in its file, for its size, is read too", "[vis]") {
  TestMachine machine("vis", "");
  const std::filesystem::path disc = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/roms/vis/disc.iso";
  CHECK(machine.session().add_media_file(0, disc, "disc.iso") == 0);
}

TEST_CASE("VIS: discs start", "[vis]") {
  for (const char* disc :
       {"Links - The Challenge of Golf (USA).zip", "Rick Ribbit - Adventures in Early Learning (USA).zip",
        "Title Sampler (USA).zip", "Mercer Mayer's Just Grandma and Me (USA) (En,Ja,Es).zip"}) {
    DYNAMIC_SECTION(disc) {
      TestMachine machine("vis", "");
      machine.insert_file("cdrom", kDiscs / disc);
      machine.run(4000);
      CHECK(machine.lit_pixels() > 5000);
    }
  }
}

TEST_CASE("VIS: the same after going back to a state", "[vis][determinism]") {
  TestMachine machine("vis", "");
  machine.insert_file("cdrom", kDiscs / "Title Sampler (USA).zip");
  cores::testing::check_replay(machine, 2400, [](int frame) {
    return frame % 200 < 10 ? std::vector<std::string>{"P1 A"} : std::vector<std::string>{};
  });
}
