// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/ti99/disk.h"

#include "common/hash.h"
#include "cores/ti99/console.h"
#include "devices/storage/floppy/media/fm_format.h"

#include <algorithm>
#include <stdexcept>

namespace vitrine::cores::ti99 {
namespace {
using namespace devices;
constexpr int kTracks = 40, kSectors = 9, kBytes = 256, kTrackBytes = kBytes * kSectors;
constexpr int kPc99Track = 3253; // FM track dump including gaps, ti99_dsk.cpp format notes
constexpr int kInterleave = 7, kSkew = 6;
constexpr int kMotorCycles = Console::kCpuHz * 423 / 100; // 74123 one-shot, 4.23 seconds

// V9T9 numbers the second side from the inside out. PC99 keeps physical
// order on both sides and stores the address marks as ordinary bytes.
int logical_track(int cylinder, int side) { return side == 0 ? cylinder : 2 * kTracks - 1 - cylinder; }

std::shared_ptr<FluxDisk> decode(std::span<const std::uint8_t> image) {
  const bool pc99 = image.size() == 2 * kTracks * kPc99Track;
  if (!pc99 && image.size() != kTracks * kTrackBytes && image.size() != 2 * kTracks * kTrackBytes) {
    throw std::runtime_error("The TI controller needs a 40-track single-density disk.");
  }
  if (!pc99 && image[12] > kSectors && image[13] == 'D' && image[14] == 'S' && image[15] == 'K') {
    throw std::runtime_error("The TI controller cannot read double-density disks.");
  }
  const int sides = image.size() == kTracks * kTrackBytes ? 1 : 2;
  auto disk = std::make_shared<FluxDisk>();
  for (int side = 0; side < sides; ++side) {
    for (int cylinder = 0; cylinder < kTracks; ++cylinder) {
      std::vector<TrackSector> sectors;
      if (pc99) {
        const auto track = image.subspan((side * kTracks + cylinder) * kPc99Track, kPc99Track);
        for (std::size_t i = 0; i + 8 + kBytes < track.size() && sectors.size() < kSectors; ++i) {
          if (track[i] != 0xfe || track[i + 1] != cylinder || track[i + 2] != side || track[i + 4] != 1) {
            continue;
          }
          // Search for the data address mark after the ID and CRC.
          for (auto mark = i + 7; mark < i + 50 && mark + 1 + kBytes <= track.size(); ++mark) {
            if (track[mark] == 0xfb || track[mark] == 0xf8) {
              const auto data = track.subspan(mark + 1, kBytes);
              sectors.push_back(
                  {track[i + 1], track[i + 2], track[i + 3], 1, {data.begin(), data.end()}, track[mark] == 0xf8});
              i = mark + kBytes;
              break;
            }
          }
        }
      } else {
        for (int position = 0; position < kSectors; ++position) {
          const int sector = (cylinder * kSkew + position * kInterleave) % kSectors;
          const auto data = image.subspan(logical_track(cylinder, side) * kTrackBytes + sector * kBytes, kBytes);
          sectors.push_back({static_cast<std::uint8_t>(cylinder),
                             static_cast<std::uint8_t>(side),
                             static_cast<std::uint8_t>(sector),
                             1,
                             {data.begin(), data.end()}});
        }
      }
      disk->set_track(cylinder, side, fm_format::build_standard_track(sectors));
    }
  }
  return disk;
}
} // namespace

DiskCard::DiskCard(const emu::CoreCreateParams& params) {
  for (int half = 0; half < 2; ++half) {
    const auto bytes = params.firmware ? params.firmware(half == 0 ? "ti99.disk1" : "ti99.disk2") : std::nullopt;
    if (!bytes || bytes->size() != 4096) {
      throw std::runtime_error("The TI disk controller needs both DSR ROMs.");
    }
    std::copy(bytes->begin(), bytes->end(), dsr_.begin() + 4096 * half);
  }
  for (auto& drive : drives_) {
    drive.set_profile(FloppyDriveProfile::kFloppy525);
    drive.configure_timing(Console::kCpuHz);
  }
  controller_.set_1793(true);
  controller_.configure_timing(Console::kCpuHz);
  reset(0);
}

void DiskCard::reset(std::int64_t cycle) {
  control_ = 0;
  clock_ = cycle;
  motor_end_ = cycle;
  controller_.reset();
  connect();
}

void DiskCard::connect() {
  controller_.drives[0] = nullptr;
  for (int i = 0; i < kDrives; ++i) {
    drives_[i].motor_on = clock_ < motor_end_;
    if ((control_ & (kDrive1 << i)) != 0) {
      controller_.drives[0] = &drives_[i];
    }
  }
  controller_.select(0, (control_ & kSide) != 0 ? 1 : 0, false);
}

void DiskCard::run_to(std::int64_t cycle) {
  if (cycle <= clock_) {
    return;
  }
  const auto elapsed = static_cast<int>(cycle - clock_);
  controller_.clock(elapsed);
  for (auto& drive : drives_) {
    if (&drive != controller_.drives[0]) {
      drive.clock(elapsed);
    }
    drive.motor_on = cycle < motor_end_;
  }
  clock_ = cycle;
}

void DiskCard::hold() {
  // CRU bit 2 gates READY on accesses to >5FFx. The CPU catches up
  // with this clock over subsequent frames if a seek spans a frame.
  while ((control_ & kWait) != 0 && !controller_.drq() && !controller_.intrq() && clock_ < motor_end_) {
    run_to(clock_ + 6);
  }
}

bool DiskCard::cru_read(int bit) const {
  const bool motor = clock_ < motor_end_;
  switch (bit - kCruBase) {
  case 0:
    return (control_ & kHead) != 0;
  case 1:
  case 2:
  case 3:
    return motor && (control_ & (kDrive1 << (bit - kCruBase - 1))) != 0;
  case 4:
    return !motor;
  case 6:
    return true; // controller identification link
  case 7:
    return (control_ & kSide) != 0;
  default:
    return false;
  }
}

void DiskCard::cru_write(int bit, bool value) {
  const int mask = 1 << ((bit - kCruBase) & 7);
  if (mask == kMotor && value && (control_ & kMotor) == 0) {
    motor_end_ = clock_ + kMotorCycles;
  }
  control_ = static_cast<std::uint8_t>(value ? control_ | mask : control_ & ~mask);
  connect();
}

std::uint8_t DiskCard::peek(std::uint16_t address) const {
  if (address >= kRegisterRead && address < kRegisterWrite && (address & 1) == 0) {
    return static_cast<std::uint8_t>(~controller_.peek((address >> 1) & 3));
  }
  return dsr_[address - kBase];
}

std::uint8_t DiskCard::read(std::uint16_t address) {
  if (address >= kRegisterRead) {
    hold();
    if (address < kRegisterWrite) {
      return static_cast<std::uint8_t>(~controller_.read((address >> 1) & 3));
    }
  }
  return peek(address);
}

void DiskCard::write(std::uint16_t address, std::uint8_t data) {
  if (address >= kRegisterWrite) {
    hold();
    controller_.write((address >> 1) & 3, static_cast<std::uint8_t>(~data));
  }
}

std::size_t DiskCard::add(std::size_t drive, std::span<const std::uint8_t> bytes, std::string name) {
  auto& queue = disks_.at(drive);
  const auto index = queue.add(std::move(name), fnv1a64(std::as_bytes(bytes)), decode(bytes));
  if (!queue.current()) {
    select(drive, index);
  }
  return index;
}

void DiskCard::select(std::size_t drive, std::optional<std::size_t> index) {
  auto& queue = disks_.at(drive);
  queue.set_current(index);
  drives_[drive].disk = queue.current_entry() ? queue.current_entry()->value : nullptr;
}

std::optional<emu::MediaBay::Written> DiskCard::written(std::size_t drive, std::size_t index) const {
  const auto& disk = *disks_.at(drive).entries().at(index).value;
  if (!disk.has_writes()) {
    return std::nullopt;
  }
  // Write back a sector image even when the source was a track dump.
  std::vector<std::uint8_t> image(kTracks * kTrackBytes * disk.sides());
  WeakBitRng random(0);
  for (int side = 0; side < disk.sides(); ++side) {
    for (int cylinder = 0; cylinder < kTracks; ++cylinder) {
      const auto track = disk.track(cylinder, side);
      if (!track) {
        continue;
      }
      for (const auto& sector : fm_format::decode_sectors(*track, random)) {
        if (sector.r < kSectors && sector.data.size() == kBytes) {
          std::copy(sector.data.begin(), sector.data.end(),
                    image.begin() + logical_track(cylinder, side) * kTrackBytes + sector.r * kBytes);
        }
      }
    }
  }
  return emu::MediaBay::Written{std::move(image), "dsk"};
}

void DiskCard::sync_state(emu::StateArchive& archive) {
  archive.section("disk", 1, [&] {
    archive.sync("control", control_);
    archive.sync("clock", clock_);
    archive.sync("motor_end", motor_end_);
    for (int i = 0; i < kDrives; ++i) {
      archive.section("drive" + std::to_string(i), 1, [&] {
        disks_[i].sync_state(archive, "ti99/disk");
        select(i, disks_[i].current());
        for (auto& entry : disks_[i].entries()) {
          entry.value->sync_writes(archive);
        }
        drives_[i].sync_state(archive);
      });
    }
    if (archive.is_reading()) {
      connect();
    }
    controller_.sync_state(archive);
  });
}
} // namespace vitrine::cores::ti99
