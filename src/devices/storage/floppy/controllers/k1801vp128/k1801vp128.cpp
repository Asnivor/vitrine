// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/controllers/k1801vp128/k1801vp128.h"

#include <algorithm>
#include <span>
#include <utility>

namespace vitrine::devices {
namespace {

constexpr int kNominalCells = 100'000; // 2 us each at 300 rpm
constexpr int kWordCells = 32;
constexpr int kByteCells = 16;
constexpr int kLongestAdvance = 100'000; // clocks: well within a turn
constexpr std::uint8_t kMark = 0xA1;
constexpr std::uint16_t kMarkCells = 0x4489; // the mark with the clock between bits 5 and 4 of its zeros missing
constexpr std::uint16_t kMissingClock = 0x0020;

} // namespace

void K1801Vp128::connect(std::span<FloppyDrive* const> drives, std::int64_t clock_hz, Wiring wiring) {
  drive_count_ = std::min(drives.size(), kMostDrives);
  wiring_ = wiring;
  for (std::size_t index = 0; index < drive_count_; ++index) {
    drives_[index] = drives[index];
    drives_[index]->configure_timing(clock_hz);
  }
  drive_ = drive_for(0);
}

void K1801Vp128::bus_reset(std::int64_t now) {
  catch_up(now);
  end_write();
  control_ = 0;
  mode_ = Mode::Search;
  transfer_ = false;
  crc_flag_ = false;
  drive_ = drive_for(0);
  for (std::size_t index = 0; index < drive_count_; ++index) {
    drives_[index]->motor_on = false;
  }
}

int K1801Vp128::drive_for(std::uint16_t control) const {
  int number = kNoDrive;
  if (wiring_ == Wiring::Decoded) {
    if ((control & kSelectDrive) == 0) {
      return drive_;
    }
    number = kDriveSelect - (control & kDriveSelect);
  } else if (const int lines = control & kDriveSelect; lines == 1 || lines == 2) {
    number = lines - 1;
  }
  return number < static_cast<int>(drive_count_) ? number : kNoDrive;
}

int K1801Vp128::cells_on_track() const {
  const auto track = selected()->current_track(side());
  return track && track->cell_count() > 0 ? track->cell_count() : kNominalCells;
}

// Where the head is, after a change of drive, side, cylinder or disk.
void K1801Vp128::find_head() {
  FloppyDrive* drive = selected();
  if (drive == nullptr) {
    return;
  }
  cells_ = cells_on_track();
  cell_ =
      static_cast<int>(static_cast<std::int64_t>(drive->rotation_cycles()) * cells_ / drive->cycles_per_revolution());
}

void K1801Vp128::catch_up(std::int64_t now) {
  while (caught_up_ < now) {
    const int clocks = static_cast<int>(std::min<std::int64_t>(now - caught_up_, kLongestAdvance));
    caught_up_ += clocks;
    advance(clocks);
  }
}

void K1801Vp128::advance(int clocks) {
  FloppyDrive* drive = selected();
  if (drive != nullptr && cells_on_track() != cells_) {
    find_head();
  }
  for (std::size_t index = 0; index < drive_count_; ++index) {
    drives_[index]->clock(clocks);
  }
  if (drive == nullptr || !drive->motor_on) {
    return;
  }
  const int target =
      static_cast<int>(static_cast<std::int64_t>(drive->rotation_cycles()) * cells_ / drive->cycles_per_revolution());
  const auto track = drive->current_track(side());
  while (cell_ != target) {
    if (mode_ == Mode::Write) {
      const bool cell = next_written_cell();
      if (!written_cells_.empty()) {
        const auto place = static_cast<std::size_t>(cell_ >> 3);
        const int mask = 1 << (cell_ & 7);
        written_cells_[place] =
            static_cast<std::uint8_t>(cell ? written_cells_[place] | mask : written_cells_[place] & ~mask);
      }
    } else if (mode_ != Mode::Held) {
      const bool weak = track && track->weak(cell_);
      read_cell(weak ? weak_.next(2) != 0 : track && track->cell(cell_));
    }
    cell_ = cell_ + 1 < cells_ ? cell_ + 1 : 0;
  }
}

// ---- reading ----
void K1801Vp128::read_cell(bool cell) {
  if (mode_ == Mode::Search) {
    cells_seen_ = static_cast<std::uint16_t>((cells_seen_ << 1) | (cell ? 1 : 0));
    if (cells_seen_ == kMarkCells) {
      mode_ = Mode::Read;
      crc_flag_ = false;
      crc_ = crc16::update(crc16::kInit, kMark);
      data_ = kMark;
      data_cell_ = false;
      cells_left_ = kByteCells; // the mark is the first word's first byte
    }
    return;
  }
  if (data_cell_) {
    data_ = static_cast<std::uint16_t>((data_ << 1) | (cell ? 1 : 0));
    update_crc(cell);
  }
  data_cell_ = !data_cell_;
  if (--cells_left_ == 0) {
    read_word();
  }
}

void K1801Vp128::read_word() {
  read_buffer_ = data_;
  transfer_ = true;
  if (crc_ == 0) {
    crc_flag_ = true;
  }
  cells_left_ = kWordCells;
}

void K1801Vp128::update_crc(bool bit) {
  constexpr std::uint16_t kPolynomial = 0x1021;
  const bool feedback = ((crc_ & 0x8000) != 0) != bit;
  crc_ = static_cast<std::uint16_t>((crc_ << 1) ^ (feedback ? kPolynomial : 0));
}

// ---- writing ----
void K1801Vp128::begin_write() {
  mode_ = Mode::Write;
  crc_flag_ = false;
  crc_running_ = false;
  high_byte_ = false;
  cells_left_ = 0;
  last_bit_ = false;
  written_cells_.clear();
  FloppyDrive* drive = selected();
  if (drive == nullptr || !drive->ready() || drive->write_protected()) {
    return; // the words go by, and nothing reaches the disk
  }
  const auto track = drive->current_track(side());
  if (track) {
    written_cells_ = track->packed_cells();
  }
  written_cells_.resize(static_cast<std::size_t>(cells_ + 7) / 8);
}

void K1801Vp128::end_write() {
  if (mode_ != Mode::Write) {
    return;
  }
  mode_ = Mode::Read;
  data_cell_ = false;
  cells_left_ = kWordCells;
  if (!written_cells_.empty()) {
    selected()->write_track(side(), std::make_shared<const MfmTrack>(std::move(written_cells_), cells_));
  }
  written_cells_.clear();
}

bool K1801Vp128::next_written_cell() {
  if (cells_left_ == 0) {
    load_byte();
  }
  const bool cell = (cells_seen_ & 0x8000) != 0;
  cells_seen_ = static_cast<std::uint16_t>(cells_seen_ << 1);
  --cells_left_;
  return cell;
}

// The low byte of a word goes first. A word not handed over in time ends the data: the CRC follows, and then zeros.
void K1801Vp128::load_byte() {
  std::uint8_t value = 0;
  if (high_byte_) {
    value = static_cast<std::uint8_t>(crc_flag_ ? crc_ & 0xFF : write_buffer_ >> 8);
    if (!crc_flag_) {
      transfer_ = true;
    }
  } else {
    crc_flag_ = false;
    if (transfer_) {
      if (crc_running_) {
        crc_flag_ = true;
        crc_running_ = false;
        transfer_ = false;
      } else {
        write_buffer_ = 0;
      }
    } else if ((write_buffer_ & 0xFF) == kMark && !crc_running_) {
      crc_running_ = true;
      crc_ = crc16::kInit;
    }
    value = static_cast<std::uint8_t>(crc_flag_ ? crc_ >> 8 : write_buffer_ & 0xFF);
  }
  high_byte_ = !high_byte_;
  if (crc_running_) {
    crc_ = crc16::update(crc_, value);
  }
  encode(value);
  cells_left_ = kByteCells;
}

void K1801Vp128::encode(std::uint8_t value) {
  std::uint16_t cells = 0;
  for (int number = 7; number >= 0; --number) {
    const bool bit = ((value >> number) & 1) != 0;
    const bool clock = !bit && !last_bit_;
    cells = static_cast<std::uint16_t>((cells << 2) | (clock ? 2 : 0) | (bit ? 1 : 0));
    last_bit_ = bit;
  }
  constexpr std::uint8_t kZerosAtTheClock = 0x0C;
  if ((control_ & kWriteMark) != 0 && (value & kZerosAtTheClock) == 0) {
    cells = static_cast<std::uint16_t>(cells & ~kMissingClock);
  }
  cells_seen_ = cells;
}

// ---- the registers ----
std::uint16_t K1801Vp128::read_status(std::int64_t now) {
  catch_up(now);
  int value = (transfer_ ? kTransfer : 0) | (crc_flag_ ? kCrc : 0);
  if (const FloppyDrive* drive = selected(); drive != nullptr) {
    value |= (drive->track0() ? kTrack0 : 0) | (drive->ready() ? kReady : 0) |
             (drive->write_protected() ? kWriteProtected : 0) | (drive->index() ? kIndex : 0);
  }
  return static_cast<std::uint16_t>(value);
}

void K1801Vp128::write_control(std::uint16_t value, std::int64_t now) {
  catch_up(now);
  const int changed = control_ ^ value;
  const bool other_drive = wiring_ == Wiring::Lines ? (changed & kDriveSelect) != 0 : drive_for(value) != drive_;
  const bool moves = (changed & kSide) != 0 || other_drive || (value & kStep) != 0;
  if (moves || (value & kFindMark) != 0) {
    end_write();
  }
  control_ = value;
  drive_ = drive_for(value);
  for (std::size_t index = 0; index < drive_count_; ++index) {
    drives_[index]->motor_on = (value & kMotor) != 0;
  }
  if (FloppyDrive* drive = selected(); drive != nullptr && (value & kStep) != 0) {
    drive->step((value & kInward) != 0);
  }
  if (moves) {
    find_head();
  }
  if ((value & kFindMark) != 0) {
    mode_ = Mode::Held;
  } else if ((changed & kFindMark) != 0 || other_drive) {
    mode_ = Mode::Search;
    cells_seen_ = 0;
    transfer_ = false;
    crc_flag_ = false;
  }
}

std::uint16_t K1801Vp128::read_data(std::int64_t now) {
  catch_up(now);
  end_write();
  transfer_ = false;
  return read_buffer_;
}

void K1801Vp128::write_data(std::uint16_t value, std::int64_t now) {
  catch_up(now);
  write_buffer_ = value;
  transfer_ = false;
  if (mode_ != Mode::Write && mode_ != Mode::Held) {
    begin_write();
  }
}

void K1801Vp128::sync_state(emu::StateArchive& archive) {
  archive.section("k1801vp128", 1, [&] {
    archive.sync("caught_up", caught_up_);
    archive.sync("control", control_);
    if (wiring_ == Wiring::Decoded) {
      archive.sync("drive", drive_);
      drive_ = std::clamp(drive_, kNoDrive, static_cast<int>(drive_count_) - 1);
    } else {
      drive_ = drive_for(control_);
    }
    archive.sync("mode", mode_);
    archive.sync("transfer", transfer_);
    archive.sync("crc_flag", crc_flag_);
    archive.sync("read_buffer", read_buffer_);
    archive.sync("write_buffer", write_buffer_);
    archive.sync("cell", cell_);
    archive.sync("cells", cells_);
    archive.sync("cells_seen", cells_seen_);
    archive.sync("data", data_);
    archive.sync("crc", crc_);
    archive.sync("cells_left", cells_left_);
    archive.sync("data_cell", data_cell_);
    archive.sync("high_byte", high_byte_);
    archive.sync("crc_running", crc_running_);
    archive.sync("last_bit", last_bit_);
    auto size = static_cast<std::uint32_t>(written_cells_.size());
    archive.sync("written_size", size);
    written_cells_.resize(std::min<std::size_t>(size, kNominalCells));
    archive.sync_array("written", std::span(written_cells_));
    std::uint64_t seed = weak_.state();
    archive.sync("weak", seed);
    weak_.set_state(seed);
  });
}

} // namespace vitrine::devices
