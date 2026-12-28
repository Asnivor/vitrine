// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <span>
#include <vector>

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
  bool command = false; // C/D
  bool input = false;   // I/O
  std::uint8_t data = 0;
  // the phase as a controller's registers number it: MSG, C/D, I/O
  [[nodiscard]] int phase() const { return (message ? 4 : 0) | (command ? 2 : 0) | (input ? 1 : 0); }
};

// A drive on a SCSI bus, answering at one ID by the bus's lines: selection, then the message, command, data and status
// phases by REQ and ACK (README.md). What the commands do is the drive's own: a hard disk's, a CD-ROM drive's.
class ScsiBusTarget {
public:
  ScsiBusTarget(const ScsiBusTarget&) = delete;
  ScsiBusTarget& operator=(const ScsiBusTarget&) = delete;

  // The initiator's lines have changed, or time has passed.
  void update(const ScsiInitiatorLines& bus, std::uint64_t now);
  [[nodiscard]] const ScsiTargetLines& lines() const { return lines_; }

  // Whether there is a drive: one that is not there never answers.
  [[nodiscard]] bool attached() const { return attached_; }
  [[nodiscard]] bool busy() const { return state_ != State::kFree; }
  // Blocks read and written since power on, for a drive light. Not state.
  [[nodiscard]] std::uint64_t accesses() const { return accesses_; }

protected:
  static constexpr std::uint8_t kIllegalRequest = 0x05;
  static constexpr std::uint8_t kBadOpcode = 0x20;
  static constexpr std::uint8_t kBadAddress = 0x21;
  static constexpr std::uint8_t kBadField = 0x24;
  static constexpr std::uint8_t kNoSuchUnit = 0x25;

  enum class State : std::uint8_t {
    kFree,
    kSelected, // BSY is up; waiting for SEL to go
    kMessageOut,
    kCommand,
    kDataIn,
    kDataOut,
    kStatus,
    kMessageIn
  };

  // `clock`: what the times count, in hertz. `buffer`: the largest block, in bytes.
  ScsiBusTarget(int id, std::uint32_t clock, std::size_t buffer) : id_(id), clock_(clock), buffer_(buffer) {}
  ~ScsiBusTarget() = default;

  // ---- what a drive does: called once a command, or once a block ----
  virtual void run_command(std::uint64_t now) = 0;
  // The block at `lba`, into buffer_.
  virtual void read_block(std::uint32_t lba) = 0;
  // buffer_ to the block at `lba`; sets the sense data if it can't be written.
  virtual void write_block(std::uint32_t /*lba*/) {}
  // The parameters that receive() asked for are in buffer_.
  virtual void take_parameters(std::span<const std::uint8_t> /*data*/) {}

  // ---- what it answers with ----
  void set_attached(bool on);
  [[nodiscard]] std::span<const std::uint8_t> command() const { return command_; }
  // The block addresses and counts of the commands of six and of ten bytes.
  [[nodiscard]] std::uint32_t lba6() const;
  [[nodiscard]] std::uint32_t lba10() const;
  [[nodiscard]] std::uint32_t blocks6() const { return command_[4] == 0 ? 256u : command_[4]; }
  [[nodiscard]] std::uint32_t blocks10() const { return (static_cast<std::uint32_t>(command_[7]) << 8) | command_[8]; }

  void reply(std::span<const std::uint8_t> bytes, std::size_t limit, std::uint64_t now);
  void request_sense(std::uint64_t now);
  void send_blocks(std::uint32_t lba, std::uint32_t blocks, std::uint64_t now, std::uint64_t delay);
  void take_blocks(std::uint32_t lba, std::uint32_t blocks, std::uint64_t now, std::uint64_t delay);
  void receive(std::uint32_t bytes, std::uint64_t now);
  void finish(std::uint64_t now);
  void fail(std::uint8_t key, std::uint8_t code, std::uint64_t now);
  void set_sense(std::uint8_t key, std::uint8_t code) {
    sense_key_ = key;
    sense_code_ = code;
  }
  void set_block_bytes(std::uint32_t bytes) { block_bytes_ = bytes; }
  [[nodiscard]] std::uint32_t block_bytes() const { return block_bytes_; }
  [[nodiscard]] std::uint32_t head() const { return head_; } // the block after the last one used
  [[nodiscard]] std::uint32_t clock() const { return clock_; }

  void sync_target(emu::StateArchive& archive);

private:
  void enter(State state, std::uint64_t now, std::uint64_t delay = 0);
  void byte_given(std::uint8_t value);
  void present();
  void data_received(std::uint64_t now);

  int id_;
  std::uint32_t clock_;
  bool attached_ = false;

  State state_ = State::kFree;
  ScsiTargetLines lines_;
  bool acknowledged_ = false;    // ACK as last seen
  std::uint64_t ready_time_ = 0; // REQ waits for this
  std::array<std::uint8_t, 12> command_{};

protected:
  std::vector<std::uint8_t> buffer_; // a block, or a command's parameters

private:
  std::uint32_t block_bytes_ = static_cast<std::uint32_t>(buffer_.size());
  std::uint32_t position_ = 0; // in the phase under way
  std::uint32_t length_ = 0;
  bool blocks_ = false; // the data phase is the medium's blocks, not parameters
  std::uint32_t lba_ = 0;
  std::uint32_t head_ = 0;
  std::uint8_t status_ = 0;
  std::uint8_t sense_key_ = 0;
  std::uint8_t sense_code_ = 0;
  std::uint64_t accesses_ = 0;
};

} // namespace vitrine::devices
