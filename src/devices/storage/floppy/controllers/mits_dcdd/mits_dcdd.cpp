// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/controllers/mits_dcdd/mits_dcdd.h"

#include <algorithm>
#include <string>

namespace vitrine::devices {
namespace {

constexpr int kMicrosecond = MitsDcdd::kClockHz / 1'000'000;
constexpr int kMillisecond = MitsDcdd::kClockHz / 1000;
constexpr int kStepTime = 10 * kMillisecond;
constexpr int kLoadTime = 40 * kMillisecond;
constexpr int kSettleTime = 20 * kMillisecond;
constexpr int kSectorPulse = 30 * kMicrosecond; // how long "a sector begins" is true
constexpr int kReadDelay = 140 * kMicrosecond;  // from the hole to where data is looked for
constexpr int kWriteDelay = 280 * kMicrosecond; // from the hole to the first byte written
constexpr std::uint8_t kNothing = 0xFF;

} // namespace

void MitsDcdd::reset() {
  selected_ = -1;
  head_loaded_ = false;
  interrupts_ = false;
  write_sector_ = -1;
}

const MitsDcdd::Drive* MitsDcdd::chosen() const {
  if (selected_ < 0) {
    return nullptr;
  }
  const Drive& drive = drives_[static_cast<std::size_t>(selected_)];
  return drive.disk != nullptr ? &drive : nullptr;
}

int MitsDcdd::byte_under_head(std::int64_t now) {
  const int since = static_cast<int>(now % kSectorClocks) - kReadDelay;
  return since < 0 ? -1 : std::min(since / kByteClocks, kSectorBytes) - 1;
}

bool MitsDcdd::wants_byte(std::int64_t now) const {
  return writing(now) && write_byte_ <= kSectorBytes &&
         now >= write_start_ + static_cast<std::int64_t>(write_byte_) * kByteClocks;
}

std::uint8_t MitsDcdd::read_status(std::int64_t now) const {
  const Drive* drive = chosen();
  if (drive == nullptr) {
    return kNothing;
  }
  constexpr int kUnused = 0x18; // always low
  int on = kUnused;
  on |= wants_byte(now) ? kWriteDataWanted : 0;
  on |= now >= step_end_ && !writing(now) ? kHeadMayMove : 0;
  on |= head_ready(now) ? kHeadLoaded : 0;
  on |= interrupts_ ? kInterruptsOn : 0;
  on |= drive->cylinder == 0 ? kTrackZero : 0;
  const int passed = byte_under_head(now);
  const bool unread = passed >= 0 && (read_sector_ != now / kSectorClocks || passed > read_byte_);
  on |= head_ready(now) && !writing(now) && unread ? kReadDataReady : 0;
  return static_cast<std::uint8_t>(~on);
}

void MitsDcdd::select(std::uint8_t value) {
  const int number = value & 0x0F;
  const bool chosen = (value & kDeselect) == 0 && number < static_cast<int>(kDrives);
  selected_ = chosen ? number : -1;
  head_loaded_ = false;
  interrupts_ = false;
  write_sector_ = -1;
}

// Bit 0 is low as a sector begins; its number is above it.
std::uint8_t MitsDcdd::read_sector(std::int64_t now) const {
  if (chosen() == nullptr || !head_ready(now)) {
    return kNothing;
  }
  constexpr int kUnused = 0xC0;
  const int number = static_cast<int>(now / kSectorClocks % kSectors);
  const bool beginning = now % kSectorClocks < kSectorPulse;
  return static_cast<std::uint8_t>(kUnused | number << 1 | (beginning ? 0 : 1));
}

void MitsDcdd::write_control(std::uint8_t value, std::int64_t now) {
  if (chosen() == nullptr) {
    return;
  }
  Drive& drive = drives_[static_cast<std::size_t>(selected_)];
  if ((value & (kStepIn | kStepOut)) != 0) {
    const int target = std::clamp(drive.cylinder + ((value & kStepIn) != 0 ? 1 : -1), 0, kTracks - 1);
    drive.steps += target != drive.cylinder ? 1 : 0;
    drive.cylinder = target;
    step_end_ = now + kStepTime;
    head_settled_ = std::max(head_settled_, now + kSettleTime);
    write_sector_ = -1;
  }
  if ((value & kLoadHead) != 0 && !head_loaded_) {
    head_loaded_ = true;
    head_settled_ = std::max(head_settled_, now + kLoadTime);
  }
  if ((value & kUnloadHead) != 0) {
    head_loaded_ = false;
    write_sector_ = -1;
  }
  if ((value & kEnableInterrupts) != 0) {
    interrupts_ = true;
  }
  if ((value & kDisableInterrupts) != 0) {
    interrupts_ = false;
  }
  if ((value & kWriteEnable) != 0 && head_ready(now)) {
    write_sector_ = now / kSectorClocks; // it goes off by itself at the next hole
    write_start_ = std::max(now, write_sector_ * kSectorClocks + kWriteDelay);
    write_byte_ = 0;
  }
}

std::uint8_t MitsDcdd::read_data(std::int64_t now) {
  const Drive* drive = chosen();
  const int passed = byte_under_head(now);
  if (drive == nullptr || !head_ready(now) || passed < 0) {
    return 0;
  }
  read_sector_ = now / kSectorClocks;
  read_byte_ = passed;
  const int number = static_cast<int>(read_sector_ % kSectors);
  return drive->disk->sector(drive->cylinder, 0, number)[static_cast<std::size_t>(passed)];
}

void MitsDcdd::write_data(std::uint8_t value, std::int64_t now) {
  const Drive* drive = chosen();
  if (drive == nullptr || !writing(now)) {
    return;
  }
  if (!drive->disk->write_protected) {
    drive->disk->write_byte(drive->cylinder, 0, static_cast<int>(write_sector_ % kSectors), write_byte_, value);
  }
  ++write_byte_;
}

void MitsDcdd::sync_state(emu::StateArchive& archive) {
  archive.section("mits_dcdd", 1, [&] {
    for (std::size_t index = 0; index < drives_.size(); ++index) {
      archive.section("drive" + std::to_string(index), 1, [&] {
        archive.sync("cylinder", drives_[index].cylinder);
        archive.sync("steps", drives_[index].steps);
      });
    }
    archive.sync("selected", selected_);
    archive.sync("head_loaded", head_loaded_);
    archive.sync("interrupts", interrupts_);
    archive.sync("head_settled", head_settled_);
    archive.sync("step_end", step_end_);
    archive.sync("read_sector", read_sector_);
    archive.sync("read_byte", read_byte_);
    archive.sync("write_sector", write_sector_);
    archive.sync("write_start", write_start_);
    archive.sync("write_byte", write_byte_);
  });
}

} // namespace vitrine::devices
