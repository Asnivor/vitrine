// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/ide/ide_channel.h"

#include <algorithm>
#include <string_view>
#include <utility>

#include "common/least.h"

namespace vitrine::devices {
namespace {

// Error bits.
constexpr int kAborted = 0x04;
constexpr int kNotFound = 0x10;

// The device register's.
constexpr int kLba = 0x40;

// The device control register's.
constexpr int kInterruptsOff = 0x02;
constexpr int kSoftReset = 0x04;

// ATAPI's sector count: the packet or data, and towards the host.
constexpr int kIsCommand = 0x01;
constexpr int kToHost = 0x02;

// A drive of about 1993: 12 ms to a sector elsewhere, half a millisecond to the next one and to each after it. The CD
// is a double-speed one, with 200 ms to find its place.
constexpr std::int64_t kCommandTime = 50;
constexpr std::int64_t kSeekTime = 12'000;
constexpr std::int64_t kSectorTime = 500;
constexpr std::int64_t kWriteTime = 300;
constexpr std::int64_t kPacketTime = 100;
constexpr std::int64_t kCdSeekTime = 200'000;
constexpr std::int64_t kCdSectorTime = 6'667;
constexpr std::int64_t kResetTime = 2'000;

// From where the CD's head is to a block: a little way forward it only waits for the disc to turn; further off it
// moves, for 60 ms next door and 300 ms across the whole disc, which makes the 200 ms average of a drive of 1994.
std::int64_t cd_seek_time(std::uint32_t from, std::uint32_t to) {
  constexpr std::uint32_t kReadsPast = 8;
  constexpr std::int64_t kShortest = 60'000;
  constexpr std::int64_t kAcross = 240'000;
  constexpr std::int64_t kDiscBlocks = 333'000;
  if (to >= from && to - from < kReadsPast) {
    return kCdSectorTime * (to - from + 1);
  }
  const std::int64_t distance = to > from ? to - from : from - to;
  return kShortest + kAcross * std::min(distance, kDiscBlocks) / kDiscBlocks;
}

void put_text(std::span<std::uint8_t> words, std::string_view text) {
  // Text has the first character of each pair in the word's high byte.
  for (std::size_t i = 0; i < words.size(); ++i) {
    words[i ^ 1] = static_cast<std::uint8_t>(i < text.size() ? text[i] : ' ');
  }
}

} // namespace

IdeChannel::IdeChannel(std::int64_t clocks_per_second)
    : clocks_per_second_(clocks_per_second), buffer_(static_cast<std::size_t>(kBufferBytes)) {}

void IdeChannel::connect_disk(int unit, IdeDisk* disk) {
  Unit& drive = units_[static_cast<std::size_t>(unit)];
  drive.kind = disk != nullptr ? Kind::Disk : Kind::None;
  drive.disk = disk;
  if (disk != nullptr) {
    drive.heads = disk->heads();
    drive.sectors = disk->sectors();
    drive.status = kReady | kSeekDone;
  }
}

void IdeChannel::connect_cd(int unit, bool fitted) {
  units_[static_cast<std::size_t>(unit)].kind = fitted ? Kind::Cd : Kind::None;
}

void IdeChannel::set_disc(int unit, const optical::CdImage* disc) {
  units_[static_cast<std::size_t>(unit)].cd.set_disc(disc);
}

void IdeChannel::reset(std::int64_t clock) {
  for (Unit& unit : units_) {
    unit.reverts = false;
    set_defaults(unit);
  }
  restart(clock);
}

void IdeChannel::set_defaults(Unit& unit) {
  unit.multiple = 1;
  if (unit.disk != nullptr) {
    unit.heads = unit.disk->heads();
    unit.sectors = unit.disk->sectors();
  }
}

// Both kinds of reset. The software one leaves the block size and the geometry as they were set, unless SET FEATURES
// CCh asked for the defaults: the PC-9801BX2's BIOS sets blocks of 16 once, and resets the drives after every transfer.
void IdeChannel::restart(std::int64_t clock) {
  interrupts_off_ = false;
  interrupt_ = false;
  device_ = 0;
  features_ = 0;
  position_ = 0;
  length_ = 0;
  blocks_left_ = 0;
  for (Unit& unit : units_) {
    unit.status = unit.kind == Kind::None ? 0 : kBusy;
    unit.error = 1; // passed
    unit.last_block = 0;
    unit.cd.reset();
    if (unit.reverts) {
      set_defaults(unit);
    }
  }
  put_signature(units_[0]);
  resetting_ = true;
  after(kResetTime, Next::Idle, clock);
}

// What the registers hold after a reset tells the two kinds of drive apart.
void IdeChannel::put_signature(const Unit& unit) {
  count_ = 1;
  sector_ = 1;
  cylinder_low_ = unit.kind == Kind::Cd ? 0x14 : 0;
  cylinder_high_ = unit.kind == Kind::Cd ? 0xEB : 0;
}

bool IdeChannel::interrupt() const { return interrupt_ && !interrupts_off_ && selected().kind != Kind::None; }

void IdeChannel::raise() { interrupt_ = true; }

void IdeChannel::after(std::int64_t delay, Next next, std::int64_t clock) {
  event_ = clock + microseconds(delay);
  next_ = next;
}

void IdeChannel::finish(Unit& unit) {
  unit.status = kReady | kSeekDone;
  unit.error = 0;
  raise();
}

void IdeChannel::fail(Unit& unit, int error) {
  unit.status = kReady | kSeekDone | kError;
  unit.error = static_cast<std::uint8_t>(error);
  length_ = 0;
  position_ = 0;
  blocks_left_ = 0;
  raise();
}

// ---- registers ----

std::uint8_t IdeChannel::alternate_status() const {
  // Drive 0 answers for a drive 1 that is not there, with nothing. For a missing drive 0 nobody answers, and the cable
  // pulls line 7 down: not busy, so that nobody waits a minute for it (RISC OS's ADFS did).
  const Unit& unit = selected();
  return unit.kind == Kind::None && &unit == &units_[0] ? 0x7F : unit.status;
}

std::uint8_t IdeChannel::read(int reg) {
  const Unit& unit = selected();
  if (units_[0].kind == Kind::None && units_[1].kind == Kind::None) {
    return 0x7F; // the cable pulls line 7 down, so that an absent drive is not a busy one
  }
  switch (reg) {
  case 1:
    return unit.error;
  case 2:
    return count_;
  case 3:
    return sector_;
  case 4:
    return cylinder_low_;
  case 5:
    return cylinder_high_;
  case 6:
    return static_cast<std::uint8_t>(device_ | 0xA0);
  case 7:
    interrupt_ = false;
    return unit.status;
  default:
    return 0xFF;
  }
}

void IdeChannel::write(int reg, std::uint8_t value, std::int64_t clock) {
  switch (reg) {
  case 1:
    features_ = value;
    break;
  case 2:
    count_ = value;
    break;
  case 3:
    sector_ = value;
    break;
  case 4:
    cylinder_low_ = value;
    break;
  case 5:
    cylinder_high_ = value;
    break;
  case 6:
    device_ = value;
    break;
  case 7:
    command(value, clock);
    break;
  default:
    break;
  }
}

void IdeChannel::write_control(std::uint8_t value, std::int64_t clock) {
  if ((value & kSoftReset) != 0) {
    if (!resetting_ || event_ != INT64_MAX) {
      restart(clock);
      event_ = INT64_MAX; // busy until the bit goes
    }
  } else if (resetting_ && event_ == INT64_MAX) {
    after(kResetTime, Next::Idle, clock);
  }
  interrupts_off_ = (value & kInterruptsOff) != 0;
}

std::uint16_t IdeChannel::read_data(std::int64_t clock) {
  Unit& unit = selected();
  if ((unit.status & kDataRequest) == 0 || writing_ || position_ >= length_) {
    return 0xFFFF;
  }
  const auto at = static_cast<std::size_t>(position_);
  const auto value = static_cast<std::uint16_t>(buffer_[at] | buffer_[at + 1] << 8);
  position_ += 2;
  if (position_ >= length_) {
    buffer_done(clock);
  }
  return value;
}

void IdeChannel::write_data(std::uint16_t value, std::int64_t clock) {
  Unit& unit = selected();
  if ((unit.status & kDataRequest) == 0 || !writing_ || position_ >= length_) {
    return;
  }
  const auto at = static_cast<std::size_t>(position_);
  buffer_[at] = static_cast<std::uint8_t>(value);
  buffer_[at + 1] = static_cast<std::uint8_t>(value >> 8);
  position_ += 2;
  if (position_ >= length_) {
    buffer_done(clock);
  }
}

// ---- where a sector is ----

bool IdeChannel::address(const Unit& unit, std::uint32_t& block) const {
  const auto total = static_cast<std::uint32_t>(unit.disk->cylinders()) *
                     static_cast<std::uint32_t>(unit.disk->heads() * unit.disk->sectors());
  if ((device_ & kLba) != 0) {
    block = static_cast<std::uint32_t>((device_ & 15) << 24 | cylinder_high_ << 16 | cylinder_low_ << 8 | sector_);
    return block < total;
  }
  const int head = device_ & 15;
  if (sector_ == 0 || sector_ > unit.sectors || head >= unit.heads) {
    return false;
  }
  const int cylinder = cylinder_high_ << 8 | cylinder_low_;
  block = static_cast<std::uint32_t>(cylinder * unit.heads + head) * static_cast<std::uint32_t>(unit.sectors) +
          static_cast<std::uint32_t>(sector_ - 1);
  return block < total;
}

void IdeChannel::set_address(const Unit& unit, std::uint32_t block) {
  if ((device_ & kLba) != 0) {
    sector_ = static_cast<std::uint8_t>(block);
    cylinder_low_ = static_cast<std::uint8_t>(block >> 8);
    cylinder_high_ = static_cast<std::uint8_t>(block >> 16);
    device_ = static_cast<std::uint8_t>((device_ & 0xF0) | (block >> 24 & 15));
    return;
  }
  const auto sectors = static_cast<std::uint32_t>(unit.sectors);
  const auto heads = static_cast<std::uint32_t>(unit.heads);
  const std::uint32_t track = block / sectors;
  sector_ = static_cast<std::uint8_t>(block % sectors + 1);
  device_ = static_cast<std::uint8_t>((device_ & 0xF0) | track % heads);
  cylinder_low_ = static_cast<std::uint8_t>(track / heads);
  cylinder_high_ = static_cast<std::uint8_t>(track / heads >> 8);
}

// ---- commands ----

void IdeChannel::command(std::uint8_t value, std::int64_t clock) {
  interrupt_ = false;
  if (value == 0x90) { // EXECUTE DEVICE DIAGNOSTIC: both drives
    for (Unit& unit : units_) {
      unit.error = 1;
      unit.status = unit.kind == Kind::None ? 0 : kBusy;
    }
    device_ = 0;
    put_signature(units_[0]);
    after(kResetTime, Next::Finish, clock);
    return;
  }
  Unit& unit = selected();
  if (unit.kind == Kind::None || ((unit.status & kBusy) != 0 && value != 0x08)) {
    return;
  }
  unit.status = kBusy;
  length_ = 0;
  position_ = 0;
  blocks_left_ = 0;
  writing_ = false;
  if (unit.kind == Kind::Cd) {
    packet_command(unit, value, clock);
  } else {
    disk_command(unit, value, clock);
  }
}

void IdeChannel::disk_command(Unit& unit, std::uint8_t value, std::int64_t clock) {
  if ((value & 0xF0) == 0x10 || (value & 0xF0) == 0x70) { // RECALIBRATE and SEEK
    if ((value & 0xF0) == 0x10) {
      cylinder_low_ = 0;
      cylinder_high_ = 0;
    }
    after(kSeekTime, Next::Finish, clock);
    return;
  }
  switch (value) {
  case 0x20: // READ SECTORS
  case 0x21:
    start_transfer(unit, false, 1, clock);
    return;
  case 0x30: // WRITE SECTORS
  case 0x31:
    start_transfer(unit, true, 1, clock);
    return;
  case 0xC4:
    start_transfer(unit, false, unit.multiple, clock);
    return;
  case 0xC5:
    start_transfer(unit, true, unit.multiple, clock);
    return;
  case 0x40: // READ VERIFY
  case 0x41: {
    std::uint32_t block = 0;
    const auto count = static_cast<std::uint32_t>(count_ == 0 ? 256 : count_);
    if (!address(unit, block)) {
      after(kSeekTime, Next::Fail, clock);
      return;
    }
    set_address(unit, block + count - 1);
    count_ = 0;
    after(kSeekTime + kSectorTime * count, Next::Finish, clock);
    return;
  }
  case 0x91: // INITIALIZE DEVICE PARAMETERS
    unit.heads = (device_ & 15) + 1;
    unit.sectors = count_ != 0 ? count_ : 1;
    after(kCommandTime, Next::Finish, clock);
    return;
  case 0xC6: // SET MULTIPLE MODE
    if (count_ > kMostMultiple || (count_ & (count_ - 1)) != 0) {
      break;
    }
    unit.multiple = std::max<int>(count_, 1);
    after(kCommandTime, Next::Finish, clock);
    return;
  case 0xEC:
    identify(unit);
    after(kCommandTime, Next::SendBuffer, clock);
    return;
  case 0xE0: // the power commands: it never stops turning
  case 0xE1:
  case 0xE2:
  case 0xE3:
  case 0xE6:
  case 0xE7:
    after(kCommandTime, Next::Finish, clock);
    return;
  case 0xEF: // SET FEATURES
    if (features_ == 0x66 || features_ == 0xCC) {
      unit.reverts = features_ == 0xCC;
    }
    after(kCommandTime, Next::Finish, clock);
    return;
  case 0xE5:
    count_ = 0xFF;
    after(kCommandTime, Next::Finish, clock);
    return;
  default:
    break;
  }
  event_ = INT64_MAX;
  fail(unit, kAborted);
}

void IdeChannel::start_transfer(Unit& unit, bool write, int each, std::int64_t clock) {
  if (!address(unit, block_)) {
    unit.error = kNotFound;
    after(kSeekTime, Next::Fail, clock);
    return;
  }
  blocks_left_ = count_ == 0 ? 256 : count_;
  each_ = each;
  writing_ = write;
  if (write) {
    // The first sectors are asked for without an interrupt.
    expect_block(unit);
    return;
  }
  const bool next = block_ == unit.last_block + 1;
  after(next ? kSectorTime : kSeekTime, Next::ReadBlock, clock);
}

void IdeChannel::expect_block(Unit& unit) {
  position_ = 0;
  length_ = std::min(each_, blocks_left_) * static_cast<int>(IdeDisk::kSector);
  unit.status = kReady | kSeekDone | kDataRequest;
}

void IdeChannel::read_block(Unit& unit) {
  const int count = std::min(each_, blocks_left_);
  const auto total = static_cast<std::uint32_t>(unit.disk->cylinders()) *
                     static_cast<std::uint32_t>(unit.disk->heads() * unit.disk->sectors());
  if (block_ + static_cast<std::uint32_t>(count) > total) {
    fail(unit, kNotFound);
    return;
  }
  for (int i = 0; i < count; ++i) {
    const auto at = static_cast<std::size_t>(i) * IdeDisk::kSector;
    unit.disk->read_sector(block_ + static_cast<std::uint32_t>(i),
                           std::span(buffer_).subspan(at).first<IdeDisk::kSector>());
  }
  block_ += static_cast<std::uint32_t>(count);
  unit.last_block = block_ - 1;
  blocks_left_ -= count;
  count_ = static_cast<std::uint8_t>(blocks_left_);
  set_address(unit, unit.last_block);
  position_ = 0;
  length_ = count * static_cast<int>(IdeDisk::kSector);
  unit.status = kReady | kSeekDone | kDataRequest;
  unit.error = 0;
  raise();
}

void IdeChannel::write_block(Unit& unit) {
  const int count = length_ / static_cast<int>(IdeDisk::kSector);
  const auto total = static_cast<std::uint32_t>(unit.disk->cylinders()) *
                     static_cast<std::uint32_t>(unit.disk->heads() * unit.disk->sectors());
  if (block_ + static_cast<std::uint32_t>(count) > total) {
    fail(unit, kNotFound);
    return;
  }
  for (int i = 0; i < count; ++i) {
    const auto at = static_cast<std::size_t>(i) * IdeDisk::kSector;
    unit.disk->write_sector(block_ + static_cast<std::uint32_t>(i),
                            std::span(std::as_const(buffer_)).subspan(at).first<IdeDisk::kSector>());
  }
  block_ += static_cast<std::uint32_t>(count);
  unit.last_block = block_ - 1;
  blocks_left_ -= count;
  count_ = static_cast<std::uint8_t>(blocks_left_);
  set_address(unit, unit.last_block);
  if (blocks_left_ == 0) {
    length_ = 0;
    position_ = 0;
    finish(unit);
    return;
  }
  expect_block(unit);
  raise();
}

void IdeChannel::identify(Unit& unit) {
  std::ranges::fill(std::span(buffer_).first(512), std::uint8_t{0});
  const auto word = [&](int index, std::uint32_t value) {
    buffer_[static_cast<std::size_t>(index) * 2] = static_cast<std::uint8_t>(value);
    buffer_[static_cast<std::size_t>(index) * 2 + 1] = static_cast<std::uint8_t>(value >> 8);
  };
  const auto long_word = [&](int index, std::uint32_t value) {
    word(index, value & 0xFFFF);
    word(index + 1, value >> 16);
  };
  const auto text = [&](int index, int words, std::string_view value) {
    put_text(std::span(buffer_).subspan(static_cast<std::size_t>(index) * 2, static_cast<std::size_t>(words) * 2),
             value);
  };
  const bool cd = unit.kind == Kind::Cd;
  text(10, 10, &unit == &units_[0] ? "VITRINE0" : "VITRINE1");
  text(23, 4, "1.0");
  word(49, 0x0200); // LBA
  word(51, 0x0200);
  length_ = 512;
  if (cd) {
    word(0, 0x8580); // a removable CD-ROM with 12-byte packets, which interrupts for none of them
    text(27, 20, unit.cd.vendor() + unit.cd.product());
    return;
  }
  const int cylinders = unit.disk->cylinders();
  const auto total = static_cast<std::uint32_t>(cylinders * unit.disk->heads() * unit.disk->sectors());
  word(0, 0x0040);
  word(1, static_cast<std::uint32_t>(cylinders));
  word(3, static_cast<std::uint32_t>(unit.disk->heads()));
  word(4, static_cast<std::uint32_t>(unit.disk->sectors()) * 512);
  word(5, 512);
  word(6, static_cast<std::uint32_t>(unit.disk->sectors()));
  text(27, 20, "VITRINE HARD DISK");
  word(47, 0x8000 | kMostMultiple);
  word(53, 1);
  const auto track = static_cast<std::uint32_t>(unit.heads * unit.sectors);
  word(54, total / track);
  word(55, static_cast<std::uint32_t>(unit.heads));
  word(56, static_cast<std::uint32_t>(unit.sectors));
  long_word(57, total / track * track);
  word(59, static_cast<std::uint32_t>(0x100 | unit.multiple));
  long_word(60, total);
}

// ---- packets ----

void IdeChannel::packet_command(Unit& unit, std::uint8_t value, std::int64_t clock) {
  switch (value) {
  case 0x08: // DEVICE RESET
    unit.cd.reset();
    put_signature(unit);
    unit.status = 0;
    unit.error = 1;
    event_ = INT64_MAX;
    return;
  case 0xA0: // PACKET
    packet_limit_ = cylinder_high_ << 8 | cylinder_low_;
    after(kCommandTime, Next::Packet, clock);
    return;
  case 0xA1: // IDENTIFY PACKET DEVICE
    identify(unit);
    after(kCommandTime, Next::SendBuffer, clock);
    return;
  case 0xEF:
    after(kCommandTime, Next::Finish, clock);
    return;
  default:
    break;
  }
  // A drive of this kind says what it is when it is asked for a disk's IDENTIFY.
  put_signature(unit);
  event_ = INT64_MAX;
  fail(unit, kAborted);
}

void IdeChannel::run_packet(Unit& unit, std::int64_t clock) {
  unit.status = kBusy;
  const AtapiCd::Result result = unit.cd.execute(std::span(std::as_const(buffer_)).first<AtapiCd::kPacket>());
  if (!result.good) {
    after(kPacketTime, Next::EndPacket, clock);
    return;
  }
  if (result.parameters > 0) {
    writing_ = true;
    position_ = 0;
    length_ = std::min((result.parameters + 1) & ~1, kBufferBytes);
    count_ = 0;
    cylinder_low_ = static_cast<std::uint8_t>(length_);
    cylinder_high_ = static_cast<std::uint8_t>(length_ >> 8);
    unit.status = kReady | kSeekDone | kDataRequest;
    raise();
    return;
  }
  writing_ = false;
  std::int64_t delay = result.seeks ? kCdSeekTime : kPacketTime;
  if (result.sectors > 0) {
    // The rest of a read that goes on from the last one is only the disc's turning.
    const auto packet = std::span(std::as_const(buffer_));
    const auto block = static_cast<std::uint32_t>(packet[2] << 24 | packet[3] << 16 | packet[4] << 8 | packet[5]);
    delay = cd_seek_time(unit.last_block, block);
    unit.last_block = block + static_cast<std::uint32_t>(result.sectors);
  }
  after(delay, unit.cd.data().empty() ? Next::EndPacket : Next::SendPacketData, clock);
  position_ = 0;
  length_ = 0;
  block_ = 0; // how much of the CD's data has gone
}

void IdeChannel::offer_packet_data(Unit& unit) {
  const auto data = unit.cd.data();
  int limit = packet_limit_ & ~1;
  if (limit == 0) {
    limit = 0xFFFE;
  }
  const int count = least(static_cast<int>(data.size() - block_), limit, kBufferBytes);
  std::copy_n(data.begin() + block_, count, buffer_.begin());
  if ((count & 1) != 0) {
    buffer_[static_cast<std::size_t>(count)] = 0;
  }
  block_ += static_cast<std::uint32_t>(count);
  position_ = 0;
  length_ = (count + 1) & ~1;
  count_ = kToHost;
  cylinder_low_ = static_cast<std::uint8_t>(count);
  cylinder_high_ = static_cast<std::uint8_t>(count >> 8);
  unit.status = kReady | kSeekDone | kDataRequest;
  raise();
}

// ---- when the time is up, and when the buffer has been through ----

void IdeChannel::run_to(std::int64_t clock) {
  if (event_ > clock) {
    return;
  }
  event_ = INT64_MAX;
  if (resetting_) {
    resetting_ = false;
    for (Unit& unit : units_) {
      // An ATAPI drive isn't ready until it has had a packet.
      unit.status = unit.kind == Kind::Disk ? kReady | kSeekDone : 0;
    }
    return;
  }
  Unit& unit = selected();
  switch (next_) {
  case Next::Idle:
    break;
  case Next::Finish:
    for (Unit& each : units_) {
      if ((each.status & kBusy) != 0 && &each != &unit) {
        each.status = each.kind == Kind::Disk ? kReady | kSeekDone : 0; // the diagnostic's other drive
      }
    }
    finish(unit);
    break;
  case Next::Fail:
    fail(unit, kNotFound);
    break;
  case Next::ReadBlock:
    read_block(unit);
    break;
  case Next::WriteBlock:
    write_block(unit);
    break;
  case Next::SendBuffer:
    position_ = 0;
    unit.status = kReady | kSeekDone | kDataRequest;
    unit.error = 0;
    raise();
    break;
  case Next::Packet:
    // Asked for without an interrupt.
    writing_ = true;
    position_ = 0;
    length_ = AtapiCd::kPacket;
    count_ = kIsCommand;
    unit.status = kReady | kSeekDone | kDataRequest;
    break;
  case Next::SendPacketData:
    offer_packet_data(unit);
    break;
  case Next::EndPacket: {
    count_ = kIsCommand | kToHost;
    length_ = 0;
    position_ = 0;
    const int sense = unit.cd.sense_key();
    unit.status = static_cast<std::uint8_t>(kReady | kSeekDone | (sense != 0 ? kError : 0));
    unit.error = static_cast<std::uint8_t>(sense << 4 | (sense == 5 ? kAborted : 0));
    raise();
    break;
  }
  }
}

void IdeChannel::buffer_done(std::int64_t clock) {
  Unit& unit = selected();
  if (unit.kind == Kind::Disk) {
    if (writing_) {
      unit.status = kBusy;
      after(kWriteTime, Next::WriteBlock, clock);
    } else if (blocks_left_ > 0) {
      unit.status = kBusy;
      after(kSectorTime, Next::ReadBlock, clock);
    } else {
      unit.status = kReady | kSeekDone;
    }
    return;
  }
  if (writing_) {
    if (count_ == kIsCommand) {
      run_packet(unit, clock);
    } else {
      unit.cd.take_parameters(std::span(std::as_const(buffer_)).first(static_cast<std::size_t>(length_)));
      unit.status = kBusy;
      after(kPacketTime, Next::EndPacket, clock);
    }
    return;
  }
  if (count_ != kToHost) {
    unit.status = kReady | kSeekDone; // IDENTIFY's
    return;
  }
  unit.status = kBusy;
  if (block_ < unit.cd.data().size()) {
    after(kCommandTime, Next::SendPacketData, clock);
  } else if (unit.cd.more()) {
    block_ = 0;
    after(kCdSectorTime, Next::SendPacketData, clock);
  } else {
    after(kCommandTime, Next::EndPacket, clock);
  }
}

void IdeChannel::sync_state(emu::StateArchive& archive) {
  archive.section("ide_channel", 2, [&] {
    for (Unit& unit : units_) {
      archive.sync("heads", unit.heads);
      archive.sync("sectors", unit.sectors);
      archive.sync("multiple", unit.multiple);
      archive.sync("reverts", unit.reverts);
      archive.sync("status", unit.status);
      archive.sync("error", unit.error);
      archive.sync("last_block", unit.last_block);
      unit.cd.sync_state(archive);
    }
    archive.sync("event", event_);
    archive.sync("next", next_);
    archive.sync("interrupt", interrupt_);
    archive.sync("interrupts_off", interrupts_off_);
    archive.sync("resetting", resetting_);
    archive.sync("features", features_);
    archive.sync("count", count_);
    archive.sync("sector", sector_);
    archive.sync("cylinder_low", cylinder_low_);
    archive.sync("cylinder_high", cylinder_high_);
    archive.sync("device", device_);
    archive.sync_array("buffer", std::span(buffer_));
    archive.sync("position", position_);
    archive.sync("length", length_);
    archive.sync("block", block_);
    archive.sync("blocks_left", blocks_left_);
    archive.sync("each", each_);
    archive.sync("writing", writing_);
    archive.sync("packet_limit", packet_limit_);
  });
}

} // namespace vitrine::devices
