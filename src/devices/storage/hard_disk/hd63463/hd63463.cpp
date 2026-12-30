// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/hard_disk/hd63463/hd63463.h"

#include <algorithm>
#include <cstdlib>

namespace vitrine::devices {
namespace {

enum Command : std::uint8_t {
  kRecall = 0x08,
  kPolling = 0x10,
  kPollingDisable = 0x18,
  kCheckEcc = 0x20,
  kCheckDrive = 0x28,
  kOpenRead = 0x30,
  kOpenWrite = 0x38,
  kReadData = 0x40,
  kCheckData = 0x48,
  kBufferToMemory = 0x50,
  kReadId = 0x60,
  kFindId = 0x61,
  kReadErroneous = 0x70,
  kWriteData = 0x87,
  kCompareData = 0x88,
  kMemoryToBuffer = 0x90,
  kWriteFormat = 0xA3,
  kSeek = 0xC0,
  kRecalibrate = 0xC8,
  kTest = 0xE0,
  kSpecify = 0xE8,
  kAbort = 0xF0
};

// Specify's operation mode 1.
constexpr int kCommandEndMask = 0x20;
constexpr int kSeekEndMask = 0x10;
constexpr int kDriveErrorMask = 0x08;
constexpr int kParallelSeek = 0x01;

constexpr std::int64_t kThinking = 150; // clocks; the data sheet gives limits of 40 to 300 for the commands without a disk
constexpr int kIdBytes = 4;
constexpr std::uint8_t kFormatFill = 0x4E;

} // namespace

Hd63463::Hd63463(std::int64_t clocks_per_second) : clocks_per_second_(clocks_per_second) {}

void Hd63463::reset() {
  status_ = 0;
  parameters_.fill(0);
  pointer_ = 0;
  buffers_open_ = false;
  initialised_ = false;
  mode_ = {};
  phase_ = Phase::Idle;
  event_ = kNever;
  seek_end_.fill(0);
  valid_units_ = 0;
  full_ = pieces_to_give_ = 0;
  request_ = false;
}

bool Hd63463::interrupt() const {
  return ((status_ & kCommandEnd) != 0 && (mode_.mode1 & kCommandEndMask) == 0) ||
         ((status_ & kSeekEnd) != 0 && (mode_.mode1 & kSeekEndMask) == 0) ||
         ((status_ & kDriveError) != 0 && (mode_.mode1 & kDriveErrorMask) == 0);
}

// ---- The registers --------------------------------------------------------------------------------------------------

std::uint16_t Hd63463::read_data() {
  if (buffers_open_) {
    const std::size_t place = (pointer_ >> 15) * kBufferBytes + (pointer_ & 0xFE);
    pointer_ = static_cast<std::uint16_t>((pointer_ & 0x8000) | ((pointer_ + 2) & 0xFF));
    return static_cast<std::uint16_t>(buffers_[place] << 8 | buffers_[place + 1]);
  }
  const std::size_t place = pointer_ & 14;
  pointer_ = static_cast<std::uint16_t>((pointer_ + 2) & 15);
  return static_cast<std::uint16_t>(parameters_[place] << 8 | parameters_[place + 1]);
}

void Hd63463::write_data(std::uint16_t value) {
  const auto high = static_cast<std::uint8_t>(value >> 8);
  const auto low = static_cast<std::uint8_t>(value);
  if (buffers_open_) {
    const std::size_t place = (pointer_ >> 15) * kBufferBytes + (pointer_ & 0xFE);
    pointer_ = static_cast<std::uint16_t>((pointer_ & 0x8000) | ((pointer_ + 2) & 0xFF));
    buffers_[place] = high;
    buffers_[place + 1] = low;
    return;
  }
  if ((status_ & (kBusy | kParametersRejected)) != 0) {
    return;
  }
  const std::size_t place = pointer_ & 14;
  pointer_ = static_cast<std::uint16_t>((pointer_ + 2) & 15);
  parameters_[place] = high;
  parameters_[place + 1] = low;
}

std::uint16_t Hd63463::read_dma(std::int64_t clock) {
  run_to(clock);
  const std::size_t place = static_cast<std::size_t>(host_buffer_) * kBufferBytes + static_cast<std::size_t>(host_place_);
  const auto value = static_cast<std::uint16_t>(buffers_[place] << 8 | buffers_[place + 1]);
  if (!request_ || to_disk_) {
    return value;
  }
  host_place_ += 2;
  if (host_place_ == static_cast<int>(kBufferBytes)) {
    host_place_ = 0;
    host_buffer_ ^= 1;
    --full_;
    update_request();
    if (phase_ == Phase::Drain && full_ == 0) {
      now_ = clock;
      at(Phase::End, kThinking);
    }
  }
  return value;
}

void Hd63463::write_dma(std::uint16_t value, std::int64_t clock) {
  run_to(clock);
  if (!request_ || !to_disk_) {
    return;
  }
  const std::size_t place = static_cast<std::size_t>(host_buffer_) * kBufferBytes + static_cast<std::size_t>(host_place_);
  buffers_[place] = static_cast<std::uint8_t>(value >> 8);
  buffers_[place + 1] = static_cast<std::uint8_t>(value);
  host_place_ += 2;
  if (host_place_ == static_cast<int>(kBufferBytes)) {
    host_place_ = 0;
    host_buffer_ ^= 1;
    ++full_;
    --pieces_to_give_;
    update_request();
    if (phase_ == Phase::Drain && pieces_to_give_ == 0) {
      now_ = clock;
      if (command_ == kWriteFormat) {
        at(Phase::Track, 2 * turn() - now_ % turn()); // it starts at the index, and takes a turn
      } else {
        at(Phase::End, kThinking);
      }
    }
  }
}

void Hd63463::update_request() { request_ = to_disk_ ? pieces_to_give_ > 0 && full_ < 2 : full_ > 0 && dma(); }

void Hd63463::command(std::uint8_t code, std::int64_t clock) {
  run_to(clock);
  now_ = clock;
  if (code == kRecall) {
    status_ = 0;
    pointer_ = 0;
    buffers_open_ = false;
    if (phase_ != Phase::Idle) {
      phase_ = Phase::Idle;
      event_ = kNever;
    }
    return;
  }
  if (code >= kAbort) {
    request_ = false;
    full_ = pieces_to_give_ = 0;
    command_ = kAbort;
    status_ = kBusy;
    end(kAborted);
    return;
  }
  if (code == kPollingDisable) {
    status_ &= static_cast<std::uint8_t>(~(kPolling | kBusy));
    phase_ = Phase::Idle;
    event_ = kNever;
    return;
  }
  if ((status_ & kBusy) != 0) {
    return;
  }
  command_ = code;
  status_ = static_cast<std::uint8_t>(kBusy | (code == Command::kPolling ? kPolling : 0));
  buffers_open_ = false;
  pointer_ = 0;
  at(Phase::Begin, kThinking);
}

// ---- Commands -------------------------------------------------------------------------------------------------------

void Hd63463::end(int error, int bits) {
  error_ = static_cast<std::uint8_t>(error);
  end_bits_ = static_cast<std::uint8_t>(bits | (error != kNone ? kAbnormalEnd : 0));
  if (request_ && !to_disk_) { // what was read before still goes to the host
    phase_ = Phase::Drain;
    event_ = kNever;
    return;
  }
  request_ = false;
  at(Phase::End, kThinking);
}

void Hd63463::begin() {
  const bool positions = command_ == kSeek || command_ == kRecalibrate;
  const bool accesses = command_ == kReadData || command_ == kCheckData || command_ == kReadErroneous ||
                        command_ == kWriteData || command_ == kCompareData;
  const bool tracks = command_ == kReadId || command_ == kFindId || command_ == kWriteFormat;
  if (positions || accesses || tracks || command_ == kCheckDrive || command_ == Command::kPolling) {
    if (!initialised_) {
      end(kNotInitialised);
      return;
    }
    if (command_ == Command::kPolling) {
      event_ = kNever;
      phase_ = Phase::Settle;
      for (const std::int64_t arrives : seek_end_) {
        event_ = arrives != 0 ? std::min(event_, std::max(arrives, now_)) : event_;
      }
      return;
    }
    unit_ = parameters_[0];
    physical_head_ = parameters_[1];
    if (command_ == kCheckDrive) {
      end(kNone, 0);
      return;
    }
    if (disk() == nullptr) {
      end(kNotReady, kCommandEnd | kDriveError);
      return;
    }
    if (positions) {
      seek(command_ == kSeek ? word(2) : 0);
    } else if (physical_head_ > mode_.last_head) {
      end(kInvalidHead);
    } else if (accesses) {
      start_access();
    } else {
      start_track();
    }
    return;
  }
  switch (command_) {
  case kSpecify:
    specify();
    break;
  case kOpenRead:
  case kOpenWrite:
    pointer_ = static_cast<std::uint16_t>(word(0));
    buffers_open_ = true;
    status_ = 0;
    phase_ = Phase::Idle;
    event_ = kNever;
    break;
  case kMemoryToBuffer:
  case kBufferToMemory:
    to_disk_ = command_ == kMemoryToBuffer;
    host_buffer_ = parameters_[0] >> 7;
    host_place_ = parameters_[1] & 0xFE;
    full_ = to_disk_ ? 0 : 1;
    pieces_to_give_ = to_disk_ ? 1 : 0;
    request_ = true;
    phase_ = Phase::Drain;
    event_ = kNever;
    end_bits_ = kCommandEnd;
    error_ = kNone;
    break;
  case kTest:
    if (initialised_) {
      end(kRejectedTest, 0);
    } else {
      phase_ = Phase::Idle;
      event_ = kNever;
    }
    break;
  case kCheckEcc: // there are never errors to correct
    end(kNone, 0);
    break;
  default:
    end(kInvalidCommand, 0);
    break;
  }
}

void Hd63463::specify() {
  const auto& p = parameters_;
  mode_.mode1 = p[1];
  mode_.step_low = p[2];
  mode_.units = p[3] & 0x0F;
  mode_.time_over = std::max(1, p[4] >> 2);
  mode_.last_cylinder = (p[4] & 3) << 8 | p[5];
  mode_.last_head = p[6] & 7;
  mode_.last_sector = p[7];
  mode_.step_high = p[8] >> 3;
  mode_.bytes = std::clamp(128 << (p[8] & 7), 256, 4096);
  initialised_ = true;
  valid_units_ = mode_.units;
  end(kNone, 0);
}

void Hd63463::seek(int cylinder) {
  if (cylinder > mode_.last_cylinder) {
    end(kInvalidCylinder);
    return;
  }
  auto& arm = cylinder_[unit_ & 3];
  const int steps = std::abs(cylinder - arm);
  arm = std::min(cylinder, disk()->cylinders() - 1);
  valid_units_ &= static_cast<std::uint8_t>(~(1 << (unit_ & 3)));
  // The step pulses (data sheet, table of STPL and STPH): slow ones the drive follows one by one, or fast ones that it
  // counts and then moves by itself.
  const bool parallel = (mode_.mode1 & kParallelSeek) != 0;
  const int low = mode_.step_low;
  const int low_clocks = parallel ? (low == 0 ? 27 : low == 0xFF ? 5 : low * 6 + 28)
                                  : (low == 0 ? 988 : (low - 1) * 1280 + 2364);
  const int high_clocks = parallel && low == 0xFF ? 2 : mode_.step_high == 0 ? 3 : mode_.step_high * 3 + 1;
  const std::int64_t pulses = static_cast<std::int64_t>(steps) * (low_clocks + high_clocks);
  const std::int64_t moving = steps == 0 ? 0 : milliseconds(3) + milliseconds(steps) / 10;
  if (parallel) {
    seek_end_[unit_ & 3] = now_ + pulses + std::max<std::int64_t>(moving, 1);
    end();
    event_ += pulses;
    return;
  }
  valid_units_ |= static_cast<std::uint8_t>(1 << (unit_ & 3) & mode_.units);
  end(kNone, kCommandEnd | kSeekEnd);
  event_ += steps == 0 ? 0 : pulses + milliseconds(3);
}

void Hd63463::start_access() {
  if (command_ == kReadErroneous) {
    logical_cylinder_ = cylinder_[unit_ & 3];
    logical_head_ = physical_head_;
    wanted_ = 0;
    count_ = word(2);
  } else {
    logical_cylinder_ = word(2);
    logical_head_ = parameters_[4];
    wanted_ = parameters_[5];
    count_ = word(6);
  }
  if (count_ == 0) {
    end();
    return;
  }
  to_disk_ = command_ == kWriteData || command_ == kCompareData;
  full_ = disk_buffer_ = host_buffer_ = host_place_ = 0;
  pieces_to_give_ = to_disk_ && dma() ? count_ * (mode_.bytes / static_cast<int>(kBufferBytes)) : 0;
  update_request();
  wait_for_sector();
}

// The heads can read any sector's ID, so the one wanted is found the next time it comes past.
void Hd63463::wait_for_sector() {
  piece_ = 0;
  const std::int64_t slot = turn() / (mode_.last_sector + 1);
  std::int64_t wait = wanted_ * slot - now_ % turn();
  if (wait < 0) {
    wait += turn();
  }
  at(Phase::Sector, wait);
}

void Hd63463::sector_start() {
  Disk* drive = disk();
  if (drive == nullptr) {
    end(kNotReady, kCommandEnd | kDriveError);
    return;
  }
  const bool found = logical_cylinder_ == cylinder_[unit_ & 3] && logical_head_ == physical_head_ &&
                     physical_head_ < drive->heads() && wanted_ < drive->sectors() &&
                     mode_.bytes == drive->sector_bytes();
  if (!found) {
    end(kTimeOver);
    if (phase_ == Phase::End) {
      event_ += static_cast<std::int64_t>(mode_.time_over) * 80'000;
    }
    return;
  }
  // Without a buffer to use, a sector of one buffer's size waits for the next turn, so it is never too late.
  const bool buffered = command_ != kCheckData && dma();
  const bool waits = buffered && (to_disk_ ? full_ == 0 : full_ == 2);
  if (waits) {
    at(Phase::Sector, turn());
    return;
  }
  const std::span<std::uint8_t> data(sector_.data(), static_cast<std::size_t>(mode_.bytes));
  if (!to_disk_) {
    drive->read(logical_cylinder_, physical_head_, wanted_, data);
  }
  const int pieces = mode_.bytes / static_cast<int>(kBufferBytes);
  at(Phase::Piece, turn() / (mode_.last_sector + 1) / pieces);
}

void Hd63463::piece_done() {
  const int pieces = mode_.bytes / static_cast<int>(kBufferBytes);
  auto buffer = std::span(buffers_).subspan(static_cast<std::size_t>(disk_buffer_) * kBufferBytes, kBufferBytes);
  auto part = std::span(sector_).subspan(static_cast<std::size_t>(piece_) * kBufferBytes, kBufferBytes);
  if (command_ != kCheckData) {
    if (dma() && (to_disk_ ? full_ == 0 : full_ == 2)) {
      end(kOverrun);
      return;
    }
    if (to_disk_) {
      std::ranges::copy(buffer, part.begin());
      full_ -= dma() ? 1 : 0;
    } else {
      std::ranges::copy(part, buffer.begin());
      full_ += dma() ? 1 : 0;
    }
    disk_buffer_ ^= 1;
    update_request();
  }
  if (++piece_ < pieces) {
    at(Phase::Piece, turn() / (mode_.last_sector + 1) / pieces);
    return;
  }
  next_sector();
}

void Hd63463::next_sector() {
  const std::span<std::uint8_t> data(sector_.data(), static_cast<std::size_t>(mode_.bytes));
  if (command_ == kWriteData && disk() != nullptr) {
    disk()->write(logical_cylinder_, physical_head_, wanted_, data);
  } else if (command_ == kCompareData && disk() != nullptr) {
    std::array<std::uint8_t, Disk::kMostBytes> there{};
    const auto on_disk = std::span(there).first(data.size());
    disk()->read(logical_cylinder_, physical_head_, wanted_, on_disk);
    if (!std::ranges::equal(data, on_disk)) {
      end(kNotHit);
      return;
    }
  }
  --count_;
  if (++wanted_ > mode_.last_sector) {
    wanted_ = 0;
    ++logical_head_;
    ++physical_head_;
  }
  if (count_ == 0) {
    end();
    return;
  }
  if (physical_head_ > mode_.last_head) {
    end(kInvalidHead);
    return;
  }
  wait_for_sector();
}

// Read ID and Write Format have the track's IDs in the buffers, four bytes each: the cylinder, head and sector.
void Hd63463::start_track() {
  count_ = command_ == kWriteFormat ? word(2) : parameters_[5];
  host_buffer_ = host_place_ = disk_buffer_ = 0;
  to_disk_ = command_ == kWriteFormat;
  if (to_disk_ && dma()) {
    full_ = 0;
    const int buffer = static_cast<int>(kBufferBytes);
    pieces_to_give_ = std::clamp((count_ * kIdBytes + buffer - 1) / buffer, 1, 2);
    update_request();
    phase_ = Phase::Drain;
    event_ = kNever;
    return;
  }
  full_ = pieces_to_give_ = 0;
  at(Phase::Track, 2 * turn() - now_ % turn());
}

void Hd63463::track_done() {
  Disk* drive = disk();
  if (drive == nullptr) {
    end(kNotReady, kCommandEnd | kDriveError);
    return;
  }
  const int cylinder = cylinder_[unit_ & 3];
  const int most = static_cast<int>(buffers_.size()) / kIdBytes;
  if (command_ == kWriteFormat) {
    sector_.fill(kFormatFill);
    const auto fill = std::span(sector_).first(static_cast<std::size_t>(drive->sector_bytes()));
    for (int i = 0; i < std::min(count_, most); ++i) {
      const int sector = buffers_[static_cast<std::size_t>(i * kIdBytes + 3)];
      if (physical_head_ < drive->heads() && sector < drive->sectors()) {
        drive->write(cylinder, physical_head_, sector, fill);
      }
    }
    full_ = 0;
    count_ = 0;
    end();
    return;
  }
  const int skipped = command_ == kReadId ? parameters_[3] : 0;
  buffers_.fill(0);
  for (int i = 0; i < std::min(count_, most); ++i) {
    const auto place = static_cast<std::size_t>(i * kIdBytes);
    buffers_[place] = static_cast<std::uint8_t>(cylinder >> 8);
    buffers_[place + 1] = static_cast<std::uint8_t>(cylinder);
    buffers_[place + 2] = static_cast<std::uint8_t>(physical_head_);
    buffers_[place + 3] = static_cast<std::uint8_t>((i + skipped) % std::max(1, drive->sectors()));
  }
  const int count = count_;
  count_ = 0;
  end();
  if (dma()) {
    const int buffer = static_cast<int>(kBufferBytes);
    full_ = std::clamp((std::min(count, most) * kIdBytes + buffer - 1) / buffer, 1, 2);
    update_request();
    phase_ = Phase::Drain;
    event_ = kNever;
  }
}

// ---- Time -----------------------------------------------------------------------------------------------------------

void Hd63463::run_to(std::int64_t clock) {
  while (event_ <= clock) {
    now_ = event_;
    event_ = kNever;
    switch (phase_) {
    case Phase::Idle:
    case Phase::Drain:
      break;
    case Phase::Begin:
      begin();
      break;
    case Phase::Settle: // Polling, and an arm has arrived
      for (std::size_t unit = 0; unit < seek_end_.size(); ++unit) {
        if (seek_end_[unit] != 0 && seek_end_[unit] <= now_) {
          seek_end_[unit] = 0;
          unit_ = static_cast<std::uint8_t>(unit);
          valid_units_ |= static_cast<std::uint8_t>(1 << unit & mode_.units);
          end(kNone, kSeekEnd);
          break;
        }
      }
      break;
    case Phase::Sector:
      sector_start();
      break;
    case Phase::Piece:
      piece_done();
      break;
    case Phase::Track:
      track_done();
      break;
    case Phase::End: {
      // The results take the parameters' place.
      auto& p = parameters_;
      p.fill(0);
      p[1] = error_;
      p[2] = unit_;
      if (command_ == kSeek || command_ == kRecalibrate || command_ == Command::kPolling) {
        p[3] = valid_units_;
      } else if (command_ == kCheckDrive) {
        const Disk* drive = disk();
        const bool still = seek_end_[unit_ & 3] == 0 || seek_end_[unit_ & 3] <= now_;
        p[4] = static_cast<std::uint8_t>((drive != nullptr ? 0x80 : 0) | (drive != nullptr && still ? 0x40 : 0) |
                                         (drive != nullptr && cylinder_[unit_ & 3] == 0 ? 0x20 : 0));
      } else if (command_ == kReadId || command_ == kFindId || command_ == kWriteFormat || command_ == kReadErroneous) {
        p[3] = static_cast<std::uint8_t>(physical_head_);
        p[4] = static_cast<std::uint8_t>(count_ >> 8);
        p[5] = static_cast<std::uint8_t>(count_);
      } else if (command_ == kReadData || command_ == kCheckData || command_ == kWriteData || command_ == kCompareData) {
        p[3] = static_cast<std::uint8_t>(physical_head_);
        p[4] = static_cast<std::uint8_t>(logical_cylinder_ >> 8);
        p[5] = static_cast<std::uint8_t>(logical_cylinder_);
        p[6] = static_cast<std::uint8_t>(logical_head_);
        p[7] = static_cast<std::uint8_t>(wanted_);
        p[8] = static_cast<std::uint8_t>(count_ >> 8);
        p[9] = static_cast<std::uint8_t>(count_);
      } else {
        p[2] = 0;
      }
      pointer_ = 0;
      phase_ = Phase::Idle;
      status_ = static_cast<std::uint8_t>(kParametersRejected | end_bits_);
      break;
    }
    }
  }
}

void Hd63463::sync_state(emu::StateArchive& archive) {
  archive.section("HD63463", 1, [&] {
    archive.sync("Status", status_);
    archive.sync("Command", command_);
    archive.sync_array("Parameters", std::span(parameters_));
    archive.sync_array("Buffers", std::span(buffers_));
    archive.sync_array("Sector", std::span(sector_));
    archive.sync("Pointer", pointer_);
    archive.sync("BuffersOpen", buffers_open_);
    archive.sync("Initialised", initialised_);
    archive.sync("Mode1", mode_.mode1);
    archive.sync("StepLow", mode_.step_low);
    archive.sync("Units", mode_.units);
    archive.sync("StepHigh", mode_.step_high);
    archive.sync("LastCylinder", mode_.last_cylinder);
    archive.sync("LastHead", mode_.last_head);
    archive.sync("LastSector", mode_.last_sector);
    archive.sync("TimeOver", mode_.time_over);
    archive.sync("SectorBytes", mode_.bytes);
    archive.sync("Phase", phase_);
    archive.sync("Event", event_);
    archive.sync("Now", now_);
    archive.sync("Error", error_);
    archive.sync("EndBits", end_bits_);
    archive.sync("Unit", unit_);
    archive.sync_array("Cylinder", std::span(cylinder_));
    archive.sync_array("SeekEnd", std::span(seek_end_));
    archive.sync("ValidUnits", valid_units_);
    archive.sync("LogicalCylinder", logical_cylinder_);
    archive.sync("LogicalHead", logical_head_);
    archive.sync("PhysicalHead", physical_head_);
    archive.sync("Wanted", wanted_);
    archive.sync("Count", count_);
    archive.sync("Piece", piece_);
    archive.sync("Full", full_);
    archive.sync("DiskBuffer", disk_buffer_);
    archive.sync("HostBuffer", host_buffer_);
    archive.sync("HostPlace", host_place_);
    archive.sync("PiecesToGive", pieces_to_give_);
    archive.sync("ToDisk", to_disk_);
    archive.sync("Request", request_);
  });
}

} // namespace vitrine::devices
