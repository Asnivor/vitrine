// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/ide/atapi_cd.h"
#include "devices/storage/scsi/disk/scsi_disk.h"
#include "emu/state_archive.h"

#include <array>
#include <climits>
#include <cstdint>
#include <span>

namespace vitrine::devices {

// A double-speed SCSI-2 CD-ROM drive as the initiator's controller chip sees it, with ScsiDisk's interface: the phase
// and request lines, and one byte per handshake. The commands are AtapiCd's (ATAPI's packets are SCSI-2's commands),
// with the six byte forms ATAPI left out: READ, SEEK, MODE SELECT and MODE SENSE. It never disconnects.
//
// Time is in clocks of the controller's choosing.
class ScsiCdrom {
public:
  using Phase = ScsiDisk::Phase;

  // `clock_hz`: the clocks in a second. `byte`: from one handshake to the next request.
  ScsiCdrom(int id, std::int64_t clock_hz, std::int64_t byte);

  void set_id(int id) { id_ = id; }
  [[nodiscard]] int id() const { return id_; }
  [[nodiscard]] AtapiCd& drive() { return drive_; } // the disc, the drive's name and the sound
  [[nodiscard]] const AtapiCd& drive() const { return drive_; }

  void reset();
  bool select(std::uint8_t ids, bool attention, std::int64_t clock);
  [[nodiscard]] bool busy() const { return busy_; }
  [[nodiscard]] Phase phase() const { return phase_; }
  [[nodiscard]] bool request() const { return request_; }
  [[nodiscard]] std::uint8_t data() const;
  void set_attention(bool on) { attention_ = on; }
  void acknowledge(std::uint8_t value);
  void release_acknowledge(std::int64_t clock);

  [[nodiscard]] std::int64_t next_event() const { return next_event_; }
  void run_to(std::int64_t clock);

  void sync_state(emu::StateArchive& archive);

private:
  // The most a command sends or takes in one piece: a raw sector.
  static constexpr std::size_t kBuffer = 2352;

  void enter(Phase phase, int length, std::int64_t clock, std::int64_t delay);
  void advance_phase(std::int64_t clock);
  void execute(std::int64_t clock);
  void finish(std::uint8_t status, std::int64_t clock);
  void send_piece(std::int64_t clock, std::int64_t delay);
  void short_mode_sense(std::int64_t clock);
  [[nodiscard]] std::int64_t sector_delay(std::int64_t clock, std::uint32_t block);

  int id_;
  std::int64_t sector_; // clocks a sector passes under the head in
  std::int64_t seek_;
  std::int64_t byte_;
  AtapiCd drive_;

  bool busy_ = false;
  bool request_ = false;
  bool attention_ = false;
  Phase phase_ = ScsiDisk::kCommand;
  std::int64_t next_event_ = INT64_MAX;
  std::array<std::uint8_t, 12> command_{};
  std::array<std::uint8_t, kBuffer> buffer_{};
  int position_ = 0;
  int length_ = 0;
  std::uint8_t status_ = 0;
  std::uint8_t identified_unit_ = 0;
  bool reading_ = false;         // the data in are sectors
  std::uint32_t next_block_ = 0; // the one under the head after the last read
  std::int64_t block_ready_ = 0; // when the last one read had passed
  bool head_known_ = false;
};

} // namespace vitrine::devices
