// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright (C) Olivier Galibert
// Derived from: MAME @ db241df3f0 src/devices/machine/swim1.cpp and swim1.h, BSD-3-Clause
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#include "devices/storage/floppy/controllers/swim/swim.h"

#include <algorithm>

namespace vitrine::devices {
namespace {

// The ISM's registers.
enum Register : int {
  kData = 0,
  kMark = 1,
  kError = 2, // written: the CRC goes out
  kParameter = 3,
  kPhases = 4,
  kSetup = 5,
  kMode = 6,     // written: clears bits of the mode
  kHandshake = 7 // written: sets bits of the mode
};
constexpr int kModeRegister = 15; // the IWM's, where the four writes go
constexpr std::uint8_t kSwitchBit = 0x40;
constexpr std::uint8_t kSwitchSteps = 4;

// The setup register.
constexpr std::uint8_t kSetupGcr = 0x04;
constexpr std::uint8_t kSetupHalfClock = 0x08;
constexpr std::uint8_t kSetupRawCells = 0x40; // the trans-space machine off: a cell a bit, as GCR is written

// The error register.
constexpr std::uint8_t kErrorUnderrun = 0x01; // when reading, an overrun
constexpr std::uint8_t kErrorMark = 0x02;     // a mark read as data
constexpr std::uint8_t kErrorFifo = 0x04;     // the processor's own
constexpr std::uint8_t kErrorCorrection = 0x08;
constexpr std::uint8_t kErrorLong = 0x20;
constexpr std::uint8_t kErrorCells = 0x40;

// What a FIFO entry says beside its byte.
constexpr unsigned kEntryMark = 0x100;
constexpr unsigned kEntryCrc = 0x200;
constexpr unsigned kEntryCrcGood = 0x400;
constexpr unsigned kNoEntry = 0xffff;

// The parameters: lengths in half clocks.
enum Parameter : std::size_t {
  kMinimum,
  kMultiplier,
  kShortShortLong,
  kShortShortShort,
  kShortLongLong,
  kShortLongShort,
  kRepeat,
  kMiddle,
  kLongShortLong,
  kLongShortShort,
  kLongLongLong,
  kLongLongShort,
  kLate,
  kTimeZero,
  kEarly,
  kTimeOne
};

constexpr std::uint16_t kCrcStart = 0xcdb4; // after the three A1 of a mark
constexpr std::uint16_t kCrcPolynomial = 0x1021;
constexpr unsigned kMeasuredCells = 64;
constexpr std::uint32_t kSlowest = 0x1c000;
constexpr std::uint32_t kFastest = 0xc000;

bool marginal(unsigned longer, unsigned shorter) {
  return (shorter == 1 && longer > 1) || (longer == 1 && shorter > 1);
}

} // namespace

void Swim::connect(int select, IwmDrive* drive, std::uint64_t now) {
  sync(now);
  drives_[static_cast<std::size_t>(select)] = drive;
  if (ism()) {
    select_ism_drive(now);
  } else {
    iwm_.connect(select, drive, now);
  }
}

void Swim::reset(std::uint64_t now) {
  if (ism()) {
    set_mode(0, now);
  }
  iwm_.reset(now);
  time_ = now * 2;
  mode_ = setup_ = error_ = switch_step_ = 0;
  phases_ = 0xf0;
  parameters_.fill(0);
  parameter_index_ = 0;
  clear_fifo();
}

void Swim::sync(std::uint64_t now) {
  if (ism()) {
    ism_sync(now);
  } else {
    iwm_.sync(now);
  }
}

std::uint8_t Swim::read(int address, std::uint64_t now) {
  if (ism()) {
    ism_sync(now);
    return ism_read(address & 7);
  }
  switch_step_ = 0;
  return iwm_.read(address, now);
}

void Swim::write(int address, std::uint8_t value, std::uint64_t now) {
  if (ism()) {
    ism_sync(now);
    ism_write(address & 7, value, now);
    return;
  }
  iwm_.write(address, value, now);
  // Bit 6 of the mode as 1, 0, 1, 1, with nothing between.
  const bool wanted = switch_step_ != 1;
  const bool given = (value & kSwitchBit) != 0;
  if (address != kModeRegister) {
    switch_step_ = 0;
  } else if (wanted == given) {
    ++switch_step_;
  } else {  // what has been written may still be how the four begin
    switch_step_ = given ? 1 : switch_step_ == 3 ? 2 : 0;
  }
  if (switch_step_ == kSwitchSteps) {
    switch_step_ = 0;
    phases_ = static_cast<std::uint8_t>((phases_ & 0xf0) | iwm_.phases());
    iwm_.connect(0, nullptr, now);
    iwm_.connect(1, nullptr, now);
    time_ = now * 2;
    set_mode(static_cast<std::uint8_t>(mode_ | kIsm), now);
  }
}

std::uint8_t Swim::peek(int address) const {
  if (!ism()) {
    return iwm_.peek(address);
  }
  Swim copy = *this;
  copy.drive_ = nullptr;
  return copy.ism_read(address & 7);
}

// ---- the registers ----

std::uint8_t Swim::ism_read(int reg) {
  switch (reg) {
  case kData: {
    const unsigned entry = pop();
    if (error_ == 0) {
      if (entry == kNoEntry) {
        error_ = kErrorFifo;
      } else if ((entry & kEntryMark) != 0) {
        error_ = kErrorMark;
      }
    }
    return static_cast<std::uint8_t>(entry);
  }
  case kMark: {
    const unsigned entry = pop();
    if (entry == kNoEntry) {
      fail(kErrorFifo);
    }
    return static_cast<std::uint8_t>(entry);
  }
  case kError: {
    const std::uint8_t value = error_;
    error_ = 0;
    return value;
  }
  case kParameter: {
    const std::uint8_t value = parameters_[parameter_index_];
    parameter_index_ = (parameter_index_ + 1) & 15;
    return value;
  }
  case kPhases:
    return phases_;
  case kSetup:
    return setup_;
  case kMode:
    return mode_;
  default:
    break;
  }
  // the handshake
  unsigned value = 0;
  if (fifo_count_ > 0) {
    const unsigned newest = fifo_[fifo_count_ - 1u];
    value |= (newest & kEntryMark) != 0 ? 0x01u : 0u;
    value |= (newest & kEntryCrcGood) == 0 ? 0x02u : 0u;
  }
  value |= drive_ == nullptr || drive_->sense(time_ / 2) ? 0x0cu : 0u;
  value |= error_ != 0 ? 0x20u : 0u;
  // the bytes it can take, or give
  const int ready = (mode_ & kWriting) != 0 ? 2 - fifo_count_ : fifo_count_;
  value |= ready == 2 ? 0xc0u : ready == 1 ? 0x80u : 0u;
  return static_cast<std::uint8_t>(value);
}

void Swim::ism_write(int reg, std::uint8_t value, std::uint64_t now) {
  switch (reg) {
  case kData:
  case kMark:
  case kError: {
    const unsigned entry = reg == kData ? value : reg == kMark ? kEntryMark | value : kEntryCrc;
    if (!push(entry)) {
      fail(kErrorFifo);
    }
    break;
  }
  case kParameter:
    parameters_[parameter_index_] = value;
    parameter_index_ = (parameter_index_ + 1) & 15;
    break;
  case kPhases:
    phases_ = value;
    drive_phases(now);
    break;
  case kSetup:
    setup_ = value;
    break;
  case kMode:
    parameter_index_ = 0;
    set_mode(static_cast<std::uint8_t>(mode_ & ~value), now);
    break;
  default:
    set_mode(static_cast<std::uint8_t>(mode_ | value), now);
    break;
  }
  if ((mode_ & kClearFifo) != 0) {
    clear_fifo();
  }
}

void Swim::set_mode(std::uint8_t mode, std::uint64_t now) {
  const std::uint8_t before = mode_;
  mode_ = mode;
  const auto writes = [](std::uint8_t of) { return (of & (kAction | kWriting)) == (kAction | kWriting); };
  const auto reads = [](std::uint8_t of) { return (of & (kAction | kWriting)) == kAction; };
  if (writes(before) && !writes(mode)) {
    if (drive_ != nullptr) {
      drive_->end_write(now);
    }
    write_wait_ = 0;
  }
  if (((before ^ mode) & (kDrives | kMotorOn | kIsm)) != 0) {
    select_ism_drive(now);
  }
  if ((mode & kIsm) == 0 && (before & kIsm) != 0) {
    iwm_.set_phases(phases_ & 0x0f, now);
    for (std::size_t i = 0; i < drives_.size(); ++i) {
      iwm_.connect(static_cast<int>(i), drives_[i], now);
    }
    return;
  }
  if (writes(mode) && !writes(before)) {
    write_bits_ = write_cell_count_ = 0;
    write_value_ = 0;
    write_wait_ = 0;
    if (drive_ != nullptr) {
      drive_->begin_write(now);
    }
  }
  if (reads(mode) && !reads(before)) {
    last_edge_ = time_;
    last_long_ = last_short_ = 1;
    correction_ = (setup_ & kSetupGcr) != 0 ? Correction::kSynchronised : Correction::kStart;
    measured_.fill(0);
    factor_.fill(0);
    side_ = measured_cells_ = 0;
    data_ = data_bits_ = 0;
    mark_ = false;
  }
}

void Swim::select_ism_drive(std::uint64_t now) {
  IwmDrive* next = nullptr;
  if ((mode_ & kIsm) != 0 && (mode_ & kMotorOn) != 0) {
    next = (mode_ & kDrives) == 0x02 ? drives_[0] : (mode_ & kDrives) == 0x04 ? drives_[1] : nullptr;
  }
  if (next == drive_) {
    return;
  }
  if (drive_ != nullptr) {
    if ((mode_ & (kAction | kWriting)) == (kAction | kWriting)) {
      drive_->end_write(now);
    }
    drive_->set_enabled(now, false);
  }
  drive_ = next;
  if (drive_ != nullptr) {
    drive_->set_enabled(now, true);
    drive_phases(now);
  }
}

// Each phase line is an output if its bit in the upper half is set; as an input it reads as low.
void Swim::drive_phases(std::uint64_t now) {
  const auto lines = static_cast<std::uint8_t>(phases_ & (phases_ >> 4));
  for (IwmDrive* drive : drives_) {
    if (drive != nullptr) {
      drive->set_phases(now, lines);
    }
  }
}

void Swim::fail(std::uint8_t error) {
  if (error_ == 0) { // the first is kept
    error_ = error;
  }
}

bool Swim::push(unsigned value) {
  if (fifo_count_ >= fifo_.size()) {
    return false;
  }
  fifo_[fifo_count_] = static_cast<std::uint16_t>(value);
  ++fifo_count_;
  return true;
}

unsigned Swim::pop() {
  if (fifo_count_ == 0) {
    return kNoEntry;
  }
  const unsigned value = fifo_[0];
  fifo_[0] = fifo_[1];
  --fifo_count_;
  return value;
}

void Swim::clear_fifo() {
  fifo_count_ = 0;
  crc_ = kCrcStart;
}

void Swim::crc_bit(int bit) {
  const bool carry = ((crc_ >> 15) & 1) != bit;
  crc_ = static_cast<std::uint16_t>((crc_ << 1) ^ (carry ? kCrcPolynomial : 0));
}

// ---- time ----

void Swim::ism_sync(std::uint64_t now) {
  const std::uint64_t end = now * 2;
  if (end <= time_) {
    return;
  }
  if ((mode_ & kAction) != 0) {
    if ((mode_ & kWriting) != 0) {
      run_write(end);
    } else {
      run_read(end);
    }
  }
  time_ = end;
}

// ---- writing ----

void Swim::run_write(std::uint64_t end) {
  while (time_ < end) {
    if (write_wait_ > 0) {
      const auto step = static_cast<std::uint32_t>(std::min<std::uint64_t>(write_wait_, end - time_));
      write_wait_ -= step;
      time_ += step;
      continue;
    }
    if (write_cell_count_ == 0) {
      next_write_bit();
      if ((mode_ & kAction) == 0) {
        return;
      }
      continue;
    }
    --write_cell_count_;
    const bool flux = ((write_cells_ >> write_cell_count_) & 1) != 0;
    if (flux && drive_ != nullptr) {
      drive_->write_flux(time_ / 2);
    }
    write_wait_ = parameters_[flux ? kTimeOne : kTimeZero] + 4u;
    write_wait_ <<= (setup_ & kSetupHalfClock) != 0 ? 1 : 0;
  }
}

// The trans-space machine: a data bit as MFM's reversals.
void Swim::next_write_bit() {
  if (write_bits_ == 0) {
    if ((write_value_ & kEntryCrc) != 0) {
      write_value_ = crc_ >> 8; // its second half
    } else {
      const unsigned entry = pop();
      if (entry == kNoEntry) {
        fail(kErrorUnderrun);
        if (drive_ != nullptr) {
          drive_->end_write(time_ / 2);
        }
        mode_ &= static_cast<std::uint8_t>(~kAction);
        return;
      }
      write_value_ = static_cast<std::uint16_t>((entry & kEntryCrc) != 0 ? kEntryCrc | (crc_ >> 8) : entry);
    }
    write_bits_ = 8;
    if ((write_value_ & kEntryMark) != 0) {
      crc_ = kCrcStart;
    }
  }
  --write_bits_;
  const int bit = (write_value_ >> write_bits_) & 1;
  const bool mark = (write_value_ & kEntryMark) != 0;
  if (!mark) {
    crc_bit(bit);
  }
  write_history_ = static_cast<std::uint8_t>((write_history_ << 1) | bit);
  if ((setup_ & kSetupRawCells) != 0) {
    write_cells_ = static_cast<std::uint8_t>(bit);
    write_cell_count_ = 1;
    return;
  }
  // Its two times are of a half and of a whole bit: a reversal takes the whole one, whether it is a zero's clock or a
  // one's middle. A one after a zero waits a half first, and a zero after a one waits the half that is left. A mark
  // leaves out the clock after a one and three zeros.
  struct Cells {
    std::uint8_t count;
    std::uint8_t reversals;
  };
  static constexpr std::array<Cells, 4> kCells = {{{1, 1}, {2, 1}, {1, 0}, {1, 1}}};
  const bool missing = mark && (write_history_ & 0x0f) == 0x08;
  const Cells cells = missing ? Cells{2, 0} : kCells[write_history_ & 3u];
  write_cells_ = cells.reversals;
  write_cell_count_ = cells.count;
}

// ---- reading ----

void Swim::run_read(std::uint64_t end) {
  while (time_ < end) {
    const std::uint64_t flux =
        drive_ != nullptr ? drive_->next_flux(time_ / 2 + 1, end / 2) : IwmDrive::kNever;
    const bool edge = flux != IwmDrive::kNever && flux * 2 <= end;
    const std::uint64_t to = edge ? flux * 2 : end;
    resolve(to - last_edge_, edge);
    if (edge) {
      last_edge_ = to;
    }
    time_ = to;
  }
}

// How many cells an interval is, up to four, by the two parameters that say where the second and third begin.
unsigned Swim::cells_in(std::uint64_t length, int first, int second) const {
  const unsigned factor = factor_[side_];
  const std::uint64_t scale = factor < 192 ? factor | 256u : factor;
  std::uint64_t limit = parameters_[kMinimum] + 6u;
  const std::array<unsigned, 3> steps = {parameters_[static_cast<std::size_t>(first)] + 4u,
                                         parameters_[static_cast<std::size_t>(second)] + 4u,
                                         parameters_[kRepeat] + 4u};
  unsigned cells = 0;
  while (length > (scale * limit) >> 8) {
    if (cells == steps.size()) {
      return cells + 1;
    }
    limit += steps[cells];
    ++cells;
  }
  return cells;
}

// An interval is judged twice, as it would be after a long one and after a short one: magnetism pulls reversals that
// are close together apart. Where the two differ the next interval decides.
void Swim::resolve(std::uint64_t length, bool edge) {
  const bool was_marginal = marginal(last_long_, last_short_);
  const bool was_short = last_long_ == 1 && last_short_ == 1;
  unsigned shorter = 0;
  unsigned longer = 0;
  if (was_short) {
    shorter = cells_in(length, kShortShortShort, kShortLongShort);
    longer = cells_in(length, kShortShortLong, kShortLongLong);
  } else if (was_marginal) {
    shorter = cells_in(length, kLongShortShort, kMiddle);
    longer = cells_in(length, kLongShortLong, kMiddle);
  } else {
    shorter = cells_in(length, kLongShortShort, kLongLongShort);
    longer = cells_in(length, kLongShortLong, kLongLongLong);
  }
  if (shorter == 4 || longer == 4) {
    fail(kErrorLong);
  }
  if (!edge) {
    return;
  }
  if (shorter == 0) {
    shorter = longer = 1; // a splice's, which the chip lets pass here
  }
  shorter = std::min(shorter, 3u);
  longer = std::min(longer, 3u);
  const bool is_marginal = marginal(longer, shorter);
  std::array<int, 2> cells{};
  std::size_t count = 0;
  if (was_marginal && is_marginal) {
    fail(kErrorCells);
    cells = {last_long_, static_cast<int>(longer)};
    count = 2;
  } else {
    if (was_marginal) {
      cells[count++] = shorter == 1 ? last_short_ : last_long_;
    }
    if (!is_marginal) {
      cells[count++] = static_cast<int>(shorter == 1 ? shorter : longer);
    }
  }
  last_long_ = static_cast<std::uint8_t>(longer);
  last_short_ = static_cast<std::uint8_t>(shorter);
  for (std::size_t i = 0; i < count; ++i) {
    take_cell(cells[i], length);
    side_ ^= 1;
  }
}

// The correction machine, then the trans-space machine backwards. Types 1, 2 and 3 are the short, middle and long
// intervals.
void Swim::take_cell(int type, std::uint64_t length) {
  bool drop_first = false;
  switch (correction_) {
  case Correction::kStart:
    measured_.fill(0);
    side_ = 0;
    measured_cells_ = 0;
    correction_ = Correction::kMeasure;
    return;
  case Correction::kMeasure:
    if (type != 1) {
      correction_ = Correction::kStart;
      return;
    }
    measured_[side_] += static_cast<std::uint32_t>(parameters_[kMultiplier] * (length >> 1));
    ++measured_cells_;
    if (measured_cells_ == kMeasuredCells) {
      for (std::size_t i = 0; i < measured_.size(); ++i) {
        factor_[i] = static_cast<std::uint8_t>(measured_[i] >> 8);
        if (measured_[i] < kFastest || measured_[i] >= kSlowest) {
          fail(kErrorCorrection);
        }
      }
      correction_ = Correction::kWaitForMark;
    }
    return;
  case Correction::kWaitForMark:
    if (type == 1) {
      return;
    }
    correction_ = Correction::kCheckMark;
    data_ = data_bits_ = 0;
    mark_ = false;
    crc_ = kCrcStart;
    drop_first = true;
    break;
  default:
    break;
  }
  if ((setup_ & kSetupGcr) == 0) {
    take_mfm_cell(type, drop_first);
    return;
  }
  for (int i = 1; i <= type; ++i) {
    data_ = static_cast<std::uint8_t>((data_ << 1) | (i == type ? 1 : 0));
    if ((data_ & 0x80) != 0) {
      if (!push(data_)) {
        fail(kErrorUnderrun);
      }
      data_ = 0;
    }
  }
}

void Swim::take_mfm_cell(int type, bool drop_first) {
  struct Bits {
    int count;
    int value;
  };
  // The data bits that each interval ends, after a one and after a zero. The last can only be a mark's.
  static constexpr std::array<Bits, 6> kBits = {{{1, 1}, {1, 0}, {2, 1}, {1, 0}, {2, 1}, {2, 0}}};
  constexpr int kMarkInterval = 5;
  const int index = ((data_ & 1) != 0 ? 0 : 3) + type - 1;
  const Bits bits = kBits[static_cast<std::size_t>(index)];
  mark_ = mark_ || index == kMarkInterval;
  for (int i = bits.count - (drop_first ? 2 : 1); i >= 0; --i) {
    const int bit = (bits.value >> i) & 1;
    data_ = static_cast<std::uint8_t>((data_ << 1) | bit);
    ++data_bits_;
    crc_bit(bit);
    if (data_bits_ != 8) {
      continue;
    }
    if (correction_ == Correction::kCheckMark) {
      if (!mark_) {
        correction_ = Correction::kStart;
        return;
      }
      correction_ = Correction::kSynchronised;
    }
    unsigned entry = data_;
    if (mark_) {
      mark_ = false;
      entry |= kEntryMark;
      crc_ = kCrcStart;
    }
    entry |= crc_ == 0 ? kEntryCrcGood : 0u;
    if (!push(entry)) {
      fail(kErrorUnderrun);
    }
    data_bits_ = 0;
  }
}

void Swim::sync_state(emu::StateArchive& archive) {
  archive.section("Swim", 1, [&] {
    archive.sync("Time", time_);
    archive.sync("Mode", mode_);
    archive.sync("Setup", setup_);
    archive.sync("Error", error_);
    archive.sync("Phases", phases_);
    archive.sync("SwitchStep", switch_step_);
    archive.sync_array("Parameters", std::span(parameters_));
    archive.sync("ParameterIndex", parameter_index_);
    archive.sync_array("Fifo", std::span(fifo_));
    archive.sync("FifoCount", fifo_count_);
    archive.sync("Crc", crc_);
    archive.sync("WriteValue", write_value_);
    archive.sync("WriteBits", write_bits_);
    archive.sync("WriteHistory", write_history_);
    archive.sync("WriteCells", write_cells_);
    archive.sync("WriteCellCount", write_cell_count_);
    archive.sync("WriteWait", write_wait_);
    archive.sync("LastEdge", last_edge_);
    archive.sync("LastLong", last_long_);
    archive.sync("LastShort", last_short_);
    archive.sync("Correction", correction_);
    archive.sync_array("Measured", std::span(measured_));
    archive.sync_array("Factor", std::span(factor_));
    archive.sync("Side", side_);
    archive.sync("MeasuredCells", measured_cells_);
    archive.sync("Data", data_);
    archive.sync("DataBits", data_bits_);
    archive.sync("Mark", mark_);
    iwm_.sync_state(archive);
  });
  if (archive.is_reading()) {
    // which drives the two halves hold follows from the mode; the drives' own states say what is enabled
    const bool motor = ism() && (mode_ & kMotorOn) != 0;
    drive_ = motor && (mode_ & kDrives) == 0x02 ? drives_[0] : motor && (mode_ & kDrives) == 0x04 ? drives_[1] : nullptr;
    iwm_.attach(ism() ? nullptr : drives_[0], ism() ? nullptr : drives_[1]);
  }
}

} // namespace vitrine::devices
