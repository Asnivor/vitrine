// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <climits>
#include <cstdint>
#include <span>

namespace vitrine::devices {

// Where a SCSI disk's bytes are kept.
class ScsiMedium {
public:
  static constexpr std::size_t kBlock = 512;
  virtual ~ScsiMedium() = default;
  [[nodiscard]] virtual std::uint32_t blocks() const = 0;
  virtual void read_block(std::uint32_t block, std::span<std::uint8_t, kBlock> data) = 0;
  virtual void write_block(std::uint32_t block, std::span<const std::uint8_t, kBlock> data) = 0;
};

// A direct-access SCSI target, a hard disk of 512-byte blocks, as the initiator's controller chip sees it: the phase
// and request lines, and one byte per handshake. The commands are SCSI-1's for direct-access devices with SCSI-2's ten
// byte ones (ANSI X3.131-1986 and X3.131-1994). It never disconnects.
//
// Time is in clocks of the controller's choosing; the delays are given to the constructor in them. The medium is lent by
// the caller for each call that can use it, and null means there is no disk: nothing then answers a selection.
class ScsiDisk {
public:
  // The bus's phases, as the MSG, C/D and I/O lines give them.
  enum Phase : std::uint8_t { kDataOut = 0, kDataIn = 1, kCommand = 2, kStatus = 3, kMessageOut = 6, kMessageIn = 7 };

  // `access`: from a command to its first block. `byte`: from one handshake to the next request.
  ScsiDisk(int id, std::int64_t access, std::int64_t byte) : id_(id), access_(access), byte_(byte) {}

  void reset();
  // The initiator asserts SEL with these IDs' data lines, and ATN or not. True if this disk answers with BSY.
  bool select(std::uint8_t ids, bool attention, std::int64_t clock, const ScsiMedium* medium);
  [[nodiscard]] bool busy() const { return busy_; }
  [[nodiscard]] Phase phase() const { return phase_; }
  [[nodiscard]] bool request() const { return request_; }
  // The data lines in an input phase.
  [[nodiscard]] std::uint8_t data() const;
  void set_attention(bool on) { attention_ = on; }
  // ACK is asserted, with this on the data lines in an output phase; then negated.
  void acknowledge(std::uint8_t value);
  void release_acknowledge(std::int64_t clock, ScsiMedium* medium);

  [[nodiscard]] std::int64_t next_event() const { return next_event_; }
  void run_to(std::int64_t clock);

  void sync_state(emu::StateArchive& archive);

private:
  void enter(Phase phase, int length, std::int64_t clock, std::int64_t delay);
  void execute(std::int64_t clock, ScsiMedium* medium);
  void advance_phase(std::int64_t clock, ScsiMedium* medium);
  void finish(std::uint8_t status, std::int64_t clock);
  void fail(std::uint8_t key, std::uint8_t code, std::int64_t clock);
  void start_blocks(bool write, std::uint32_t block, std::uint32_t count, std::int64_t clock, ScsiMedium* medium);
  void mode_sense(std::int64_t clock, const ScsiMedium& medium);

  int id_;
  std::int64_t access_;
  std::int64_t byte_;

  bool busy_ = false;
  bool request_ = false;
  bool attention_ = false;
  Phase phase_ = kCommand;
  std::int64_t next_event_ = INT64_MAX;
  std::array<std::uint8_t, 12> command_{};
  std::array<std::uint8_t, ScsiMedium::kBlock> buffer_{};
  int position_ = 0;
  int length_ = 0;
  std::uint32_t block_ = 0;
  std::uint32_t blocks_left_ = 0;
  std::uint8_t status_ = 0;
  std::uint8_t sense_key_ = 0;
  std::uint8_t sense_code_ = 0;
  std::uint8_t identified_unit_ = 0; // the logical unit of the initiator's IDENTIFY message
};

} // namespace vitrine::devices
