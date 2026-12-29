// SPDX-License-Identifier: GPL-3.0-or-later AND MIT
// Copyright (c) 2015-2026 Lior Halphon
// Derived from: SameBoy @ ea667ad79a Core/memory.c
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

// The chip's memory map, its registers and the two transfers: into the OAM, and the Color's into the video memory.

#include "devices/soc/game_boy/game_boy_chip.h"
#include "devices/soc/game_boy/mega_duck.h"
#include "devices/soc/game_boy/registers.h"

namespace vitrine::devices {

using namespace gb;

namespace {

constexpr std::uint8_t kFloating = 0xFF;

// The buses that a transfer can keep the processor from. On the Color the RAM has one of its own.
enum class Bus : std::uint8_t { Cartridge, Ram, Video };

constexpr Bus bus_of(std::uint16_t address, bool color) {
  if (address >= 0x8000 && address < 0xA000) {
    return Bus::Video;
  }
  return address >= 0xC000 && color ? Bus::Ram : Bus::Cartridge;
}

} // namespace

// ---- where the bytes are ----
std::uint8_t* GameBoyChip::video_byte(std::uint16_t address) {
  return &vram_[(address & 0x1FFFU) + (vram_bank_ ? 0x2000U : 0U)];
}
std::uint8_t* GameBoyChip::ram_byte(std::uint16_t address) {
  const unsigned bank = (address & 0x1000) != 0 ? ram_bank_ : 0U;
  return &ram_[(address & 0x0FFFU) + bank * 0x1000U];
}

std::uint8_t GameBoyChip::peek(std::uint16_t address) const {
  if (address < 0x8000 || (address >= 0xA000 && address < 0xC000)) {
    if (!boot_done_ && (address < 0x100 || (is_color() && address >= 0x200 && address < 0x900))) {
      return boot_rom_[address];
    }
    return cartridge_->peek(address);
  }
  if (address < 0xA000) {
    return vram_[(address & 0x1FFFU) + (vram_bank_ ? 0x2000U : 0U)];
  }
  if (address < 0xFE00) {
    return ram_[(address & 0x0FFFU) + ((address & 0x1000) != 0 ? ram_bank_ : 0U) * 0x1000U];
  }
  if (address < 0xFF00) {
    return address < 0xFEA0 ? oam_[address & 0xFF] : std::uint8_t{0};
  }
  if (address == 0xFFFF) {
    return interrupt_enable_;
  }
  if (address >= 0xFF80) {
    return hram_[address & 0x7F];
  }
  if (address == 0xFF00 + kDivider) {
    return low8(divider_ >> 8U);
  }
  const std::uint16_t there = register_address(address);
  const std::uint8_t value = io_[there & 0x7F];
  return there != address ? from_nintendo(low8(there), value) : value;
}

void GameBoyChip::poke(std::uint16_t address, std::uint8_t value) {
  if (address >= 0x8000 && address < 0xA000) {
    *video_byte(address) = value;
  } else if (address >= 0xA000 && address < 0xC000) {
    cartridge_->poke(address, value);
  } else if (address >= 0xC000 && address < 0xFE00) {
    *ram_byte(address) = value;
  } else if (address >= 0xFE00 && address < 0xFEA0) {
    oam_[address & 0xFF] = value;
  } else if (address >= 0xFF80 && address != 0xFFFF) {
    hram_[address & 0x7F] = value;
  }
}

// ---- the processor's accesses ----
bool GameBoyChip::dma_uses(std::uint16_t address) const {
  if (!dma_active() || address >= 0xFE00 || video_dma_running_ || dma_to_ == 0xFF || dma_to_ == 0 ||
      dma_from_ == address || (dma_from_ >= 0xE000 && (dma_from_ & ~0x2000) == address)) {
    return false;
  }
  if (is_color()) {
    if (address >= 0xC000) {
      return bus_of(dma_from_, true) != Bus::Video;
    }
    if (dma_from_ >= 0xE000) {
      return bus_of(address, true) != Bus::Video;
    }
  }
  return bus_of(address, is_color()) == bus_of(dma_from_, is_color());
}

// What goes over the cartridge's lines stays on them for a moment.
void GameBoyChip::hold_bus(std::uint16_t address, std::uint8_t value) {
  constexpr std::uint8_t kHeld = 12;
  if (address < 0xFF00 && bus_of(address, is_color()) == Bus::Cartridge) {
    cartridge_bus_ = value;
    bus_held_ = kHeld;
  }
}

// While a transfer has the bus, the processor's access goes where the transfer's did.
std::uint8_t GameBoyChip::read(std::uint16_t address) {
  if (dma_uses(address)) {
    if (is_color() && bus_of(address, true) == Bus::Cartridge && dma_from_ >= 0xE000) {
      return kFloating;
    }
    if (is_color() && address >= 0xC000 && (bus_of(dma_from_, true) != Bus::Ram || dma_from_ >= 0xE000)) {
      address = low16(((dma_from_ - 1U) & 0x1000) | (address & 0xFFFU) | 0xC000);
    } else {
      address = low16(dma_from_ - 1U);
    }
  }
  const std::uint8_t value = read_mapped(address);
  hold_bus(address, value);
  return value;
}

void GameBoyChip::write(std::uint16_t address, std::uint8_t value) {
  hold_bus(address, value);
  if (dma_uses(address)) {
    if (is_color() && bus_of(address, true) == Bus::Cartridge && dma_from_ >= 0xE000) {
      return;
    }
    if (is_color() && address >= 0xC000 && (dma_from_ < 0xC000 || dma_from_ >= 0xE000)) {
      write_mapped(low16(((dma_from_ - 1U) & 0x1000) | (address & 0xFFFU) | 0xC000), value);
      return;
    }
    address = low16(dma_from_ - 1U);
    std::uint8_t& moved = oam_[(dma_to_ - 1U) % oam_.size()];
    if (is_color()) {
      if (address >= 0xA000) {
        return;
      }
      moved = 0;
    } else if (address >= 0xA000) {
      moved &= value;
      return;
    }
  }
  write_mapped(address, value);
}

std::uint8_t GameBoyChip::read_mapped(std::uint16_t address) {
  if (address < 0x8000) {
    if (!boot_done_ && (address < 0x100 || (is_color() && address >= 0x200 && address < 0x900))) {
      return boot_rom_[address];
    }
    return cartridge_->read(address, cartridge_bus_);
  }
  if (address < 0xA000) {
    return read_video(address);
  }
  if (address < 0xC000) {
    return cartridge_->read(address, cartridge_bus_);
  }
  if (address < 0xFE00) {
    return *ram_byte(address);
  }
  if (address < 0xFF00) {
    return read_oam_area(address);
  }
  if (address < 0xFF80) {
    return read_register(low8(address));
  }
  return address == 0xFFFF ? interrupt_enable_ : hram_[address & 0x7F];
}

void GameBoyChip::write_mapped(std::uint16_t address, std::uint8_t value) {
  if (address < 0x8000 || (address >= 0xA000 && address < 0xC000)) {
    cartridge_->write(address, value);
  } else if (address < 0xA000) {
    if (!vram_write_blocked_) {
      *video_byte(address) = value;
    }
  } else if (address < 0xFE00) {
    *ram_byte(address) = value;
  } else if (address < 0xFF00) {
    write_oam_area(address, value);
  } else if (address < 0xFF80) {
    write_register(low8(address), value);
  } else if (address == 0xFFFF) {
    interrupt_enable_ = value;
  } else {
    hram_[address & 0x7F] = value;
  }
}

// In the period after the picture's last tile its address is still on the lines.
std::uint8_t GameBoyChip::read_video(std::uint16_t address) {
  constexpr std::uint8_t kLastTile = 22;
  constexpr unsigned kHighArea = 0x1000;
  if (dma_active() && (dma_to_ & 0xE0) == 0x80) {
    return cpu_video_bus_ = *video_byte(address);
  }
  if (vram_read_blocked_ && !in_dma_read_) {
    return kFloating;
  }
  if (video_state_ == kLastTile) {
    if (!is_color()) {
      if ((address & kHighArea) != 0 && (tile_address_ & kHighArea) == 0) {
        address = low16(address & ~kHighArea);
      }
    } else if (!double_speed_) {
      if ((address & kHighArea) != 0) {
        address = tile_index_address_;
      } else if ((tile_address_ & kHighArea) != 0) {
        const std::uint8_t before = cpu_video_bus_;
        cpu_video_bus_ = *video_byte(address);
        return before;
      } else {
        address = tile_address_;
      }
    }
  }
  return cpu_video_bus_ = *video_byte(address);
}

std::uint8_t GameBoyChip::read_oam_area(std::uint16_t address) {
  if (oam_write_blocked_ && !is_color()) {
    spoil_oam_read(address);
    return kFloating;
  }
  if (dma_active() && (dma_to_ != 0 || dma_restarting_)) {
    return kFloating;
  }
  if (oam_read_blocked_) {
    if (!is_color()) {
      spoil_blocked_read(address);
    }
    return kFloating;
  }
  const std::uint8_t at = low8(address);
  if (at < oam_.size()) {
    return oam_[at];
  }
  return is_color() ? low8((at & 0xF0U) | at >> 4U) : std::uint8_t{0};
}

void GameBoyChip::write_oam_area(std::uint16_t address, std::uint8_t value) {
  const std::uint8_t at = low8(address);
  if (oam_write_blocked_) {
    spoil_oam(address);
    return;
  }
  if (dma_active()) {
    return;
  }
  if (is_color()) {
    if (at < oam_.size()) {
      oam_[at] = value;
    }
    return;
  }
  // The row that the picture reads at the time mixes with the one written.
  const auto mixed = [](unsigned a, unsigned b, unsigned c) { return low8(((a ^ c) & (b ^ c)) ^ c); };
  const std::size_t row = at & 0xF8U;
  if (at >= oam_.size()) {
    if (oam_row_ == 0) {
      oam_[at & 7U] = value;
    }
    return;
  }
  if (oam_row_ == 0xA0) {
    for (std::size_t index = 0; index < 8; ++index) {
      std::uint8_t& byte = oam_[row + index];
      byte = (index & 6) != (at & 6U) ? oam_[0x98 + index] : mixed(byte, oam_[0x9C], oam_[0x98 + index]);
    }
  }
  oam_[at] = value;
  if (oam_row_ == 0) {
    oam_[0] = mixed(oam_[0], oam_[row], oam_[at & 0xFEU]);
    oam_[1] = mixed(oam_[1], oam_[row + 1], oam_[at | 1U]);
    for (std::size_t index = 2; index < 8; ++index) {
      oam_[index] = oam_[row + index];
    }
  }
}

// ---- registers ----
std::uint8_t GameBoyChip::read_register(std::uint8_t index) {
  const std::uint8_t value = io_[index];
  switch (index) {
  case kButtons:
    polled_ = true;
    return button_delay_ != 0 ? low8((value & ~0x30U) | (button_select_ & 0x30U)) : value;
  case kDivider:
    return low8(divider_ >> 8U);
  case kTimer:
    return timer_reload_ == TimerReload::Reloading ? std::uint8_t{0} : value;
  case kTimerControl:
    return value | 0xF8;
  case kRequests:
    return value | 0xE0;
  case kStat:
    return value | 0x80;
  case kLinkData:
  case kLinkControl:
  case kTimerReload:
  case kLcdc:
  case kScy:
  case kScx:
  case kLy:
  case kLyc:
  case kDma:
  case kBgp:
  case kObp0:
  case kObp1:
  case kWy:
  case kWx:
    return value;
  default:
    break;
  }
  if (index >= kNr10 && index <= kWaveRamEnd) {
    return read_sound(index);
  }
  if (!is_color()) {
    return index == kBootOff ? low8(0xFEU | (boot_done_ ? 1U : 0U)) : kFloating;
  }
  switch (index) {
  case kBootOff:
    return low8(0xFEU | (boot_done_ ? 1U : 0U));
  case kVideoBank:
    return low8(0xFEU | (vram_bank_ ? 1U : 0U));
  case kBgPaletteIndex:
  case kObjPaletteIndex:
    return value | 0x40;
  case kBgPaletteData:
  case kObjPaletteData:
    if ((!color_mode_ && boot_done_) || palettes_blocked_) {
      return kFloating;
    }
    return (index == kBgPaletteData ? background_palettes_ : object_palettes_)[io_[index - 1U] & 0x3FU];
  case kObjPriority:
    return value | 0xFE;
  case kPcm12:
  case kPcm34: {
    run_sound(true);
    const std::size_t first = index == kPcm12 ? kSquare1 : kWave;
    return low8((sound_.active[first] ? sound_.samples[first] : 0U) |
                (sound_.active[first + 1] ? static_cast<unsigned>(sound_.samples[first + 1]) << 4 : 0U));
  }
  case kSpare72:
  case kSpare73:
    return value;
  case kSpare75:
    return value | 0x8F;
  default:
    break;
  }
  if (!color_mode_) {
    return kFloating;
  }
  switch (index) {
  case kSpeed:
    return low8((value & 1U) | (double_speed_ ? 0xFEU : 0x7EU));
  case kHdma5:
    return low8((video_dma_on_ || video_dma_by_line_ ? 0U : 0x80U) | ((video_dma_blocks_ - 1U) & 0x7F));
  case kInfrared:
    return low8((value & 0xC1U) | 0x2E); // it sees no light
  case kRamBank:
  case kSpare74:
    return value;
  default:
    return kFloating;
  }
}

void GameBoyChip::write_register(std::uint8_t index, std::uint8_t value) {
  if (index >= kNr10 && index <= kWaveRamEnd) {
    write_sound(index, value);
    return;
  }
  switch (index) {
  case kButtons:
    write_buttons(value);
    break;
  case kLinkControl:
    write_link_control(value);
    break;
  case kDivider:
    writing_divider_ = true;
    set_divider(0);
    writing_divider_ = false;
    divider_state_ = 0;
    divider_cycles_ = 0;
    break;
  case kTimer:
    if (timer_reload_ != TimerReload::Reloaded) {
      io_[kTimer] = value;
    }
    break;
  case kTimerReload:
    io_[kTimerReload] = value;
    if (timer_reload_ != TimerReload::Running) {
      io_[kTimer] = value;
    }
    break;
  case kTimerControl:
    change_timer_control(value);
    break;
  case kLcdc:
    write_lcdc(value);
    break;
  case kStat:
    io_[kStat] = low8((io_[kStat] & 7U) | (value & ~7U) | 0x80);
    if (double_speed_ && video_state_ == 8 && search_ == 0 && video_ticks_ == 0 && (value & 0x20) != 0) {
      interrupt_mode_ = 2;
      update_stat();
      interrupt_mode_ = 0xFF;
    } else {
      update_stat();
    }
    break;
  case kLyc:
    write_lyc(value);
    break;
  case kWx:
    io_[kWx] = value;
    update_window_fault();
    break;
  case kWy:
    io_[kWy] = value;
    window_check_due_ = true;
    break;
  case kDma:
    dma_restarting_ = dma_to_ != kDmaIdle && dma_to_ != 0xA0;
    dma_cycles_ = 0;
    dma_part_ = 2;
    dma_to_ = 0xFF;
    dma_from_ = static_cast<std::uint16_t>(value << 8);
    io_[kDma] = value;
    update_stat();
    break;
  case kBootOff:
    boot_done_ = boot_done_ || (value & 1) != 0;
    break;
  case kLinkData:
  case kRequests:
  case kScx:
  case kScy:
  case kBgp:
  case kObp0:
  case kObp1:
    io_[index] = value;
    break;
  default:
    if (is_color()) {
      write_palette(index, value);
    }
    break;
  }
}

void GameBoyChip::write_lcdc(std::uint8_t value) {
  const bool was_on = lcdc(kPanelOn);
  if ((value & kPanelOn) != 0 && !was_on) {
    if (since_picture_ > (kLines - unsigned{kHeight}) * kLineCycles) {
      end_picture(false);
    }
    video_ticks_ = 0;
    video_state_ = 0;
    speed_alignment_ = 0;
    line_cycles_ = 0;
    panel_just_on_ = true;
  } else if ((value & kPanelOn) == 0 && was_on) {
    speed_alignment_ = 0;
    turn_panel_off();
  }
  if (!is_color() && lcdc(kObjOn) && (value & kObjOn) == 0 && object_fetching_) {
    line_cycles_ = static_cast<std::uint16_t>(line_cycles_ + video_ticks_ / 2);
    video_ticks_ = 0;
    object_aborted_ = true;
  }
  io_[kLcdc] = value;
  window_check_due_ = true;
}

// LYC is compared in the middle of the changes of LY; the picture's states are those round the last lines.
void GameBoyChip::write_lyc(std::uint8_t value) {
  constexpr int kLastLine = 153;
  if (!is_color()) {
    io_[kLyc] = value;
    update_stat();
    return;
  }
  if (video_state_ == 29) {
    compared_line_ = kLastLine;
    update_stat();
    compared_line_ = 0;
  }
  io_[kLyc] = value;
  if (video_state_ == 14) {
    compared_line_ = kLastLine;
    update_stat();
    compared_line_ = kNoLine;
  } else if (video_state_ != 35 && video_state_ != 26 && video_state_ != 15 && video_state_ != 16) {
    update_stat();
  }
}

// The Color's registers.
void GameBoyChip::write_palette(std::uint8_t index, std::uint8_t value) {
  switch (index) {
  case kBgPaletteIndex:
  case kObjPaletteIndex:
  case kSpare72:
  case kSpare73:
  case kSpare74:
  case kSpare75:
  case kInfrared:
    io_[index] = value;
    break;
  case kBgPaletteData:
  case kObjPaletteData: {
    if (!color_mode_ && boot_done_) {
      break;
    }
    std::uint8_t& at = io_[index - 1U];
    if (!palettes_blocked_) {
      (index == kBgPaletteData ? background_palettes_ : object_palettes_)[at & 0x3FU] = value;
    }
    if ((at & 0x80) != 0) {
      at = low8((at + 1U) | 0x80);
    }
    break;
  }
  case kObjPriority:
    if (!boot_done_) {
      io_[index] = value;
      objects_by_index_ = (value & 1) == 0;
    } else if (color_mode_) {
      io_[index] = value;
    }
    break;
  case kColorMode:
    if (!boot_done_) {
      color_mode_ = (value & 0x0C) == 0;
      io_[index] = value;
    }
    break;
  case kRamBank:
    if (color_mode_ || !boot_done_) {
      ram_bank_ = (value & 7) != 0 ? low8(value & 7U) : std::uint8_t{1};
      io_[index] = value | 0xF8;
    }
    break;
  default:
    if (color_mode_) {
      write_transfer(index, value);
    }
    break;
  }
}

void GameBoyChip::write_transfer(std::uint8_t index, std::uint8_t value) {
  const auto high = [value](std::uint16_t& address) { address = low16((address & 0xF0U) | (unsigned{value} << 8)); };
  const auto low = [value](std::uint16_t& address) { address = low16((address & 0xFF00U) | (value & 0xF0U)); };
  switch (index) {
  case kSpeed:
    io_[index] = value;
    break;
  case kVideoBank:
    vram_bank_ = (value & 1) != 0;
    break;
  case kHdma1:
    high(video_dma_from_);
    if (video_dma_from_ >= 0xE000) {
      video_dma_from_ |= 0xF000;
    }
    break;
  case kHdma2:
    low(video_dma_from_);
    break;
  case kHdma3:
    high(video_dma_to_);
    break;
  case kHdma4:
    low(video_dma_to_);
    break;
  case kHdma5:
    video_dma_blocks_ = low8((value & 0x7FU) + 1);
    if ((value & 0x80) == 0 && video_dma_by_line_) {
      video_dma_by_line_ = false; // which stops it
      break;
    }
    video_dma_on_ = (value & 0x80) == 0;
    video_dma_by_line_ = !video_dma_on_;
    if (video_dma_by_line_ && (io_[kStat] & 3) == 0 && video_state_ != 7) {
      video_dma_on_ = true;
    }
    break;
  default:
    break;
  }
}

// ---- transfers ----
void GameBoyChip::run_dma() {
  constexpr std::uint8_t kSearching = 8;
  if (!dma_active() || halted_ || stopped_) {
    return;
  }
  int cycles = dma_cycles_ + dma_part_;
  in_dma_read_ = true;
  while (cycles >= 4) {
    cycles -= 4;
    if (dma_to_ >= oam_.size()) { // it warms up and winds down
      ++dma_to_;
      if (video_state_ == kSearching) {
        io_[kStat] |= 2;
        update_stat();
      }
      break;
    }
    if (video_dma_running_ && (video_dma_blocks_ > 1 || (video_dma_to_ & 0xF) != 0xF)) {
      ++dma_to_;
    } else {
      std::uint8_t value = kFloating;
      if (dma_from_ < 0xE000) {
        value = read(dma_from_);
      } else if (!is_color()) {
        value = read(low16(dma_from_ & ~0x2000U));
      }
      oam_[dma_to_++] = value;
    }
    ++dma_from_;
    dma_conflict_ = false;
  }
  in_dma_read_ = false;
  dma_part_ = static_cast<std::int8_t>(cycles);
  dma_cycles_ = 0;
}

// Two bytes a microsecond, whatever the processor's speed. While the picture reads its memory, the two addresses mix.
void GameBoyChip::run_video_dma() {
  constexpr std::uint32_t kNoConflict = 0xFFFF;
  const unsigned cycles = double_speed_ ? 4 : 2;
  const unsigned bank = vram_bank_ ? 0x2000 : 0;
  const auto put = [&](unsigned address, std::uint8_t value) {
    vram_[bank + address] = value;
    if (vram_write_blocked_) {
      vram_[(bank ^ 0x2000) + address] = value;
    }
  };
  video_dma_conflict_ = kNoConflict;
  video_dma_running_ = true;
  advance(cycles);
  while (video_dma_on_) {
    std::uint8_t value = cartridge_bus_;
    video_dma_conflict_ = kNoConflict;
    if (video_dma_from_ < 0x8000 || (video_dma_from_ >= 0xA000 && video_dma_from_ < 0xE000)) {
      value = read(video_dma_from_);
    }
    if (dma_active() && (dma_part_ == 2 || double_speed_) && (video_dma_from_ & 0xFF) < 0xA0) {
      oam_[video_dma_from_ & 0xFF] = value;
    }
    ++video_dma_from_;
    advance(cycles);
    const unsigned to = video_dma_to_ & 0x1FFF;
    put(video_dma_conflict_ == kNoConflict ? to : to & video_dma_conflict_, value);
    ++video_dma_to_;
    if ((video_dma_to_ & 0xF) == 0) {
      if (--video_dma_blocks_ == 0 || video_dma_to_ == 0) {
        video_dma_on_ = video_dma_by_line_ = false;
      } else if (video_dma_by_line_) {
        video_dma_on_ = false;
      }
    }
  }
  video_dma_running_ = false;
  if (!double_speed_) {
    advance(2);
  }
}

} // namespace vitrine::devices
