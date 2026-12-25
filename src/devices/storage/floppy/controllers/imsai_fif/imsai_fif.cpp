// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/controllers/imsai_fif/imsai_fif.h"

#include <bit>
#include <cstdlib>
#include <span>
#include <string>
#include <utility>

namespace vitrine::devices {
namespace {

constexpr int kMillisecond = ImsaiFif::kClockHz / 1000;
constexpr int kStepTime = 10 * kMillisecond;
constexpr int kTurn = ImsaiFif::kClockHz * 60 / 360;
constexpr int kSectorTime = kTurn / ImsaiFif::kSectors;

// Orders, in the port's upper four bits; the lower four are a descriptor's number or a bit for each drive.
enum Order : std::uint8_t { kExecute = 0, kSetDescriptor = 1, kRestore = 2, kProtect = 3, kUnprotect = 4 };
// Commands, in the upper four bits of a descriptor.
enum Command : std::uint8_t { kWrite = 1, kRead = 2, kFormat = 3, kVerify = 4 };

// Where a descriptor's bytes are.
constexpr int kResultOffset = 1;
constexpr int kTrackOffset = 3;
constexpr int kSectorOffset = 4;
constexpr int kMemoryOffset = 5;

constexpr std::uint8_t kFormatFiller = 0xE5;

std::uint16_t plus(std::uint16_t address, int offset) { return static_cast<std::uint16_t>(address + offset); }

} // namespace

ImsaiFif::ImsaiFif(Memory memory) : memory_(std::move(memory)) { reset(); }

// The board's program starts with the first descriptor at &0080 and the others 4K apart from &1000.
void ImsaiFif::reset() {
  constexpr std::uint16_t kFirst = 0x0080;
  constexpr int kApart = 0x1000;
  for (std::size_t number = 0; number < addresses_.size(); ++number) {
    addresses_[number] = static_cast<std::uint16_t>(static_cast<int>(number) * kApart);
  }
  addresses_[0] = kFirst;
  protected_ = 0;
  address_bytes_ = 0;
  waiting_ = 0;
  active_ = -1;
}

void ImsaiFif::write(std::uint8_t value, std::int64_t now) {
  run_to(now);
  if (address_bytes_ > 0) {
    std::uint16_t& address = addresses_[static_cast<std::size_t>(address_of_)];
    address = address_bytes_ == 2 ? static_cast<std::uint16_t>((address & 0xFF00) | value)
                                  : static_cast<std::uint16_t>((address & 0x00FF) | value << 8);
    --address_bytes_;
    return;
  }
  const int which = value & 0x0F;
  switch (value >> 4) {
  case kExecute:
    waiting_ = static_cast<std::uint16_t>(waiting_ | 1 << which);
    if (active_ < 0) {
      start_next(now);
    }
    break;
  case kSetDescriptor:
    address_of_ = which;
    address_bytes_ = 2;
    break;
  case kRestore:
    restore(which);
    break;
  case kProtect:
    protected_ = static_cast<std::uint8_t>(protected_ | which);
    break;
  case kUnprotect:
    protected_ = static_cast<std::uint8_t>(which == 0 ? 0 : protected_ & ~which);
    break;
  default:
    break;
  }
}

void ImsaiFif::restore(int units) {
  for (std::size_t index = 0; index < drives_.size(); ++index) {
    if (((units >> index) & 1) != 0) {
      drives_[index].steps += static_cast<std::uint64_t>(drives_[index].cylinder);
      drives_[index].cylinder = 0;
    }
  }
}

ImsaiFif::Descriptor ImsaiFif::read_descriptor(int number) const {
  const std::uint16_t at = addresses_[static_cast<std::size_t>(number)];
  const int first = memory_.read(at);
  const int low = memory_.read(plus(at, kMemoryOffset));
  const int high = memory_.read(plus(at, kMemoryOffset + 1));
  return {first >> 4, first & 0x0F, memory_.read(plus(at, kTrackOffset)), memory_.read(plus(at, kSectorOffset)),
          static_cast<std::uint16_t>(high << 8 | low)};
}

// Works out how long the next order takes: to move the head, and until the sector has passed it.
void ImsaiFif::start_next(std::int64_t now) {
  if (waiting_ == 0) {
    active_ = -1;
    return;
  }
  active_ = std::countr_zero(waiting_);
  waiting_ = static_cast<std::uint16_t>(waiting_ & (waiting_ - 1));
  const Descriptor descriptor = read_descriptor(active_);
  done_ = now + kMillisecond;
  if (std::has_single_bit(static_cast<unsigned>(descriptor.unit))) {
    const Drive& drive = drives_[static_cast<std::size_t>(std::countr_zero(static_cast<unsigned>(descriptor.unit)))];
    if (drive.disk != nullptr && descriptor.track < kTracks && descriptor.sector >= 1 &&
        descriptor.sector <= kSectors) {
      const std::int64_t there =
          now + static_cast<std::int64_t>(std::abs(descriptor.track - drive.cylinder)) * kStepTime;
      const std::int64_t start = static_cast<std::int64_t>(descriptor.sector - 1) * kSectorTime;
      const std::int64_t wait = (start - there % kTurn + kTurn) % kTurn;
      done_ = there + (descriptor.command == kFormat ? kTurn : wait + kSectorTime);
    }
  }
}

void ImsaiFif::run_to(std::int64_t now) {
  while (active_ >= 0 && now >= done_) {
    const Result result = carry_out(read_descriptor(active_));
    memory_.write(plus(addresses_[static_cast<std::size_t>(active_)], kResultOffset),
                  static_cast<std::uint8_t>(result));
    start_next(done_);
  }
}

ImsaiFif::Result ImsaiFif::carry_out(const Descriptor& descriptor) {
  if (!std::has_single_bit(static_cast<unsigned>(descriptor.unit))) {
    return Result::DriveNotReady;
  }
  Drive& drive = drives_[static_cast<std::size_t>(std::countr_zero(static_cast<unsigned>(descriptor.unit)))];
  if (drive.disk == nullptr) {
    return Result::DriveNotReady;
  }
  if (descriptor.track >= kTracks) {
    return Result::NoSuchTrack;
  }
  if (descriptor.command != kFormat && (descriptor.sector < 1 || descriptor.sector > kSectors)) {
    return Result::NoSuchSector;
  }
  drive.steps += static_cast<std::uint64_t>(std::abs(descriptor.track - drive.cylinder));
  drive.cylinder = descriptor.track;
  HardSectorDisk& disk = *drive.disk;
  const bool may_write = !disk.write_protected && (protected_ & descriptor.unit) == 0;
  const int number = descriptor.sector - 1;
  switch (descriptor.command) {
  case kRead: {
    const auto bytes = disk.sector(drive.cylinder, 0, number);
    for (int offset = 0; offset < kSectorBytes; ++offset) {
      memory_.write(plus(descriptor.memory, offset), bytes[static_cast<std::size_t>(offset)]);
    }
    return Result::Done;
  }
  case kWrite:
    if (!may_write) {
      return Result::WriteProtected;
    }
    for (int offset = 0; offset < kSectorBytes; ++offset) {
      disk.write_byte(drive.cylinder, 0, number, offset, memory_.read(plus(descriptor.memory, offset)));
    }
    return Result::Done;
  case kFormat:
    if (!may_write) {
      return Result::WriteProtected;
    }
    for (int sector = 0; sector < kSectors; ++sector) {
      for (int offset = 0; offset < kSectorBytes; ++offset) {
        disk.write_byte(drive.cylinder, 0, sector, offset, kFormatFiller);
      }
    }
    return Result::Done;
  case kVerify:
    return Result::Done;
  default:
    return Result::NoSuchCommand;
  }
}

void ImsaiFif::sync_state(emu::StateArchive& archive) {
  archive.section("imsai_fif", 1, [&] {
    for (std::size_t index = 0; index < drives_.size(); ++index) {
      archive.section("drive" + std::to_string(index), 1, [&] {
        archive.sync("cylinder", drives_[index].cylinder);
        archive.sync("steps", drives_[index].steps);
      });
    }
    archive.sync_array("addresses", std::span(addresses_));
    archive.sync("address_bytes", address_bytes_);
    archive.sync("address_of", address_of_);
    archive.sync("protected", protected_);
    archive.sync("waiting", waiting_);
    archive.sync("active", active_);
    archive.sync("done", done_);
  });
}

} // namespace vitrine::devices
