// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/tape/formats/tape_formats.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <vector>

using namespace vitrine::devices;

namespace {

void put16(std::vector<std::uint8_t>& bytes, std::uint16_t value) {
  bytes.push_back(static_cast<std::uint8_t>(value));
  bytes.push_back(static_cast<std::uint8_t>(value >> 8));
}

void put24(std::vector<std::uint8_t>& bytes, std::uint32_t value) {
  put16(bytes, static_cast<std::uint16_t>(value));
  bytes.push_back(static_cast<std::uint8_t>(value >> 16));
}

void put32(std::vector<std::uint8_t>& bytes, std::uint32_t value) {
  put16(bytes, static_cast<std::uint16_t>(value));
  put16(bytes, static_cast<std::uint16_t>(value >> 16));
}

std::vector<std::uint8_t> tzx_header() { return {'Z', 'X', 'T', 'a', 'p', 'e', '!', 0x1A, 1, 20}; }

void add_pure_tone(std::vector<std::uint8_t>& tzx, std::uint16_t period, std::uint16_t count) {
  tzx.push_back(0x12);
  put16(tzx, period);
  put16(tzx, count);
}

const TapeBlock* block_of_type(const std::vector<TapeBlock>& blocks, TapeBlockType type) {
  for (const auto& block : blocks) {
    if (block.type == type) {
      return &block;
    }
  }
  return nullptr;
}

} // namespace

TEST_CASE("TZX block 10: standard-speed data uses ROM pilot, sync and bit widths", "[tzx]") {
  SECTION("a header flag selects the 8063-pulse pilot") {
    auto tzx = tzx_header();
    tzx.push_back(0x10);
    put16(tzx, 100);
    put16(tzx, 1);
    tzx.push_back(0x00);
    const auto blocks = read_tzx(tzx);
    REQUIRE(blocks.size() == 2);
    const auto& block = blocks.front();
    CHECK(block.type == TapeBlockType::StandardSpeedData);
    CHECK(block.block_id == 0x10);
    CHECK(block.data == std::vector<std::uint8_t>{0x00});
    // TZX 1.20 section 10: 8063 x 2168 T-states, sync 667/735, two 855/1710 half-periods per bit.
    REQUIRE(block.periods.size() == 8063 + 2 + 16 + 2);
    CHECK(block.periods.front() == 2168);
    CHECK(block.periods[8062] == 2168);
    CHECK(block.periods[8063] == 667);
    CHECK(block.periods[8064] == 735);
    CHECK(block.periods[8065] == 855);
    CHECK(block.periods.back() == 345946); // the rest of the 100 ms pause at 3,494,400 T-states a second
  }

  SECTION("a data flag at or above 128 selects the 3223-pulse pilot") {
    auto tzx = tzx_header();
    tzx.push_back(0x10);
    put16(tzx, 100);
    put16(tzx, 1);
    tzx.push_back(0x80);
    const auto blocks = read_tzx(tzx);
    REQUIRE_FALSE(blocks.empty());
    const auto& block = blocks.front();
    REQUIRE(block.periods.size() >= 3223 + 2 + 16);
    CHECK(block.periods.size() == 3223 + 2 + 16 + 2);
    CHECK(block.periods[3222] == 2168);
    CHECK(block.periods[3223] == 667);
    CHECK(block.periods[3224] == 735);
  }

  SECTION("pause zero means stop the tape") {
    auto tzx = tzx_header();
    tzx.push_back(0x10);
    put16(tzx, 0);
    put16(tzx, 1);
    tzx.push_back(0x00);
    const auto blocks = read_tzx(tzx);
    REQUIRE(blocks.size() == 2);
    CHECK(blocks[0].pause_ms == 1000);
  }
}

