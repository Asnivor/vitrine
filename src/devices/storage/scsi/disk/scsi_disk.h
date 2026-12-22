// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/ata/ata_device.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <span>

namespace vitrine::devices {

// The bus lines an initiator drives, and those a target does (true: asserted, which is low on the cable).
struct ScsiInitiatorLines {
  bool reset = false;
  bool busy = false;
  bool select = false;
  bool attention = false;
  bool acknowledge = false;
  std::uint8_t data = 0;
};
struct ScsiTargetLines {
  bool busy = false;
  bool request = false;
  bool message = false;
  bool command = false;  // C/D
  bool input = false;    // I/O
  std::uint8_t data = 0;
  // the phase as a controller's registers number it: MSG, C/D, I/O
  [[nodiscard]] int phase() const { return (message ? 4 : 0) | (command ? 2 : 0) | (input ? 1 : 0); }
};

// A SCSI-1 hard disk of 512-byte sectors, answering on the bus at one ID (README.md): selection, the message,
// command, data and status phases by REQ and ACK, and the commands a computer of the middle 1980s sends.
class ScsiDisk {
public:
  // `clock`: what the times count, in hertz.
  ScsiDisk(int id, std::uint32_t clock) : id_(id), clock_(clock) {}

  // The disk; null for a drive that is not there (it never answers).
  void attach(AtaImage* image);
  [[nodiscard]] bool attached() const { return image_ != nullptr; }
  void set_write_protected(bool on) { write_protected_ = on; }

  // The initiator's lines have changed, or time has passed.
  void update(const ScsiInitiatorLines& bus, std::uint64_t now);
  [[nodiscard]] const ScsiTargetLines& lines() const { return lines_; }

  [[nodiscard]] bool busy() const { return state_ != State::kFree; }
  // Sectors read and written since power on, for a drive light. Not state.
  [[nodiscard]] std::uint64_t accesses() const { return accesses_; }

  void sync_state(emu::StateArchive& archive);

private:
  enum class State : std::uint8_t {
    kFree,
    kSelected,  // BSY is up; waiting for SEL to go
    kMessageOut,
    kCommand,
    kDataIn,
    kDataOut,
    kStatus,
    kMessageIn
  };

  void enter(State state, std::uint64_t now, std::uint64_t delay = 0);
  void byte_taken(std::uint64_t now);           // the initiator has the byte
  void byte_given(std::uint8_t value, std::uint64_t now);
  void present();
  void run_command(std::uint64_t now);
  void start_transfer(bool write, std::uint32_t lba, std::uint32_t blocks, std::uint64_t now);
  void reply(std::span<const std::uint8_t> bytes, std::size_t limit, std::uint64_t now);
  void finish(std::uint64_t now);
  void fail(std::uint8_t key, std::uint8_t code, std::uint64_t now);
  void inquiry(std::uint64_t now);
  void mode_sense(std::uint64_t now);
  void data_received(std::uint64_t now);
  [[nodiscard]] std::uint64_t seek_time(std::uint32_t lba) const;

  int id_;
  std::uint32_t clock_;
  AtaImage* image_ = nullptr;
  bool write_protected_ = false;

  State state_ = State::kFree;
  ScsiTargetLines lines_;
  bool acknowledged_ = false;      // ACK as last seen
  std::uint64_t ready_time_ = 0;   // REQ waits for this
  std::array<std::uint8_t, 10> command_{};
  std::array<std::uint8_t, AtaImage::kSectorSize> buffer_{};
  std::uint32_t position_ = 0;     // in the phase under way
  std::uint32_t length_ = 0;
  bool sectors_ = false;           // the data phase is the disk's sectors, not parameters
  std::uint32_t lba_ = 0;
  std::uint32_t head_ = 0;         // the sector after the last one used
  std::uint8_t status_ = 0;
  std::uint8_t sense_key_ = 0;
  std::uint8_t sense_code_ = 0;
  std::uint64_t accesses_ = 0;
};

} // namespace vitrine::devices
