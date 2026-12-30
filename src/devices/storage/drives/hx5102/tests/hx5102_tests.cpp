// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders:Michael Zapf
// Derived from: MAME @ db241df3f0 src/devices/bus/hexbus/hx5102.cpp
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#include "devices/storage/drives/hx5102/hx5102.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

using vitrine::devices::FluxDisk;
using vitrine::devices::Hexbus;
using vitrine::devices::Hx5102;
using vitrine::devices::MfmTrack;
using vitrine::devices::MfmTrackWriter;

TEST_CASE("HX5102 ROM and RAM memory map", "[hx5102]") {
  Hexbus bus;
  std::vector<std::uint8_t> rom(Hx5102::kRomBytes, 0xA5);
  rom[0] = 0x12;
  rom[Hx5102::kRomBytes - 1] = 0x34;
  Hx5102 drive(std::move(rom), bus, 1);

  CHECK(drive.peek(0x0000) == 0x12);
  CHECK(drive.peek(0x3FFF) == 0x34);
  CHECK(drive.peek(0x4000) == 0x12); // address 4000 is a mirror of the ROM's first byte
  CHECK(drive.peek(0xE000) == 0);
  vitrine::devices::hx5102_detail::Link{&drive}.write(0xE123, 0xC7);
  CHECK(drive.peek(0xE123) == 0xC7);
  CHECK(drive.peek(0xC000) == 0);
  drive.power_on();
  CHECK(drive.peek(0xE123) == 0);
}

TEST_CASE("HX5102 disk drive: first and last medium tracks, missing and protected", "[hx5102]") {
  Hexbus bus;
  Hx5102 drive(std::vector<std::uint8_t>(Hx5102::kRomBytes, 0), bus, 1);
  auto disk = std::make_shared<FluxDisk>();
  disk->declare_geometry(40, 2);
  MfmTrackWriter first;
  first.write_bytes(std::vector<std::uint8_t>{0x11, 0x22, 0x33, 0x44});
  MfmTrackWriter last;
  last.write_bytes(std::vector<std::uint8_t>{0xAA, 0xBB, 0xCC, 0xDD});
  disk->set_track(0, 0, first.build());
  disk->set_track(39, 1, last.build());
  drive.drive(0).disk = disk;

  CHECK(drive.drive(0).side_count() == 2);
  CHECK(drive.drive(0).current_track(0)->cell_count() > 0);
  drive.drive(0).seek_to(39);
  CHECK(drive.drive(0).current_track(1)->cell_count() > 0);
  drive.drive(0).seek_to(40);
  CHECK(drive.drive(0).current_cylinder() == 40); // beyond the nominal 40 cylinders is permitted for overshoot

  disk->write_protected = true;
  CHECK(drive.drive(0).write_protected());
  drive.drive(1).disk.reset();
  CHECK_FALSE(drive.drive(1).ready());
}

TEST_CASE("HX5102 state round-trips RAM and drive position", "[hx5102]") {
  Hexbus bus;
  Hx5102 a(std::vector<std::uint8_t>(Hx5102::kRomBytes, 0), bus, 1);
  vitrine::devices::hx5102_detail::Link{&a}.write(0xE000, 0x6D);
  a.drive(0).seek_to(17);
  std::vector<std::byte> bytes;
  auto writer = vitrine::emu::StateArchive::writer(bytes);
  a.sync_state(writer);

  Hexbus other_bus;
  Hx5102 b(std::vector<std::uint8_t>(Hx5102::kRomBytes, 0), other_bus, 1);
  auto reader = vitrine::emu::StateArchive::reader(bytes);
  b.sync_state(reader);
  CHECK(b.peek(0xE000) == 0x6D);
  CHECK(b.drive(0).current_cylinder() == 17);
  b.power_on();
  CHECK(b.peek(0xE000) == 0);
  CHECK(b.drive(0).current_cylinder() == 17); // the power moves no head
}

TEST_CASE("HX5102 reset presents 8272A ready and no interrupt", "[hx5102]") {
  Hexbus bus;
  Hx5102 drive(std::vector<std::uint8_t>(Hx5102::kRomBytes, 0), bus, 1);
  vitrine::devices::hx5102_detail::Link link{&drive};

  CHECK(link.read(0xF7E0) == 0x80); // MSR RQM; neither busy nor DMA execution
  CHECK(link.read(0xF7E4) == 0xFF); // no result/data byte
  CHECK(link.read(0xF7E2) == 0xFF);
  CHECK(link.read(0xF7EA) == 0xFF);
  CHECK_FALSE(link.cru_read(0x17E0 / 2));
  CHECK_FALSE(link.cru_read(0x17E0 / 2 + 1));
  CHECK_FALSE(link.cru_read(0x17E0 / 2 + 2));
  CHECK(link.cru_read(0x17E0 / 2 + 4)); // four 40-track switches are closed
}

TEST_CASE("HX5102 motor and watch lines use rising-edge one-shots", "[hx5102]") {
  Hexbus bus;
  Hx5102 drive(std::vector<std::uint8_t>(Hx5102::kRomBytes, 0), bus, 1);
  vitrine::devices::hx5102_detail::Link link{&drive};
  const int motor_line = 0x17E0 / 2 + 1;
  const int watch_line = 0x17E0 / 2 + 6;

  link.cru_write(motor_line, true);
  link.cru_write(watch_line, true);
  CHECK(link.cru_read(motor_line));
  CHECK(link.cru_read(watch_line));

  // Falling the output does not discharge the 74123 one-shot.
  link.cru_write(motor_line, false);
  link.cru_write(watch_line, false);
  CHECK(link.cru_read(motor_line));
  CHECK(link.cru_read(watch_line));

  drive.step();
  CHECK(link.cru_read(motor_line));
  CHECK(link.cru_read(watch_line));
}

TEST_CASE("HX5102 SPECIFY state continues alike after a half-command restore", "[hx5102]") {
  Hexbus bus;
  Hx5102 a(std::vector<std::uint8_t>(Hx5102::kRomBytes, 0), bus, 1);
  vitrine::devices::hx5102_detail::Link a_link{&a};
  a_link.write(0xF7E8, 0x03); // SPECIFY
  a_link.write(0xF7E8, 0x1A); // first of its two parameters

  std::vector<std::byte> bytes;
  auto writer = vitrine::emu::StateArchive::writer(bytes);
  a.sync_state(writer);

  Hexbus other_bus;
  Hx5102 b(std::vector<std::uint8_t>(Hx5102::kRomBytes, 0), other_bus, 1);
  auto reader = vitrine::emu::StateArchive::reader(bytes);
  b.sync_state(reader);
  vitrine::devices::hx5102_detail::Link b_link{&b};

  // 0x91 is HLT 9 and ND 1: HLT uses the high nibble and DMA mode uses bit 0.
  a_link.write(0xF7E8, 0x91);
  b_link.write(0xF7E8, 0x91);
  a.step();
  b.step();

  CHECK(a_link.read(0xF7E0) == b_link.read(0xF7E0));
  CHECK(a_link.read(0xF7E0) == 0x80); // SPECIFY has no result; RQM is the idle request
  CHECK(a_link.cru_read(0x17E0 / 2) == b_link.cru_read(0x17E0 / 2));
}