TEST_CASE("TZX blocks 11 to 15: turbo and direct pulse forms honour their fields", "[tzx]") {
  SECTION("11 turbo data uses every timing and the last-byte bit count") {
    auto tzx = tzx_header();
    tzx.push_back(0x11);
    put16(tzx, 100);
    put16(tzx, 111);
    put16(tzx, 222);
    put16(tzx, 333);
    put16(tzx, 666);
    put16(tzx, 3);
    tzx.push_back(5);
    put16(tzx, 20);
    put24(tzx, 1); // the data length is three bytes
    tzx.push_back(0xA5);
    const auto blocks = read_tzx(tzx);
    REQUIRE_FALSE(blocks.empty());
    const auto& block = blocks.front();
    CHECK(block.type == TapeBlockType::TurboSpeedData);
    CHECK(block.data == std::vector<std::uint8_t>{0xA5});
    // 3 pilot, 2 sync, 5 used bits at two pulses each, then the 20 ms pause.
    REQUIRE(block.periods.size() == 3 + 2 + 10 + 2);
    CHECK(block.periods.front() == 100);
    CHECK(block.periods[2] == 100);
    CHECK(block.periods[3] == 111);
    CHECK(block.periods[4] == 222);
  }

  SECTION("12 pure tone alternates levels") {
    auto tzx = tzx_header();
    add_pure_tone(tzx, 500, 4);
    const auto blocks = read_tzx(tzx);
    const auto* block = block_of_type(blocks, TapeBlockType::PureTone);
    REQUIRE(block != nullptr);
    REQUIRE(block->periods.size() == 4);
    CHECK(block->periods == std::vector<int>{500, 500, 500, 500});
    CHECK(block->levels == std::vector<std::uint8_t>{1, 0, 1, 0});
  }

  SECTION("13 pulse sequence uses each listed period") {
    auto tzx = tzx_header();
    tzx.push_back(0x13);
    tzx.push_back(3);
    put16(tzx, 100);
    put16(tzx, 200);
    put16(tzx, 300);
    const auto blocks = read_tzx(tzx);
    const auto* block = block_of_type(blocks, TapeBlockType::PulseSequence);
    REQUIRE(block != nullptr);
    CHECK(block->periods == std::vector<int>{100, 200, 300});
    CHECK(block->levels == std::vector<std::uint8_t>{1, 0, 1});
  }

  SECTION("14 pure data has no pilot or sync") {
    auto tzx = tzx_header();
    tzx.push_back(0x14);
    put16(tzx, 333);
    put16(tzx, 666);
    tzx.push_back(5);
    put16(tzx, 20);
    put24(tzx, 1); // the data length is three bytes
    tzx.push_back(0xA5);
    const auto blocks = read_tzx(tzx);
    const auto* block = block_of_type(blocks, TapeBlockType::PureData);
    REQUIRE(block != nullptr);
    REQUIRE(block->periods.size() == 10 + 2);
    CHECK(block->periods.front() == 666);
    CHECK(block->periods[1] == 666);
  }

  SECTION("15 direct recording emits one period per used sample") {
    auto tzx = tzx_header();
    tzx.push_back(0x15);
    put16(tzx, 50);
    put16(tzx, 0);
    tzx.push_back(5);
    put24(tzx, 1); // the data length is three bytes
    tzx.push_back(0xA5);
    const auto blocks = read_tzx(tzx);
    const auto* block = block_of_type(blocks, TapeBlockType::DirectRecording);
    REQUIRE(block != nullptr);
    CHECK(block->periods == std::vector<int>{50, 50, 50, 50, 50});
    CHECK(block->levels == std::vector<std::uint8_t>{1, 0, 1, 0, 0});
  }
}

