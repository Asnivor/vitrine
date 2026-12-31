// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/optical/cd_image/cd_image.h"
#include "devices/storage/optical/saturn_cd/saturn_cd.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

using vitrine::devices::optical::CdImage;
using vitrine::devices::optical::SaturnCd;

namespace {

struct Bench {
  std::vector<std::uint8_t> bytes;
  CdImage disc;
  std::unique_ptr<SaturnCd> drive = std::make_unique<SaturnCd>();
  std::int64_t clock = 0;

  explicit Bench(std::size_t sectors = 32) : bytes(sectors * 2048) {
    for (std::size_t at = 0; at < bytes.size(); ++at) {
      bytes[at] = static_cast<std::uint8_t>(at * 7 + at / 2048);
    }
    disc = CdImage::from_iso(bytes);
    drive->reset(true, 0);
  }
  void run(std::int64_t clocks) {
    clock += clocks;
    drive->run_to(clock);
  }
  [[nodiscard]] std::uint16_t flags() { return drive->read(0x08, clock); }
  bool wait(std::uint16_t flag) {
    for (int round = 0; (flags() & flag) == 0; ++round) {
      if (round > 3000) {
        return false;
      }
      run(SaturnCd::kClockHz / 1000);
    }
    return true;
  }
  std::array<std::uint16_t, 4> command(const std::array<std::uint16_t, 4>& words) {
    drive->write(0x08, 0xFFFE, clock);
    for (std::uint32_t at = 0; at < 4; ++at) {
      drive->write(0x18 + at * 4, words[at], clock);
    }
    CHECK(wait(1));
    return answer();
  }
  std::array<std::uint16_t, 4> answer() {
    std::array<std::uint16_t, 4> all{};
    for (std::uint32_t at = 0; at < 4; ++at) {
      all[at] = drive->read(0x18 + at * 4, clock);
    }
    return all;
  }
};

} // namespace

TEST_CASE("Saturn's CD block: says its name after a reset", "[saturn_cd]") {
  Bench bench;
  const auto name = bench.answer();
  CHECK((name[0] & 0xFF) == 'C');
  CHECK(name[1] == ('D' << 8 | 'B'));
  CHECK(name[2] == ('L' << 8 | 'O'));
  CHECK(name[3] == ('C' << 8 | 'K'));
}

TEST_CASE("Saturn's CD block: the first session begins at the disc's beginning", "[saturn_cd]") {
  Bench bench;
  bench.drive->set_disc(&bench.disc);
  bench.run(SaturnCd::kClockHz * 3);
  const auto first = bench.command({0x0301, 0, 0, 0});
  CHECK(first[2] == 0x0100);
  CHECK(first[3] == 0); // the console adds the 150 sectors before it
}

TEST_CASE("Saturn's CD block: reads sectors into a heap and gives them out", "[saturn_cd]") {
  Bench bench;
  bench.drive->set_disc(&bench.disc);
  bench.run(SaturnCd::kClockHz * 3);
  bench.command({0x48FC, 0, 0, 0});          // all heaps and filters as they begin
  bench.command({0x3000, 0, 0, 0});          // the drive to the first filter
  bench.command({0x1080, 150 + 4, 0x80, 2}); // plays two sectors
  REQUIRE(bench.wait(0x10));
  CHECK(bench.command({0x5100, 0, 0, 0})[3] == 2);
  bench.command({0x6100, 0, 0, 2});
  REQUIRE(bench.wait(2));
  bool same = true;
  for (std::size_t at = 4 * 2048; at < 6 * 2048; at += 2) {
    same = same && bench.drive->read(0, bench.clock) == (bench.bytes[at] << 8 | bench.bytes[at + 1]);
  }
  CHECK(same);
}

TEST_CASE("Saturn's CD block: it still knows where the drive goes while it resets its selectors", "[saturn_cd]") {
  Bench bench;
  bench.drive->set_disc(&bench.disc);
  bench.run(SaturnCd::kClockHz);
  bench.command({0x3000, 0, 0x0500, 0}); // the drive to the sixth filter
  const auto quickly = [&bench](std::uint16_t first) {
    bench.drive->write(0x08, 0, bench.clock);
    for (std::uint32_t at = 0; at < 4; ++at) {
      bench.drive->write(0x18 + at * 4, at == 0 ? first : std::uint16_t{0}, bench.clock);
    }
    bench.run(200);
    CHECK((bench.flags() & 1) != 0);
    return bench.answer();
  };
  quickly(0x48FC);
  CHECK((bench.flags() & 0x40) == 0); // not done yet
  CHECK(quickly(0x3100)[2] == 0x0500);
  REQUIRE(bench.wait(0x40));
  CHECK(quickly(0x3100)[2] == 0xFF00);

  // Any other command finds it done.
  bench.command({0x3000, 0, 0x0500, 0});
  quickly(0x48FC);
  quickly(0x5100);
  CHECK((bench.flags() & 0x41) != 0);
  CHECK(quickly(0x3100)[2] == 0xFF00);
}

