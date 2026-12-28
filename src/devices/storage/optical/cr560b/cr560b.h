// SPDX-License-Identifier: GPL-3.0-or-later AND BSD-3-Clause
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0 src/devices/machine/cr560b.{h,cpp} (the commands, their answers, the status bits),
// license BSD-3-Clause, copyright-holders Angelo Salese and others named there

#pragma once

#include "devices/storage/optical/cd_image/cd_image.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <initializer_list>
#include <utility>

namespace vitrine::devices {

// Panasonic's CR-560-B, the double-speed CD-ROM drive of the 3DO. Commands of seven bytes go in, a few bytes of status
// come back, and sectors arrive in a buffer that must be emptied before the next one is read. See README.md.
class Cr560b {
public:
  void set_clock(std::int32_t ticks_per_second);
  void reset();
  // Another disc, or nullptr for none. `restored` after a state was loaded: nothing is signalled then.
  void insert(const optical::CdImage* disc, bool restored);
  [[nodiscard]] bool has_disc() const { return disc_ != nullptr; }

  void run(std::int32_t ticks);

  void write(std::uint8_t value);
  [[nodiscard]] std::uint8_t read_status();
  [[nodiscard]] std::uint8_t read_data();
  [[nodiscard]] bool status_ready() const { return status_ready_; }
  [[nodiscard]] bool data_ready() const { return data_ready_; }
  // A disc went in or out.
  [[nodiscard]] bool take_media_change() { return std::exchange(media_change_, false); }
  // Sectors are being asked for.
  [[nodiscard]] bool busy() const { return sectors_ > 0 || data_ready_; }

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr std::uint8_t kDoorClosed = 0x80;
  static constexpr std::uint8_t kMedia = 0x40;
  static constexpr std::uint8_t kMotor = 0x20;
  static constexpr std::uint8_t kError = 0x10;
  static constexpr std::uint8_t kSuccess = 0x08;
  static constexpr std::uint8_t kPlaying = 0x04;
  static constexpr std::uint8_t kDoubleSpeed = 0x02;
  static constexpr std::uint8_t kReady = 0x01;

  void execute();
  void answer(std::initializer_list<int> bytes); // and the status after them
  void set_status(std::uint8_t set, std::uint8_t clear = 0) {
    status_ = static_cast<std::uint8_t>((status_ & ~clear) | set);
  }
  void set_mode();
  void play(std::int32_t from, std::int32_t to);
  void start_read();
  void read_sector();
  void send_toc();
  [[nodiscard]] std::int32_t track_start(int number) const;
  [[nodiscard]] std::int32_t sector_ticks() const { return clock_ / ((status_ & kDoubleSpeed) != 0 ? 150 : 75); }

  const optical::CdImage* disc_ = nullptr;
  std::int32_t clock_ = 12'500'000;
  std::uint8_t status_ = kDoorClosed;
  std::array<std::uint8_t, 7> command_{};
  std::uint8_t command_bytes_ = 0;
  std::array<std::uint8_t, 12> answer_{};
  std::uint8_t answer_bytes_ = 0;
  std::uint8_t answer_at_ = 0;
  std::int32_t answer_ticks_ = 0; // until it can be read
  bool status_ready_ = false;

  std::uint16_t sector_bytes_ = 2048;
  std::int32_t lba_ = 0;
  std::int32_t sectors_ = 0; // still to read
  std::int32_t sector_ticks_left_ = 0;
  std::int32_t play_end_ = 0;
  std::array<std::uint8_t, 2448> buffer_{};
  std::uint16_t buffer_at_ = 0;
  bool data_ready_ = false;
  bool failed_ = false; // a sector of this read wasn't on the disc
  bool media_change_ = false;
};

} // namespace vitrine::devices