TEST_CASE("TZX blocks 18 and 19: CSW and generalized data are decoded", "[tzx]") {
  SECTION("18 CSW RLE data becomes pulses and a closing period") {
    auto tzx = tzx_header();
    tzx.push_back(0x18);
    put32(tzx, 12);
    put16(tzx, 10);
    put24(tzx, 44100);
    tzx.push_back(1);
    put32(tzx, 2);
    tzx.push_back(20);
    tzx.push_back(10);
    const auto blocks = read_tzx(tzx);
    const auto* block = block_of_type(blocks, TapeBlockType::CswRecording);
    REQUIRE(block != nullptr);
    REQUIRE(block->periods.size() == 5);
    // Samples to T-states at the tape clock (69,888 x 50 = 3,494,400 a second), rounded down.
    CHECK(block->periods[0] == 20 * 3'494'400 / 44100);
    CHECK(block->periods[1] == 10 * 3'494'400 / 44100);
    CHECK(block->periods[2] == 349440);
  }

  SECTION("19 generalized pilot and data symbols use their tables") {
    auto tzx = tzx_header();
    std::vector<std::uint8_t> body;
    put16(body, 0);
    put32(body, 1);
    body.push_back(1);
    body.push_back(1);
    put32(body, 8);
    body.push_back(2);
    body.push_back(2);
    body.push_back(0);
    put16(body, 1000);
    body.push_back(0);
    put16(body, 4);
    body.push_back(0);
    put16(body, 300);
    put16(body, 300);
    body.push_back(0);
    put16(body, 600);
    put16(body, 600);
    body.push_back(0xA5);
    tzx.push_back(0x19);
    put32(tzx, static_cast<std::uint32_t>(body.size()));
    tzx.insert(tzx.end(), body.begin(), body.end());
    const auto blocks = read_tzx(tzx);
    const auto* block = block_of_type(blocks, TapeBlockType::GeneralizedData);
    REQUIRE(block != nullptr);
    // TZX 1.20 generalized data: 0xA5 is 1010 0101, and two table entries emit 300/600 pulses.
    CHECK(block->periods == std::vector<int>{1000, 1000, 1000, 1000, 600, 600, 300, 300, 600, 600,
                                             300,  300,  300,  300,  600, 600, 300, 300, 600, 600});
  }
}

TEST_CASE("TZX block 20: pauses and stop-the-tape", "[tzx]") {
  SECTION("a positive pause ends low after a 1 ms opposite-level edge") {
    auto tzx = tzx_header();
    tzx.push_back(0x20);
    put16(tzx, 100);
    const auto blocks = read_tzx(tzx);
    const auto* block = block_of_type(blocks, TapeBlockType::PauseOrStop);
    REQUIRE(block != nullptr);
    REQUIRE(block->periods.size() == 2);
    CHECK(block->pause_ms == 100);
    // The tape clock is 3,494,400 T-states a second (69,888 x 50): 1 ms is 3,494, the rest of 100 ms 345,946.
    CHECK(block->periods[0] == 3494);
    CHECK(block->periods[1] == 345946);
    CHECK(block->levels == std::vector<std::uint8_t>{1, 0});
  }

  SECTION("zero is stop the tape") {
    auto tzx = tzx_header();
    tzx.push_back(0x20);
    put16(tzx, 0);
    const auto blocks = read_tzx(tzx);
    REQUIRE_FALSE(blocks.empty());
    const auto* block = block_of_type(blocks, TapeBlockType::PauseOrStop);
    REQUIRE(block != nullptr);
    CHECK(block->command == TapeCommand::StopTheTape);
  }
}

TEST_CASE("TZX control-flow blocks are expanded or consumed", "[tzx]") {
  SECTION("21 group start and 22 group end are kept as markers, with the following data intact") {
    auto tzx = tzx_header();
    tzx.push_back(0x21);
    tzx.push_back(4);
    tzx.insert(tzx.end(), {'T', 'e', 's', 't'});
    tzx.push_back(0x22);
    add_pure_tone(tzx, 600, 2);
    const auto blocks = read_tzx(tzx);
    CHECK(block_of_type(blocks, TapeBlockType::GroupStart) != nullptr);
    CHECK(block_of_type(blocks, TapeBlockType::GroupEnd) != nullptr);
    const auto* tone = block_of_type(blocks, TapeBlockType::PureTone);
    REQUIRE(tone != nullptr);
    CHECK(tone->periods == std::vector<int>{600, 600});
  }

  SECTION("23 jump offsets skip the indicated block") {
    auto tzx = tzx_header();
    tzx.push_back(0x23);
    put16(tzx, 2);
    add_pure_tone(tzx, 500, 1);
    add_pure_tone(tzx, 700, 1);
    const auto blocks = read_tzx(tzx);
    const auto* tone = block_of_type(blocks, TapeBlockType::PureTone);
    REQUIRE(tone != nullptr);
    CHECK(tone->periods == std::vector<int>{700});
  }

  SECTION("24 loop start and 25 loop end repeat the loop body") {
    auto tzx = tzx_header();
    tzx.push_back(0x24);
    put16(tzx, 3);
    add_pure_tone(tzx, 500, 1);
    tzx.push_back(0x25);
    const auto blocks = read_tzx(tzx);
    std::vector<int> periods;
    for (const auto& block : blocks) {
      if (block.type == TapeBlockType::PureTone) {
        periods.push_back(block.periods.front());
      }
    }
    CHECK(periods == std::vector<int>{500, 500, 500});
  }

  SECTION("26 call and 27 return expand the called sequence") {
    auto tzx = tzx_header();
    tzx.push_back(0x26);
    put16(tzx, 1);
    put16(tzx, 2);
    add_pure_tone(tzx, 500, 1);
    add_pure_tone(tzx, 600, 1);
    tzx.push_back(0x27);
    const auto blocks = read_tzx(tzx);
    std::vector<int> periods;
    for (const auto& block : blocks) {
      if (block.type == TapeBlockType::PureTone) {
        periods.push_back(block.periods.front());
      }
    }
    CHECK(periods == std::vector<int>{600, 500, 600});
  }

  SECTION("28 select takes its first choice") {
    auto tzx = tzx_header();
    tzx.push_back(0x28);
    put16(tzx, 7);
    tzx.push_back(1);
    put16(tzx, 2);
    tzx.push_back(3);
    tzx.insert(tzx.end(), {'A', ' ', ' '});
    add_pure_tone(tzx, 800, 1);
    add_pure_tone(tzx, 900, 1);
    const auto blocks = read_tzx(tzx);
    const auto* tone = block_of_type(blocks, TapeBlockType::PureTone);
    REQUIRE(tone != nullptr);
    CHECK(tone->periods == std::vector<int>{900});
  }
}

