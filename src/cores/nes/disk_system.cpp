// SPDX-License-Identifier: GPL-3.0-or-later AND MIT
// Copyright (C) 2026 Vitrine contributors
// Derived from: BizHawk @ b30494f03b src/BizHawk.Emulation.Cores/Consoles/Nintendo/NES/FDS/ (RamAdapter.cs, FDS.cs)

#include "cores/nes/disk_system.h"

#include <algorithm>
#include <array>
#include <stdexcept>
#include <string_view>

namespace vitrine::cores::nes {
namespace {

constexpr std::size_t kHeader = 16;
constexpr std::size_t kFirstBlock = 56;
constexpr std::size_t kCountBlock = 2;
constexpr std::size_t kNameBlock = 16;

// ---- a side as the head reads it ----
constexpr std::size_t kFirstGap = 3537; // bytes
constexpr std::size_t kGap = 122;
constexpr std::size_t kTrack = 76'000; // about what fits into the seven seconds of a side

// The check sum of X.25, a bit at a time.
constexpr std::uint16_t check(std::uint16_t sum, bool bit) {
  constexpr unsigned kPolynomial = 0x8408;
  const bool turn = ((sum & 1) != 0) != bit;
  return static_cast<std::uint16_t>((sum >> 1) ^ (turn ? kPolynomial : 0U));
}

void put_block(std::vector<std::uint8_t>& track, std::span<const std::uint8_t> block, std::size_t gap) {
  constexpr std::uint8_t kEnd = 0x80;
  track.insert(track.end(), gap - 1, std::uint8_t{0});
  std::uint16_t sum = 0;
  const auto put = [&](std::uint8_t byte) {
    track.push_back(byte);
    for (unsigned bit = 0; bit < 8; ++bit) {
      sum = check(sum, (byte >> bit & 1) != 0);
    }
  };
  put(kEnd);
  for (const std::uint8_t byte : block) {
    put(byte);
  }
  track.push_back(static_cast<std::uint8_t>(sum));
  track.push_back(static_cast<std::uint8_t>(sum >> 8));
}

// How long the block at the start of `rest` is; `size` is what the last file's name block said. 0: there is none.
std::size_t block_length(std::uint8_t kind, std::size_t size) {
  switch (kind) {
  case 1:
    return kFirstBlock;
  case 2:
    return kCountBlock;
  case 3:
    return kNameBlock;
  case 4:
    return size + 1;
  default:
    return 0;
  }
}
std::size_t file_size(std::span<const std::uint8_t> name_block) {
  return static_cast<std::size_t>(name_block[13]) | static_cast<std::size_t>(name_block[14]) << 8;
}

// The kinds come in this order: 1, 2, then 3 and 4 for each file.
constexpr std::uint8_t kind_after(std::uint8_t kind) { return kind == 4 ? 3 : static_cast<std::uint8_t>(kind + 1); }

std::vector<std::uint8_t> as_track(std::span<const std::uint8_t> blocks) {
  std::vector<std::uint8_t> track;
  track.reserve(kTrack);
  std::size_t at = 0;
  std::size_t size = 0;
  std::uint8_t kind = 1;
  // Files beyond the number that the disk admits to are there as well: some games look for them
  while (at < blocks.size() && blocks[at] == kind) {
    const std::size_t length = std::min(block_length(kind, size), blocks.size() - at);
    const auto block = blocks.subspan(at, length);
    if (kind == 3 && length == kNameBlock) {
      size = file_size(block);
    }
    put_block(track, block, kind == 1 ? kFirstGap : kGap);
    at += length;
    kind = kind_after(kind);
  }
  track.resize(std::max(kTrack, track.size() + kGap), 0);
  return track;
}

bool bit_at(std::span<const std::uint8_t> track, std::size_t place) {
  return (track[place / 8] >> (place % 8) & 1) != 0;
}

// The blocks of a track, put over those in `blocks`. False if there is something else.
bool from_track(std::span<const std::uint8_t> track, std::span<std::uint8_t> blocks) {
  constexpr std::size_t kSplice = 160; // bits after a block where a write may have left something
  const std::size_t bits = track.size() * 8;
  std::size_t place = 0;
  std::size_t at = 0;
  std::size_t size = 0;
  std::uint8_t kind = 1;
  while (at < blocks.size()) {
    while (place < bits && !bit_at(track, place)) {
      ++place;
    }
    if (place >= bits) {
      break;
    }
    ++place;
    const std::size_t length = std::min(block_length(kind, size), blocks.size() - at);
    if (place + (length + 2) * 8 > bits) {
      break;
    }
    const std::size_t start = at;
    for (std::size_t byte = 0; byte < length; ++byte) {
      unsigned value = 0;
      for (unsigned bit = 0; bit < 8; ++bit) {
        value |= bit_at(track, place++) ? 1U << bit : 0U;
      }
      if (byte == 0 && value != kind) {
        return kind == 3; // rubbish behind the last file
      }
      blocks[at++] = static_cast<std::uint8_t>(value);
    }
    if (kind == 3 && length == kNameBlock) {
      size = file_size(blocks.subspan(start, length));
    }
    place += 2 * 8 + kSplice;
    kind = kind_after(kind);
  }
  return kind == 3;
}

// ---- the drive's times in dots of the picture, 5.37 million a second ----
constexpr std::int32_t kBit = 56; // 96,000 a second
constexpr std::int32_t kInsertTime = 535'000;
constexpr std::int32_t kStartTime = 1'070'000;
constexpr std::int32_t kReturnTime = 535'000;
constexpr std::int32_t kDotsInCycle = 3;

// ---- 4025h ----
constexpr std::uint8_t kMotor = 0x01;
constexpr std::uint8_t kHold = 0x02;
constexpr std::uint8_t kReads = 0x04;
constexpr std::uint8_t kCheckNow = 0x10;
constexpr std::uint8_t kTransfer = 0x40;
constexpr std::uint8_t kInterrupts = 0x80;

} // namespace

// ---- the disk ----
DiskCard::DiskCard(std::span<const std::uint8_t> file) : file_(file.begin(), file.end()) {
  constexpr std::array<std::uint8_t, 4> kMark = {'F', 'D', 'S', 0x1A};
  constexpr std::string_view kMaker = "*NINTENDO-HVC*";
  if (file.size() > kHeader && std::ranges::equal(file.first(kMark.size()), kMark)) {
    header_ = kHeader;
  }
  const std::size_t count = (file.size() - header_) / kSideBytes;
  if (count == 0) {
    throw std::runtime_error("this isn't a Disk System disk: it is shorter than a side");
  }
  for (std::size_t number = 0; number < count; ++number) {
    const auto side = blocks(number);
    const bool marked =
        side[0] == 1 && std::equal(kMaker.begin(), kMaker.end(), side.begin() + 1,
                                   [](char a, std::uint8_t b) { return static_cast<std::uint8_t>(a) == b; });
    if (number == 0 && !marked) {
      throw std::runtime_error("this isn't a Disk System disk: Nintendo's mark is missing");
    }
    sides_.push_back({as_track(side), false});
  }
}

std::span<const std::uint8_t> DiskCard::blocks(std::size_t number) const {
  return std::span(file_).subspan(header_ + number * kSideBytes, kSideBytes);
}

bool DiskCard::has_writes() const { return std::ranges::any_of(sides_, &Side::written); }

std::optional<std::vector<std::uint8_t>> DiskCard::file() const {
  std::vector<std::uint8_t> out = file_;
  for (std::size_t number = 0; number < sides_.size(); ++number) {
    const auto place = std::span(out).subspan(header_ + number * kSideBytes, kSideBytes);
    if (sides_[number].written && !from_track(sides_[number].bytes, place)) {
      return std::nullopt;
    }
  }
  return out;
}

void DiskCard::sync_writes(emu::StateArchive& archive) {
  archive.section("disk_card", 1, [&] {
    archive.sync("write_protected", write_protected);
    for (std::size_t number = 0; number < sides_.size(); ++number) {
      Side& side = sides_[number];
      const bool was = side.written;
      archive.sync("written", side.written);
      if (side.written) {
        archive.sync_array("bytes", std::span(side.bytes));
      } else if (archive.is_reading() && was) {
        side.bytes = as_track(blocks(number));
      }
    }
  });
}

// ---- the adapter ----
void DiskSystem::power_on() {
  const auto disk = disk_;
  const std::size_t side = side_;
  *this = DiskSystem{};
  port_ = 0x80; // the drive's batteries are good
  disk_ = disk;
  side_ = side;
  set_drive(Drive::Still); // it has been in for a while
}

void DiskSystem::insert(std::shared_ptr<DiskCard> disk) {
  disk_ = std::move(disk);
  side_ = 0;
  put_in();
}
void DiskSystem::turn() {
  if (disk_ != nullptr) {
    side_ = (side_ + 1) % disk_->sides();
    put_in();
  }
}
void DiskSystem::put_in() {
  place_ = 0;
  set_drive(disk_ != nullptr ? Drive::Inserting : Drive::Still);
}

std::int32_t DiskSystem::bits() const {
  return disk_ != nullptr ? static_cast<std::int32_t>(disk_->side(side_).size() * 8) : 0;
}

void DiskSystem::set_drive(Drive now) {
  drive_ = now;
  switch (now) {
  case Drive::Inserting:
    left_ = kInsertTime;
    break;
  case Drive::Starting:
    left_ = kStartTime;
    break;
  case Drive::Returning:
    left_ = kReturnTime;
    break;
  case Drive::Running:
  case Drive::Still:
    left_ = kBit;
    break;
  }
}

void DiskSystem::tick() {
  if (timer_on_) {
    if (timer_ != 0) {
      --timer_;
    } else {
      timer_interrupt_ = true;
      timer_ = timer_latch_;
      timer_on_ = timer_again_;
    }
  }
  if (drive_ != Drive::Still) {
    left_ -= kDotsInCycle;
    if (left_ <= 0) {
      drive_step();
    }
  }
  sound_.tick();
}

void DiskSystem::drive_step() {
  const std::int32_t over = left_;
  switch (drive_) {
  case Drive::Running:
    left_ = kBit + over;
    if ((control_ & kHold) != 0) { // the head goes on to the end without a transfer
      constexpr std::int32_t kQuickly = 5000;
      place_ += kQuickly;
    } else if ((control_ & kReads) != 0) {
      read_bit();
    } else {
      write_bit();
    }
    if (place_ >= bits()) {
      place_ = bits();
      set_drive(Drive::Returning);
    }
    break;
  case Drive::Starting:
    set_drive(Drive::Running);
    break;
  case Drive::Inserting:
  case Drive::Returning:
    place_ = 0;
    // With the motor on it goes round and round
    set_drive((control_ & kMotor) != 0 && disk_ != nullptr ? Drive::Starting : Drive::Still);
    break;
  case Drive::Still:
    break;
  }
}

void DiskSystem::byte_done() {
  shift_place_ = 0;
  byte_done_ = true;
  byte_interrupt_ = byte_interrupt_ || (control_ & kInterrupts) != 0;
}

void DiskSystem::read_bit() {
  const bool bit = bit_at(disk_->side(side_), static_cast<std::size_t>(place_));
  ++place_;
  if ((control_ & kTransfer) == 0) { // the head goes over it, and no byte comes of it
    return;
  }
  if (in_gap_ && (control_ & kCheckNow) == 0) {
    if (bit) {
      in_gap_ = false;
      shift_place_ = 0;
      check_ = check(0, true);
    }
    return;
  }
  check_ = check(check_, bit);
  shift_ = static_cast<std::uint8_t>((shift_ & ~(1U << shift_place_)) | (bit ? 1U << shift_place_ : 0U));
  if (++shift_place_ == 8) {
    byte_done();
    read_byte_ = shift_;
    control_ &= static_cast<std::uint8_t>(~kCheckNow);
  }
}

void DiskSystem::write_bit() {
  if (disk_->write_protected) {
    ++place_;
    return;
  }
  bool bit = false;
  if (in_gap_) {
    bit = (shift_ >> shift_place_ & 1) != 0;
    if (checking_) {
      check_ = check(check_, bit);
    }
    if (++shift_place_ == 8) {
      byte_done();
      shift_ = write_byte_;
      if ((control_ & kCheckNow) != 0) { // the sum's two bytes go out, and then noughts
        if (check_ == 0) {
          control_ &= static_cast<std::uint8_t>(~kCheckNow);
          write_byte_ = 0;
        }
        shift_ = static_cast<std::uint8_t>(check_);
        check_ >>= 8;
        checking_ = false;
      }
    }
  }
  std::uint8_t& byte = disk_->side(side_)[static_cast<std::size_t>(place_) / 8];
  const unsigned mask = 1U << (static_cast<unsigned>(place_) % 8U);
  byte = static_cast<std::uint8_t>(bit ? byte | mask : byte & ~mask);
  disk_->wrote(side_);
  ++place_;
}

void DiskSystem::write_control(std::uint8_t value) {
  if ((value & kMotor) != 0 && drive_ == Drive::Still && disk_ != nullptr) {
    set_drive(Drive::Starting);
  }
  if ((control_ & kTransfer) == 0 && (value & kTransfer) != 0) {
    in_gap_ = true;
    byte_done_ = false;
    if ((value & kReads) == 0) {
      shift_place_ = 0;
      shift_ = write_byte_;
      byte_done_ = true;
      check_ = 0;
      checking_ = true;
    }
  } else if ((value & (kTransfer | kReads)) == 0) {
    in_gap_ = false; // it writes a gap
  }
  byte_interrupt_ = false;
  control_ = value;
}

void DiskSystem::write(std::uint16_t address, std::uint8_t value) {
  switch (address) {
  case 0x4020:
    timer_latch_ = static_cast<std::uint16_t>((timer_latch_ & 0xFF00) | value);
    return;
  case 0x4021:
    timer_latch_ = static_cast<std::uint16_t>((timer_latch_ & 0x00FF) | value << 8);
    return;
  case 0x4022:
    if (disk_enabled_) {
      timer_again_ = (value & 1) != 0;
      timer_on_ = (value & 2) != 0;
      if (timer_on_) {
        timer_ = timer_latch_;
      } else {
        timer_interrupt_ = false;
      }
    }
    return;
  case 0x4023:
    disk_enabled_ = (value & 1) != 0;
    sound_enabled_ = (value & 2) != 0;
    if (!disk_enabled_) {
      timer_on_ = timer_interrupt_ = byte_interrupt_ = false;
    }
    return;
  case 0x4024:
    if (disk_enabled_) {
      byte_done_ = byte_interrupt_ = false;
      write_byte_ = value;
    }
    return;
  case 0x4025:
    if (disk_enabled_) {
      write_control(value);
    }
    return;
  case 0x4026:
    if (disk_enabled_) {
      port_ = value | 0x80;
    }
    return;
  default:
    if (sound_enabled_ && address >= 0x4040 && address < 0x4093) {
      sound_.write(address, value);
    }
    return;
  }
}

std::uint8_t DiskSystem::read(std::uint16_t address, std::uint8_t open) {
  if (address >= 0x4040 && address < 0x4093) {
    return sound_enabled_ ? sound_.read(address, open) : open;
  }
  if (!disk_enabled_) {
    return open;
  }
  const bool in = disk_ != nullptr && drive_ != Drive::Inserting;
  switch (address) {
  case 0x4030: {
    unsigned value = open & 0x24U;
    value |= timer_interrupt_ ? 0x01U : 0U;
    value |= byte_done_ ? 0x02U : 0U;
    value |= control_ & 0x08U;
    value |= check_ != 0 ? 0x10U : 0U;
    value |= disk_ != nullptr && place_ >= bits() ? 0x40U : 0U;
    value |= in && !disk_->write_protected ? 0x80U : 0U;
    timer_interrupt_ = byte_interrupt_ = byte_done_ = false;
    return static_cast<std::uint8_t>(value);
  }
  case 0x4031:
    byte_interrupt_ = byte_done_ = false;
    return read_byte_;
  case 0x4032: {
    const bool ready = in && drive_ == Drive::Running && (control_ & kHold) == 0;
    unsigned value = open & 0xF8U;
    value |= in ? 0U : 0x01U;
    value |= ready ? 0U : 0x02U;
    value |= in && !disk_->write_protected ? 0U : 0x04U;
    return static_cast<std::uint8_t>(value);
  }
  case 0x4033:
    return port_;
  default:
    return open;
  }
}

void DiskSystem::sync_state(emu::StateArchive& archive) {
  archive.section("disk_system", 1, [&] {
    archive.sync("side", side_);
    archive.sync("disk_enabled", disk_enabled_);
    archive.sync("sound_enabled", sound_enabled_);
    archive.sync("port", port_);
    archive.sync("timer_latch", timer_latch_);
    archive.sync("timer", timer_);
    archive.sync("timer_on", timer_on_);
    archive.sync("timer_again", timer_again_);
    archive.sync("timer_interrupt", timer_interrupt_);
    archive.sync("drive", drive_);
    archive.sync("left", left_);
    archive.sync("place", place_);
    archive.sync("control", control_);
    archive.sync("byte_interrupt", byte_interrupt_);
    archive.sync("byte_done", byte_done_);
    archive.sync("in_gap", in_gap_);
    archive.sync("check", check_);
    archive.sync("checking", checking_);
    archive.sync("shift", shift_);
    archive.sync("shift_place", shift_place_);
    archive.sync("read_byte", read_byte_);
    archive.sync("write_byte", write_byte_);
    sound_.sync_state(archive);
  });
  if (archive.is_reading()) {
    side_ = disk_ != nullptr ? side_ % disk_->sides() : 0;
    shift_place_ &= 7;
    place_ = std::clamp(place_, 0, bits());
    if (disk_ == nullptr || (drive_ == Drive::Running && place_ >= bits())) {
      drive_ = Drive::Still;
    }
  }
}

} // namespace vitrine::cores::nes
