// SPDX-License-Identifier: GPL-3.0-or-later AND MIT
// Copyright (c) 2015-2026 Lior Halphon
// Derived from: SameBoy @ ea667ad79a Core/mbc.c, Core/memory.c, Core/timing.c, Core/camera.c
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#include "devices/soc/game_boy/cartridge.h"

#include <algorithm>
#include <bit>
#include <stdexcept>
#include <string_view>

namespace vitrine::devices {

namespace {

constexpr std::size_t kSmallest = 0x8000;
constexpr std::size_t kLogo = 0x104;
constexpr std::size_t kLogoSize = 0x30;
constexpr std::size_t kType = 0x147;
constexpr std::size_t kRamSizeAt = 0x149;
constexpr std::size_t kMultiGame = 0x40000; // where an MBC1 with several games has the second
constexpr std::uint32_t kTicksPerSecond = 8'388'608;
constexpr std::uint8_t kOpen = 0xFF;
constexpr std::size_t kCameraShoot = 0;
constexpr std::size_t kCameraGain = 1;
constexpr std::size_t kCameraExposure = 2; // two bytes, the high one first
constexpr std::size_t kCameraEdge = 4;
constexpr std::size_t kCameraPattern = 6;

constexpr std::uint8_t low8(unsigned value) { return static_cast<std::uint8_t>(value & 0xFF); }
constexpr std::uint16_t low16(unsigned value) { return static_cast<std::uint16_t>(value & 0xFFFF); }
constexpr bool unlocks(std::uint8_t value) { return (value & 0x0F) == 0x0A; }

} // namespace

// ---- in and out ----
void GameBoyCartridge::check(std::span<const std::uint8_t> image) {
  if (image.size() < 0x150 || image.size() > kLargest) {
    throw std::runtime_error("a Game Boy cartridge has 32K to 8M");
  }
}

void GameBoyCartridge::insert(std::span<const std::uint8_t> image) {
  check(image);
  rom_.assign(image.begin(), image.end());
  rom_.resize(std::bit_ceil(std::max(rom_.size(), kSmallest)), kOpen);
  find_board();
  power_on();
}

void GameBoyCartridge::check_mega_duck(std::span<const std::uint8_t> image) {
  constexpr std::size_t kLeast = 0x100;
  constexpr std::size_t kMost = 0x400000; // 256 banks
  if (image.size() < kLeast || image.size() > kMost) {
    throw std::runtime_error("a Mega Duck cartridge has at most 4M");
  }
}

void GameBoyCartridge::insert_mega_duck(std::span<const std::uint8_t> image) {
  check_mega_duck(image);
  remove();
  rom_.assign(image.begin(), image.end());
  rom_.resize(std::bit_ceil(std::max(rom_.size(), kSmallest)), kOpen);
  board_ = Board::MegaDuck;
  power_on();
}

void GameBoyCartridge::remove() { *this = {}; }

void GameBoyCartridge::find_board() {
  const auto same_logo = [this](std::size_t other) {
    const auto logo = rom_.begin() + kLogo;
    return other + kLogo + kLogoSize <= rom_.size() &&
           std::equal(logo, logo + kLogoSize, rom_.begin() + static_cast<std::ptrdiff_t>(other + kLogo));
  };
  constexpr auto kFirstMmm01 = std::uint8_t{0x0B};
  const auto is_mmm01 = [](std::uint8_t type) { return type >= kFirstMmm01 && type <= kFirstMmm01 + 2; };

  // The MMM01 starts in its last 32K, which some images have first.
  std::uint8_t type = rom_[kType];
  std::size_t header = 0;
  if (rom_.size() > kSmallest) {
    const std::size_t last = rom_.size() - kSmallest;
    if (is_mmm01(type)) {
      std::rotate(rom_.begin(), rom_.begin() + static_cast<std::ptrdiff_t>(kSmallest), rom_.end());
      header = last;
    } else if (same_logo(last) && (is_mmm01(rom_[last + kType]) || rom_[last + kType] == 0x11)) {
      type = is_mmm01(rom_[last + kType]) ? rom_[last + kType] : kFirstMmm01;
      header = last;
    }
  }

  bool has_ram = false;
  has_battery_ = has_clock_ = has_motor_ = large_mbc3_ = false;
  const auto put = [&](Board board, bool ram, bool battery) {
    board_ = board;
    has_ram = ram;
    has_battery_ = battery;
  };
  switch (type) {
  case 0x01:
  case 0x02:
  case 0x03:
    put(Board::Mbc1, type != 0x01, type == 0x03);
    break;
  case 0x05:
  case 0x06:
    put(Board::Mbc2, true, type == 0x06);
    break;
  case 0x08:
  case 0x09:
    put(Board::None, true, type == 0x09);
    break;
  case 0x0B:
  case 0x0C:
  case 0x0D:
    put(Board::Mmm01, type != 0x0B, type == 0x0D);
    break;
  case 0x0F:
  case 0x10:
  case 0x11:
  case 0x12:
  case 0x13:
    put(Board::Mbc3, type != 0x0F && type != 0x11, type != 0x11 && type != 0x12);
    has_clock_ = type <= 0x10;
    break;
  case 0x19:
  case 0x1A:
  case 0x1B:
  case 0x1C:
  case 0x1D:
  case 0x1E:
    put(Board::Mbc5, type != 0x19 && type != 0x1C, type == 0x1B || type == 0x1E);
    has_motor_ = type >= 0x1C;
    break;
  case 0x22:
    put(Board::Mbc7, true, true);
    break;
  case 0xFC:
    put(Board::Camera, true, true);
    break;
  case 0xFE:
    put(Board::Huc3, true, true);
    has_clock_ = true;
    break;
  case 0xFF:
    put(Board::Huc1, true, true);
    break;
  default:
    put(Board::None, false, false);
    break;
  }

  if (board_ == Board::None && rom_.size() > kSmallest) { // the header leaves the board out
    const auto names = [this](std::string_view name) {
      const auto end = rom_.begin() + static_cast<std::ptrdiff_t>(kSmallest);
      return std::search(rom_.begin(), end, name.begin(), name.end(), [](std::uint8_t byte, char letter) {
               return byte == static_cast<std::uint8_t>(letter);
             }) != end;
    };
    using namespace std::string_view_literals;
    board_ = names("WISDOM TREE"sv) || names("WISDOM\0TREE"sv) ? Board::WisdomTree : Board::Mbc3;
  }
  if (board_ == Board::Mbc1 && rom_.size() > kMultiGame && same_logo(kMultiGame)) {
    board_ = Board::Mbc1Multi;
  }

  constexpr std::array<std::size_t, 6> kRamSizes = {0, 0x800, 0x2000, 0x8000, 0x20000, 0x10000};
  const std::uint8_t size = rom_[header + kRamSizeAt];
  if (board_ == Board::Mbc2) {
    ram_size_ = 0x200;
  } else if (board_ == Board::Mbc7) {
    ram_size_ = 0x100;
  } else {
    const bool wanted = has_ram || (board_ != Board::None && board_ != Board::WisdomTree);
    ram_size_ = wanted && size < kRamSizes.size() ? kRamSizes[size] : 0;
  }
  large_mbc3_ = board_ == Board::Mbc3 && (rom_.size() > 0x200000 || ram_size_ > 0x8000);
  ram_.assign(ram_size_ + (has_clock_ ? kClockSize : 0), kOpen);
  if (has_clock_) {
    std::fill_n(clock(), kClockSize, std::uint8_t{0});
  }
}

void GameBoyCartridge::power_on() {
  if (!present()) {
    return;
  }
  if (!has_battery_) {
    std::fill_n(ram_.begin(), ram_size_, kOpen);
  }
  bank_ = {};
  mode_ = 0;
  ram_bank_ = 0;
  ram_on_ = false;
  motor_ = false;
  mmm01_ = {};
  mmm01_.ram_mask = 3;
  huc3_ = {};
  mbc7_ = {};
  mbc7_.latch = {0x8000, 0x8000};
  camera_ = {};
  camera_busy_ = 0;
  camera_cycles_ = 0;
  if (board_ == Board::Mbc5 || board_ == Board::Camera) {
    bank_[0] = 1;
  } else if (board_ == Board::MegaDuck) {
    bank_[1] = 1;
  }
  update_banks();
  if (board_ == Board::Mbc7 || board_ == Board::Huc1 || board_ == Board::Huc3) {
    set_rom_banks(0, 1);
  }
}

// ---- banks ----
void GameBoyCartridge::set_rom_banks(unsigned low, unsigned high) {
  const std::size_t mask = rom_.size() - 1;
  low_bank_ = static_cast<std::uint32_t>(low * kBankSize & mask);
  high_bank_ = static_cast<std::uint32_t>(high * kBankSize & mask);
}

void GameBoyCartridge::update_banks() {
  switch (board_) {
  case Board::None:
    set_rom_banks(0, 1);
    break;
  case Board::Mbc1:
  case Board::Mbc1Multi: {
    const unsigned shift = board_ == Board::Mbc1 ? 5 : 4;
    const unsigned low = bank_[0] & 0x1FU;
    const unsigned high = bank_[1] & 3U;
    const unsigned bank = (low & ((1U << shift) - 1)) | high << shift;
    const bool all = (mode_ & 1) != 0;
    set_rom_banks(all ? high << shift : 0, low == 0 ? bank + 1 : bank);
    ram_bank_ = all && shift == 5 ? low8(high) : std::uint8_t{0};
    break;
  }
  case Board::Mbc2:
    set_rom_banks(0, std::max(bank_[0] & 0x0FU, 1U));
    break;
  case Board::Mbc3:
    set_rom_banks(0, std::max(bank_[0] & (large_mbc3_ ? 0xFFU : 0x7FU), 1U));
    break;
  case Board::Mbc5:
  case Board::Camera:
    set_rom_banks(0, bank_[0] | (bank_[1] & 1U) << 8);
    ram_bank_ = bank_[2] & 0x0F;
    break;
  case Board::Mbc7:
  case Board::Huc3:
    set_rom_banks(0, bank_[0] & 0x7FU);
    break;
  case Board::Huc1:
    set_rom_banks(0, bank_[0] & 0x3FU);
    break;
  case Board::WisdomTree:
    set_rom_banks(bank_[0] * 2U, bank_[0] * 2U + 1);
    break;
  case Board::MegaDuck:
    // Duck Adventures chooses bank 0 for its first world, whose maps are in bank 1.
    set_rom_banks(bank_[0] * 2U, std::max(unsigned{bank_[1]}, 1U));
    break;
  case Board::Mmm01: {
    const Mmm01& chip = mmm01_;
    if (!chip.locked) {
      const auto banks = static_cast<unsigned>(rom_.size() / kBankSize);
      set_rom_banks(banks - 2, banks - 1);
      break;
    }
    const unsigned mid = chip.multiplexed ? chip.ram_low : chip.rom_mid;
    const unsigned above = unsigned{chip.rom_high} << 7;
    const unsigned low =
        (chip.rom_low & (unsigned{chip.rom_mask} << 1)) | (chip.multiplexed && chip.as_mbc1 ? 0 : mid << 5) | above;
    const unsigned high = chip.rom_low | mid << 5 | above;
    set_rom_banks(low, high == low ? high + 1 : high);
    ram_bank_ = low8((chip.multiplexed ? chip.rom_mid : chip.ram_low) | unsigned{chip.ram_high} << 2);
    break;
  }
  }
}

void GameBoyCartridge::write_mmm01(std::uint16_t address, std::uint8_t value) {
  Mmm01& chip = mmm01_;
  const unsigned fixed = unsigned{chip.rom_mask} << 1;
  switch (address >> 13) {
  case 0:
    ram_on_ = unlocks(value);
    if (!chip.locked) {
      chip.ram_mask = value >> 4 & 3;
      chip.locked = (value & 0x40) != 0;
    }
    break;
  case 1:
    if (!chip.locked) {
      chip.rom_mid = value >> 5 & 3;
    }
    chip.rom_low = low8((chip.rom_low & fixed) | (value & ~fixed & 0x1F));
    break;
  case 2:
    chip.ram_low = low8((value | ~unsigned{chip.ram_mask}) & 3);
    if (!chip.locked) {
      chip.ram_high = value >> 2 & 3;
      chip.rom_high = value >> 4 & 3;
      chip.no_mode = (value & 0x40) != 0;
    }
    break;
  default:
    if (!chip.no_mode) {
      chip.as_mbc1 = (value & 1) != 0;
    }
    if (!chip.locked) {
      chip.rom_mask = value >> 2 & 0x0F;
      chip.multiplexed = (value & 0x40) != 0;
    }
    break;
  }
}

void GameBoyCartridge::write_board(std::uint16_t address, std::uint8_t value) {
  const unsigned quarter = address >> 13; // of the ROM's 32K
  switch (board_) {
  case Board::None:
    return;
  case Board::MegaDuck: // boards of either kind: 0001h changes the upper 16K, B000h all of it
    if (address == 0x0001) {
      bank_[1] = value;
    }
    break;
  case Board::WisdomTree:
    if (quarter < 2) {
      bank_[0] = low8(address);
    }
    break;
  case Board::Mbc1:
  case Board::Mbc1Multi:
    if (quarter == 0) {
      ram_on_ = unlocks(value);
    } else if (quarter == 3) {
      mode_ = value;
    } else {
      bank_[quarter - 1] = value;
    }
    break;
  case Board::Mbc2:
    if (quarter < 2) {
      if ((address & 0x100) != 0) {
        bank_[0] = value;
      } else {
        ram_on_ = unlocks(value);
      }
    }
    break;
  case Board::Mbc3:
    if (quarter == 0) {
      ram_on_ = unlocks(value);
    } else if (quarter == 1) {
      bank_[0] = value;
    } else if (quarter == 2) {
      ram_bank_ = value & 7;
      mode_ = value & 8; // the clock instead of the RAM
    } else if (has_clock_) {
      std::copy_n(clock(), kMbc3Clock, clock() + kMbc3Clock);
    }
    break;
  case Board::Mbc5:
    if (quarter == 0) {
      ram_on_ = value == 0x0A;
    } else if (quarter == 1) {
      bank_[address >> 12 & 1U] = value;
    } else if (quarter == 2) {
      motor_ = has_motor_ && (value & 8) != 0;
      bank_[2] = has_motor_ ? value & 7 : value;
    }
    break;
  case Board::Camera:
    if (quarter == 0) {
      ram_on_ = unlocks(value);
    } else if (quarter == 1) {
      bank_[0] = value;
    } else if (quarter == 2) {
      bank_[2] = value;
      mode_ = value & 0x10; // the camera's registers instead of the RAM
    }
    break;
  case Board::Mbc7:
    if (quarter == 0) {
      ram_on_ = value == 0x0A;
    } else if (quarter == 1) {
      bank_[0] = value;
    } else if (quarter == 2) {
      mode_ = value;
    }
    break;
  case Board::Huc1:
  case Board::Huc3:
    if (quarter == 0) {
      mode_ = value & 0x0F;
      ram_on_ = mode_ == 0x0A;
    } else if (quarter == 1) {
      bank_[0] = value;
    } else if (quarter == 2) {
      ram_bank_ = value & (board_ == Board::Huc1 ? 0x07 : 0x0F);
    }
    break;
  case Board::Mmm01:
    write_mmm01(address, value);
    break;
  }
  update_banks();
}

// ---- accesses ----
std::size_t GameBoyCartridge::ram_offset(std::uint16_t address) const {
  const unsigned bank = board_ == Board::Mbc3 && !large_mbc3_ ? ram_bank_ & 3U : ram_bank_;
  return ((address & (kRamBankSize - 1)) + bank * kRamBankSize) & (ram_size_ - 1);
}

std::uint8_t GameBoyCartridge::peek(std::uint16_t address) const {
  if (!present()) {
    return kOpen;
  }
  if (address < 0x8000) {
    return rom_[(address & (kBankSize - 1)) + (address < kBankSize ? low_bank_ : high_bank_)];
  }
  return ram_size_ != 0 ? ram_[ram_offset(address)] : kOpen;
}
void GameBoyCartridge::poke(std::uint16_t address, std::uint8_t value) {
  if (address >= 0x8000 && ram_size_ != 0) {
    ram_[ram_offset(address)] = value;
  }
}

std::uint8_t GameBoyCartridge::read(std::uint16_t address, std::uint8_t bus) {
  constexpr std::uint8_t kNoLight = 0xC0;
  constexpr std::uint8_t kInfrared = 0x0E;
  if (address < 0x8000) {
    return peek(address);
  }
  if (!present()) {
    return kOpen;
  }
  switch (board_) {
  case Board::Mbc7:
    return read_tilt(address);
  case Board::Huc3:
    return read_huc3(address, bus);
  case Board::Huc1:
    if (mode_ == kInfrared) {
      return kNoLight;
    }
    break;
  case Board::Camera: {
    if (mode_ != 0) {
      return (address & 0x7F) == kCameraShoot ? camera_[kCameraShoot] : std::uint8_t{0};
    }
    if ((camera_[kCameraShoot] & 1) != 0) {
      return 0;
    }
    constexpr std::uint16_t kImage = 0xA100;
    constexpr std::uint16_t kImageEnd = 0xAF00;
    if (ram_bank_ == 0 && address >= kImage && address < kImageEnd) {
      return camera_image(address - unsigned{kImage});
    }
    break;
  }
  case Board::Mbc3:
    if (ram_on_ && mode_ != 0) {
      constexpr std::array<std::uint8_t, kMbc3Clock> kBits = {0x3F, 0x3F, 0x1F, 0xFF, 0xC1};
      return has_clock_ && ram_bank_ < kMbc3Clock ? ram_[ram_size_ + kMbc3Clock + ram_bank_] & kBits[ram_bank_] : bus;
    }
    if (ram_on_ && has_clock_ && !large_mbc3_ && ram_bank_ > 3) {
      return kOpen;
    }
    [[fallthrough]];
  default:
    if (!ram_on_) {
      return bus;
    }
    break;
  }
  if (ram_size_ == 0) {
    return bus;
  }
  const std::uint8_t value = ram_[ram_offset(address)];
  return board_ == Board::Mbc2 ? value | 0xF0 : value;
}

void GameBoyCartridge::write(std::uint16_t address, std::uint8_t value) {
  constexpr std::uint8_t kInfrared = 0x0E;
  if (!present()) {
    return;
  }
  if (address < 0x8000) {
    write_board(address, value);
    return;
  }
  switch (board_) {
  case Board::MegaDuck:
    if (address == 0xB000) {
      bank_[0] = value;
      bank_[1] = low8(value * 2U + 1);
      update_banks();
    }
    return;
  case Board::Mbc7:
    write_tilt(address, value);
    return;
  case Board::Huc3:
    if (!ram_on_) {
      write_huc3(value);
      return;
    }
    break;
  case Board::Huc1:
    if (mode_ == kInfrared) {
      return;
    }
    break;
  case Board::Camera:
    if (mode_ != 0) {
      write_camera(address, value);
      return;
    }
    if (!ram_on_ || (camera_[kCameraShoot] & 1) != 0) {
      return;
    }
    break;
  default:
    if (!ram_on_) {
      return;
    }
    break;
  }
  if (board_ == Board::Mbc3 && has_clock_) {
    if (mode_ != 0) {
      if (ram_bank_ < kMbc3Clock) {
        clock()[ram_bank_] = value;
        if (ram_bank_ == kSeconds) {
          clock_ticks_ = 0;
        }
      }
      return;
    }
    if (!large_mbc3_ && ram_bank_ > 3) {
      return;
    }
  }
  if (ram_size_ != 0) {
    ram_[ram_offset(address)] = value;
  }
}

// ---- time ----
void GameBoyCartridge::run(unsigned ticks, bool processor_runs) {
  if (has_clock_) {
    if (board_ == Board::Huc3 || (clock()[kDaysHigh] & 0x40) == 0) {
      clock_ticks_ += ticks;
      if (clock_ticks_ >= kTicksPerSecond) {
        clock_ticks_ -= kTicksPerSecond;
        second_passed();
      }
    }
  } else if (board_ == Board::Camera && processor_runs) {
    camera_cycles_ += ticks / 2;
    if (camera_busy_ > 0) {
      camera_busy_ -= static_cast<std::int32_t>(ticks / 2);
      if (camera_busy_ <= 0) {
        camera_busy_ = 0;
        camera_[kCameraShoot] &= 0xFE;
      }
    }
  }
}

unsigned GameBoyCartridge::word_at(std::size_t at) const {
  return ram_[ram_size_ + at] | static_cast<unsigned>(ram_[ram_size_ + at + 1]) << 8;
}
void GameBoyCartridge::set_word(std::size_t at, unsigned value) {
  ram_[ram_size_ + at] = low8(value);
  ram_[ram_size_ + at + 1] = low8(value >> 8);
}

void GameBoyCartridge::second_passed() {
  constexpr unsigned kMinutesPerDay = 24 * 60;
  if (board_ == Board::Huc3) { // it counts minutes, and shows no seconds
    if (++huc3_seconds_ < 60) {
      return;
    }
    huc3_seconds_ = 0;
    const unsigned minute = word_at(kMinuteOfDay) + 1;
    set_word(kMinuteOfDay, minute == kMinutesPerDay ? 0 : minute);
    if (minute == kMinutesPerDay) {
      set_word(kDayCount, word_at(kDayCount) + 1);
    }
    return;
  }
  // Each field goes round at its number of bits, and only the right value moves the next.
  std::uint8_t* now = clock();
  const auto count = [now](std::size_t field, unsigned end, unsigned mask) {
    const unsigned value = (now[field] & mask) + 1;
    now[field] = low8(value == end ? 0 : value & mask);
    return value == end;
  };
  if (!count(kSeconds, 60, 0x3F) || !count(kMinutes, 60, 0x3F) || !count(kHours, 24, 0x1F) ||
      !count(kDays, 0x100, 0xFF)) {
    return;
  }
  if ((now[kDaysHigh] & 1) != 0) {
    now[kDaysHigh] |= 0x80;
  }
  now[kDaysHigh] ^= 1;
}

// ---- HuC3 ----
std::uint8_t GameBoyCartridge::read_huc3(std::uint16_t address, std::uint8_t bus) {
  switch (mode_) {
  case 0x0C:
    return huc3_.flags == 2 ? std::uint8_t{1} : huc3_.value;
  case 0x0E:
    return 0;
  case 0x00:
  case 0x0A:
    return ram_size_ != 0 ? ram_[ram_offset(address)] : bus;
  default:
    return 1; // it is ready
  }
}

// The clock's memory is one of nibbles, read and written with an index that moves on.
void GameBoyCartridge::write_huc3(std::uint8_t value) {
  constexpr std::uint8_t kCommand = 0x0B;
  constexpr unsigned kDays = 3;
  constexpr unsigned kEnd = 7;
  constexpr unsigned kAlarm = 0x58;
  constexpr unsigned kAlarmDays = 0x5B;
  constexpr unsigned kAlarmSwitch = 0x5F;
  if (mode_ != kCommand) {
    return;
  }
  const unsigned nibble = value & 0x0F;
  const unsigned index = huc3_.index;
  const auto put = [this, nibble](std::size_t word, unsigned digit) {
    set_word(word, (word_at(word) & ~(0xFU << digit * 4)) | nibble << digit * 4);
  };
  switch (value >> 4) {
  case 1:
    if (index < kEnd) {
      huc3_.value =
          low8((index < kDays ? word_at(kMinuteOfDay) >> index * 4 : word_at(kDayCount) >> (index - kDays) * 4) & 0x0F);
    }
    ++huc3_.index;
    break;
  case 2:
  case 3:
    if (index < kDays) {
      put(kMinuteOfDay, index);
    } else if (index < kEnd) {
      put(kDayCount, index - kDays);
    } else if (index >= kAlarm && index < kAlarmDays) {
      put(kAlarmMinute, index - kAlarm);
    } else if (index >= kAlarmDays && index < kAlarmSwitch) {
      put(kAlarmDay, index - kAlarmDays);
    } else if (index == kAlarmSwitch) {
      clock()[kAlarmOn] = value & 1;
    }
    if (value >> 4 == 3) {
      ++huc3_.index;
    }
    break;
  case 4:
    huc3_.index = low8((index & 0xF0) | nibble);
    break;
  case 5:
    huc3_.index = low8((index & 0x0F) | nibble << 4);
    break;
  case 6:
    huc3_.flags = low8(nibble);
    break;
  default:
    break;
  }
}

// ---- MBC7: the tilt, and a serial EEPROM of 128 words ----
std::uint8_t GameBoyCartridge::read_tilt(std::uint16_t address) const {
  if (!ram_on_ || mode_ != 0x40 || address >= 0xB000) {
    return kOpen;
  }
  switch (address >> 4 & 0x0F) {
  case 2:
    return low8(mbc7_.latch[0]);
  case 3:
    return low8(mbc7_.latch[0] >> 8U);
  case 4:
    return low8(mbc7_.latch[1]);
  case 5:
    return low8(mbc7_.latch[1] >> 8U);
  case 6:
    return 0;
  case 8:
    return low8((mbc7_.out ? 1U : 0U) | (mbc7_.in ? 2U : 0U) | (mbc7_.clocked ? 0x40U : 0U) |
                (mbc7_.selected ? 0x80U : 0U));
  default:
    return kOpen;
  }
}

void GameBoyCartridge::write_tilt(std::uint16_t address, std::uint8_t value) {
  constexpr int kRest = 0x81D0;
  constexpr int kWholeG = 0x70;
  if (!ram_on_ || mode_ != 0x40 || address >= 0xB000) {
    return;
  }
  switch (address >> 4 & 0x0F) {
  case 0:
    if (value == 0x55) {
      mbc7_.latch = {0x8000, 0x8000};
    }
    break;
  case 1:
    if (value == 0xAA) {
      for (std::size_t axis = 0; axis < tilt_.size(); ++axis) {
        mbc7_.latch[axis] = static_cast<std::uint16_t>(kRest + kWholeG * tilt_[axis] / kLevel);
      }
    }
    break;
  case 8: {
    const bool clock = (value & 0x40) != 0;
    mbc7_.selected = (value & 0x80) != 0;
    mbc7_.in = (value & 2) != 0;
    if (mbc7_.selected && clock && !mbc7_.clocked) {
      clock_eeprom(mbc7_.in);
    }
    mbc7_.clocked = clock;
    break;
  }
  default:
    break;
  }
}

void GameBoyCartridge::clock_eeprom(bool in) {
  constexpr unsigned kStart = 0x400; // a command is a one and ten bits
  constexpr unsigned kOneWord = 0x100;
  constexpr std::uint16_t kSettles = 0x3FFF;
  constexpr std::uint16_t kSettlesLonger = 0xFF;
  Mbc7& chip = mbc7_;
  chip.out = (chip.shift & 0x8000) != 0;
  chip.shift = low16(unsigned{chip.shift} << 1 | 1U);
  if (chip.arguments == 0) {
    chip.command = low16((unsigned{chip.command} << 1 | (in ? 1U : 0U)) & 0x7FF);
    if ((chip.command & kStart) != 0) {
      run_eeprom_command();
    }
    return;
  }
  --chip.arguments;
  chip.out = true;
  const bool one_word = (chip.command & kOneWord) != 0;
  if (in && chip.writable) {
    const std::size_t byte = chip.arguments / 8U;
    const auto bit = static_cast<std::uint8_t>(1U << (chip.arguments & 7U));
    for (std::size_t word = 0; word < ram_size_; word += 2) {
      if (!one_word || word == (chip.command & 0x7FU) * 2) {
        ram_[word + byte] |= bit;
      }
    }
  }
  if (chip.arguments == 0) {
    chip.command = 0;
    chip.shift = one_word ? kSettlesLonger : kSettles;
  }
}

void GameBoyCartridge::run_eeprom_command() {
  constexpr std::uint16_t kSettles = 0x3FFF;
  constexpr std::uint16_t kSettlesLonger = 0xFF;
  Mbc7& chip = mbc7_;
  const std::size_t word = (chip.command & 0x7FU) * 2;
  const unsigned operation = chip.command >> 6U & 0x0F;
  const auto fill = [&](std::size_t from, std::size_t size, std::uint8_t value) {
    if (chip.writable) {
      std::fill_n(ram_.begin() + static_cast<std::ptrdiff_t>(from), size, value);
    }
  };
  bool more = false;
  switch (operation) {
  case 0:
    chip.writable = false;
    break;
  case 1: // every word
    fill(0, ram_size_, 0);
    more = true;
    break;
  case 2:
    fill(0, ram_size_, kOpen);
    chip.shift = kSettlesLonger;
    break;
  case 3:
    chip.writable = true;
    break;
  case 4:
  case 5:
  case 6:
  case 7:
    fill(word, 2, 0);
    more = true;
    break;
  case 8:
  case 9:
  case 10:
  case 11:
    chip.shift = low16(ram_[word] | static_cast<unsigned>(ram_[word + 1]) << 8);
    break;
  default: // erase
    fill(word, 2, kOpen);
    chip.shift = kSettles;
    break;
  }
  if (more) {
    chip.arguments = 16;
  } else {
    chip.command = 0;
  }
}

// ---- the camera ----
void GameBoyCartridge::write_camera(std::uint16_t address, std::uint8_t value) {
  const std::size_t index = address & 0x7FU;
  if (index >= camera_.size()) {
    return;
  }
  if (index == kCameraShoot) {
    const bool busy = (camera_[kCameraShoot] & 1) != 0;
    value &= 7;
    if (busy) {
      value |= 1;
    } else if ((value & 1) != 0) {
      const int exposure = camera_[kCameraExposure] << 8 | camera_[kCameraExposure + 1];
      camera_busy_ = 129'792 + ((camera_[kCameraGain] & 0x80) != 0 ? 0 : 2048) + exposure * 64 +
                     static_cast<int>(camera_cycles_ & 4);
    }
  }
  camera_[index] = value;
}

// What stands before the camera: a ball in the light of a lamp, before a wall that gets darker downwards.
int GameBoyCartridge::camera_light(int x, int y) const {
  constexpr std::array<int, 32> kGains = {// in 1024ths
                                          902,  937,  968,  997,  1024, 1049, 1072, 1093, 1114, 1151, 1185,
                                          1215, 1243, 1269, 1305, 1347, 1385, 1419, 1450, 1478, 1504, 1528,
                                          1551, 1572, 1592, 1611, 1629, 1646, 1663, 1678, 1693, 1707};
  constexpr int kWidth = 128;
  constexpr int kHeight = 112;
  constexpr int kRadius = 34;
  x = std::clamp(x, 0, kWidth - 1);
  y = std::clamp(y, 0, kHeight - 1);
  int light = 200 - y;
  const int right = x - kWidth / 2;
  const int down = y - kHeight / 2;
  if (right * right + down * down <= kRadius * kRadius) {
    const int from_lamp = (right + 12) * (right + 12) + (down + 14) * (down + 14);
    light = std::max(230 - from_lamp / 11, 24);
  }
  const int exposure = camera_[kCameraExposure] << 8 | camera_[kCameraExposure + 1];
  return light * kGains[camera_[kCameraGain] & 0x1FU] / 1024 * exposure / 0x1000;
}

// The chip compares each pixel with three levels of its own, for a pattern of four by four.
std::uint8_t GameBoyCartridge::camera_image(unsigned address) const {
  constexpr std::array<int, 8> kEdges = {2, 3, 4, 5, 8, 12, 16, 20}; // in quarters
  const auto row = static_cast<int>((address >> 1 & 7) + address / 0x100 * 8);
  const auto column = static_cast<int>(address / 0x10 % 0x10 * 8);
  unsigned out = 0;
  for (int x = column; x < column + 8; ++x) {
    int light = camera_light(x, row);
    if ((camera_[kCameraGain] & 0xE0) == 0xE0) {
      const int around =
          camera_light(x - 1, row) + camera_light(x + 1, row) + camera_light(x, row - 1) + camera_light(x, row + 1);
      light += (light * 4 - around) * kEdges[camera_[kCameraEdge] >> 4U & 7] / 4;
    }
    const std::size_t pattern = kCameraPattern + static_cast<std::size_t>((x & 3) + (row & 3) * 4) * 3;
    unsigned grey = 0;
    for (std::size_t level = 0; level < 3; ++level) {
      if (light < camera_[pattern + level]) {
        grey = static_cast<unsigned>(3 - level);
        break;
      }
    }
    out = out << 1 | (grey >> (address & 1) & 1);
  }
  return low8(out);
}

// ---- state ----
void GameBoyCartridge::sync_state(emu::StateArchive& archive) {
  archive.section("game_boy_cartridge", 1, [&] {
    archive.sync_array("ram", std::span(ram_));
    archive.sync("low_bank", low_bank_);
    archive.sync("high_bank", high_bank_);
    archive.sync("ram_bank", ram_bank_);
    archive.sync("ram_on", ram_on_);
    archive.sync_array("bank", std::span(bank_));
    archive.sync("mode", mode_);
    archive.sync("motor", motor_);
    archive.sync("clock_ticks", clock_ticks_);
    archive.sync("mmm01_rom_low", mmm01_.rom_low);
    archive.sync("mmm01_rom_mid", mmm01_.rom_mid);
    archive.sync("mmm01_rom_high", mmm01_.rom_high);
    archive.sync("mmm01_rom_mask", mmm01_.rom_mask);
    archive.sync("mmm01_ram_low", mmm01_.ram_low);
    archive.sync("mmm01_ram_high", mmm01_.ram_high);
    archive.sync("mmm01_ram_mask", mmm01_.ram_mask);
    archive.sync("mmm01_as_mbc1", mmm01_.as_mbc1);
    archive.sync("mmm01_no_mode", mmm01_.no_mode);
    archive.sync("mmm01_multiplexed", mmm01_.multiplexed);
    archive.sync("mmm01_locked", mmm01_.locked);
    archive.sync("huc3_index", huc3_.index);
    archive.sync("huc3_flags", huc3_.flags);
    archive.sync("huc3_value", huc3_.value);
    archive.sync("huc3_seconds", huc3_seconds_);
    archive.sync_array("tilt_latch", std::span(mbc7_.latch));
    archive.sync("eeprom_command", mbc7_.command);
    archive.sync("eeprom_shift", mbc7_.shift);
    archive.sync("eeprom_arguments", mbc7_.arguments);
    archive.sync("eeprom_out", mbc7_.out);
    archive.sync("eeprom_in", mbc7_.in);
    archive.sync("eeprom_clocked", mbc7_.clocked);
    archive.sync("eeprom_selected", mbc7_.selected);
    archive.sync("eeprom_writable", mbc7_.writable);
    archive.sync_array("camera", std::span(camera_));
    archive.sync("camera_busy", camera_busy_);
    archive.sync("camera_cycles", camera_cycles_);
    archive.sync_array("tilt", std::span(tilt_));
  });
  if (archive.is_reading() && present()) {
    low_bank_ &= static_cast<std::uint32_t>(rom_.size() - 1) & ~std::uint32_t{kBankSize - 1};
    high_bank_ &= static_cast<std::uint32_t>(rom_.size() - 1) & ~std::uint32_t{kBankSize - 1};
  }
}

} // namespace vitrine::devices
