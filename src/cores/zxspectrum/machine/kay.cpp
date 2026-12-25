// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/zxspectrum/machine/kay.h"

#include <algorithm>
#include <array>

namespace vitrine::cores::zx {
namespace {

// Port &7FFD, and what &1FFD adds to it
constexpr std::uint8_t kPage = 0x07;
constexpr std::uint8_t kShadowScreen = 0x08;
constexpr std::uint8_t kRom48 = 0x10;
constexpr std::uint8_t kLock = 0x20; // of &7FFD alone
constexpr std::uint8_t kPageBit5 = 0x80;
constexpr std::uint8_t kUpperRoms = 0x08;
constexpr std::uint8_t kPageBit3 = 0x10;
constexpr std::uint8_t kPageBit4 = 0x80;

// The decoder looks at A15, A14, A1 and A0.
constexpr std::uint16_t kPortMask = 0xC003;
constexpr std::uint16_t kPort7ffd = 0x4001;
constexpr std::uint16_t kPort1ffd = 0x0001;

constexpr std::size_t kRomPage = 0x4000;
// The ROM's four pages by what the board shows them for: its two BASICs, and above them the menu and TR-DOS.
enum Role : std::size_t { kEditor, kBasic48, kMenu, kTrDos };

Role role_of(std::span<const std::uint8_t> page, std::size_t place) {
  constexpr std::array<std::uint8_t, 4> kEditorStart{0xF3, 0x01, 0x2B, 0x69};
  constexpr std::array<std::uint8_t, 4> kBasicStart{0xF3, 0xAF, 0x11, 0xFF};
  constexpr std::array<std::uint8_t, 4> kTrDosStart{0xF3, 0x11, 0xFF, 0xFF};
  const auto begins = [&](const auto& with) { return std::equal(with.begin(), with.end(), page.begin()); };
  return begins(kEditorStart)  ? kEditor
         : begins(kBasicStart) ? kBasic48
         : begins(kTrDosStart) ? kTrDos
                               : static_cast<Role>(place);
}

} // namespace

Kay1024::Kay1024(const MachineConfig& config) : SpectrumBase(config) {
  ram_extended.resize(static_cast<std::size_t>(kPages) - 16);
}

// The board's jumper JP5 and the disk interface decide in what order an EPROM has its pages, and the EPROMs differ:
// they are put in the order of the standard jumper here. (Ours, for tests, has none of these beginnings and is taken
// as it is; the menu has no beginning of its own that all versions share, and takes the place that is left.)
void Kay1024::init_rom(std::span<const std::uint8_t> image) {
  std::array<bool, 4> taken{};
  std::size_t left_over = 4;
  const auto page = [&](std::size_t i) { return image.subspan(i * kRomPage, kRomPage); };
  for (std::size_t i = 0; i < 4 && (i + 1) * kRomPage <= image.size(); ++i) {
    const auto role = role_of(page(i), 4);
    if (role >= 4 || taken[role]) {
      left_over = i;
      continue;
    }
    taken[role] = true;
    std::ranges::copy(page(i), rom[role].begin());
  }
  if (!taken[kEditor] || !taken[kBasic48] || !taken[kTrDos]) {
    for (std::size_t i = 0; i < 4 && (i + 1) * kRomPage <= image.size(); ++i) {
      std::ranges::copy(page(i), rom[i].begin());
    }
  } else if (left_over < 4) {
    std::ranges::copy(page(left_over), rom[kMenu].begin());
  }
  rebuild_memory_map();
}

void Kay1024::hard_reset() {
  SpectrumBase::hard_reset();
  last_1ffd = 0;
  for (int i = 8; i < kPages; ++i) {
    ram_page(i).fill(0);
  }
  rebuild_memory_map();
}

void Kay1024::soft_reset() {
  SpectrumBase::soft_reset();
  last_1ffd = 0;
  rebuild_memory_map();
}

// ---- memory ----

// A15 is &1FFD's bit 3, the other way while the interface holds /DOS; A14 is &7FFD's bit 4.
std::size_t Kay1024::rom_page() const {
  const bool upper = ((last_1ffd & kUpperRoms) != 0) != trdos_paged;
  return (upper ? 2U : 0U) | (rom_paged != 0 ? 1U : 0U);
}

int Kay1024::page_at_c000() const {
  return ram_paged | ((last_1ffd & kPageBit3) != 0 ? 8 : 0) | ((last_1ffd & kPageBit4) != 0 ? 16 : 0) |
         ((last_7ffd & kPageBit5) != 0 ? 32 : 0);
}

std::uint8_t Kay1024::read_bus(std::uint16_t addr) {
  const auto index = static_cast<std::size_t>(addr & 0x3FFF);
  switch (addr >> 14) {
  case 0:
    return ram_low() ? ram[0][index] : rom[rom_page()][index];
  case 1:
    return ram[5][index];
  case 2:
    return ram[2][index];
  default:
    return ram_page(page_at_c000())[index];
  }
}

void Kay1024::write_bus(std::uint16_t addr, std::uint8_t value) {
  const auto index = static_cast<std::size_t>(addr & 0x3FFF);
  switch (addr >> 14) {
  case 0:
    if (ram_low()) {
      ram[0][index] = value;
    }
    break;
  case 1:
    ram[5][index] = value;
    break;
  case 2:
    ram[2][index] = value;
    break;
  default:
    ram_page(page_at_c000())[index] = value;
    break;
  }
}

std::uint8_t Kay1024::fetch_screen_memory(std::uint16_t addr) { return ram[shadow_paged ? 7 : 5][addr & 0x3FFF]; }

// The Beta 128's own logic: in at a fetch from &3Dxx of the 48K's BASIC, out at one from RAM.
void Kay1024::trap_trdos(std::uint16_t addr) {
  if (!trdos_paged) {
    trdos_paged = (addr & 0xFF00) == 0x3D00 && !ram_low() && rom_page() == kBasic48;
  } else if (addr >= 0x4000) {
    trdos_paged = false;
  }
}

// ---- ports ----

std::uint8_t Kay1024::read_port(std::uint16_t port) {
  if (std::uint8_t mouse = 0; kempston_mouse_read(port, mouse)) [[unlikely]] {
    return mouse;
  }
  int result = 0xFF;
  if (trdos_paged && disk_->read_port(port, result)) {
    return static_cast<std::uint8_t>(result);
  }
  if (ay_read_port(port, result)) {
    return static_cast<std::uint8_t>(result);
  }
  if ((port & 0x0001) != 0) {
    // every odd port that the sound chip and TR-DOS leave: the joystick's, which reads 0 with nothing in its socket
    input_read_ = true;
    const auto* joystick = trdos_paged ? nullptr : kempston();
    return trdos_paged           ? std::uint8_t{0xFF}
           : joystick != nullptr ? static_cast<std::uint8_t>(joystick->line())
                                 : std::uint8_t{0};
  }
  if (keyboard_.read_port(port, result)) {
    input_read_ = true;
    (void)tape_->read_port(port, result);
  }
  return static_cast<std::uint8_t>(result);
}

void Kay1024::write_port(std::uint16_t port, std::uint8_t value) {
  if (trdos_paged && disk_->write_port(port, value)) {
    return;
  }
  (void)ay_write_port(port, value);
  if ((port & kPortMask) == kPort7ffd) {
    if (!paging_disabled) {
      last_7ffd = value;
      ram_paged = value & kPage;
      shadow_paged = (value & kShadowScreen) != 0;
      rom_paged = (value & kRom48) != 0 ? 1 : 0;
      paging_disabled = (value & kLock) != 0;
      rebuild_memory_map();
    }
  } else if ((port & kPortMask) == kPort1ffd) {
    last_1ffd = value;
    rebuild_memory_map();
  }
  if ((port & 0x0001) == 0) {
    last_fe = value;
    last_ula_out_byte = value;
    ula_out(port, value);
  }
}

} // namespace vitrine::cores::zx
