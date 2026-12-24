// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/controllers/f011/f011.h"

#include <algorithm>
#include <memory>
#include <span>
#include <utility>

namespace vitrine::devices {

namespace {

enum Register {
  kControl,
  kCommand,
  kStatusA,
  kStatusB,
  kTrack,
  kSector,
  kSideNumber,
  kData,
  kClock,
  kStep,
  kProtectCode,
};

// the command register
constexpr std::uint8_t kWriteCommand = 0x80, kReadCommand = 0x40, kFree = 0x20, kStepCommand = 0x10, kInward = 0x08,
                       kNoPulse = 0x04, kClearPointers = 0x01;
constexpr std::uint8_t kSpinUp = 0x20;

// status register A
constexpr std::uint8_t kBusy = 0x80, kDataRequest = 0x40, kEqual = 0x20, kRecordNotFound = 0x10, kCrcError = 0x08,
                       kLost = 0x04, kProtected = 0x02, kTrack0 = 0x01;
// status register B
constexpr std::uint8_t kReadRequest = 0x80, kWriteRequest = 0x40, kRun = 0x20, kWriteGate = 0x10, kDiskIn = 0x08,
                       kIndex = 0x04, kIrqFlag = 0x02, kDiskChanged = 0x01;

constexpr int kNominalCells = 100'000;  // of 2 us in a turn
constexpr int kCellsPerByte = 16;
constexpr std::uint16_t kSync = 0x4489;  // an A1 without one of its clocks
constexpr std::uint8_t kSyncByte = 0xA1, kSyncClocks = 0xFB, kAllClocks = 0xFF;
constexpr std::uint8_t kHeaderMark = 0xFE, kDataMark = 0xFB, kDeletedMark = 0xF8, kGapByte = 0x4E;
constexpr int kTurnsToFind = 6;
constexpr int kStepsPerSecond = 16'000;    // the step register counts 62.5 us
constexpr int kRoundTripUs = 60;           // fifteen bits at 250 kHz
constexpr int kTurnsPerSecond = 5;
// A sector's write: the gap left after the header, then zeroes, three syncs and the mark, the data, the CRC and one
// more gap byte (specification 2.5.4, "Formatting a track").
constexpr int kGapAfterHeader = 22, kZeroes = 12, kSyncs = 3;

} // namespace

void F011::configure_timing(std::int64_t hz) {
  hz_ = hz;
  drive_.configure_timing(hz);
}

void F011::power_on() {
  control_ = command_ = track_register_ = sector_register_ = side_register_ = 0;
  clock_register_ = step_register_ = 0xFF;
  buffer_.fill(0);
  cpu_pointer_ = disk_pointer_ = 0;
  drq_ = record_not_found_ = crc_error_ = lost_ = false;
  index_timer_ = 0;
  blink_ = 0;
  drive_.motor_on = false;
  reset();
  refresh_track();
}

void F011::reset() {
  phase_ = Phase::Idle;
  irq_ = false;
  read_request_ = write_request_ = run_ = write_gate_ = false;
  unbuffered_ = false;
  field_ = Field::None;
  found_ = false;
  written_.clear();
}

void F011::disk_changed() {
  changed_ = true;
  refresh_track();
}

void F011::refresh_track() { track_ = drive_.current_track((control_ & kSide) != 0 ? 1 : 0); }

int F011::cells_in_turn() const {
  return track_ && phase_ != Phase::WriteTrack ? track_->cell_count() : kNominalCells;
}

bool F011::led() const {
  const bool blink = (blink_ / static_cast<std::uint32_t>(hz_ / 4) & 1) != 0;
  return (control_ & kMotor) != 0 || ((control_ & kLed) != 0 && blink);
}

// ---- the clock ----

void F011::clock() {
  if ((control_ & kLed) != 0) {
    ++blink_;
  }
  const int before = drive_.rotation_cycles();
  drive_.clock(1);
  const bool turning_now = turning();
  if (turning_now) {
    index_timer_ = 0;
    if (drive_.rotation_cycles() < before) {
      index_pulse();
    }
  } else if (++index_timer_ >= hz_ / kTurnsPerSecond) {
    index_timer_ = 0;
    index_pulse();
  }
  if (phase_ == Phase::Idle) {
    return;
  }
  if (phase_ == Phase::RoundTrip || phase_ == Phase::Step) {
    if (--wait_ <= 0) {
      finish();
    }
    return;
  }
  if (!turning_now) {
    return;
  }
  const int cells = cells_in_turn();
  const auto head = static_cast<int>(static_cast<std::int64_t>(drive_.rotation_cycles()) * cells /
                                     drive_.cycles_per_revolution());
  if (head >= cells || cell_ >= cells) {
    cell_ = 0;
  }
  while (cell_ != head) {
    switch (phase_) {
    case Phase::ReadSector:
    case Phase::WriteSector:
    case Phase::ReadTrack:
      if (track_) {
        pass_cell(track_->weak(cell_) ? rng_.noise_bit() : track_->cell(cell_));
      }
      break;
    case Phase::WriteField:
    case Phase::WriteTrack:
      if (++cells_in_byte_ == kCellsPerByte) {
        cells_in_byte_ = 0;
        write_next_byte();
      }
      break;
    default: break;
    }
    if (++cell_ >= cells) {
      cell_ = 0;
    }
  }
}

void F011::index_pulse() {
  switch (phase_) {
  case Phase::SpinUp:
    if (++index_pulses_ >= kTurnsToFind) {
      record_not_found_ = true;
      finish();
    }
    break;
  case Phase::ReadSector:
  case Phase::WriteSector:
    if (field_ != Field::Data && ++index_pulses_ > kTurnsToFind) {
      record_not_found_ = true;
      finish();
    }
    break;
  case Phase::WriteTrackIndex:
    phase_ = Phase::WriteTrack;
    write_gate_ = true;
    written_.clear();
    written_.reserve(kNominalCells + kCellsPerByte);
    last_bit_ = false;
    cell_ = 0;
    cells_in_byte_ = 0;
    write_next_byte();
    break;
  case Phase::WriteTrack: end_track_write(); break;
  default: break;
  }
}

// ---- commands ----

void F011::command(std::uint8_t value) {
  if (phase_ == Phase::WriteTrack) {
    end_track_write();
  }
  command_ = value;
  irq_ = false;
  record_not_found_ = crc_error_ = lost_ = false;
  read_request_ = write_request_ = run_ = write_gate_ = false;
  written_.clear();
  unbuffered_ = (value & kClearPointers) != 0 && (value & (kReadCommand | kWriteCommand)) != 0;
  if ((value & kClearPointers) != 0) {
    cpu_pointer_ = disk_pointer_ = 0;
    drq_ = false;
  }
  const bool reads = (value & kReadCommand) != 0;
  const bool writes = (value & kWriteCommand) != 0;
  if (reads == writes) {
    if (!reads && (value & kStepCommand) != 0) {
      if ((value & kNoPulse) == 0 && local()) {
        drive_.step((value & kInward) != 0);
      }
      begin(Phase::Step);
      wait_ = static_cast<std::int64_t>(step_register_) * hz_ / kStepsPerSecond;
    } else if (value == kSpinUp || value == (kSpinUp | kClearPointers)) {
      begin(Phase::SpinUp);
    } else {
      round_trip();  // cancel, clear the pointers, or no command at all
    }
    return;
  }
  if (reads) {
    drq_ = false;
    begin((value & kFree) != 0 ? Phase::ReadTrack : Phase::ReadSector);
  } else if (local() && drive_.write_protected()) {
    round_trip();
  } else {
    begin((value & kFree) != 0 ? Phase::WriteTrackIndex : Phase::WriteSector);
  }
}

void F011::begin(Phase phase) {
  phase_ = phase;
  index_pulses_ = 0;
  field_ = Field::None;
  found_ = false;
  syncs_ = 0;
  cells_in_byte_ = 0;
  window_ = 0;
  refresh_track();
  const int cells = cells_in_turn();
  cell_ = static_cast<int>(static_cast<std::int64_t>(drive_.rotation_cycles()) * cells / drive_.cycles_per_revolution());
  if (cell_ >= cells) {
    cell_ = 0;
  }
}

void F011::round_trip() {
  phase_ = Phase::RoundTrip;
  wait_ = hz_ * kRoundTripUs / 1'000'000;
}

void F011::finish() {
  phase_ = Phase::Idle;
  irq_ = true;
  read_request_ = write_request_ = run_ = write_gate_ = false;
  field_ = Field::None;
  found_ = false;
}

// ---- reading ----

void F011::pass_cell(bool value) {
  window_ = static_cast<std::uint16_t>(window_ << 1 | (value ? 1 : 0));
  if (window_ == kSync) {
    cells_in_byte_ = 0;
    sync_found();
    return;
  }
  if (++cells_in_byte_ < kCellsPerByte) {
    return;
  }
  cells_in_byte_ = 0;
  std::uint8_t byte = 0;
  for (int bit = 7; bit >= 0; --bit) {
    byte = static_cast<std::uint8_t>(byte << 1 | (window_ >> (2 * bit) & 1));
  }
  byte_found(byte);
}

void F011::sync_found() {
  if (field_ != Field::Mark) {
    syncs_ = 0;
    crc_ = crc16::kInit;
    field_ = Field::Mark;
  }
  ++syncs_;
  crc_ = crc16::update(crc_, kSyncByte);
  if (phase_ == Phase::ReadTrack) {
    to_buffer(kSyncByte);
  }
}

void F011::byte_found(std::uint8_t value) {
  if (phase_ == Phase::ReadTrack) {
    field_ = Field::None;
    to_buffer(value);
    return;
  }
  switch (field_) {
  case Field::None:
    if (phase_ == Phase::WriteSector && found_ && ++position_ == kGapAfterHeader) {
      phase_ = Phase::WriteField;
      write_gate_ = true;
      write_start_ = cell_ + 1;
      write_position_ = 0;
      last_bit_ = (value & 1) != 0;
      write_next_byte();
    }
    break;
  case Field::Mark:
    crc_ = crc16::update(crc_, value);
    position_ = 0;
    if (syncs_ >= kSyncs && value == kHeaderMark) {
      field_ = Field::Header;
      found_ = false;
      run_ = true;
    } else if ((value == kDataMark || value == kDeletedMark) && found_ && phase_ == Phase::ReadSector) {
      field_ = Field::Data;
      read_request_ = true;
    } else {
      field_ = Field::None;
      found_ = false;
      run_ = false;
    }
    break;
  case Field::Header: header_byte(value); break;
  case Field::Data: data_byte(value); break;
  }
}

void F011::header_byte(std::uint8_t value) {
  header_[position_] = value;
  crc_ = crc16::update(crc_, value);
  const std::array<std::uint8_t, 3> wanted{track_register_, side_register_, sector_register_};
  if (position_ < wanted.size() && value != wanted[position_]) {
    run_ = false;
  }
  if (++position_ < header_.size()) {
    return;
  }
  found_ = run_ && crc_ == 0;
  run_ = found_;
  constexpr std::size_t kLengthCode = 3;
  size_ = static_cast<std::uint16_t>(128 << (header_[kLengthCode] & 3));
  field_ = Field::None;
  position_ = 0;
}

void F011::data_byte(std::uint8_t value) {
  crc_ = crc16::update(crc_, value);
  ++position_;
  if (position_ <= size_) {
    to_buffer(value);
    if (position_ == size_) {
      read_request_ = false;
    }
  } else if (position_ == size_ + 2) {
    crc_error_ = crc_ != 0;
    finish();
  }
}

// ---- the buffer ----

void F011::to_buffer(std::uint8_t value) {
  if (drq_ && cpu_pointer_ == disk_pointer_) {
    lost_ = true;  // full, or the last byte not taken
  }
  buffer_[disk_pointer_] = value;
  if (!unbuffered_) {
    disk_pointer_ = (disk_pointer_ + 1) & 0x1FF;
  }
  drq_ = true;
}

std::uint8_t F011::from_buffer() {
  if (drq_ && cpu_pointer_ == disk_pointer_) {
    lost_ = true;  // empty: the old byte again
  }
  const std::uint8_t value = buffer_[disk_pointer_];
  if (!unbuffered_) {
    disk_pointer_ = (disk_pointer_ + 1) & 0x1FF;
  }
  drq_ = true;
  return value;
}

// ---- writing ----

void F011::write_next_byte() {
  if (phase_ == Phase::WriteTrack) {
    const std::uint8_t clocks = clock_register_;
    lay_byte(from_buffer(), clocks);
  } else {
    write_field_byte();
  }
}

void F011::write_field_byte() {
  constexpr int kMarkAt = kZeroes + kSyncs, kDataAt = kMarkAt + 1;
  const int position = write_position_++;
  const int crc_at = kDataAt + size_;
  if (position < kZeroes) {
    lay_byte(0, kAllClocks);
    crc_ = crc16::kInit;
  } else if (position < kMarkAt) {
    lay_byte(kSyncByte, kSyncClocks);
    crc_ = crc16::update(crc_, kSyncByte);
  } else if (position < crc_at) {
    write_request_ = position >= kDataAt;
    const std::uint8_t value = position == kMarkAt ? kDataMark : from_buffer();
    lay_byte(value, kAllClocks);
    crc_ = crc16::update(crc_, value);
  } else if (position < crc_at + 2) {
    write_request_ = false;
    lay_byte(static_cast<std::uint8_t>(position == crc_at ? crc_ >> 8 : crc_), kAllClocks);
  } else if (position == crc_at + 2) {
    lay_byte(kGapByte, kAllClocks);
  } else {
    splice_field();
    finish();
  }
}

// A byte's sixteen cells: a clock between two zeroes, unless the clock register leaves it out.
void F011::lay_byte(std::uint8_t value, std::uint8_t clocks) {
  for (int bit = 7; bit >= 0; --bit) {
    const bool data = (value >> bit & 1) != 0;
    const bool clock = !last_bit_ && !data && (clocks >> bit & 1) != 0;
    written_.push_back(clock ? 1 : 0);
    written_.push_back(data ? 1 : 0);
    last_bit_ = data;
  }
}

void F011::splice_field() {
  if (!track_) {
    return;
  }
  auto cells = track_->packed_cells();
  auto weak = track_->weak_mask();
  const int count = track_->cell_count();
  int at = write_start_ % count;
  for (const std::uint8_t cell : written_) {
    const auto byte = static_cast<std::size_t>(at >> 3);
    const auto bit = static_cast<std::uint8_t>(1 << (at & 7));
    cells[byte] = static_cast<std::uint8_t>(cell != 0 ? cells[byte] | bit : cells[byte] & ~bit);
    if (!weak.empty()) {
      weak[byte] = static_cast<std::uint8_t>(weak[byte] & ~bit);
    }
    if (++at == count) {
      at = 0;
    }
  }
  drive_.write_track((control_ & kSide) != 0 ? 1 : 0,
                     std::make_shared<const MfmTrack>(std::move(cells), count, std::move(weak)));
  written_.clear();
  refresh_track();
}

void F011::end_track_write() {
  // the turn's cells and no more
  const auto count = std::min(written_.size(), static_cast<std::size_t>(kNominalCells));
  std::vector<std::uint8_t> cells((count + 7) / 8);
  for (std::size_t i = 0; i < count; ++i) {
    if (written_[i] != 0) {
      cells[i >> 3] = static_cast<std::uint8_t>(cells[i >> 3] | 1 << (i & 7));
    }
  }
  if (count != 0) {
    drive_.write_track((control_ & kSide) != 0 ? 1 : 0,
                       std::make_shared<const MfmTrack>(std::move(cells), static_cast<int>(count)));
  }
  written_.clear();
  finish();
  refresh_track();
}

// ---- registers ----

std::uint8_t F011::status_a() const {
  int value = phase_ != Phase::Idle ? kBusy : 0;
  value |= drq_ ? kDataRequest : 0;
  value |= cpu_pointer_ == disk_pointer_ ? kEqual : 0;
  value |= record_not_found_ ? kRecordNotFound : 0;
  value |= crc_error_ ? kCrcError : 0;
  value |= lost_ ? kLost : 0;
  value |= local() && drive_.write_protected() ? kProtected : 0;
  value |= !local() || drive_.track0() ? kTrack0 : 0; // (see Drives 1 to 7 in f011.h)
  return static_cast<std::uint8_t>(value);
}

std::uint8_t F011::status_b() const {
  int value = read_request_ ? kReadRequest : 0;
  value |= write_request_ ? kWriteRequest : 0;
  value |= run_ ? kRun : 0;
  value |= write_gate_ ? kWriteGate : 0;
  value |= local() && drive_.disk != nullptr ? kDiskIn : 0;
  value |= local() && drive_.index() ? kIndex : 0;
  value |= irq_ ? kIrqFlag : 0;
  value |= local() && changed_ ? kDiskChanged : 0;
  return static_cast<std::uint8_t>(value);
}

std::uint8_t F011::peek(int reg) const {
  switch (reg) {
  case kControl: return control_;
  case kCommand: return command_;
  case kStatusA: return status_a();
  case kStatusB: return status_b();
  case kTrack: return track_register_;
  case kSector: return sector_register_;
  case kSideNumber: return side_register_;
  case kData: return buffer_[cpu_address()];
  case kClock: return clock_register_;
  case kStep: return step_register_;
  case kProtectCode: return 0;
  default: return 0xFF;
  }
}

std::uint8_t F011::read(int reg) {
  const std::uint8_t value = peek(reg);
  if (reg == kData) {
    if (!unbuffered_) {
      cpu_pointer_ = (cpu_pointer_ + 1) & 0x1FF;
    }
    drq_ = false;
  }
  return value;
}

void F011::write(int reg, std::uint8_t value) {
  switch (reg) {
  case kControl: {
    const auto changes = static_cast<std::uint8_t>(control_ ^ value);
    if ((value & kDrive) == 0) {
      drive_.motor_on = (value & kMotor) != 0;
      control_ = value;
    } else {  // the local drive keeps its motor and its light
      changed_ = false;
      control_ = value;
    }
    if ((value & kIrqEnable) == 0) {
      irq_ = false;
    }
    if ((changes & kSide) != 0 || !track_) {
      refresh_track();
    }
    if (phase_ == Phase::Idle || phase_ == Phase::RoundTrip) {
      round_trip();
    }
    break;
  }
  case kCommand: command(value); break;
  case kTrack: track_register_ = value; break;
  case kSector: sector_register_ = value; break;
  case kSideNumber: side_register_ = value; break;
  case kData:
    buffer_[cpu_address()] = value;
    if (!unbuffered_) {
      cpu_pointer_ = (cpu_pointer_ + 1) & 0x1FF;
    }
    drq_ = false;
    break;
  case kClock: clock_register_ = value; break;
  case kStep: step_register_ = value; break;
  default: break;
  }
}

void F011::sync_state(emu::StateArchive& ar) {
  ar.section("F011", 1, [&] {
    ar.sync("control", control_);
    ar.sync("command", command_);
    ar.sync("track_register", track_register_);
    ar.sync("sector_register", sector_register_);
    ar.sync("side_register", side_register_);
    ar.sync("clock_register", clock_register_);
    ar.sync("step_register", step_register_);
    ar.sync_array("buffer", std::span(buffer_));
    ar.sync("cpu_pointer", cpu_pointer_);
    ar.sync("disk_pointer", disk_pointer_);
    ar.sync("unbuffered", unbuffered_);
    ar.sync("drq", drq_);
    ar.sync("record_not_found", record_not_found_);
    ar.sync("crc_error", crc_error_);
    ar.sync("lost", lost_);
    ar.sync("irq", irq_);
    ar.sync("changed", changed_);
    ar.sync("read_request", read_request_);
    ar.sync("write_request", write_request_);
    ar.sync("run", run_);
    ar.sync("write_gate", write_gate_);
    ar.sync("phase", phase_);
    ar.sync("wait", wait_);
    ar.sync("index_pulses", index_pulses_);
    ar.sync("index_timer", index_timer_);
    ar.sync("cell", cell_);
    ar.sync("window", window_);
    ar.sync("cells_in_byte", cells_in_byte_);
    ar.sync("syncs", syncs_);
    ar.sync("field", field_);
    ar.sync("position", position_);
    ar.sync("crc", crc_);
    ar.sync_array("header", std::span(header_));
    ar.sync("found", found_);
    ar.sync("size", size_);
    ar.sync("write_start", write_start_);
    ar.sync("write_position", write_position_);
    ar.sync("last_bit", last_bit_);
    ar.sync_vector("written", written_);
    ar.sync("blink", blink_);
    auto rng = rng_.state();
    ar.sync("rng", rng);
    rng_.set_state(rng);
  });
  if (ar.is_reading()) {
    refresh_track();
  }
}

} // namespace vitrine::devices
