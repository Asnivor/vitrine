// SPDX-License-Identifier: GPL-3.0-or-later AND ISC
// Copyright (c) 2004-2025 ares team, Near et al
// Derived from: ares @ 620acad1fa
// ares/sfc/coprocessor/{necdsp,armdsp,obc1,sharprtc,superfx,sdd1,spc7110,epsonrtc,mcc}/*,
// ares/sfc/expansion/satellaview/*
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#include "cores/snes/boards.h"

#include "common/mirrored.h"

#include <algorithm>
#include <array>

namespace vitrine::cores::snes {

namespace {

constexpr int nec_speed(Chip chip) {
  return chip == Chip::St010 ? 11'000'000 : chip == Chip::St011 ? 15'000'000 : 7'600'000;
}

constexpr int kArmSpeed = 21'440'000;
constexpr std::uint32_t kArmPort = 0x3800; // of the console's banks

} // namespace

// ---- the ST018 ----

ArmBoard::ArmBoard(int crystal) : cpu_(*this, devices::kArm60, 1), divider_(kArmSpeed, crystal) {}

bool ArmBoard::load(std::span<const std::uint8_t> rom) {
  if (rom.size() != kRomSize) {
    return false;
  }
  rom_.assign(rom.begin(), rom.end());
  cpu_.memory_changed();
  return true;
}

void ArmBoard::power_on() {
  ram_.fill(0);
  divider_.reset();
  held_ = false;
  reset();
}

void ArmBoard::reset() {
  constexpr std::int32_t kStart = 0x10000;
  cpu_.reset();
  starts_ = kStart;
  signal_ = false;
  to_console_ = to_arm_ = {};
}

void ArmBoard::run(int clocks) {
  int left = divider_.take(clocks);
  if (held_) {
    return;
  }
  if (starts_ > 0) {
    const int waited = std::min(left, starts_);
    starts_ -= waited;
    left -= waited;
    if (starts_ > 0) {
      return;
    }
  }
  time_ += left;
  cpu_.run(time_);
}

std::uint8_t ArmBoard::status() const {
  return static_cast<std::uint8_t>((to_console_.waits ? 0x01U : 0U) | (signal_ ? 0x04U : 0U) |
                                   (to_arm_.waits ? 0x08U : 0U) | (starts_ == 0 && !held_ ? 0x80U : 0U));
}

std::uint8_t ArmBoard::read(std::uint32_t address, std::uint8_t open) {
  if ((address & 0xFF00) != kArmPort) {
    return open;
  }
  switch (address & 6) {
  case 0:
    return to_console_.take();
  case 2:
    signal_ = false;
    return 0;
  case 4:
    return status();
  default:
    return 0;
  }
}

void ArmBoard::write(std::uint32_t address, std::uint8_t value) {
  if ((address & 0xFF00) != kArmPort) {
    return;
  }
  switch (address & 6) {
  case 2:
    to_arm_ = {value, true};
    break;
  case 4: {
    const bool hold = (value & 1) != 0;
    if (hold && !held_) {
      reset();
    }
    held_ = hold;
    break;
  }
  default:
    break;
  }
}

// The top three address lines choose: 0 the program, 2 (40000000h) the port, 5 the data, 7 the RAM.
ArmBoard::Page ArmBoard::memory(std::uint32_t physical) {
  switch (physical >> 29) {
  case 0:
    return {rom_.data() + (physical & (kProgramSize - 1) & ~0xFFFU), false, 1, 1};
  case 5:
    return {rom_.data() + kProgramSize + (physical & (kDataSize - 1) & ~0xFFFU), false, 1, 1};
  case 7:
    return {ram_.data() + (physical & (kRamSize - 1) & ~0xFFFU), true, 1, 1};
  default:
    return {nullptr, false, 1, 1};
  }
}

std::uint32_t ArmBoard::read_device(std::uint32_t address, bool /*byte*/) {
  constexpr std::uint32_t kPort = 0x40000000;
  constexpr std::uint32_t kUnknown = 0x40404001; // what 60000000h answers
  switch (address >> 29) {
  case kPort >> 29:
    switch (address & 0x3C) {
    case 0x10:
      return to_arm_.take();
    case 0x20:
      return status();
    default:
      return 0;
    }
  case 3:
    return kUnknown;
  default: { // nothing answers: what was fetched last is still on the bus
    const std::uint32_t at = cpu_.pc() + 4;
    if (at >= kProgramSize) {
      return 0;
    }
    const auto word = std::span(rom_).subspan(at & ~3U, 4);
    return static_cast<std::uint32_t>(word[0] | word[1] << 8 | word[2] << 16) | static_cast<std::uint32_t>(word[3])
                                                                                    << 24;
  }
  }
}

// It also has a timer, at 40000020h to 4000002Ch, whose end nothing is known to see.
void ArmBoard::write_device(std::uint32_t address, std::uint32_t value, bool /*byte*/) {
  if (address >> 29 != 2) {
    return;
  }
  if ((address & 0x3C) == 0x00) {
    to_console_ = {static_cast<std::uint8_t>(value & 0xFF), true};
  } else if ((address & 0x3C) == 0x10) {
    signal_ = true;
  }
}

void ArmBoard::sync_state(emu::StateArchive& archive) {
  archive.section("st018", 1, [&] {
    cpu_.sync_state(archive);
    divider_.sync_state(archive);
    archive.sync_array("ram", std::span(ram_));
    archive.sync("time", time_);
    archive.sync("starts", starts_);
    to_console_.sync_state(archive);
    to_arm_.sync_state(archive);
    archive.sync("held", held_);
    archive.sync("signal", signal_);
  });
}

// ---- NEC's processors ----

NecBoard::NecBoard(Chip chip, std::uint32_t line, int crystal)
    : dsp_(chip == Chip::St010 || chip == Chip::St011 ? devices::Upd7725::Kind::Upd96050
                                                      : devices::Upd7725::Kind::Upd7725),
      line_(line), divider_(nec_speed(chip), crystal) {}

void NecBoard::power_on() {
  dsp_.reset();
  divider_.reset();
}

std::uint8_t NecBoard::read(std::uint32_t address, std::uint8_t /*open*/) {
  if (is_ram(address)) {
    return dsp_.read_ram(address & 0xFFF);
  }
  return (address & line_) != 0 ? dsp_.status() : dsp_.read_data();
}

void NecBoard::write(std::uint32_t address, std::uint8_t value) {
  if (is_ram(address)) {
    dsp_.write_ram(address & 0xFFF, value);
  } else if ((address & line_) == 0) {
    dsp_.write_data(value);
  }
}

void NecBoard::sync_state(emu::StateArchive& archive) {
  dsp_.sync_state(archive);
  divider_.sync_state(archive);
}

// A battery keeps the RAM of the larger ones.
std::span<std::uint8_t> NecBoard::kept() {
  if (dsp_.kind() != devices::Upd7725::Kind::Upd96050) {
    return {};
  }
  const auto words = dsp_.ram();
  return {reinterpret_cast<std::uint8_t*>(words.data()), words.size() * 2}; // NOLINT(*-reinterpret-cast): bytes
}

// ---- the OBC1 ----

void Obc1Board::power_on() {
  constexpr std::uint16_t kTables = 0x1800;
  table_ = static_cast<std::uint16_t>((ram_[kTable] & 1) != 0 ? kTables : kTables + 0x400);
  object_ = ram_[kObject] & 0x7F;
}

unsigned Obc1Board::place(unsigned address) const {
  if (address >= kFirst && address < kRest) {
    return table_ + object_ * 4U + (address - kFirst);
  }
  return address == kRest ? table_ + 0x200U + object_ / 4U : address;
}

std::uint8_t Obc1Board::read(std::uint32_t address, std::uint8_t /*open*/) { return ram_[place(address & 0x1FFF)]; }

void Obc1Board::write(std::uint32_t address, std::uint8_t value) {
  const unsigned number = address & 0x1FFF;
  std::uint8_t& byte = ram_[place(number)];
  if (number == kRest) {
    const unsigned shift = object_ % 4U * 2;
    byte = static_cast<std::uint8_t>((byte & ~(3U << shift)) | (value & 3U) << shift);
    return;
  }
  byte = value;
  if (number == kTable || number == kObject) {
    power_on();
  }
}

void Obc1Board::sync_state(emu::StateArchive& archive) {
  archive.section("obc1", 1, [&] {
    archive.sync("table", table_);
    archive.sync("object", object_);
    table_ = table_ == 0x1800 ? 0x1800 : 0x1C00;
    object_ &= 0x7F;
  });
}

// ---- the Super FX ----

SuperFxBoard::Found SuperFxBoard::find(std::uint32_t address) {
  const std::uint32_t bank = address >> 16 & 0x7F;
  const std::uint32_t low = address & 0xFFFF;
  if (bank < 0x40) {
    if (low >= 0x8000) {
      return {Place::Rom, bank << 15 | (low & 0x7FFF)};
    }
    if (low >= 0x6000) {
      return {Place::Ram, low & 0x1FFF};
    }
    return {low >= 0x3000 && low < 0x3500 ? Place::Registers : Place::Nothing, low};
  }
  if (bank < 0x60) {
    return {Place::Rom, address & 0x1FFFFF};
  }
  return {bank == 0x70 || bank == 0x71 ? Place::Ram : Place::Nothing, address & 0x1FFFF};
}

void SuperFxBoard::power_on() {
  fx_.reset();
  divider_.reset();
}

std::uint8_t SuperFxBoard::read(std::uint32_t address, std::uint8_t open) {
  // While the ROM is the chip's the console finds these there, so that its interrupts go to its own RAM.
  constexpr std::array<std::uint8_t, 16> kVectors = {0x00, 0x01, 0x00, 0x01, 0x04, 0x01, 0x00, 0x01,
                                                     0x00, 0x01, 0x08, 0x01, 0x00, 0x01, 0x0C, 0x01};
  const Found found = find(address);
  switch (found.what) {
  case Place::Registers:
    return fx_.read(found.at);
  case Place::Rom:
    return fx_.has_rom() ? kVectors[address & 15] : fx_.rom_at(found.at);
  case Place::Ram:
    return fx_.has_ram() || ram_.empty() ? open : ram_[found.at % ram_.size()];
  default:
    return open;
  }
}

std::uint8_t SuperFxBoard::peek(std::uint32_t address) const {
  const Found found = find(address);
  if (found.what == Place::Rom) {
    return fx_.rom_at(found.at);
  }
  return found.what == Place::Ram && !ram_.empty() ? ram_[found.at % ram_.size()] : std::uint8_t{0xFF};
}

void SuperFxBoard::write(std::uint32_t address, std::uint8_t value) {
  const Found found = find(address);
  if (found.what == Place::Registers) {
    fx_.write(found.at, value);
  } else if (found.what == Place::Ram && !ram_.empty()) {
    ram_[found.at % ram_.size()] = value;
  }
}

void SuperFxBoard::sync_state(emu::StateArchive& archive) {
  fx_.sync_state(archive);
  divider_.sync_state(archive);
}

// ---- S-DD1 ----

namespace {

enum class Region : std::uint8_t { Nothing, Registers, Ram, Rom, LowRom };

// Both chips see the same parts of the console's space.
Region region(std::uint32_t address) {
  constexpr std::uint32_t kUpperBanks = 0x400000;
  constexpr std::uint32_t kFast = 0x800000;
  if ((address & kUpperBanks) != 0) {
    return (address & kFast) != 0 ? Region::Rom : Region::Nothing;
  }
  const std::uint32_t low = address & 0xFFFF;
  return low >= 0x8000   ? Region::LowRom
         : low >= 0x6000 ? Region::Ram
         : low >= 0x4800 ? Region::Registers
                         : Region::Nothing;
}

} // namespace

std::uint8_t Sdd1Board::read(std::uint32_t address, std::uint8_t open) {
  switch (region(address)) {
  case Region::Registers:
    return (address & 0xFFF0) == 0x4800 ? chip_.read_register(address & 15) : open;
  case Region::Rom:
  case Region::LowRom:
    return chip_.read(address);
  default:
    return open;
  }
}
void Sdd1Board::write(std::uint32_t address, std::uint8_t value) {
  if (region(address) == Region::Registers && (address & 0xFFF0) == 0x4800) {
    chip_.write_register(address & 15, value);
  }
}
std::uint8_t Sdd1Board::peek(std::uint32_t address) const {
  const Region where = region(address);
  return where == Region::Rom || where == Region::LowRom ? chip_.peek(address) : std::uint8_t{0xFF};
}

// ---- SPC7110 ----

Spc7110Board::Spc7110Board(std::span<const std::uint8_t> rom, std::span<std::uint8_t> ram,
                           std::span<std::uint8_t> clock, int crystal)
    : third_(rom.size() == kWithThird ? rom.last(kProgram) : std::span<const std::uint8_t>()),
      chip_(rom.first(std::min(rom.size(), kProgram)),
            rom.subspan(std::min(rom.size(), kProgram))
                .first(rom.size() - std::min(rom.size(), kProgram) - third_.size()),
            ram),
      divider_(devices::Rtc4513::kSpeed, crystal) {
  if (!clock.empty()) {
    clock_.emplace(clock);
  }
}

void Spc7110Board::power_on() {
  chip_.reset();
  divider_.reset();
  if (clock_) {
    clock_->power_on();
  }
}

void Spc7110Board::run(int clocks) {
  chip_.run(clocks);
  if (clock_) {
    clock_->run(divider_.take(clocks));
  }
}

std::uint8_t Spc7110Board::read(std::uint32_t address, std::uint8_t open) {
  const std::uint32_t bank = address >> 16;
  if (bank == 0x50 || bank == 0x58) { // two of the registers, for DMA
    return chip_.read_register(bank == 0x50 ? 0 : 8);
  }
  if (region(address) == Region::Registers) {
    const std::uint32_t low = address & 0xFFFF;
    if (low < 0x4840) {
      return chip_.read_register(low & 0x3F);
    }
    return clock_ && low <= 0x4842 ? clock_->read(low & 3, open) : open;
  }
  if (region(address) == Region::Nothing && (bank & 0xF0) != 0x40) {
    return open;
  }
  return peek(address);
}

void Spc7110Board::write(std::uint32_t address, std::uint8_t value) {
  const std::uint32_t low = address & 0xFFFF;
  if (region(address) == Region::Ram) {
    chip_.write_ram((address >> 16 & 0x3F) * 0x2000 + low % 0x2000, value);
  } else if (region(address) == Region::Registers && low < 0x4840) {
    chip_.write_register(low & 0x3F, value);
  } else if (region(address) == Region::Registers && clock_ && low <= 0x4842) {
    clock_->write(low & 3, value);
  }
}

std::uint8_t Spc7110Board::peek(std::uint32_t address) const {
  constexpr std::uint8_t kNothing = 0xFF;
  switch (region(address)) {
  case Region::Rom:
  case Region::LowRom:
    return chip_.read_rom(address & 0x3FFFFF);
  case Region::Ram:
    return chip_.read_ram((address >> 16 & 0x3F) * 0x2000 + (address & 0x1FFF));
  default:
    return address >> 20 == 4 && !third_.empty() ? third_[address % third_.size()] : kNothing;
  }
}

void Spc7110Board::sync_state(emu::StateArchive& archive) {
  chip_.sync_state(archive);
  if (clock_) {
    clock_->sync_state(archive);
  }
  divider_.sync_state(archive);
}

// ---- the Satellaview ----

void BsxBoard::power_on() {
  switches_.fill(false);
  for (const Switch on : {kHighMap, kRamLow, kRamPlace, kRomLow, kRomHigh, kOutsideLow, kOutsidePlace}) {
    switches_[on] = true;
  }
  switches_[kRamPlace + 1] = true;
  next_ = switches_;
  receiver_.fill(0);
  time_place_ = 0;
  clocks_ = 0;
  second_ = told_second_ = 0;
  std::ranges::fill(download_, std::uint8_t{0});
  if (pack_ != nullptr) {
    pack_->power_on();
  }
  commit();
}

void BsxBoard::commit() {
  switches_ = next_;
  if (pack_ != nullptr) {
    pack_->set_writable(switches_[kPackWritable]);
  }
}

void BsxBoard::run(int clocks) {
  constexpr std::int32_t kDay = 24 * 60 * 60;
  if (pack_ != nullptr) {
    pack_->run(clocks);
  }
  clocks_ += clocks;
  if (clocks_ >= crystal_) {
    clocks_ -= crystal_;
    second_ = (second_ + 1) % kDay;
  }
}

bool BsxBoard::is_ram(std::uint32_t address, bool high_half) const {
  if (!switches_[high_half ? kRamHigh : kRamLow]) {
    return false;
  }
  const unsigned place = (switches_[kRamPlace] ? 1U : 0U) | (switches_[kRamPlace + 1] ? 2U : 0U);
  const unsigned bank = address >> 16 & 0x7F;
  const bool upper = (address & 0x8000) != 0;
  if (!switches_[kHighMap]) {
    constexpr std::array<std::uint8_t, 4> kBanks = {0x00, 0x20, 0x40, 0x60};
    return ((bank & 0x70) == kBanks[place] && (upper || place >= 2)) || ((bank & 0x70) == 0x70 && !upper);
  }
  return ((bank & 0x78) == place << 4 && upper) || (bank & 0x78) == (0x40 | place << 4) ||
         ((bank & 0x60) == 0x20 && (address & 0xE000) == 0x6000);
}

bool BsxBoard::is_outside(std::uint32_t address, bool high_half) const {
  if (!switches_[high_half ? kOutsideHigh : kOutsideLow]) {
    return false;
  }
  const unsigned bank = address >> 16 & 0x7F;
  const bool upper = (address & 0x8000) != 0;
  const bool second = switches_[kOutsidePlace];
  if (!switches_[kHighMap]) {
    return second ? (bank & 0x60) == 0x40 : (bank & 0x60) == 0 && upper;
  }
  const unsigned wanted = second ? 0x20 : 0x00;
  return ((bank & 0x70) == wanted && upper) || (bank & 0x70) == (0x40 | wanted);
}

BsxBoard::Found BsxBoard::find(std::uint32_t address) const {
  const bool high_half = (address & 0x800000) != 0;
  const bool far_bank = (address & 0x400000) != 0;
  const bool upper = (address & 0x8000) != 0;
  const std::uint32_t halves = (address & 0x3F0000) >> 1 | (address & 0x7FFF); // only the banks' upper halves
  if (!far_bank && upper && switches_[high_half ? kRomHigh : kRomLow]) {
    return {Place::Rom, halves};
  }
  if (is_ram(address, high_half)) {
    const bool small = switches_[kHighMap] && !far_bank && !upper; // 8K in each bank
    return {Place::Download, small                 ? (address & 0x3F0000) >> 3 | (address & 0x1FFF)
                             : switches_[kHighMap] ? address
                                                   : halves};
  }
  if (is_outside(address, high_half) || (!far_bank && !upper)) {
    return {Place::Nothing, 0};
  }
  return {pack_ != nullptr ? Place::Pack : Place::Nothing, switches_[kHighMap] ? address & 0x3FFFFF : halves};
}

std::uint8_t BsxBoard::read(std::uint32_t address, std::uint8_t open) {
  const std::uint32_t number = address & 0xFFFF;
  if ((address & 0x40FFFF) >= kReceiver && (address & 0x40FFFF) < kReceiver + kReceiverSize) {
    return read_receiver(number - kReceiver, open);
  }
  if ((address & 0xF0F000) == 0x005000) {
    const std::size_t index = address >> 16;
    return index < kCommit && switches_[index] ? 0x80 : 0;
  }
  if ((address & 0xF8F000) == 0x105000) {
    return ram_[(address & 0x070000) >> 4 | (address & 0x0FFF)];
  }
  const Found found = find(address);
  switch (found.what) {
  case Place::Rom:
    return rom_[mirrored(found.at, rom_.size())];
  case Place::Download:
    return download_[found.at % kDownload];
  case Place::Pack:
    return pack_->read(found.at);
  case Place::Nothing:
    break;
  }
  return open;
}

void BsxBoard::write(std::uint32_t address, std::uint8_t value) {
  const std::uint32_t number = address & 0xFFFF;
  if ((address & 0x40FFFF) >= kReceiver && (address & 0x40FFFF) < kReceiver + kReceiverSize) {
    write_receiver(number - kReceiver, value);
    return;
  }
  if ((address & 0xF0F000) == 0x005000) {
    const std::size_t index = address >> 16;
    const bool on = (value & 0x80) != 0;
    if (index == kInterrupt) {
      next_[index] = switches_[index] = on;
    } else if (index == kCommit) {
      if (on) {
        commit();
      }
    } else if (index != 0) {
      next_[index] = on;
    }
    return;
  }
  if ((address & 0xF8F000) == 0x105000) {
    ram_[(address & 0x070000) >> 4 | (address & 0x0FFF)] = value;
    return;
  }
  const Found found = find(address);
  if (found.what == Place::Download) {
    download_[found.at % kDownload] = value;
  } else if (found.what == Place::Pack && switches_[kPackCommands]) {
    pack_->write(found.at, value);
  }
}

std::uint8_t BsxBoard::peek(std::uint32_t address) const {
  if ((address & 0xF8F000) == 0x105000) {
    return ram_[(address & 0x070000) >> 4 | (address & 0x0FFF)];
  }
  const Found found = find(address);
  switch (found.what) {
  case Place::Rom:
    return rom_[mirrored(found.at, rom_.size())];
  case Place::Download:
    return download_[found.at % kDownload];
  case Place::Pack:
    return pack_->peek(found.at);
  case Place::Nothing:
    break;
  }
  return 0xFF;
}

// The time of day comes a byte at a time, among others that are always the same.
std::uint8_t BsxBoard::next_of_time() {
  constexpr std::uint8_t kBytes = 18;
  constexpr std::int32_t kMinute = 60;
  const std::uint8_t place = time_place_;
  time_place_ = static_cast<std::uint8_t>((time_place_ + 1) % kBytes);
  switch (place) {
  case 0:
    told_second_ = second_;
    return 0;
  case 5:
  case 6:
    return 1;
  case 10:
    return static_cast<std::uint8_t>(told_second_ % kMinute);
  case 11:
    return static_cast<std::uint8_t>(told_second_ / kMinute % kMinute);
  case 12:
    return static_cast<std::uint8_t>(told_second_ / (kMinute * kMinute));
  default:
    return 0;
  }
}

std::uint8_t BsxBoard::read_receiver(unsigned number, std::uint8_t open) {
  switch (number + kReceiver) {
  case 0x218B:
  case 0x218D:
  case 0x2191:
  case 0x2195:
  case 0x2198:
    return open;
  case 0x2192:
    return next_of_time();
  case 0x2193:
    return receiver_[number] & 0xF3;
  default:
    return number + kReceiver < 0x219A ? receiver_[number] : open;
  }
}

void BsxBoard::write_receiver(unsigned number, std::uint8_t value) {
  constexpr std::size_t kFirstCount = 0x218E - kReceiver;
  constexpr std::size_t kSecondCount = 0x218F - kReceiver;
  constexpr std::size_t kTimeState = 0x2190 - kReceiver;
  switch (number + kReceiver) {
  case 0x218F:
    receiver_[kFirstCount] = static_cast<std::uint8_t>(receiver_[kSecondCount] - (receiver_[kFirstCount] >> 1));
    receiver_[kSecondCount] >>= 1;
    break;
  case 0x2191:
    receiver_[number] = value;
    time_place_ = 0;
    break;
  case 0x2192:
    receiver_[kTimeState] = 0x80;
    break;
  case 0x218D: // these do nothing
  case 0x2190:
  case 0x2195:
  case 0x2196:
  case 0x2198:
    break;
  default:
    receiver_[number] = value;
    break;
  }
}

void BsxBoard::sync_state(emu::StateArchive& archive) {
  archive.section("bsx", 1, [&] {
    archive.sync_array("download", std::span(download_));
    archive.sync_array("switches", std::span(switches_));
    archive.sync_array("next", std::span(next_));
    archive.sync_array("receiver", std::span(receiver_));
    archive.sync("time_place", time_place_);
    archive.sync("clocks", clocks_);
    archive.sync("second", second_);
    archive.sync("told_second", told_second_);
    if (pack_ != nullptr) {
      pack_->sync_state(archive);
    }
  });
}

// ---- Sharp's clock ----

void SharpClock::power_on() {
  mode_ = Mode::Read;
  index_ = -1;
  if (std::ranges::all_of(digits_, [](std::uint8_t digit) { return digit == 0; })) { // from an empty battery
    constexpr std::array<std::uint8_t, kKept> kStart = {0, 0, 0, 0, 0, 0, 1, 0, 1, 5, 9, 9, 0};
    std::ranges::copy(kStart, digits_.begin());
  }
}

void SharpClock::put_two(Digit at, int value) {
  digits_[at] = static_cast<std::uint8_t>(value % 10);
  digits_[at + 1U] = static_cast<std::uint8_t>(value / 10);
}

void SharpClock::run(int clocks) {
  clocks_ += clocks;
  for (; clocks_ >= crystal_; clocks_ -= crystal_) {
    tick();
  }
}

void SharpClock::tick() {
  constexpr int kSixty = 60;
  constexpr int kHours = 24;
  if (two(kSecond) + 1 < kSixty) {
    put_two(kSecond, two(kSecond) + 1);
    return;
  }
  put_two(kSecond, 0);
  if (two(kMinute) + 1 < kSixty) {
    put_two(kMinute, two(kMinute) + 1);
    return;
  }
  put_two(kMinute, 0);
  if (two(kHour) + 1 < kHours) {
    put_two(kHour, two(kHour) + 1);
    return;
  }
  put_two(kHour, 0);
  next_day();
}

namespace {

constexpr int kMonths = 12;

int days_in(int year, int month) {
  constexpr std::array<int, kMonths> kDays = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
  const bool leap = year % 4 == 0 && (year % 100 != 0 || year % 400 == 0);
  return kDays[static_cast<std::size_t>(std::clamp(month, 1, kMonths) - 1)] + (month == 2 && leap ? 1 : 0);
}

} // namespace

void SharpClock::next_day() {
  digits_[kWeekday] = static_cast<std::uint8_t>((digits_[kWeekday] + 1) % 7);
  if (two(kDay) < days_in(year(), digits_[kMonth])) {
    put_two(kDay, two(kDay) + 1);
    return;
  }
  put_two(kDay, 1);
  if (digits_[kMonth] < kMonths) {
    ++digits_[kMonth];
    return;
  }
  digits_[kMonth] = 1;
  const int next = year() + 1 - 1000;
  digits_[kYear] = static_cast<std::uint8_t>(next % 10);
  digits_[10] = static_cast<std::uint8_t>(next / 10 % 10);
  digits_[11] = static_cast<std::uint8_t>(next / 100 & 15);
}

// By counting from the first of January 1000, which was a Wednesday in this calendar.
void SharpClock::find_weekday() {
  int days = 3;
  for (int y = 1000; y < year(); ++y) {
    days += days_in(y, 2) == 29 ? 366 : 365;
  }
  for (int month = 1; month < digits_[kMonth]; ++month) {
    days += days_in(year(), month);
  }
  digits_[kWeekday] = static_cast<std::uint8_t>((days + std::max(two(kDay), 1) - 1) % 7);
}

std::uint8_t SharpClock::read(std::uint32_t address, std::uint8_t open) {
  constexpr std::uint8_t kMark = 15; // before the digits and after them
  if ((address & 1) != 0) {
    return open;
  }
  if (mode_ != Mode::Read) {
    return 0;
  }
  if (index_ < 0) {
    index_ = 0;
    return kMark;
  }
  if (index_ > kWeekday) {
    index_ = -1;
    return kMark;
  }
  return digits_[static_cast<std::size_t>(index_++)];
}

void SharpClock::write(std::uint32_t address, std::uint8_t value) {
  constexpr unsigned kToRead = 0x0D;
  constexpr unsigned kToCommand = 0x0E;
  constexpr unsigned kNothing = 0x0F;
  constexpr unsigned kClear = 4;
  const unsigned digit = value & 15;
  if ((address & 1) == 0 || digit == kNothing) {
    return;
  }
  if (digit == kToRead) {
    mode_ = Mode::Read;
    index_ = -1;
  } else if (digit == kToCommand) {
    mode_ = Mode::Command;
  } else if (mode_ == Mode::Command) {
    mode_ = digit == 0 ? Mode::Write : Mode::Ready;
    index_ = digit == 0 ? 0 : -1;
    if (digit == kClear) {
      std::ranges::fill(digits_, std::uint8_t{0});
    }
  } else if (mode_ == Mode::Write && index_ >= 0 && index_ < kWeekday) {
    digits_[static_cast<std::size_t>(index_++)] = static_cast<std::uint8_t>(digit);
    if (index_ == kWeekday) {
      find_weekday();
    }
  }
}

void SharpClock::sync_state(emu::StateArchive& archive) {
  archive.section("sharp_clock", 1, [&] {
    archive.sync("clocks", clocks_);
    archive.sync("mode", mode_);
    archive.sync("index", index_);
    index_ = std::clamp<std::int8_t>(index_, -1, kWeekday + 1);
  });
}

} // namespace vitrine::cores::snes
