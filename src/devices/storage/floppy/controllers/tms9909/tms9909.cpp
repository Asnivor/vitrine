// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/controllers/tms9909/tms9909.h"

#include <algorithm>
#include <memory>
#include <span>
#include <utility>

namespace vitrine::devices {
namespace {

// The commands, by their top four bits.
constexpr int kClearInterrupt = 0x0;
constexpr int kAbort = 0x1;
constexpr int kReset = 0x2;
constexpr int kRecalibrate = 0x4;
constexpr int kHeadUnload = 0x6;
constexpr int kHeadLoad = 0x7;
constexpr int kReadSector = 0x8;
constexpr int kWriteSector = 0x9;
constexpr int kFormatTrack = 0xA;
constexpr int kSoftSectors = 0x08; // the next bit of the last three

// The partitions of the registers.
constexpr int kIds = 0;
constexpr int kRates = 1;
constexpr int kTransfer = 2;
constexpr int kFill = 3;
constexpr int kLast = 7;
constexpr int kNewTrack = 4;
constexpr int kFirstLocation = 4; // of the drives' tracks

// What a command ends with: the busy bit and the handshake's are high, and a code below.
constexpr int kDone = 0xFF;
constexpr std::uint8_t kNotBusy = 0x80;
constexpr std::uint8_t kHandshake = 0x40;
constexpr int kReadErrors = 0x20;
constexpr int kWriteErrors = 0x30;
constexpr int kFormatErrors = 0x10;
constexpr int kNotReady = 0x00;
constexpr int kNoRates = 0x04;
constexpr int kNoTrack0 = 0x08;
constexpr int kWrongTrack0 = 0x0C;
constexpr int kNoSync = 0x09;
constexpr int kNoIdMark = 0x0A;
constexpr int kIdCheck = 0x0B;
constexpr int kNoId = 0x0C;
constexpr int kNoData = 0x0D;      // reading
constexpr int kProtected = 0x0D;   // writing and formatting
constexpr int kLostData = 0x0E;
constexpr int kDataCheck = 0x0F;
constexpr int kFormatLostData = 0x3F;

constexpr int kNominalCells = 100'000;
constexpr int kReadyMilliseconds = 1250;
constexpr int kMostSteps = 255;

} // namespace

void Tms9909::configure_timing(std::int64_t clock_hz) {
  clock_hz_ = clock_hz;
  for (FloppyDrive* unit : drives) {
    if (unit != nullptr) {
      unit->configure_timing(clock_hz);
    }
  }
}

void Tms9909::reset() {
  phase_ = Phase::Idle;
  wait_ = kNever;
  status_ = kDone;
  interrupt_ = false;
  selected_ = -1;
  head_loaded_ = false;
  idle_turns_ = 0;
  cells_.clear();
}

// ---- the bus ----

std::uint8_t Tms9909::read(int address) const {
  return address == 0 ? status_ : reg(command_ >> 6, address);
}

void Tms9909::write(int address, std::uint8_t value) {
  if (address != 0) {
    const int partition = command_ >> 6;
    set_reg(partition, address, value);
    const int kind = command_ >> 4;
    const bool transfer = (kind == kReadSector || kind == kWriteSector) && address == kLast;
    if (!busy() && ((kind == kRecalibrate && address == kLast) || transfer ||
                    (kind == kFormatTrack && address == kNewTrack))) {
      start();
    }
    return;
  }
  const int kind = value >> 4;
  if (busy() && kind != kClearInterrupt && kind != kReset) {
    // A command stops the one in hand.
    if (phase_ == Phase::Write) {
      commit_write();
    }
    command_ = value;
    finish(status_ & 0x3F);
    return;
  }
  command_ = value;
  switch (kind) {
  case kClearInterrupt: interrupt_ = false; break;
  case kAbort: interrupt_ = true; break;
  case kReset:
    reset();
    interrupt_ = true;
    break;
  case kHeadUnload:
  case kHeadLoad:
    head_loaded_ = kind == kHeadLoad;
    finish(kDone);
    break;
  default: break;
  }
}

void Tms9909::finish(int code) {
  constexpr int kMicroseconds = 20;
  const int handshake = aborted_ ? 0 : kHandshake;
  status_ = static_cast<std::uint8_t>(code == kDone ? kDone & ~kNotBusy : (code & 0x3F) | handshake);
  phase_ = Phase::Finish;
  wait_ = std::max<std::int64_t>(1, clock_hz_ * kMicroseconds / 1'000'000);
}

int Tms9909::command_base() const {
  switch (command_ >> 4) {
  case kReadSector: return kReadErrors;
  case kWriteSector: return kWriteErrors;
  case kFormatTrack: return kFormatErrors;
  default: return 0;
  }
}

void Tms9909::start() {
  status_ = static_cast<std::uint8_t>(kDone & ~kNotBusy);
  aborted_ = false;
  idle_turns_ = 0;
  if ((command_ >> 4) == kRecalibrate) {
    recalibrating_ = command_ & 0x0F;
    set_reg(kTransfer, kNewTrack, 0);
    next_recalibration();
    return;
  }
  if ((command_ & kSoftSectors) == 0) {
    finish(command_base() + 8); // no disk here has sector holes
    return;
  }
  select(command_ & 3);
}

// ---- time ----

void Tms9909::clock(int cycles) {
  while (cycles > 0) {
    std::int64_t step = std::min<std::int64_t>(cycles, wait_);
    FloppyDrive* unit = drive();
    const bool turning = unit != nullptr && unit->disk != nullptr && unit->motor_on && unit->at_speed();
    if (turning) {
      step = std::min<std::int64_t>(step, unit->cycles_per_revolution() - unit->rotation_cycles());
    }
    step = std::max<std::int64_t>(step, 1);
    const int before = unit != nullptr ? unit->rotation_cycles() : 0;
    for (FloppyDrive* any : drives) {
      if (any != nullptr) {
        any->clock(static_cast<int>(step));
      }
    }
    cycles -= static_cast<int>(step);
    if (wait_ != kNever) {
      wait_ -= step;
    }
    if (turning && unit->rotation_cycles() < before) {
      index_passed();
    }
    if (phase_ == Phase::Ready && ready_) {
      drive_ready();
    } else if (wait_ <= 0) {
      event();
    }
  }
}

void Tms9909::index_passed() {
  constexpr int kTurnsLoaded = 4;
  switch (phase_) {
  case Phase::Idle:
    if (++idle_turns_ >= kTurnsLoaded) {
      head_loaded_ = false;
      selected_ = -1;
    }
    break;
  case Phase::Search:
  case Phase::CheckId:
    if (++turns_ > 1) {
      finish(command_base() + search_code_);
    }
    break;
  case Phase::FormatStart:
    field_cell_ = 0;
    cells_.clear();
    phase_ = Phase::Format;
    wait_ = 1;
    break;
  case Phase::Format:
    commit_format();
    finish(kDone);
    break;
  default: break;
  }
}

void Tms9909::event() {
  wait_ = kNever;
  switch (phase_) {
  case Phase::Finish:
    status_ |= kNotBusy;
    phase_ = Phase::Idle;
    interrupt_ = true;
    idle_turns_ = 0;
    break;
  case Phase::Ready: finish(command_base() + kNotReady + std::max(selected_, 0)); break;
  case Phase::StepIn:
    step(true);
    if (--steps_ == 0) {
      phase_ = Phase::StepOut;
    }
    wait_ = head_time(1);
    break;
  case Phase::StepOut:
    if (drive() != nullptr && drive()->track0()) {
      set_reg(kFill, kFirstLocation + selected_, 0);
      recalibrating_ &= ~(1 << selected_);
      next_recalibration();
    } else if (++steps_ > kMostSteps) {
      finish(kNoTrack0 + selected_);
    } else {
      step(false);
      wait_ = head_time(1);
    }
    break;
  case Phase::Seek: seek(); break;
  case Phase::Settle: after_seek(); break;
  case Phase::HeadLoad: head_loaded(); break;
  case Phase::CheckId: check_id(); break;
  case Phase::DataMark: find_data_mark(); break;
  case Phase::Read: read_byte(); break;
  case Phase::ReadCheck: check_data(); break;
  case Phase::Write: write_byte(); break;
  case Phase::WriteEnd:
    commit_write();
    if (aborted_) {
      finish(kWriteErrors + kLostData);
    } else {
      record_done();
    }
    break;
  case Phase::Format: format_field(); break;
  default: break;
  }
}

// ---- the drive ----

void Tms9909::select(int number) {
  if (selected_ == number) {
    drive_ready();
    return;
  }
  selected_ = number;
  head_loaded_ = false;
  phase_ = Phase::Ready;
  wait_ = clock_hz_ * kReadyMilliseconds / 1000;
}

bool Tms9909::rates_defined(int number) const {
  const int rates = (reg(kRates, kLast) >> (2 * number)) & 3;
  return rates == 1 || rates == 2;
}

// The drive's own set of the three times: the first (A) or the second (B).
std::int64_t Tms9909::head_time(int index) const {
  constexpr int kSetB = 3;
  const int rates = (reg(kRates, kLast) >> (2 * std::max(selected_, 0))) & 3;
  const std::int64_t halves = reg(kRates, index + (rates == 1 ? kSetB : 0));
  return std::max<std::int64_t>(1, halves * clock_hz_ / 2000);
}

void Tms9909::drive_ready() {
  if (!rates_defined(selected_)) {
    finish(command_base() + kNoRates + selected_);
    return;
  }
  if ((command_ >> 4) == kRecalibrate) {
    constexpr int kStepsIn = 3;
    steps_ = kStepsIn;
    phase_ = Phase::StepIn;
    wait_ = head_time(1);
    return;
  }
  steps_ = 0;
  phase_ = Phase::Seek;
  seek();
}

void Tms9909::next_recalibration() {
  for (int number = 0; number < kDrives; ++number) {
    if ((recalibrating_ >> number & 1) != 0) {
      select(number);
      return;
    }
  }
  finish(kDone);
}

void Tms9909::step(bool inwards) {
  if (FloppyDrive* unit = drive()) {
    unit->step(inwards);
  }
}

void Tms9909::seek() {
  const int location = kFirstLocation + selected_;
  const int at = reg(kFill, location);
  const int target = reg(kTransfer, kNewTrack);
  if (steps_ > 0) {
    const bool track0 = drive() != nullptr && drive()->track0();
    if (track0 != (at == 0)) {
      finish(kWrongTrack0 + selected_);
      return;
    }
  }
  if (at == target) {
    phase_ = Phase::Settle;
    if (steps_ > 0) {
      wait_ = head_time(2);
    } else {
      after_seek();
    }
    return;
  }
  const bool inwards = target > at;
  step(inwards);
  ++steps_;
  set_reg(kFill, location, static_cast<std::uint8_t>(inwards ? at + 1 : at - 1));
  phase_ = Phase::Seek;
  wait_ = head_time(1);
}

void Tms9909::after_seek() {
  constexpr std::uint8_t kTransferData = 0x40;
  const bool formatting = (command_ >> 4) == kFormatTrack;
  if (!formatting && (reg(kTransfer, kLast) & kTransferData) == 0) {
    finish(kDone);
    return;
  }
  phase_ = Phase::HeadLoad;
  if (head_loaded_) {
    head_loaded();
    return;
  }
  head_loaded_ = true;
  wait_ = head_time(3);
}

void Tms9909::head_loaded() {
  const bool formatting = (command_ >> 4) == kFormatTrack;
  const bool writing = (command_ >> 4) == kWriteSector;
  if ((formatting || writing) && drive() != nullptr && drive()->write_protected()) {
    finish(command_base() + kProtected);
    return;
  }
  if (formatting) {
    phase_ = Phase::FormatStart; // at the index hole
    return;
  }
  records_ = std::max(reg(kTransfer, 3) & 0x3F, 1);
  search_code_ = kNoSync;
  turns_ = 0;
  search();
}

// ---- the track ----

// A disk of 5.25 inches turns at the rates of 125,000 bits a second in FM and 250,000 in MFM.
bool Tms9909::rate_fits() const {
  constexpr int kFmSlow = 0x5;
  constexpr int kMfmMiddle = 0xA;
  const int choice = reg(kTransfer, 1) >> 4;
  return choice == kFmSlow || choice == kMfmMiddle;
}

FluxDisk::Track Tms9909::track() const {
  const FloppyDrive* unit = drive();
  return unit != nullptr ? unit->current_track(side()) : nullptr;
}

int Tms9909::cell_count() const {
  const auto media = track();
  return media != nullptr && media->cell_count() > 0 ? media->cell_count() : kNominalCells;
}

int Tms9909::current_cell() const {
  FloppyDrive* unit = drive();
  if (unit == nullptr) {
    return 0;
  }
  return static_cast<int>(std::int64_t{unit->rotation_cycles()} * cell_count() / unit->cycles_per_revolution());
}

// Until the head has reached a cell, which is ahead of it.
std::int64_t Tms9909::cycles_to_cell(int cell) const {
  FloppyDrive* unit = drive();
  if (unit == nullptr) {
    return kNever;
  }
  const std::int64_t count = cell_count();
  std::int64_t distance = (cell - current_cell()) % count;
  if (distance <= 0) {
    distance += count;
  }
  return std::max<std::int64_t>(1, (distance * unit->cycles_per_revolution() + count - 1) / count);
}

bool Tms9909::bit_at(const MfmTrack& media, int cell) {
  const int at = cell % media.cell_count();
  return media.weak(at) ? weak_rng.noise_bit() : media.cell(at);
}

std::uint8_t Tms9909::byte_at(const MfmTrack& media, int cell) {
  const int spacing = cells_per_byte() / 8;
  int value = 0;
  for (int bit = 0; bit < 8; ++bit) {
    value = (value << 1) | (bit_at(media, cell + bit * spacing + spacing / 2) ? 1 : 0);
  }
  return static_cast<std::uint8_t>(value);
}

int Tms9909::find_mark(const MfmTrack& media, int from, int reach, std::uint8_t clock_bits, std::uint8_t data_bits, int count,
                       bool& sync_seen) {
  constexpr int kHalfBits = 16;
  const auto interleave = [](int clocks, int bits) {
    std::uint32_t value = 0;
    for (int bit = 7; bit >= 0; --bit) {
      value = (value << 2) | static_cast<std::uint32_t>((clocks >> bit & 1) << 1 | (bits >> bit & 1));
    }
    return value;
  };
  const std::uint32_t mark = interleave(clock_bits, data_bits);
  // The synchronisation is all of one byte with its proper clock bits: 0 or FF, as nothing else repeats.
  const int sync = reg(kFill, 2);
  const std::uint32_t before = interleave(single_density() || sync == 0 ? 0xFF : 0, sync);

  const int half = cells_per_byte() / kHalfBits;
  // One shift register for each cell of a half bit, as the marks may start at any.
  std::array<std::uint64_t, 2> window{};
  std::array<std::uint32_t, 2> earlier{};
  const int size = count * kHalfBits;
  const std::uint64_t mask = size >= 64 ? ~std::uint64_t{0} : (std::uint64_t{1} << size) - 1;
  std::uint64_t wanted = 0;
  for (int index = 0; index < count; ++index) {
    wanted = (wanted << kHalfBits) | mark;
  }
  for (int offset = 0; offset < reach; ++offset) {
    const auto phase = static_cast<std::size_t>(offset % half);
    const std::uint64_t leaving = (window[phase] >> (size - 1)) & 1;
    earlier[phase] = ((earlier[phase] << 1) | static_cast<std::uint32_t>(leaving)) & 0xFFFF;
    window[phase] = ((window[phase] << 1) | (bit_at(media, from + offset) ? 1 : 0)) & mask;
    sync_seen = sync_seen || earlier[phase] == before;
    if (window[phase] == wanted && earlier[phase] == before) {
      const int start = from + offset - (size - 1) * half;
      return start % media.cell_count();
    }
  }
  return -1;
}

// ---- finding a sector ----

void Tms9909::search() {
  constexpr std::uint8_t kThreeMarks = 0x40;
  phase_ = Phase::Search;
  wait_ = kNever;
  const auto media = track();
  if (media == nullptr || !rate_fits()) {
    return; // the index pulses end it
  }
  const int marks = (reg(kIds, kLast) & kThreeMarks) != 0 ? 3 : 1;
  bool sync_seen = false;
  const int found =
      find_mark(*media, current_cell(), media->cell_count(), reg(kIds, 1), reg(kIds, 2), marks, sync_seen);
  if (sync_seen) {
    search_code_ = std::max(search_code_, kNoIdMark);
  }
  if (found < 0) {
    return;
  }
  constexpr int kCheckBytes = 2;
  const int id_length = reg(kIds, kLast) & 0x0F;
  field_cell_ = found;
  phase_ = Phase::CheckId;
  wait_ = cycles_to_cell((found + (id_length + kCheckBytes) * cells_per_byte()) % media->cell_count());
}

void Tms9909::check_id() {
  constexpr int kIdBytes = 4;
  constexpr std::uint8_t kChecked = 0x80;
  constexpr std::uint8_t kThreeMarks = 0x40;
  const auto media = track();
  if (media == nullptr) {
    search();
    return;
  }
  const std::uint8_t information = reg(kIds, kLast);
  const int marks = (information & kThreeMarks) != 0 ? 3 : 1;
  const int length = information & 0x0F;
  std::uint16_t crc = crc16::kInit;
  bool matches = true;
  for (int index = 0; index < length; ++index) {
    const std::uint8_t value = byte_at(*media, field_cell_ + index * cells_per_byte());
    crc = crc16::update(crc, value);
    const int id = index - marks;
    if (id >= 0 && id < kIdBytes && value != reg(kIds, 3 + id)) {
      matches = false;
    }
  }
  if (!matches) {
    search_code_ = kNoId;
    search();
    return;
  }
  if ((information & kChecked) != 0) {
    crc = crc16::update(crc, byte_at(*media, field_cell_ + length * cells_per_byte()));
    crc = crc16::update(crc, byte_at(*media, field_cell_ + (length + 1) * cells_per_byte()));
    if (crc != 0) {
      finish(command_base() + kIdCheck);
      return;
    }
    field_cell_ += 2 * cells_per_byte();
  }
  field_cell_ = (field_cell_ + length * cells_per_byte()) % media->cell_count(); // after the ID

  const int gap = reg(kTransfer, kLast) & 0x1F;
  length_ = (reg(kTransfer, 1) & 0x0F) << 8 | reg(kTransfer, 2);
  position_ = 0;
  crc_ = crc16::kInit;
  if ((command_ >> 4) == kWriteSector) {
    field_cell_ = (field_cell_ + gap * cells_per_byte()) % media->cell_count();
    cells_.clear();
    previous_bit_ = false;
    phase_ = Phase::Write;
    const int sync = reg(kFill, 3);
    for (int index = 0; index < sync; ++index) {
      put_byte(cells_, reg(kFill, 2));
    }
    wait_ = cycles_to_cell((field_cell_ + static_cast<int>(cells_.size())) % media->cell_count());
    return;
  }
  phase_ = Phase::DataMark;
  wait_ = std::max<std::int64_t>(1, cycles_to_cell((field_cell_ + std::max(gap, 1) * cells_per_byte()) %
                                                   media->cell_count()));
}

// ---- reading ----

void Tms9909::find_data_mark() {
  constexpr std::uint8_t kThreeMarks = 0x80;
  const auto media = track();
  if (media == nullptr) {
    finish(command_base() + kNoData);
    return;
  }
  const int marks = (reg(kTransfer, kLast) & kThreeMarks) != 0 ? 3 : 1;
  // It gives the synchronisation twice its length to go by.
  constexpr int kMargin = 8;
  const int gap = reg(kTransfer, kLast) & 0x1F;
  const int reach = (gap + 2 * reg(kFill, 3) + marks + kMargin) * cells_per_byte();
  bool sync_seen = false;
  const int found = find_mark(*media, field_cell_, reach, reg(kTransfer, 5), reg(kTransfer, 6), marks, sync_seen);
  if (found < 0) {
    finish(command_base() + kNoData);
    return;
  }
  field_cell_ = found;
  for (; position_ < marks; ++position_) {
    crc_ = crc16::update(crc_, reg(kTransfer, 6));
  }
  phase_ = position_ < length_ ? Phase::Read : Phase::ReadCheck;
  wait_ = cycles_to_cell((field_cell_ + (position_ + 1) * cells_per_byte()) % media->cell_count());
}

void Tms9909::read_byte() {
  const auto media = track();
  if (media == nullptr) {
    finish(command_base() + kNoData);
    return;
  }
  const std::uint8_t value = byte_at(*media, field_cell_ + position_ * cells_per_byte());
  crc_ = crc16::update(crc_, value);
  if (!aborted_ && !dma_.to_memory(value)) {
    aborted_ = true;
    status_ &= static_cast<std::uint8_t>(~kHandshake);
  }
  constexpr int kCheckBytes = 2;
  ++position_;
  const bool more = position_ < length_;
  phase_ = more ? Phase::Read : Phase::ReadCheck;
  wait_ = cycles_to_cell((field_cell_ + (position_ + (more ? 1 : kCheckBytes)) * cells_per_byte()) %
                         media->cell_count());
}

void Tms9909::check_data() {
  constexpr std::uint8_t kChecked = 0x20;
  const auto media = track();
  if (media != nullptr && (reg(kTransfer, kLast) & kChecked) != 0) {
    crc_ = crc16::update(crc_, byte_at(*media, field_cell_ + position_ * cells_per_byte()));
    crc_ = crc16::update(crc_, byte_at(*media, field_cell_ + (position_ + 1) * cells_per_byte()));
    if (crc_ != 0) {
      finish(kReadErrors + kDataCheck);
      return;
    }
  }
  if (aborted_) {
    finish(kReadErrors + kLostData);
    return;
  }
  record_done();
}

void Tms9909::record_done() {
  if (--records_ <= 0) {
    finish(kDone);
    return;
  }
  const int sector = 3 + ((reg(kIds, kLast) >> 4) & 3);
  set_reg(kIds, sector, static_cast<std::uint8_t>(reg(kIds, sector) + 1));
  search_code_ = kNoSync;
  turns_ = 0;
  search();
}

// ---- writing ----

void Tms9909::put_mark(std::vector<std::uint8_t>& cells, std::uint8_t clock_bits, std::uint8_t data_bits) {
  const bool wide = single_density();
  for (int bit = 7; bit >= 0; --bit) {
    cells.push_back(clock_bits >> bit & 1);
    if (wide) {
      cells.push_back(0);
    }
    cells.push_back(data_bits >> bit & 1);
    if (wide) {
      cells.push_back(0);
    }
  }
  previous_bit_ = (data_bits & 1) != 0;
}

void Tms9909::put_byte(std::vector<std::uint8_t>& cells, std::uint8_t data) {
  int clock_bits = 0xFF;
  if (!single_density()) {
    clock_bits = ~(data | data >> 1 | (previous_bit_ ? 0x80 : 0));
  }
  put_mark(cells, static_cast<std::uint8_t>(clock_bits & 0xFF), data);
}

void Tms9909::write_byte() {
  constexpr std::uint8_t kThreeMarks = 0x80;
  constexpr std::uint8_t kChecked = 0x20;
  const std::uint8_t information = reg(kTransfer, kLast);
  const int marks = (information & kThreeMarks) != 0 ? 3 : 1;
  if (position_ < marks) {
    put_mark(cells_, reg(kTransfer, 5), reg(kTransfer, 6));
    crc_ = crc16::update(crc_, reg(kTransfer, 6));
  } else {
    if (!aborted_) {
      if (const auto value = dma_.from_memory()) {
        last_byte_ = *value;
      } else {
        aborted_ = true;
        status_ &= static_cast<std::uint8_t>(~kHandshake);
      }
    }
    put_byte(cells_, last_byte_);
    crc_ = crc16::update(crc_, last_byte_);
  }
  ++position_;
  if (position_ >= length_) {
    if ((information & kChecked) != 0) {
      put_byte(cells_, static_cast<std::uint8_t>(crc_ >> 8));
      put_byte(cells_, static_cast<std::uint8_t>(crc_ & 0xFF));
    }
    put_byte(cells_, reg(kFill, 1));
    phase_ = Phase::WriteEnd;
  }
  wait_ = cycles_to_cell((field_cell_ + static_cast<int>(cells_.size())) % cell_count());
}

void Tms9909::commit_write() {
  overlay(field_cell_, cells_);
  cells_.clear();
}

void Tms9909::overlay(int first_cell, const std::vector<std::uint8_t>& cells) {
  FloppyDrive* unit = drive();
  if (unit == nullptr || unit->disk == nullptr) {
    return;
  }
  const auto media = track();
  const int count = cell_count();
  std::vector<std::uint8_t> packed =
      media != nullptr ? media->packed_cells() : std::vector<std::uint8_t>(static_cast<std::size_t>(count + 7) / 8);
  std::vector<std::uint8_t> weak = media != nullptr ? media->weak_mask() : std::vector<std::uint8_t>{};
  const std::size_t amount = std::min(cells.size(), static_cast<std::size_t>(count));
  for (std::size_t index = 0; index < amount; ++index) {
    const int cell = (first_cell + static_cast<int>(index)) % count;
    const auto byte = static_cast<std::size_t>(cell >> 3);
    const int mask = 1 << (cell & 7);
    packed[byte] = static_cast<std::uint8_t>(cells[index] != 0 ? packed[byte] | mask : packed[byte] & ~mask);
    if (!weak.empty()) {
      weak[byte] = static_cast<std::uint8_t>(weak[byte] & ~mask);
    }
  }
  unit->write_track(side(), std::make_shared<const MfmTrack>(std::move(packed), count, std::move(weak)));
}

// ---- formatting ----

// Each field comes as five bytes: its options and its length, its mark's clock and data, and the byte that fills it.
// Without the option to fill, its bytes follow one by one.
void Tms9909::format_field() {
  constexpr std::size_t kDescription = 5;
  constexpr int kChecked = 0x80;
  constexpr int kFilled = 0x40;
  constexpr int kThreeMarks = 0x20;
  std::array<std::uint8_t, kDescription> description{};
  for (std::uint8_t& value : description) {
    const auto given = dma_.from_memory();
    if (!given) {
      aborted_ = true;
      commit_format();
      finish(kFormatLostData);
      return;
    }
    value = *given;
  }
  const int options = description[0];
  const int length = (options & 0x0F) << 8 | description[1];
  const int marks = (options & kThreeMarks) != 0 ? 3 : 1;
  std::uint16_t crc = crc16::kInit;
  for (int index = 0; index < length; ++index) {
    std::uint8_t value = description[4];
    if (index < marks) {
      value = description[3];
      put_mark(cells_, description[2], value);
    } else {
      if ((options & kFilled) == 0) {
        const auto given = dma_.from_memory();
        aborted_ = aborted_ || !given;
        value = given.value_or(0);
      }
      put_byte(cells_, value);
    }
    crc = crc16::update(crc, value);
  }
  if ((options & kChecked) != 0) {
    put_byte(cells_, static_cast<std::uint8_t>(crc >> 8));
    put_byte(cells_, static_cast<std::uint8_t>(crc & 0xFF));
  }
  const int written = static_cast<int>(cells_.size());
  // The next is asked for once this one is on the disk; the index pulse ends the track.
  wait_ = written < kNominalCells && length > 0 ? cycles_to_cell(written) : kNever;
}

void Tms9909::commit_format() {
  FloppyDrive* unit = drive();
  if (unit == nullptr || unit->disk == nullptr || cells_.empty()) {
    return;
  }
  cells_.resize(static_cast<std::size_t>(kNominalCells));
  std::vector<std::uint8_t> packed(cells_.size() / 8);
  for (std::size_t index = 0; index < cells_.size(); ++index) {
    if (cells_[index] != 0) {
      packed[index >> 3] = static_cast<std::uint8_t>(packed[index >> 3] | 1 << (index & 7));
    }
  }
  unit->write_track(side(), std::make_shared<const MfmTrack>(std::move(packed), kNominalCells));
  cells_.clear();
}

void Tms9909::sync_state(emu::StateArchive& archive) {
  archive.section("tms9909", 1, [&] {
    archive.sync_array("registers", std::span(registers_));
    archive.sync("command", command_);
    archive.sync("status", status_);
    archive.sync("interrupt", interrupt_);
    archive.sync("ready", ready_);
    archive.sync("phase", phase_);
    archive.sync("wait", wait_);
    archive.sync("selected", selected_);
    archive.sync("head_loaded", head_loaded_);
    archive.sync("idle_turns", idle_turns_);
    archive.sync("recalibrating", recalibrating_);
    archive.sync("steps", steps_);
    archive.sync("turns", turns_);
    archive.sync("search_code", search_code_);
    archive.sync("field_cell", field_cell_);
    archive.sync("position", position_);
    archive.sync("length", length_);
    archive.sync("records", records_);
    archive.sync("aborted", aborted_);
    archive.sync("last_byte", last_byte_);
    archive.sync("crc", crc_);
    archive.sync("previous_bit", previous_bit_);
    archive.sync_vector("cells", cells_);
    std::uint64_t noise = weak_rng.state();
    archive.sync("noise", noise);
    weak_rng.set_state(noise);
  });
}

} // namespace vitrine::devices
