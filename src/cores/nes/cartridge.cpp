// SPDX-License-Identifier: GPL-3.0-or-later AND BSD-3-Clause
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0 src/devices/bus/nes/ (what some of the boards' registers do), copyright-holders Fabio
// Priuli

// What all boards have in common: how banks are put into place, the counters behind their interrupts, the sound chips,
// the state. The boards themselves are in boards_*.cpp.

#include "cores/nes/cartridge.h"

#include "common/sha1.h"

#include <algorithm>
#include <span>
#include <string_view>
#include <utility>

namespace vitrine::cores::nes {
namespace {

constexpr int kPage = 0x1000;
constexpr int kNamesPage = 0x400;
constexpr std::size_t kRamPage = 0x2000;

constexpr int kOnePage = 15; // a submapper of our own, for the board 30

// The boards that are here.
constexpr std::array kKnown = {
    0,   1,   2,   3,   4,   5,   7,   9,   10,  11,  12,  13,  15,  16,  18,  19,  21,  22,  23,  24,  25,  26,  28,
    29,  30,  31,  32,  33,  34,  37,  38,  41,  44,  45,  47,  48,  49,  52,  57,  58,  60,  61,  62,  64,  65,  66,
    67,  68,  69,  70,  71,  72,  73,  74,  75,  76,  77,  78,  79,  80,  82,  85,  86,  87,  88,  89,  92,  93,  94,
    95,  96,  97,  101, 105, 107, 111, 112, 113, 115, 118, 119, 133, 140, 144, 145, 146, 147, 148, 149, 150, 152, 153,
    154, 155, 157, 158, 159, 177, 180, 184, 185, 189, 191, 192, 194, 195, 200, 201, 202, 203, 204, 205, 206, 207, 210,
    212, 213, 225, 226, 227, 228, 229, 230, 231, 232, 233, 234, 240, 241, 242, 243, 244, 245, 246, 250, 255, 552};

} // namespace

Cartridge::Cartridge() { eject(); }

bool Cartridge::knows(int mapper) { return std::ranges::find(kKnown, mapper) != kKnown.end(); }

void Cartridge::insert(Game game) {
  eject();
  game_ = std::move(game);
  mapper_ = game_.mapper;
  submapper_ = game_.submapper;
  inserted_ = true;
  // Famicom Jump II's music hangs before its program has cleared the RAM, unless that isn't all noughts
  ram_.assign(game_.ram + game_.kept_ram, mapper_ == 153 ? 0xFF : 0);
  chr_ram_.assign(game_.chr_ram, 0);
  set_up();
  if (game_.chr.empty() && chr_ram_.empty()) {
    chr_ram_.assign(0x2000, 0); // something has to be there
  }
}

void Cartridge::eject() {
  inserted_ = false;
  game_ = {};
  mapper_ = submapper_ = 0;
  ram_.clear();
  chr_ram_.assign(0x2000, 0);
  kept_.clear();
  watch_ = Watch::None;
  sound_ = Sound::None;
  counts_cycles_ = watches_reads_ = false;
  read_page_.fill(nullptr);
  write_page_.fill(nullptr);
  chr_page_.fill(nothing_.data());
  chr_writable_.fill(false);
  names_page_.fill(names_.data());
  names_writable_.fill(true);
}

// What the board has beside its banks.
void Cartridge::set_up() {
  switch (mapper_) {
  case 4:
  case 12:
  case 37:
  case 44:
  case 45:
  case 47:
  case 48:
  case 49:
  case 52:
  case 64:
  case 74:
  case 115:
  case 118:
  case 119:
  case 158:
  case 189:
  case 191:
  case 192:
  case 194:
  case 195:
  case 205:
  case 245:
  case 250:
    watch_ = Watch::A12;
    break;
  case 9:
  case 10:
    watch_ = Watch::Latches;
    break;
  case 96:
    watch_ = Watch::Names;
    break;
  case 5:
    watch_ = Watch::Mmc5;
    sound_ = Sound::Mmc5;
    break;
  case 19:
    sound_ = submapper_ == 2 ? Sound::None : Sound::N163;
    break;
  case 24:
  case 26:
    sound_ = Sound::Vrc6;
    break;
  case 69:
    sound_ = Sound::Fme7;
    break;
  case kDiskSystem:
    sound_ = Sound::Disk;
    break;
  case 85:
    sound_ = submapper_ == 1 ? Sound::None : Sound::Vrc7;
    break;
  default:
    break;
  }
  constexpr std::array kCounting = {5,  16, 18, 19, kDiskSystem, 21,  23,  24,  25,  26,  64, 65,
                                    67, 69, 73, 85, 105,         153, 157, 158, 159, 552, 82};
  counts_cycles_ = std::ranges::find(kCounting, mapper_) != kCounting.end();
  watches_reads_ = mapper_ == 5 || mapper_ == 234;
  if (mapper_ == 78) { // two boards; an old header told them apart by the bit for four pages
    submapper_ = submapper_ == 0 && game_.four_pages ? 3 : submapper_;
    game_.four_pages = false;
  } else if (mapper_ == 30 && game_.four_pages && !game_.vertical) { // here it means one page, which a register picks
    submapper_ = kOnePage;
    game_.four_pages = false;
  }

  // Sizes that an old header leaves out
  if (!game_.detailed) {
    constexpr std::size_t kK = 0x400;
    switch (mapper_) {
    case 5:
      ram_.assign(64 * kK, 0);
      game_.ram = game_.battery ? 32 * kK : 64 * kK;
      game_.kept_ram = game_.battery ? 32 * kK : 0;
      break;
    case 16:
    case 157:
    case 159:
      ram_.clear(); // the registers are there
      game_.ram = game_.kept_ram = 0;
      break;
    case 119:
      chr_ram_.assign(8 * kK, 0);
      break;
    case 74:
    case 194:
      chr_ram_.assign(2 * kK, 0);
      break;
    case 192:
    case 195:
      chr_ram_.assign(4 * kK, 0);
      break;
    case 191:
      chr_ram_.assign(8 * kK, 0);
      break;
    case 77:
      chr_ram_.assign(8 * kK, 0);
      break;
    default:
      break;
    }
  }
  constexpr std::size_t kSmallRam = 0x80;
  constexpr std::size_t kTaitoRam = 0x1400;
  if (mapper_ == 80 || mapper_ == 207) {
    ram_.clear();
    game_.ram = game_.kept_ram = 0;
    kept_.assign(kSmallRam, 0);
  } else if (mapper_ == 82 || mapper_ == 552) {
    ram_.clear();
    game_.ram = game_.kept_ram = 0;
    kept_.assign(kTaitoRam, 0);
  } else if (mapper_ == 159) {
    kept_.assign(devices::X24c01::kSize, 0);
  } else if (mapper_ == 157 || (mapper_ == 16 && submapper_ != 4)) {
    // One small cartridge for the Datach has an EEPROM of its own besides the adapter's: Battle Rush.
    constexpr std::string_view kBattleRush = "29cc759d5ca214eefc0cc1c6ce0f8b9111e58124";
    second_eeprom_ = mapper_ == 157 && sha1_hex(std::as_bytes(std::span(game_.prg))) == kBattleRush;
    kept_.assign(eeprom_.contents().size() + (second_eeprom_ ? devices::X24c01::kSize : 0), 0);
  } else if (mapper_ == 19 && game_.battery) {
    kept_.assign(devices::N163::kRamSize, 0);
  }
}

void Cartridge::power_on(int host_clock_hz) {
  const auto battery = kept_.empty() ? kept() : std::span<std::uint8_t>{};
  for (std::uint8_t& byte : ram_) {
    if (battery.empty() || &byte < battery.data() || &byte >= battery.data() + battery.size()) {
      byte = 0;
    }
  }
  std::ranges::fill(chr_ram_, std::uint8_t{0});
  names_.fill(0);
  more_names_.fill(0);
  if (!game_.trainer.empty() && ram_.size() >= kRamPage) {
    constexpr std::ptrdiff_t kPlace = 0x1000;
    std::ranges::copy(game_.trainer, ram_.begin() + kPlace);
  }
  reg_.fill(0);
  wide_.fill(0);
  counter_ = {};
  interrupt_ = false;
  cycle_ = 0;
  last_write_ = -2;
  a12_ = false;
  a12_low_since_ = 0;
  ex_ram_.fill(0);
  latches_ = {1, 1};
  mmc5_ = {};
  extra_first_ = devices::ApuPulse(devices::ApuPulse::Kind::NoSweep);
  extra_second_ = devices::ApuPulse(devices::ApuPulse::Kind::NoSweep);
  vrc6_.reset();
  n163_.reset();
  vrc7_.reset();
  eeprom_ = devices::I2cEeprom(256);
  small_eeprom_ = {};
  card_ = {};
  if (mapper_ == kDiskSystem) {
    disk_system_.power_on();
  }
  restore_kept();
  if (sound_ == Sound::Fme7) {
    fme7_.set_variant(devices::Ay3891x::Variant::YM2149);
    fme7_.set_half_clock(true);
    fme7_.init_variable(host_clock_hz, host_clock_hz);
  }

  if (watch_ == Watch::A12 || mapper_ == 206 || mapper_ == 88 || mapper_ == 154 || mapper_ == 95 || mapper_ == 76) {
    constexpr std::array<std::uint8_t, 8> kBanks = {0, 2, 4, 5, 6, 7, 0, 1};
    std::ranges::copy(kBanks, reg_.begin());
    reg_[10] = 0x80;
  }
  switch (mapper_) { // the registers that a board comes on with
  case 1:
  case 155:
    reg_[0] = 0x0C;
    break;
  case 105:
    reg_[0] = 0x0C;
    reg_[1] = 0x10;
    break;
  case 5:
    reg_[0] = 3; // 8K banks, of which the last is the last
    reg_[12] = 0xFF;
    break;
  case 19:
  case 210:
    std::fill_n(reg_.begin(), 12, std::uint8_t{0xFF});
    break;
  case 28:
    reg_[3] = 0xFF;
    break;
  case 31:
    reg_[7] = 0xFF;
    break;
  case 34:
    reg_[2] = 1;
    break;
  case 45:
    reg_[13] = 0x0F;
    break;
  case 48:
    reg_ = {};
    break;
  case 64:
  case 158:
    reg_[18] = 0xFF;
    break;
  case 65:
    reg_[2] = 1;
    reg_[11] = 0xFE;
    break;
  default:
    break;
  }
  map();
}

void Cartridge::reset() {
  switch (mapper_) {
  case 60: // each time the next game
    reg_[0] = (reg_[0] + 1) & 3;
    break;
  case 230:
    reg_[1] ^= 1;
    break;
  case 1:
  case 155:
    reg_[8] = reg_[9] = 0;
    reg_[0] |= 0x0C;
    break;
  case 28:
    reg_[3] = 0xFF;
    break;
  case 233:
    reg_[1] ^= 0x20;
    break;
  case 15:
  case 45:
  case 52:
  case 57:
  case 58:
  case 200:
  case 202:
  case 203:
  case 212:
  case 213:
  case 225:
  case 226:
  case 227:
  case 228:
  case 229:
  case 231:
  case 234:
  case 242:
  case 255:
    std::fill(reg_.begin() + 11, reg_.end(), std::uint8_t{0});
    if (mapper_ == 45) {
      reg_[13] = 0x0F;
    } else if (watch_ != Watch::A12) {
      reg_.fill(0);
      wide_.fill(0);
    }
    break;
  default:
    break;
  }
  map();
}

// ---- banks ----
void Cartridge::map() {
  if (!inserted_) {
    return;
  }
  read_page_.fill(nullptr);
  write_page_.fill(nullptr);
  ram8(-1, 0);
  solder_mirror();
  chr8(0);
  prg32(0);
  // Each family says whether the board was one of its own
  static_cast<void>(map_nintendo() || map_mmc3() || map_konami() || map_makers() || map_latches());
}

void Cartridge::solder_mirror() {
  mirror(game_.four_pages ? Mirror::Four : game_.vertical ? Mirror::Vertical : Mirror::Horizontal);
}

void Cartridge::prg(int size, int slot, int bank) {
  const int whole = static_cast<int>(game_.prg.size());
  const int banks = std::max(whole / size, 1);
  if (bank < 0) {
    bank = std::max(banks + bank, 0);
  }
  const std::int64_t start = static_cast<std::int64_t>(bank) * size;
  constexpr int kFirst = 8;
  for (int page = 0; page < size / kPage; ++page) {
    const auto place = static_cast<std::size_t>((start + static_cast<std::int64_t>(page) * kPage) % whole);
    const auto where = static_cast<std::size_t>(kFirst + slot * (size / kPage) + page);
    read_page_[where] = game_.prg.data() + place;
    write_page_[where] = nullptr;
  }
}

void Cartridge::prg_at(int page, int bank4k) {
  const std::int64_t place = static_cast<std::int64_t>(bank4k) * kPage % static_cast<std::int64_t>(game_.prg.size());
  read_page_[static_cast<std::size_t>(page)] = game_.prg.data() + place;
  write_page_[static_cast<std::size_t>(page)] = nullptr;
}

void Cartridge::ram8(int slot, int bank, bool readable, bool writable) {
  constexpr int kFirst = 8;
  const auto where = static_cast<std::size_t>(kFirst + slot * 2);
  for (std::size_t half = 0; half < 2; ++half) {
    std::uint8_t* page = nullptr;
    if (!ram_.empty()) {
      page = ram_.data() + (static_cast<std::size_t>(bank) * kRamPage + half * kPage) % ram_.size();
      if (ram_.size() < kPage) { // a small one shows several times, which pages can't: see read_special()
        page = nullptr;
      }
    }
    read_page_[where + half] = readable ? page : nullptr;
    write_page_[where + half] = writable ? page : nullptr;
  }
}

void Cartridge::chr(int size, int slot, int bank) {
  const bool rom = !game_.chr.empty();
  std::vector<std::uint8_t>& memory = rom ? game_.chr : chr_ram_;
  const int whole = static_cast<int>(memory.size());
  if (bank < 0) {
    bank = std::max(whole / size + bank, 0);
  }
  for (int page = 0; page < size / kNamesPage; ++page) {
    const auto place = static_cast<std::size_t>(
        (static_cast<std::int64_t>(bank) * size + static_cast<std::int64_t>(page) * kNamesPage) % whole);
    const auto where = static_cast<std::size_t>(slot * (size / kNamesPage) + page);
    chr_page_[where] = memory.data() + place;
    chr_writable_[where] = !rom;
  }
}

void Cartridge::chr_ram1(int slot, int bank) {
  if (chr_ram_.empty()) {
    return;
  }
  chr_page_[static_cast<std::size_t>(slot)] =
      chr_ram_.data() + static_cast<std::size_t>(bank) * kNamesPage % chr_ram_.size();
  chr_writable_[static_cast<std::size_t>(slot)] = true;
}

void Cartridge::names(int page, int which) {
  names_page_[static_cast<std::size_t>(page)] = names_.data() + (which & 1) * kNamesPage;
  names_writable_[static_cast<std::size_t>(page)] = true;
}
void Cartridge::names_rom(int page, int bank) {
  if (game_.chr.empty()) {
    names(page, bank);
    return;
  }
  names_page_[static_cast<std::size_t>(page)] =
      game_.chr.data() + static_cast<std::size_t>(bank) * kNamesPage % game_.chr.size();
  names_writable_[static_cast<std::size_t>(page)] = false;
}

void Cartridge::mirror(Mirror how) {
  if (game_.four_pages && how != Mirror::Four && mapper_ != 218) {
    return; // soldered, whatever a register says
  }
  constexpr std::array<std::array<std::uint8_t, 4>, 4> kPages = {
      {{0, 0, 1, 1}, {0, 1, 0, 1}, {0, 0, 0, 0}, {1, 1, 1, 1}}};
  for (std::size_t page = 0; page < names_page_.size(); ++page) {
    if (how == Mirror::Four) {
      std::array<std::uint8_t, kNamesSize>& memory = page < 2 ? names_ : more_names_;
      names_page_[page] = memory.data() + page % 2 * kNamesPage;
    } else {
      names_page_[page] = names_.data() + kPages[static_cast<std::size_t>(how)][page] * kNamesPage;
    }
    names_writable_[page] = true;
  }
}
void Cartridge::mirror_two(unsigned bits) {
  constexpr std::array<Mirror, 4> kInOrder = {Mirror::Vertical, Mirror::Horizontal, Mirror::Low, Mirror::High};
  mirror(kInOrder[bits & 3]);
}

std::uint8_t Cartridge::conflict(std::uint16_t address, std::uint8_t value) const {
  const std::uint8_t* const page = read_page_[address >> 12];
  return page != nullptr ? value & page[address & 0xFFF] : value;
}

// ---- the processor's side ----
void Cartridge::write(std::uint16_t address, std::uint8_t value) {
  if (!inserted_) {
    return;
  }
  if (std::uint8_t* const page = write_page_[address >> 12]; page != nullptr) {
    page[address & 0xFFF] = value;
  }
  if (mapper_ == kDiskSystem) {
    disk_system_.write(address, value);
    interrupt_ = disk_system_.interrupt();
    constexpr std::uint16_t kControl = 0x4025;
    if (address == kControl) {
      map();
    }
    return;
  }
  static_cast<void>(write_nintendo(address, value) || write_mmc3(address, value) || write_konami(address, value) ||
                    write_makers(address, value) || write_latches(address, value));
}

std::uint8_t Cartridge::read_special(std::uint16_t address, std::uint8_t open) {
  if (mapper_ == 5) {
    return read_mmc5(address, open);
  }
  if (const std::uint8_t* const page = read_page_[address >> 12]; page != nullptr) {
    const std::uint8_t value = page[address & 0xFFF];
    if (mapper_ == 234) {
      read_maxi(address, value);
    }
    return value;
  }
  constexpr unsigned kEepromBit = 0x10;
  switch (mapper_) {
  case kDiskSystem: {
    const std::uint8_t value = disk_system_.read(address, open);
    interrupt_ = disk_system_.interrupt();
    return value;
  }
  case 4:
    if (submapper_ == 1 && address >= 0x7000 && address < 0x8000 && (reg_[8] & 0x20) != 0) { // the MMC6's own 1K
      const unsigned half = (address & 0x200U) != 0 ? 0x80U : 0x20U;
      if ((reg_[10] & 0xA0) == 0) {
        return open;
      }
      return (reg_[10] & half) != 0 && !ram_.empty() ? ram_[(address & 0x3FFU) % ram_.size()] : std::uint8_t{0};
    }
    break;
  case 16:
  case 157:
  case 159:
    if (address >= 0x6000 && address < 0x8000) {
      const bool bit = mapper_ == 159 ? small_eeprom_.data() : eeprom_.data() && small_eeprom_.data();
      unsigned value = (open & ~kEepromBit) | (bit ? kEepromBit : 0U);
      if (mapper_ == 157) {
        constexpr unsigned kReaderBit = 0x08;
        value = (value & ~kReaderBit) | (card_is_light() ? kReaderBit : 0U);
      }
      return static_cast<std::uint8_t>(value);
    }
    break;
  case 19:
    switch (address & 0xF800) {
    case 0x4800:
      return n163_.read_data();
    case 0x5000:
      return static_cast<std::uint8_t>(counter_.count);
    case 0x5800:
      return static_cast<std::uint8_t>(counter_.count >> 8 | (counter_.on ? 0x80 : 0));
    default:
      break;
    }
    break;
  case 80:
  case 207:
    if (address >= 0x7F00 && address < 0x8000 && reg_[8] == 0xA3) {
      return kept_[address & 0x7F];
    }
    break;
  case 82:
  case 552: {
    const unsigned place = address - 0x6000U;
    if (address >= 0x6000 && place < 0x1400) {
      constexpr std::array<std::uint8_t, 3> kKeys = {0xCA, 0x69, 0x84};
      return reg_[9 + place / 0x800] == kKeys[place / 0x800] ? kept_[place] : std::uint8_t{0};
    }
    break;
  }
  case 22:
  case 23:
  case 25:
    if (ram_.empty() && address >= 0x6000 && address < 0x7000) { // one bit, meant for an EEPROM
      return static_cast<std::uint8_t>((open & 0xFE) | (reg_[15] & 1));
    }
    break;
  case 225:
  case 255:
    if (address >= 0x5800 && address < 0x6000) {
      return reg_[address & 3] & 15;
    }
    break;
  default:
    if (address >= 0x6000 && address < 0x8000 && !ram_.empty() && ram_.size() < kPage &&
        write_page_[address >> 12] == nullptr) {
      return ram_[address % ram_.size()];
    }
    break;
  }
  return open;
}

// ---- the picture's side ----
void Cartridge::ppu_write(std::uint16_t address, std::uint8_t value) {
  if (address < 0x2000) {
    const std::size_t page = address >> 10;
    if (chr_writable_[page]) {
      chr_page_[page][address & 0x3FF] = value;
    }
    return;
  }
  const std::size_t page = address >> 10 & 3;
  if (names_writable_[page]) {
    names_page_[page][address & 0x3FF] = value;
  }
}

std::uint8_t Cartridge::ppu_read_special(std::uint16_t address, const PictureState& now) {
  if (watch_ == Watch::Mmc5) {
    return ppu_read_mmc5(address, now);
  }
  // The MMC2 and MMC4 change their banks after two of the tiles, FDh and FEh, have been read. The MMC2 looks at one
  // line only for the first half
  const std::uint8_t value = ppu_peek(address);
  constexpr unsigned kFirst = 0xFD8;
  constexpr unsigned kSecond = 0xFE8;
  if (address < 0x2000) {
    const std::size_t half = address >> 12;
    const unsigned place = address & (mapper_ == 9 && half == 0 ? 0xFFFU : 0xFF8U);
    const std::uint8_t wanted = place == kSecond ? 1 : 0;
    if ((place == kFirst || place == kSecond) && latches_[half] != wanted) {
      latches_[half] = wanted;
      map();
    }
  }
  return value;
}

void Cartridge::watch_names(std::uint16_t address) { // Bandai's drawing board takes a bank from the names' address
  const bool in_names =
      (address & 0x3000) == 0x2000; // when it comes there: the colours' address after it doesn't count
  if (std::exchange(a12_, in_names) != in_names && in_names) {
    const auto bank = static_cast<std::uint8_t>(address >> 8 & 3);
    if (bank != reg_[1]) {
      reg_[1] = bank;
      map();
    }
  }
}

// The MMC3 counts the rises of the address line that tells the two halves of the tiles apart, if it was low before for
// about three of the processor's cycles.
void Cartridge::a12_moves(bool high, std::int64_t dot) {
  a12_ = high;
  if (!high) {
    a12_low_since_ = dot;
    return;
  }
  constexpr std::int64_t kLeast = 9;
  if (dot - a12_low_since_ < kLeast) {
    return;
  }
  if (mapper_ == 64 || mapper_ == 158) {
    if (counter_.mode == 0) {
      clock_rambo();
    }
  } else {
    clock_mmc3();
  }
}

void Cartridge::clock_mmc3() {
  const bool older = mapper_ == 12 || (mapper_ == 4 && submapper_ == 4);
  const std::int32_t before = counter_.count;
  if (counter_.count == 0 || counter_.again) {
    counter_.count = counter_.latch;
  } else {
    --counter_.count;
  }
  if (counter_.count == 0 && counter_.on && (!older || before != 0 || counter_.again)) {
    interrupt_ = true;
  }
  counter_.again = false;
}

void Cartridge::clock_rambo() {
  if (counter_.again) {
    counter_.count = counter_.latch + (counter_.latch != 0 ? 1 : 0);
    counter_.again = false;
  } else if (counter_.count == 0) {
    counter_.count = counter_.latch;
  } else {
    --counter_.count;
  }
  if (counter_.count == 0 && counter_.on) {
    constexpr std::uint8_t kLate = 4; // cycles
    reg_[20] = kLate;
  }
}

// ---- the counters of the processor's cycles ----
void Cartridge::count_cycle() {
  Counter& c = counter_;
  switch (mapper_) {
  case kDiskSystem:
    disk_system_.tick();
    interrupt_ = disk_system_.interrupt();
    break;
  case 5: { // the two voices' envelopes, 240 times a second
    constexpr std::int32_t kIdle = 4;
    if (mmc5_.in_picture && ++c.part >= kIdle) { // no fetch for three cycles: the picture is over
      mmc5_.in_picture = false;
      mmc5_.line = -1;
    }
    constexpr std::int32_t kQuarter = 7457;
    if (++mmc5_.quarter == kQuarter) {
      mmc5_.quarter = 0;
      extra_first_.quarter();
      extra_second_.quarter();
      extra_first_.half();
      extra_second_.half();
    }
    break;
  }
  case 16:
  case 153:
  case 157:
  case 159:
    if (c.on) {
      if (c.count == 0) {
        interrupt_ = true;
      }
      c.count = (c.count - 1) & 0xFFFF;
    }
    break;
  case 18:
    if (c.on) {
      const std::int32_t mask = (c.mode & 8) != 0 ? 0xF : (c.mode & 4) != 0 ? 0xFF : (c.mode & 2) != 0 ? 0xFFF : 0xFFFF;
      if ((c.count & mask) == 0) {
        interrupt_ = true;
      }
      c.count = (c.count & ~mask) | ((c.count - 1) & mask);
    }
    break;
  case 19:
    if (c.on && c.count < 0x7FFF && ++c.count == 0x7FFF) {
      interrupt_ = true;
    }
    break;
  case 21:
  case 23:
  case 24:
  case 25:
  case 26:
  case 85:
    if (!c.on) {
      break;
    }
    if (c.mode == 0) { // a line has 341 dots, three to a cycle
      constexpr std::int32_t kDots = 341;
      c.part -= 3;
      if (c.part > 0) {
        break;
      }
      c.part += kDots;
    }
    if (c.count == 0xFF) {
      c.count = c.latch;
      interrupt_ = true;
    } else {
      ++c.count;
    }
    break;
  case 64:
  case 158:
    if (c.mode != 0 && (cycle_ & 3) == 0) {
      clock_rambo();
    }
    if (reg_[20] != 0 && --reg_[20] == 0) {
      interrupt_ = true;
    }
    break;
  case 65:
    if (c.on && c.count != 0 && --c.count == 0) {
      interrupt_ = true;
      c.on = false;
    }
    break;
  case 67:
    if (c.on) {
      if (c.count == 0) {
        interrupt_ = true;
        c.on = false;
      }
      c.count = (c.count - 1) & 0xFFFF;
    }
    break;
  case 69:
    if (c.on) {
      if (c.count == 0 && c.again) {
        interrupt_ = true;
      }
      c.count = (c.count - 1) & 0xFFFF;
    }
    break;
  case 73:
    if (c.on) {
      const std::int32_t mask = c.mode != 0 ? 0xFF : 0xFFFF;
      if ((c.count & mask) == mask) {
        c.count = (c.count & ~mask) | (c.latch & mask);
        interrupt_ = true;
      } else {
        ++c.count;
      }
    }
    break;
  case 82:
  case 552:
    if ((c.mode & 5) == 1 && c.count != 0) {
      --c.count;
    }
    if (c.count == 0 && (c.mode & 2) != 0) {
      interrupt_ = true;
    }
    break;
  case 105:
    if ((reg_[1] & 0x10) == 0) {
      constexpr std::int32_t kTime = 0x28000000; // about six minutes, by the switches as they came
      if (++c.count == kTime) {
        interrupt_ = true;
      }
    }
    break;
  default:
    break;
  }
}

// ---- sound ----
int Cartridge::tick_sound() {
  // A step of each chip, in the units of the console's own level(), by how loud recordings have them
  switch (sound_) {
  case Sound::Vrc6: {
    constexpr int kStep = 980;
    vrc6_.tick();
    return vrc6_.level() * kStep;
  }
  case Sound::N163: {
    constexpr std::array<int, 6> kEighths = {30, 30, 0, 21, 35, 45}; // by the submapper: the boards differ
    n163_.tick();
    return n163_.level() * kEighths[static_cast<std::size_t>(std::clamp(submapper_, 0, 5))];
  }
  case Sound::Mmc5: {
    constexpr int kStep = 650;
    constexpr int kSample = 150;
    mmc5_.odd = !mmc5_.odd;
    if (mmc5_.odd) {
      extra_first_.tick();
      extra_second_.tick();
    }
    extra_first_.settle();
    extra_second_.settle();
    return static_cast<int>(extra_first_.level() + extra_second_.level()) * kStep + mmc5_.pcm * kSample;
  }
  case Sound::Disk: {
    constexpr int kStep = 18;
    return disk_system_.sound().level() * kStep;
  }
  default:
    return 0;
  }
}

void Cartridge::run_sound(int time, devices::StereoSynth& synth) {
  if (sound_ == Sound::Vrc7) {
    vrc7_.run_to(time, synth);
  } else if (sound_ == Sound::Fme7) {
    fme7_.update(synth, time);
  }
}
void Cartridge::end_sound_frame(int time, devices::StereoSynth& synth) {
  if (sound_ == Sound::Vrc7) {
    vrc7_.end_frame(time, synth);
  } else if (sound_ == Sound::Fme7) {
    fme7_.end_frame(synth, time);
  }
}
void Cartridge::set_sound_volume(int percent) {
  constexpr int kVrc7 = 400;
  vrc7_.set_gain(kVrc7 * percent / 100);
  fme7_.set_volume(percent);
}

// ---- what outlives the power ----
std::span<std::uint8_t> Cartridge::kept() {
  if (!kept_.empty()) {
    return kept_;
  }
  if (game_.kept_ram == 0 || ram_.empty()) {
    return {};
  }
  // The MMC5 has the chip with the battery first, the others last
  const std::size_t size = std::min(game_.kept_ram, ram_.size());
  return std::span(ram_).subspan(mapper_ == 5 ? 0 : ram_.size() - size, size);
}
// The reader's eye sees the card's white edge, the bars, and white again. Nothing comes back from an empty slot. How
// fast a hand draws a card isn't measured: a bar takes 1000 of the processor's cycles, as other emulators have it.
bool Cartridge::card_is_light() const {
  constexpr std::int64_t kBarCycles = 1000;
  constexpr int kEdge = 33;
  const std::int64_t place = (cycle_ - card_start_) / kBarCycles;
  const int width = card_.width();
  return width != 0 && place < width + 2 * kEdge && !card_.dark(static_cast<int>(place) - kEdge);
}

void Cartridge::store_kept() {
  if (mapper_ == 159) {
    std::ranges::copy(small_eeprom_.contents(), kept_.begin());
  } else if (mapper_ == 157 || mapper_ == 16) {
    std::ranges::copy(eeprom_.contents(), kept_.begin());
    if (second_eeprom_) {
      std::ranges::copy(small_eeprom_.contents(), kept_.end() - devices::X24c01::kSize);
    }
  } else if (mapper_ == 19 && !kept_.empty()) {
    std::ranges::copy(n163_.ram(), kept_.begin());
  }
}
void Cartridge::restore_kept() {
  if (kept_.empty()) {
    return;
  }
  if (mapper_ == 159) {
    std::ranges::copy(kept_, small_eeprom_.contents().begin());
  } else if (mapper_ == 157 || mapper_ == 16) {
    const std::span<const std::uint8_t> kept(kept_);
    eeprom_.set_contents(kept.first(eeprom_.contents().size()));
    if (second_eeprom_) {
      std::ranges::copy(kept.last(devices::X24c01::kSize), small_eeprom_.contents().begin());
    }
  } else if (mapper_ == 19) {
    std::ranges::copy(kept_, n163_.ram().begin());
  }
}

void Cartridge::sync_state(emu::StateArchive& archive) {
  archive.section("nes_cartridge", 1, [&] {
    archive.sync_array("ram", std::span(ram_));
    archive.sync_array("chr_ram", std::span(chr_ram_));
    archive.sync_array("kept", std::span(kept_));
    archive.sync_array("names", std::span(names_));
    archive.sync_array("more_names", std::span(more_names_));
    archive.sync_array("reg", std::span(reg_));
    archive.sync_array("wide", std::span(wide_));
    archive.sync_array("ex_ram", std::span(ex_ram_));
    archive.sync_array("latches", std::span(latches_));
    archive.sync("count", counter_.count);
    archive.sync("latch", counter_.latch);
    archive.sync("part", counter_.part);
    archive.sync("counts", counter_.on);
    archive.sync("again", counter_.again);
    archive.sync("mode", counter_.mode);
    archive.sync("interrupt", interrupt_);
    archive.sync("cycle", cycle_);
    archive.sync("last_write", last_write_);
    archive.sync("a12", a12_);
    archive.sync("a12_low_since", a12_low_since_);
    archive.sync("mmc5_line", mmc5_.line);
    archive.sync("mmc5_in_picture", mmc5_.in_picture);
    archive.sync("mmc5_pending", mmc5_.pending);
    archive.sync("mmc5_ex_byte", mmc5_.ex_byte);
    archive.sync("mmc5_pcm", mmc5_.pcm);
    archive.sync("mmc5_pcm_reads", mmc5_.pcm_reads);
    archive.sync("mmc5_quarter", mmc5_.quarter);
    archive.sync("mmc5_odd", mmc5_.odd);
    archive.sync("mmc5_split", mmc5_.split);
    archive.sync("mmc5_split_row", mmc5_.split_row);
    switch (sound_) {
    case Sound::Mmc5:
      extra_first_.sync_state(archive, "extra1");
      extra_second_.sync_state(archive, "extra2");
      break;
    case Sound::Vrc6:
      vrc6_.sync_state(archive);
      break;
    case Sound::Vrc7:
      vrc7_.sync_state(archive);
      break;
    case Sound::Fme7:
      fme7_.sync_state(archive);
      break;
    case Sound::Disk:
      disk_system_.sync_state(archive);
      break;
    case Sound::N163:
    case Sound::None:
      break;
    }
    if (mapper_ == 19) {
      n163_.sync_state(archive);
    } else if (mapper_ == 159) {
      small_eeprom_.sync_state(archive);
    } else if (mapper_ == 157 || mapper_ == 16) {
      eeprom_.sync_state(archive);
      if (mapper_ == 157) {
        small_eeprom_.sync_state(archive);
        card_.sync_state(archive);
        archive.sync("card_start", card_start_);
      }
    }
  });
  if (archive.is_reading()) {
    map();
  }
}

} // namespace vitrine::cores::nes
