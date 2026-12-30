// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/controllers/lisa_fdc/lisa_fdc.h"
#include "emu/state_archive.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <vector>

namespace {

using vitrine::devices::LisaDiskController;
using vitrine::devices::Sony35Drive;
using Board = LisaDiskController::Board;

constexpr std::uint32_t kMachineClock = 5'093'760;

std::vector<std::uint8_t> rom(std::initializer_list<std::uint8_t> program) {
  std::vector<std::uint8_t> bytes(LisaDiskController::kRomBytes, 0xea);
  std::ranges::copy(program, bytes.begin());
  bytes[0xffc] = 0x00;
  bytes[0xffd] = 0x10;
  return bytes;
}

} // namespace

TEST_CASE("Lisa disk controller: its lines and its memory on the IWM board", "[lisa_fdc]") {
  // LDA 3; STA 81D; STA 81F; ADC #1; STA 4; JMP self
  LisaDiskController board(Board::kIwm,
                           rom({0xad, 0x03, 0x00, 0x8d, 0x1d, 0x08, 0x8d, 0x1f, 0x08, 0x18, 0x69, 0x01, 0x8d, 0x04, 0x00,
                                0x4c, 0x0f, 0x10}),
                           {}, kMachineClock);
  board.write(3, 41);
  CHECK_FALSE(board.ready());
  board.run_to(200);
  CHECK(board.ready());
  CHECK(board.interrupt());
  CHECK(board.read(4) == 42);
}

TEST_CASE("Lisa disk controller: it can keep its memory to itself", "[lisa_fdc]") {
  // STA base+19; LDX #0; loop: DEX; BNE loop; STA base+18; JMP self
  for (const Board kind : {Board::kIwm, Board::kLisaLite}) {
    const std::uint8_t page = kind == Board::kIwm ? 0x08 : 0x04;
    LisaDiskController board(kind,
                             rom({0x8d, 0x19, page, 0xa2, 0x00, 0xca, 0xd0, 0xfd, 0x8d, 0x18, page, 0x4c, 0x0b, 0x10}),
                             std::vector<std::uint8_t>(LisaDiskController::kSequencerBytes, 0), kMachineClock);
    CHECK_FALSE(board.locked());
    board.run_to(200);
    CHECK(board.locked());
    board.run_to(6000);  // 1290 cycles at 2 MHz have passed
    CHECK_FALSE(board.locked());
  }
}

