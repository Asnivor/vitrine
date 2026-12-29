// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/optical/cd_image/cd_bundle.h"
#include "devices/storage/scsi/nec_cd_fx/nec_cd_fx.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>
#include <vector>

using vitrine::devices::NecCdFx;
using vitrine::devices::optical::CdImage;

namespace {

constexpr std::int64_t kSecond = 21'477'272;

// The disc of the PC-FX's test ROM: two seconds of sound, then 17 sectors of data.
std::shared_ptr<const CdImage> our_disc() {
  std::ifstream in(std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/roms/pcfx/disc.bundle", std::ios::binary);
  const std::vector<std::uint8_t> bytes{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
  return vitrine::devices::optical::cd_from_image(bytes);
}

struct Bench {
  std::shared_ptr<const CdImage> disc = our_disc();
  NecCdFx drive{kSecond};
  std::int64_t clock = 0;

  Bench() {
    drive.power_on();
    drive.set_disc(disc.get(), false);
    CHECK(run({0, 0, 0, 0, 0, 0}) == 2); // it says once that the disc is new
  }
  void request() {
    for (int round = 0; !drive.request(); ++round) {
      REQUIRE(round < 100);
      REQUIRE(drive.next_event() < clock + 2 * kSecond);
      clock = std::max(clock, drive.next_event());
      drive.run_to(clock);
    }
  }
  std::uint8_t take() {
    request();
    const std::uint8_t value = drive.data();
    drive.acknowledge(0);
    drive.release_acknowledge(clock);
    return value;
  }
  std::vector<std::uint8_t> answer;
  int run(const std::vector<std::uint8_t>& command) {
    REQUIRE(drive.select(1U << NecCdFx::kId, false, clock));
    for (const std::uint8_t byte : command) {
      request();
      REQUIRE(drive.phase() == NecCdFx::kCommand);
      drive.acknowledge(byte);
      drive.release_acknowledge(clock);
    }
    answer.clear();
    request();
    while (drive.phase() == NecCdFx::kDataIn) {
      answer.push_back(take());
      request();
    }
    REQUIRE(drive.phase() == NecCdFx::kStatus);
    const int status = take();
    CHECK(take() == 0);
    CHECK_FALSE(drive.busy());
    return status;
  }
  int sense() {
    CHECK(run({0x03, 0, 0, 0, 18, 0}) == 0);
    REQUIRE(answer.size() == 18);
    return answer[2] << 8 | answer[12];
  }
};

} // namespace

TEST_CASE("CD-ROM DRIVE:FX: its name, and what is wrong", "[nec_cd_fx][pcfx]") {
  Bench bench;
  CHECK(bench.sense() == 0x0628);
  CHECK(bench.sense() == 0);
  CHECK(bench.run({0x12, 0, 0, 0, 36, 0}) == 0);
  REQUIRE(bench.answer.size() == 36);
  CHECK(std::string(bench.answer.begin() + 8, bench.answer.end()) == "NEC     CD-ROM DRIVE:FX 1.0 ");
  CHECK(bench.run({0x08, 0, 0, 10, 1, 0}) == 2); // a sector of sound isn't read as data
  CHECK(bench.sense() == 0x0564);
  bench.drive.set_disc(nullptr, false);
  CHECK(bench.run({0, 0, 0, 0, 0, 0}) == 2);
  CHECK(bench.sense() == 0x020D);
  CHECK_FALSE(bench.drive.select(1, false, bench.clock)); // that is somebody else
}

TEST_CASE("CD-ROM DRIVE:FX: the disc's directory", "[nec_cd_fx][pcfx]") {
  Bench bench;
  CHECK(bench.run({0xDE, 0, 0, 0, 0, 0, 0, 0, 0, 0}) == 0);
  CHECK(bench.answer == std::vector<std::uint8_t>{0x01, 0x02, 0, 0});
  CHECK(bench.run({0xDE, 2, 0x02, 0, 0, 0, 0, 0, 0, 0}) == 0);
  CHECK(bench.answer == std::vector<std::uint8_t>{0x00, 0x04, 0x00, 4});
  CHECK(bench.run({0xDE, 1, 0, 0, 0, 0, 0, 0, 0, 0}) == 0);
  CHECK(bench.answer == std::vector<std::uint8_t>{0x00, 0x04, 0x17, 0});
}

TEST_CASE("CD-ROM DRIVE:FX: sectors come at double speed, the drive's memory full of them", "[nec_cd_fx][pcfx]") {
  Bench bench;
  CHECK(bench.run({0x28, 0, 0, 0, 0, 150, 0, 0, 1, 0}) == 0);
  REQUIRE(bench.answer.size() == 2048);
  CHECK(bench.answer[0] == 0x67);
  const std::int64_t begun = bench.clock;
  CHECK(bench.run({0x28, 0, 0, 0, 0, 151, 0, 0, 16, 0}) == 0);
  CHECK(bench.answer.size() == 16 * 2048);
  const auto took = static_cast<double>(bench.clock - begun) / static_cast<double>(kSecond);
  CHECK(took > 16.0 / 150);
  CHECK(took < 18.0 / 150 + 0.03);
}

TEST_CASE("CD-ROM DRIVE:FX: a track plays with its subcode, and says where it is", "[nec_cd_fx][pcfx]") {
  Bench bench;
  CHECK(bench.run({0xDD, 10, 0, 0, 0, 0, 0, 0, 0, 0}) == 0);
  CHECK(bench.answer[0] == 3); // stopped
  CHECK(bench.run({0x48, 0, 0, 0, 1, 0, 0, 2, 0, 0}) == 0);
  int symbols = 0, loudest = 0;
  for (int at = 0; at < 588 * 80; ++at) { // 80 blocks
    const auto sound = bench.drive.sample();
    symbols += sound.symbol ? 1 : 0;
    loudest = std::max(loudest, int{sound.left});
  }
  CHECK(symbols == 80 * 98);
  CHECK(loudest > 8500);
  CHECK(bench.run({0xDD, 10, 0, 0, 0, 0, 0, 0, 0, 0}) == 0);
  CHECK(bench.answer == std::vector<std::uint8_t>{0, 0x01, 0x01, 0x01, 0x00, 0x01, 0x05, 0x00, 0x03, 0x05});
  CHECK(bench.run({0xDA, 0, 0, 0, 0, 0, 0, 0, 0, 0}) == 0); // still
  CHECK(bench.drive.sample().left == 0);
  bench.run({0xDD, 10, 0, 0, 0, 0, 0, 0, 0, 0});
  CHECK(bench.answer[0] == 1);
}
