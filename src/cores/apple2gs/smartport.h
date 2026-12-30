// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/hard_disk/apple_blocks/block_disk.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <span>

namespace vitrine::cores::apple2gs {

using BlockDisk = devices::AppleBlockDisk;

// Hard disks on the disk port's SmartPort bus, as intelligent devices: they talk to the firmware in packets of
// disk-coded bytes (Apple IIGS Firmware Reference, chapter 7, and the Apple IIc's SmartPort bus description).
//
// The bus borrows the Disk II's lines. Phases 1 and 3 high together enable it, phase 0 is the host's request (REQ),
// phases 0 and 2 alone reset it, and the sense line is the device's acknowledge (ACK): high when it is ready, low once
// a packet has gone over.
class SmartPortDisks {
public:
  static constexpr int kUnits = 2;

  void set_disk(int unit, BlockDisk* disk) { units_[static_cast<std::size_t>(unit)].disk = disk; }
  void reset();

  void set_phases(std::uint8_t phases, std::uint64_t time);
  // The bus is enabled and there is a device on it.
  [[nodiscard]] bool selected() const { return enabled_ && present(); }
  [[nodiscard]] bool acknowledge(std::uint64_t time) const;
  // A bit the host writes, and the transitions a device sends. `cell` is a bit's time.
  void receive_bit(bool one);
  bool next_flux(std::uint64_t from, std::uint64_t to, std::uint64_t cell, std::uint64_t& at) const;
  // Whether the last packet moved a block, for the drive light; it stays on for a moment.
  [[nodiscard]] bool busy(std::uint64_t time) const { return time < busy_until_; }

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr std::size_t kMaxData = 767;
  static constexpr std::size_t kMaxPacket = 960;

  enum class State : std::uint8_t {
    Idle, // ready for a command
    Receiving,
    Received,  // a packet is in, and the host still has REQ high
    AwaitData, // ready for the data that goes with the command
    Reply,     // the reply waits for REQ
    Sending    // until REQ falls
  };

  struct Unit {
    BlockDisk* disk = nullptr;
    std::uint8_t address = 0; // given by INIT; 0 until then
  };

  [[nodiscard]] bool present() const { return units_[0].disk != nullptr || units_[1].disk != nullptr; }
  void take_byte(std::uint8_t value);
  void packet_received();
  void request_ended(std::uint64_t time);
  void run_command(std::uint64_t time);
  void run_data(std::uint64_t time);
  void initialise(std::uint8_t address);
  void send_status(Unit& unit, std::uint8_t code);
  void reply(std::uint8_t type, std::uint8_t status, std::span<const std::uint8_t> data);
  [[nodiscard]] Unit* addressed(std::uint8_t address);

  std::array<Unit, kUnits> units_{};
  bool enabled_ = false, request_ = false;
  State state_ = State::Idle;

  // The packet coming in: the header, then the body.
  std::uint8_t shift_ = 0;
  bool in_packet_ = false;
  std::array<std::uint8_t, kMaxPacket> packet_{};
  std::uint32_t received_ = 0, expected_ = 0;
  bool good_ = false; // its checksum was right
  std::array<std::uint8_t, kMaxData> data_{};
  std::uint32_t data_length_ = 0;
  std::array<std::uint8_t, 9> command_{}; // while its data comes
  std::uint8_t command_address_ = 0;

  // The packet going out.
  std::array<std::uint8_t, kMaxPacket> output_{};
  std::uint32_t output_length_ = 0;
  std::uint64_t sending_since_ = 0;
  std::uint64_t busy_until_ = 0;
  mutable std::uint64_t cell_ = 56; // the bit time the host last read with
};

} // namespace vitrine::cores::apple2gs