TEST_CASE("Lisa disk controller: the speed register's scale", "[lisa_fdc]") {
  // LDA #C0; STA 820; JMP self
  LisaDiskController board(Board::kIwm, rom({0xa9, 0xc0, 0x8d, 0x20, 0x08, 0x4c, 0x05, 0x10}), {}, kMachineClock);
  Sony35Drive drive(Sony35Drive::Model::k400K, LisaDiskController::kDriveClock);
  board.connect(&drive);
  board.run_to(200);
  // the controller's own first guess for cylinders 16 to 31, whose speed is 429 rpm
  CHECK(drive.speed() > 427'000);
  CHECK(drive.speed() < 431'000);
}

TEST_CASE("Lisa disk controller: the Lisa Lite adapter takes the speed from PH0", "[lisa_fdc]") {
  // LDX #7; LDA #C0; loop: STA 400; ASL; BCC +3; STA 401; STA 417; STA 416; DEX; BPL loop; JMP self
  LisaDiskController board(Board::kLisaLite,
                           rom({0xa2, 0x07, 0xa9, 0xc0, 0x8d, 0x00, 0x04, 0x0a, 0x90, 0x03, 0x8d, 0x01, 0x04, 0x8d, 0x17,
                                0x04, 0x8d, 0x16, 0x04, 0xca, 0x10, 0xee, 0x4c, 0x16, 0x10}),
                           std::vector<std::uint8_t>(LisaDiskController::kSequencerBytes, 0), kMachineClock);
  Sony35Drive drive(Sony35Drive::Model::k400K, LisaDiskController::kDriveClock);
  board.connect(&drive);
  board.run_to(1000);
  CHECK(drive.speed() > 427'000);
  CHECK(drive.speed() < 431'000);
}

TEST_CASE("Lisa disk controller: it runs at 2 MHz whatever the steps", "[lisa_fdc]") {
  LisaDiskController board(Board::kIwm, rom({0x4c, 0x00, 0x10}), {}, kMachineClock);
  for (std::uint64_t time = 0; time <= kMachineClock; time += 224) {
    board.run_to(time);
  }
  board.run_to(kMachineClock);
  CHECK(board.drive_time() == LisaDiskController::kDriveClock);
}

TEST_CASE("Lisa disk controller: reset clears its status and control lines", "[lisa_fdc]") {
  // Set the locked, ready and interrupt latches, then reset the 6504 and the board.
  LisaDiskController board(Board::kIwm,
                           rom({0xa9, 0x29, 0x8d, 0x19, 0x08, 0x8d, 0x1d, 0x08, 0x8d, 0x1f, 0x08, 0x4c, 0x03, 0x10}),
                           {}, kMachineClock);
  board.run_to(200);
  REQUIRE(board.locked());
  REQUIRE(board.ready());
  REQUIRE(board.interrupt());

  board.reset();
  CHECK_FALSE(board.locked());
  CHECK_FALSE(board.ready());
  CHECK_FALSE(board.interrupt());
}

TEST_CASE("Lisa disk controller: shared RAM wraps at 1 KB", "[lisa_fdc]") {
  LisaDiskController board(Board::kIwm, rom({0x4c, 0x00, 0x10}), {}, kMachineClock);
  // Address 1027 on the 68000 bus is address 3 in the 1 KB shared memory.
  board.write(LisaDiskController::kRamBytes + 3, 0x6a);
  CHECK(board.read(3) == 0x6a);
  CHECK(board.ram()[3] == 0x6a);
  board.write(1024 - 1, 0xa5);
  CHECK(board.read(2047) == 0xa5);
}

TEST_CASE("Lisa disk controller: Lisa Lite clear addresses drop their latches", "[lisa_fdc]") {
  // Each odd address sets a latch and the following even address clears it.
  LisaDiskController board(Board::kLisaLite,
                           rom({0xa9, 0x01, 0x8d, 0x19, 0x04, 0x8d, 0x1d, 0x04, 0x8d, 0x1f, 0x04, 0x8d,
                                0x18, 0x04, 0x8d, 0x1c, 0x04, 0x8d, 0x1e, 0x04, 0x4c, 0x03, 0x10}),
                           std::vector<std::uint8_t>(LisaDiskController::kSequencerBytes, 0), kMachineClock);
  board.run_to(1000);
  CHECK_FALSE(board.locked());
  CHECK_FALSE(board.ready());
  CHECK_FALSE(board.interrupt());
}

TEST_CASE("Lisa disk controller: its Lisa Lite latch addresses set independently", "[lisa_fdc]") {
  LisaDiskController board(Board::kLisaLite,
                           rom({0xa9, 0x01, 0x8d, 0x19, 0x04, 0x8d, 0x1d, 0x04, 0x8d, 0x1f, 0x04, 0x4c, 0x03, 0x10}),
                           std::vector<std::uint8_t>(LisaDiskController::kSequencerBytes, 0), kMachineClock);
  board.run_to(1000);
  CHECK(board.locked());
  CHECK(board.ready());
  CHECK(board.interrupt());
}

TEST_CASE("Lisa disk controller: savestate in the middle of lock continues alike", "[lisa_fdc]") {
  // STA 0819 holds DIS on for this loop; STA 0818 releases it after 1290 CPU cycles.
  const std::vector<std::uint8_t> program =
      rom({0x8d, 0x19, 0x08, 0xa2, 0x00, 0xca, 0xd0, 0xfd, 0x8d, 0x18, 0x08, 0x4c, 0x0b, 0x10});
  LisaDiskController first(Board::kIwm, program, {}, kMachineClock);
  LisaDiskController second(Board::kIwm, program, {}, kMachineClock);
  first.run_to(200);
  second.run_to(200);
  REQUIRE(first.locked());
  REQUIRE(second.locked());

  std::vector<std::byte> saved;
  auto writer = vitrine::emu::StateArchive::writer(saved);
  first.sync_state(writer);

  auto reader = vitrine::emu::StateArchive::reader(saved);
  second.sync_state(reader);
  reader.finish();

  first.run_to(6000);
  second.run_to(6000);
  CHECK_FALSE(first.locked());
  CHECK_FALSE(second.locked());
  CHECK(first.read(4) == second.read(4));
  CHECK(first.pc() == second.pc());
  CHECK(first.ready() == second.ready());
  CHECK(first.interrupt() == second.interrupt());
}