TEST_CASE("Saturn's CD block: while it seeks, it says that it reads no data", "[saturn_cd]") {
  Bench bench;
  bench.drive->set_disc(&bench.disc);
  bench.run(SaturnCd::kClockHz * 3);
  bench.command({0x48FC, 0, 0, 0});
  bench.command({0x3000, 0, 0, 0});
  constexpr std::uint16_t kReadsData = 0x80;
  bench.command({0x1080, 150 + 4, 0x80, 2});
  REQUIRE(bench.wait(4));
  CHECK((bench.command({0, 0, 0, 0})[0] & kReadsData) != 0);
  bench.command({0x1080, 150 + 1, 0x80, 2});
  bench.run(SaturnCd::kClockHz / 1000);
  CHECK((bench.command({0, 0, 0, 0})[0] & kReadsData) == 0);
  bench.drive->write(0x08, 0xFFFB, bench.clock);
  REQUIRE(bench.wait(4));
  CHECK((bench.command({0, 0, 0, 0})[0] & kReadsData) != 0);
}

TEST_CASE("Saturn's CD block: it never says that it plays when it reads a single sector", "[saturn_cd]") {
  constexpr unsigned kPlay = 3, kPause = 1;
  const auto says_play = [](std::uint16_t sectors) {
    Bench bench;
    bench.drive->set_disc(&bench.disc);
    bench.run(SaturnCd::kClockHz * 3);
    bench.command({0x48FC, 0, 0, 0});
    bench.command({0x3000, 0, 0, 0});
    bench.command({0x1080, 150 + 4, 0x80, sectors});
    bool plays = false;
    unsigned status = 0;
    for (int look = 0; look < 1000 && status != kPause; ++look) {
      bench.run(SaturnCd::kClockHz / 2000);
      status = bench.command({0, 0, 0, 0})[0] >> 8 & 15;
      plays = plays || status == kPlay;
    }
    CHECK(status == kPause);
    return plays;
  };
  CHECK_FALSE(says_play(1));
  CHECK(says_play(3));
}

TEST_CASE("Saturn's CD block: the drive pauses while there is no room for sectors", "[saturn_cd]") {
  constexpr unsigned kBusy = 0, kPause = 1;
  Bench bench(300);
  bench.drive->set_disc(&bench.disc);
  bench.run(SaturnCd::kClockHz * 3);
  bench.command({0x48FC, 0, 0, 0});
  bench.command({0x3000, 0, 0, 0});
  const auto status = [&bench] { return bench.command({0, 0, 0, 0})[0] >> 8 & 15U; };
  bench.command({0x1080, 150, 0x80, 280});
  REQUIRE(bench.wait(8)); // full
  bench.run(SaturnCd::kClockHz / 10);
  CHECK(status() == kPause);
  bench.drive->write(0x08, 0xFFFB, bench.clock);
  bench.command({0x4804, 0, 0, 0});
  const std::int64_t begun = bench.clock;
  CHECK(status() == kBusy);
  REQUIRE(bench.wait(4)); // the next sector, after a seek
  const std::int64_t milliseconds = (bench.clock - begun) * 1000 / SaturnCd::kClockHz;
  CHECK(milliseconds >= 80);
  CHECK(milliseconds <= 130);
}

TEST_CASE("Saturn's CD block: the drive takes its time to another place", "[saturn_cd]") {
  Bench bench;
  bench.drive->set_disc(&bench.disc);
  bench.run(SaturnCd::kClockHz * 3);
  bench.command({0x48FC, 0, 0, 0});
  bench.command({0x3000, 0, 0, 0});
  bench.command({0x1080, 150 + 4, 0x80, 1});
  const std::int64_t begun = bench.clock;
  REQUIRE(bench.wait(4)); // a sector is there
  const std::int64_t milliseconds = (bench.clock - begun) * 1000 / SaturnCd::kClockHz;
  CHECK(milliseconds >= 105);
  CHECK(milliseconds <= 115);
}