TEST_CASE("TZX blocks 2A and 2B affect stop and signal state", "[tzx]") {
  auto tzx = tzx_header();
  tzx.push_back(0x2A);
  put16(tzx, 0);
  const auto stopped = read_tzx(tzx);
  const auto* stop = block_of_type(stopped, TapeBlockType::StopTheTape48K);
  REQUIRE(stop != nullptr);
  CHECK(stop->command == TapeCommand::StopTheTape48K);

  tzx = tzx_header();
  tzx.push_back(0x2B);
  tzx.insert(tzx.end(), {0, 0, 0, 0, 1});
  add_pure_tone(tzx, 400, 1);
  const auto leveled = read_tzx(tzx);
  const auto* tone = block_of_type(leveled, TapeBlockType::PureTone);
  REQUIRE(tone != nullptr);
  // The set-level block establishes high; the next block's first edge goes low.
  CHECK(tone->levels == std::vector<std::uint8_t>{0});
}

TEST_CASE("TZX metadata and glue blocks keep or skip their payload", "[tzx]") {
  SECTION("30 text, 31 message and 32 archive info") {
    auto tzx = tzx_header();
    tzx.push_back(0x30);
    tzx.push_back(4);
    tzx.insert(tzx.end(), {'T', 'e', 's', 't'});
    tzx.push_back(0x31);
    tzx.push_back(2);
    tzx.push_back(3);
    tzx.insert(tzx.end(), {'A', 'B', 'C'});
    tzx.push_back(0x32);
    put16(tzx, 4);
    tzx.push_back(1);
    tzx.push_back(0);
    tzx.push_back(1);
    tzx.push_back('X');
    const auto blocks = read_tzx(tzx);
    const auto* text = block_of_type(blocks, TapeBlockType::TextDescription);
    REQUIRE(text != nullptr);
    REQUIRE_FALSE(text->info.empty());
    CHECK(text->info.back() == std::pair<TapeInfo, std::string>{TapeInfo::TextDescription, "Test"});
    CHECK(block_of_type(blocks, TapeBlockType::MessageBlock) != nullptr);
    CHECK(block_of_type(blocks, TapeBlockType::ArchiveInfo) != nullptr);
  }

  SECTION("33 hardware, 35 custom info and 5A glue are handled") {
    auto tzx = tzx_header();
    tzx.push_back(0x33);
    tzx.push_back(1);
    tzx.insert(tzx.end(), {1, 0, 1});
    tzx.push_back(0x35);
    tzx.insert(tzx.end(), {'V', 'I', 'T', 'R', 'I', 'N', 'E', ' ', ' ', ' ', ' ', ' ', ' ', ' ', ' ', ' '});
    put32(tzx, 1);
    tzx.push_back('Z');
    tzx.push_back(0x5A);
    tzx.insert(tzx.end(), 9, 0);
    add_pure_tone(tzx, 650, 1);
    const auto blocks = read_tzx(tzx);
    CHECK(block_of_type(blocks, TapeBlockType::HardwareType) != nullptr);
    CHECK(block_of_type(blocks, TapeBlockType::CustomInfo) != nullptr);
    CHECK(block_of_type(blocks, TapeBlockType::Glue) != nullptr);
    const auto* tone = block_of_type(blocks, TapeBlockType::PureTone);
    REQUIRE(tone != nullptr);
    CHECK(tone->periods == std::vector<int>{650});
  }

  SECTION("34 emulation info and 40 snapshot are skipped") {
    auto tzx = tzx_header();
    tzx.push_back(0x34);
    tzx.insert(tzx.end(), 8, 0);
    tzx.push_back(0x40);
    tzx.push_back(0);
    tzx.push_back(1);
    tzx.push_back(0);
    tzx.push_back(0);
    tzx.push_back('Z');
    add_pure_tone(tzx, 700, 1);
    const auto blocks = read_tzx(tzx);
    CHECK(block_of_type(blocks, TapeBlockType::EmulationInfo) != nullptr);
    CHECK(block_of_type(blocks, TapeBlockType::Snapshot) != nullptr);
    const auto* tone = block_of_type(blocks, TapeBlockType::PureTone);
    REQUIRE(tone != nullptr);
    CHECK(tone->periods == std::vector<int>{700});
  }
}

