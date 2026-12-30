// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Olivier Galibert
// Derived from: MAME @ db241df3f0 src/devices/machine/thmfc1.cpp and thmfc1.h
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/thomson/thmfc1.h"

#include <algorithm>

namespace vitrine::cores::thomson {
namespace {
enum Register { kCommand, kFormat, kDrive, kData, kClock, kSector, kTrack, kCell };
enum Command { kReset, kWriteSector, kReadHeader, kReadSector };
constexpr int kByte = 0x80, kEnd = 0x10, kFree = 8, kCrcError = 4, kRequest = 2;
constexpr int kIndex = 0x40, kMotorOn = 0x10, kTrackZero = 8, kWritable = 4, kReady = 2;
constexpr int kSideZero = 0x40, kInwards = 0x20, kStep = 0x10, kMotor = 4, kDriveB = 2, kDriveA = 1;
constexpr int kCellTime = 2, kCells = 16, kHeaderBytes = 10, kPrefix = 4, kCrcBytes = 2;
constexpr int kMotorDelay = 2000000, kSearchLimit = 1000000;
} // namespace

int SectorWrites::index(int track, int side, int sector) {
  if (track < 0 || track >= kTracks || sector < 1 || sector > kSectors) {
    return -1;
  }
  return (side * kTracks + track) * kSectors + sector - 1;
}

const SectorWrites::Sector* SectorWrites::get(int index) const {
  return index >= 0 && index < kCount && dirty_[index] != 0 ? &sectors_[index] : nullptr;
}

void SectorWrites::put(int index, const Sector& data) {
  if (index >= 0 && index < kCount) {
    dirty_[index] = 1;
    sectors_[index] = data;
  }
}

bool SectorWrites::changed() const { return std::find(dirty_.begin(), dirty_.end(), 1) != dirty_.end(); }

void SectorWrites::sync_state(emu::StateArchive& archive) {
  archive.sync_array("dirty", std::span(dirty_));
  for (int i = 0; i < kCount; ++i) {
    if (dirty_[i] != 0) {
      archive.sync_array("sector" + std::to_string(i), std::span(sectors_[i]));
    }
  }
}

void Thmfc1::write(int reg, std::uint8_t value, Drives& drives) {
  switch (reg) {
  case kCommand:
    command_ = value & 3;
    remaining_ = 0;
    until_byte_ = 0;
    timeout_ = kSearchLimit;
    status_ = command_ == kReset ? kFree : 0;
    written_ = 0;
    if (command_ == kWriteSector &&
        (selected_ < 0 || !writes_[selected_] || drives[selected_].write_protected() || ((format_ >> 5) & 3) != 1)) {
      status_ = kFree | kCrcError;
    }
    break;
  case kFormat:
    format_ = value;
    break; // N in bits 5 and 6
  case kDrive: {
    const int previous = control_;
    control_ = value;
    if (selected_ >= 0 && (previous & kMotor) != 0 && (value & kMotor) == 0) {
      coast_[selected_] = kMotorDelay; // cmd2_w keeps the spindle turning for two seconds
    }
    selected_ = (value & kDriveA) != 0 ? 0 : (value & kDriveB) != 0 ? 1 : -1;
    if (selected_ >= 0) {
      auto& drive = drives[selected_];
      if ((value & kMotor) != 0) {
        drive.motor_on = true;
        coast_[selected_] = 0;
      }
      if ((value & kStep) != 0 && (previous & kStep) == 0) {
        drive.step((value & kInwards) != 0);
      }
    }
    break;
  }
  case kData:
    data_ = value;
    if (command_ == kWriteSector && (status_ & (kRequest | kByte)) != 0) {
      // TO8D $E1A7 writes two sync bytes and the mark before the payload.
      if (written_ >= 3 && written_ < 3 + SectorWrites::kSize) {
        buffer_[written_ - 3] = value;
      }
      ++written_;
      status_ = 0;
    }
    break;
  case kSector:
    sector_ = value;
    break;
  case kTrack:
    track_ = value;
    break;
  // Standard FD and SAP tracks have fixed A1 sync and cell spacing.
  case kClock:
  case kCell:
    break;
  }
}

std::uint8_t Thmfc1::read(int reg, bool effects, const Drives& drives) {
  if (reg == kCommand) {
    return status_;
  }
  if (reg == kFormat && selected_ >= 0) {
    const auto& drive = drives[selected_];
    return static_cast<std::uint8_t>((drive.ready() && drive.index() ? kIndex : 0) | (drive.motor_on ? kMotorOn : 0) |
                                     (drive.track0() ? kTrackZero : 0) |
                                     (drive.disk && !drive.write_protected() ? kWritable : 0) |
                                     (drive.ready() && drive.at_speed() ? kReady : 0));
  }
  if (reg == kData) {
    if (effects) {
      status_ &= ~(kByte | kRequest);
    }
    return data_;
  }
  return 0;
}

void Thmfc1::tick(Drives& drives) {
  for (int i = 0; i < 2; ++i) {
    if (coast_[i] > 0 && --coast_[i] == 0) {
      drives[i].motor_on = false;
    }
    drives[i].clock(1);
  }
  if ((status_ & kFree) != 0) {
    return;
  }
  if (--timeout_ <= 0) {
    status_ = kFree | kCrcError;
    return;
  }
  if (selected_ < 0) {
    return;
  }
  auto& drive = drives[selected_];
  if (!drive.ready() || !drive.at_speed()) {
    return;
  }
  const auto track = drive.current_track((control_ & kSideZero) != 0 ? 0 : 1);
  if (!track) {
    return;
  }
  // A capture's track is the whole turn, however many cells the drive that wrote it made of one. The formatter's ends
  // after gap 4b: leave the unused fraction of a turn blank up to INDEX. Wrapping here duplicated sector 1 on MultiDOS.
  const int position = drive.disk->captured ? static_cast<int>(static_cast<std::int64_t>(drive.rotation_cycles()) *
                                                               track->cell_count() / drive.cycles_per_revolution())
                                            : drive.rotation_cycles() / kCellTime;
  if (position == cell_ || position >= track->cell_count()) {
    return;
  }
  cell_ = position;
  if (until_byte_ < 0) { // (a state from before bytes could begin anywhere)
    if (position % kCells != 0) {
      return;
    }
    until_byte_ = 0;
  }
  if (until_byte_ > 0 && --until_byte_ > 0) {
    return;
  }
  transfer(*track, position);
}

void Thmfc1::transfer(const devices::MfmTrack& track, int position) {
  devices::WeakBitRng rng;
  devices::MfmTrackReader reader(track, rng);
  const int size = (format_ >> 5) & 3;
  if (remaining_ == 0) {
    // The shared formatter lays down three missing-clock A1s before each mark.
    if (track.window16(position) != devices::MfmTrackWriter::kSyncA1) {
      return;
    }
    int cursor = position;
    std::array<std::uint8_t, kHeaderBytes> header{};
    std::uint16_t check = devices::crc16::kInit;
    for (auto& byte : header) {
      byte = reader.read_byte(cursor);
      check = devices::crc16::update(check, byte);
    }
    if (header[3] != 0xfe || check != 0) {
      return;
    }
    if (command_ == kReadHeader) {
      remaining_ = kHeaderBytes;
    } else {
      // thmfc1_device::sync compares the physical head, not CMD1 SIDE.
      if (header[4] != track_ || header[5] != ((control_ & kSideZero) != 0 ? 0 : 1) || header[6] != sector_ ||
          header[7] != size) {
        return;
      }
      // Skip the other two A1s of this ID field before looking for the data mark.
      remaining_ = -kHeaderBytes;
      until_byte_ = kCells;
      return;
    }
  } else if (remaining_ < -1) {
    ++remaining_;
    until_byte_ = remaining_ < -1 ? kCells : 0;
    return;
  } else if (remaining_ < 0) {
    if (track.window16(position) != devices::MfmTrackWriter::kSyncA1) {
      return;
    }
    remaining_ = kPrefix + (128 << size) + kCrcBytes;
  }
  until_byte_ = kCells;
  const bool first = remaining_ == (command_ == kReadHeader ? kHeaderBytes : kPrefix + (128 << size) + kCrcBytes);
  if ((status_ & (kByte | kRequest)) != 0) {
    status_ = kFree | kCrcError;
    return;
  }
  const int side = (control_ & kSideZero) != 0 ? 0 : 1;
  const int index = SectorWrites::index(track_, side, sector_);
  const auto& writes = writes_[selected_];
  if (command_ == kWriteSector) {
    if (!writes || index < 0) {
      status_ = kFree | kCrcError;
    } else if (written_ == 3 + SectorWrites::kSize) {
      writes->put(index, buffer_);
      status_ = kFree | kEnd;
    } else {
      status_ = first ? kRequest : kByte;
      --remaining_;
    }
    return;
  }
  const auto* overlay = writes && command_ == kReadSector && size == 1 ? writes->get(index) : nullptr;
  const int offset = SectorWrites::kSize + kCrcBytes - remaining_;
  data_ = reader.read_byte(position);
  if (overlay != nullptr && offset >= 0 && offset < SectorWrites::kSize) {
    data_ = (*overlay)[offset];
  }
  crc_ = devices::crc16::update(first ? devices::crc16::kInit : crc_, data_);
  // TO8D $E3E5 waits for FREE immediately after 256 bytes. CRC bytes
  // go to the checker without requesting a further read from the CPU.
  status_ = first ? kRequest : remaining_ <= kCrcBytes ? 0 : kByte;
  if (--remaining_ == 0) {
    status_ |= kEnd | kFree;
    if (overlay == nullptr && crc_ != 0) {
      status_ |= kCrcError;
    }
  }
}

void Thmfc1::sync_state(emu::StateArchive& archive) {
  archive.sync("written", written_);
  if (archive.section_version() >= 2) { // (before, bytes came at every 16th cell from INDEX)
    archive.sync("cell", cell_);
    archive.sync("until_byte", until_byte_);
  } else {
    cell_ = -1;
    until_byte_ = -1;
  }
  archive.sync_array("buffer", std::span(buffer_));
  archive.sync_array("coast", std::span(coast_));
  archive.sync("selected", selected_);
  archive.sync("remaining", remaining_);
  archive.sync("timeout", timeout_);
  archive.sync("control", control_);
  archive.sync("format", format_);
  archive.sync("track", track_);
  archive.sync("sector", sector_);
  archive.sync("status", status_);
  archive.sync("data", data_);
  archive.sync("command", command_);
  archive.sync("crc", crc_);
}
} // namespace vitrine::cores::thomson