TEST_CASE("TZX block 4B: Kansas City Standard framing is handled", "[tzx]") {
  auto tzx = tzx_header();
  tzx.push_back(0x4B);
  put32(tzx, 14);
  put16(tzx, 10);
  put16(tzx, 100);
  put16(tzx, 4);
  put16(tzx, 200);
  put16(tzx, 400);
  tzx.push_back(0x11);
  tzx.push_back(0);
  tzx.push_back(0x54);
  tzx.push_back(0);
  const auto blocks = read_tzx(tzx);
  const auto* block = block_of_type(blocks, TapeBlockType::TurboSpeedData);
  REQUIRE(block != nullptr);
  CHECK(block->periods.front() == 100);
  CHECK_FALSE(block->periods.empty());
}

TEST_CASE("TZX unknown and truncated blocks are safe", "[tzx]") {
  SECTION("an unknown ID with a standard four-byte length is skipped") {
    auto tzx = tzx_header();
    tzx.push_back(0xFE);
    put32(tzx, 3);
    tzx.insert(tzx.end(), {1, 2, 3});
    add_pure_tone(tzx, 750, 1);
    const auto blocks = read_tzx(tzx);
    CHECK(block_of_type(blocks, TapeBlockType::Unsupported) != nullptr);
    const auto* tone = block_of_type(blocks, TapeBlockType::PureTone);
    REQUIRE(tone != nullptr);
    CHECK(tone->periods == std::vector<int>{750});
  }

  SECTION("a truncated known block throws TapeFormatError") {
    auto tzx = tzx_header();
    tzx.push_back(0x10);
    put16(tzx, 100);
    put16(tzx, 4);
    tzx.push_back(0xA5);
    CHECK_THROWS_AS(read_tzx(tzx), TapeFormatError);
  }

  SECTION("a truncated unknown length does not crash") {
    auto tzx = tzx_header();
    tzx.push_back(0xFE);
    tzx.push_back(0);
    CHECK_THROWS_AS(read_tzx(tzx), TapeFormatError);
  }

  SECTION("a huge CSW pulse count is refused") {
    auto tzx = tzx_header();
    tzx.push_back(0x18);
    put32(tzx, 10);
    put16(tzx, 10);
    put24(tzx, 44100);
    tzx.push_back(1);
    put32(tzx, 0xFFFFFFFFu);
    CHECK_THROWS_AS(read_tzx(tzx), TapeFormatError);
  }

  SECTION("a negative custom-info length is refused") {
    auto tzx = tzx_header();
    tzx.push_back(0x35);
    tzx.insert(tzx.end(), 16, 0);
    put32(tzx, 0xFFFFFFFFu);
    CHECK_THROWS_AS(read_tzx(tzx), TapeFormatError);
  }
}
