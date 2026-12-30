// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders: Andrei I. Holub
// Derived from: MAME @ db241df3f0 src/mame/sinclair/next/specnext.cpp (bank_update and memory_change)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#include "cores/specnext/memory.h"

#include <algorithm>

namespace vitrine::cores::specnext {
namespace {

constexpr std::size_t kDivMmcRomPage = 8;
constexpr std::size_t kMultifacePage = 10; // its ROM, and then its RAM
constexpr std::size_t kFirstAlternativePage = 12;
constexpr std::size_t kDivMmcRamPage = 16;
constexpr int kDivMmcKeptPage = 3; // of its RAM, the one that may be in the ROM's place

// Port &1FFD
constexpr int kSpecial = 0x01;
constexpr int kRomHigh = 0x04;
// Port &7FFD
constexpr int kRomLow = 0x10;
constexpr int kLock = 0x20;
constexpr int kShadowScreen = 0x08;
// Register &8C
constexpr int kAlternativeOn = 0x80;
constexpr int kAlternativeWrites = 0x40; // it takes writes, and the usual ROM is read
constexpr int kLockRom1 = 0x20;
constexpr int kLockRom0 = 0x10;
// Port &123B
constexpr int kLayer2Writes = 0x01;
constexpr int kLayer2Shown = 0x02;
constexpr int kLayer2Reads = 0x04;
constexpr int kLayer2Shadow = 0x08;
constexpr int kLayer2SetsOffset = 0x10;
constexpr int kLayer2All = 3; // the segment that is the whole 48K

constexpr int kMachine48K = 1;
constexpr int kMachinePlus3 = 3;

} // namespace

Memory::Memory() : memory_(kSize) {
  nothing_.fill(0xFF);
  map();
}

void Memory::power_on() {
  std::ranges::fill(memory_, std::uint8_t{0}); // the ROMs too: they are put in the same chips at every start
  boot_rom_in_ = false;
  config_ = false;
  config_bank_ = 0;
  mapping_mode_ = 0;
  alternative_rom_ = 0;
  machine_ = kMachinePlus3;
  reset();
}

void Memory::reset() {
  divmmc_in_ = false;
  divmmc_ram_for_rom_ = false;
  divmmc_page_ = 0;
  multiface_in_ = false;
  port_7ffd_ = 0;
  port_dffd_ = 0;
  port_1ffd_ = 0;
  port_eff7_ = 0;
  was_special_ = false;
  alternative_rom_ = static_cast<std::uint8_t>((alternative_rom_ << 4) | (alternative_rom_ & 0x0F));
  layer2_port_ = 0;
  layer2_offset_ = 0;
  layer2_bank_ = 8;
  layer2_shadow_bank_ = 11;
  pages_ = {kRomPage, kRomPage, 0x0A, 0x0B, 0x04, 0x05, 0x00, 0x01};
  map();
}

void Memory::load_rom(int number, std::span<const std::uint8_t> image) {
  const std::size_t size = std::min(image.size(), kRomSize);
  std::copy_n(image.begin(), size, memory_.begin() + static_cast<std::ptrdiff_t>(number * 0x4000));
}

void Memory::load_boot_rom(std::span<const std::uint8_t> image) {
  std::copy_n(image.begin(), std::min(image.size(), kPageSize), boot_rom_.begin());
}

void Memory::set_boot_rom(bool on) {
  boot_rom_in_ = on;
  map_low();
}

void Memory::set_config(bool on, std::uint8_t bank) {
  config_ = on;
  config_bank_ = bank & 0x7F;
  map_low();
}

void Memory::set_divmmc(bool in, bool ram_for_rom, int page) {
  divmmc_in_ = in;
  divmmc_ram_for_rom_ = ram_for_rom;
  divmmc_page_ = page;
  map_low();
}

void Memory::set_multiface(bool in) {
  multiface_in_ = in;
  map_low();
}

// ---- the paging ports ----
bool Memory::locked() const { return !pentagon_1024() && (port_7ffd_ & kLock) != 0; }

// The bank of 16K at &C000: port &DFFD has the higher bits, or &7FFD's top two on a Pentagon.
int Memory::bank() const {
  int number = port_7ffd_ & 7;
  if (mapping_mode_ < 2) {
    return number | ((port_dffd_ & 0x0F) << 3);
  }
  number |= (port_7ffd_ & 0xC0) >> 3;
  if (pentagon_1024()) {
    number |= port_7ffd_ & kLock;
  }
  return number;
}

void Memory::set_bank(int slot, int number) {
  pages_[static_cast<std::size_t>(slot)] = static_cast<std::uint8_t>(number * 2);
  pages_[static_cast<std::size_t>(slot) + 1] = static_cast<std::uint8_t>(number * 2 + 1);
}

void Memory::change_from_ports(bool ram_too) {
  const bool special = (port_1ffd_ & kSpecial) != 0;
  if (special) {
    // the +3's four maps of RAM alone
    static constexpr int kMaps[4][4] = {{0, 1, 2, 3}, {4, 5, 6, 7}, {4, 5, 6, 3}, {4, 7, 6, 3}};
    const auto& chosen = kMaps[(port_1ffd_ >> 1) & 3];
    for (int part = 0; part < 4; ++part) {
      set_bank(part * 2, chosen[part]);
    }
  } else {
    if ((port_eff7_ & 0x08) != 0) {
      set_bank(0, 0); // the Pentagon 1024's RAM instead of ROM
    } else {
      pages_[0] = kRomPage;
      pages_[1] = kRomPage;
    }
    if (was_special_) {
      set_bank(2, 5);
      set_bank(4, 2);
    }
    if (was_special_ || ram_too) {
      set_bank(6, bank());
    }
  }
  was_special_ = special;
  map();
}

void Memory::write_7ffd(std::uint8_t value) {
  if (!locked()) {
    port_7ffd_ = value;
    change_from_ports(true);
  }
}
void Memory::write_dffd(std::uint8_t value) {
  if (!locked()) {
    port_dffd_ = value;
    change_from_ports(true);
  }
}
void Memory::write_1ffd(std::uint8_t value) {
  if (!locked()) {
    port_1ffd_ = value;
    change_from_ports(true);
  }
}
void Memory::write_eff7(std::uint8_t value) {
  port_eff7_ = value;
  change_from_ports(true);
}

void Memory::write_all(std::uint8_t value) {
  const bool ram_too = (value & 0x08) != 0;
  if (ram_too) {
    port_dffd_ = static_cast<std::uint8_t>((port_dffd_ & ~0x0F) | (value >> 7));
    port_7ffd_ = static_cast<std::uint8_t>((port_7ffd_ & ~0x07) | ((value >> 4) & 7));
  }
  if ((value & 0x04) == 0) {
    port_7ffd_ = static_cast<std::uint8_t>((port_7ffd_ & ~kRomLow) | ((value & 1) != 0 ? kRomLow : 0));
  }
  port_1ffd_ = static_cast<std::uint8_t>((port_1ffd_ & ~0x07) | ((value & 2) << 1) | ((value & 1) << 1) |
                                         ((value >> 2) & 1));
  change_from_ports(ram_too);
}

std::uint8_t Memory::read_all() const {
  const bool special = (port_1ffd_ & kSpecial) != 0;
  const bool lowest = special ? (port_1ffd_ & 2) != 0 : (port_7ffd_ & kRomLow) != 0;
  return static_cast<std::uint8_t>(((port_dffd_ & 1) << 7) | ((port_7ffd_ & 7) << 4) | 0x08 | (special ? 0x04 : 0) |
                                   ((port_1ffd_ & kRomHigh) >> 1) | (lowest ? 1 : 0));
}

void Memory::set_shadow_screen(bool on) {
  port_7ffd_ = static_cast<std::uint8_t>((port_7ffd_ & ~kShadowScreen) | (on ? kShadowScreen : 0));
}

void Memory::set_mapping_mode(std::uint8_t value) {
  mapping_mode_ = value & 3;
  change_from_ports(true);
}

void Memory::set_alternative_rom(std::uint8_t value) {
  alternative_rom_ = value;
  map();
}

void Memory::set_machine(int type) {
  machine_ = type;
  map();
}

void Memory::set_page(int slot, std::uint8_t page) {
  pages_[static_cast<std::size_t>(slot)] = page;
  map_slot(slot);
}

// ---- Layer 2 ----
void Memory::write_123b(std::uint8_t value) {
  if ((value & kLayer2SetsOffset) != 0) {
    layer2_offset_ = value & 7;
  } else {
    layer2_port_ = value;
  }
  map();
}

std::uint8_t Memory::read_123b(bool layer2_shown) const {
  return static_cast<std::uint8_t>((layer2_port_ & ~(kLayer2Shown | 0x30)) | (layer2_shown ? kLayer2Shown : 0));
}

void Memory::set_layer2_banks(std::uint8_t shown, std::uint8_t shadow) {
  layer2_bank_ = shown & 0x7F;
  layer2_shadow_bank_ = shadow & 0x7F;
  map();
}

// ---- the slots ----
void Memory::map() {
  for (int slot = 0; slot < 8; ++slot) {
    map_slot(slot);
  }
}

void Memory::map_slot(int slot) {
  constexpr std::size_t kPages = kSize / kPageSize;
  const auto at = static_cast<std::size_t>(slot);
  const std::size_t odd = at & 1;
  const std::uint8_t* reads = nothing_.data();
  std::uint8_t* writes = discarded_.data();
  int ram_page = -1;
  std::size_t written = 0;
  bool rom3 = false;

  if (pages_[at] < kRamPages) {
    written = kFirstRamPage + pages_[at];
    ram_page = pages_[at];
    writes = &memory_[written * kPageSize];
    reads = writes;
  } else if (pages_[at] == kRomPage && slot < 2 && config_) {
    const std::size_t page = static_cast<std::size_t>(config_bank_) * 2 + odd;
    writes = &memory_[page * kPageSize];
    reads = writes;
  } else if (pages_[at] == kRomPage && slot < 2) {
    const int locked_rom = (alternative_rom_ >> 4) & 3;
    int rom = 0;
    bool second = false; // of the two alternative ROMs, the 48K one
    if (machine_ == kMachine48K) {
      second = (alternative_rom_ & (kLockRom1 | kLockRom0)) != kLockRom0;
    } else if (machine_ == kMachinePlus3) {
      rom = ((port_1ffd_ & kRomHigh) >> 1) | ((port_7ffd_ & kRomLow) >> 4);
      second = (rom & 1) != 0;
      if (locked_rom != 0) {
        rom = locked_rom;
        second = (alternative_rom_ & kLockRom1) != 0;
      }
    } else {
      rom = (port_7ffd_ & kRomLow) >> 4;
      if (locked_rom != 0) {
        rom = locked_rom >> 1;
      }
      second = rom != 0;
    }
    const std::size_t rom_page = static_cast<std::size_t>(rom) * 2 + odd;
    const std::size_t alternative_page = kFirstAlternativePage + (second ? 2 : 0) + odd;
    const bool alternative = (alternative_rom_ & kAlternativeOn) != 0;
    const bool takes_writes = (alternative_rom_ & kAlternativeWrites) != 0;
    reads = &memory_[(alternative && !takes_writes ? alternative_page : rom_page) * kPageSize];
    const bool last_rom = machine_ == kMachine48K || rom == (machine_ == kMachinePlus3 ? 3 : 1);
    rom3 = alternative && !takes_writes ? second : last_rom;
    if (alternative && takes_writes) {
      writes = &memory_[alternative_page * kPageSize];
    }
  }

  // Layer 2 goes over the lowest 16K, one third of it at a time, or over 48K
  const int segment = layer2_port_ >> 6;
  if (slot < 2 || (slot < 6 && segment == kLayer2All)) {
    const int part = segment == kLayer2All ? slot >> 1 : segment;
    const int first = (layer2_port_ & kLayer2Shadow) != 0 ? layer2_shadow_bank_ : layer2_bank_;
    const std::size_t page = kFirstRamPage + static_cast<std::size_t>(first + part + layer2_offset_) * 2 + odd;
    if ((layer2_port_ & kLayer2Reads) != 0) {
      reads = page < kPages ? &memory_[page * kPageSize] : nothing_.data();
      ram_page = page < kPages ? static_cast<int>(page - kFirstRamPage) : -1;
      rom3 = false;
    }
    if ((layer2_port_ & kLayer2Writes) != 0) {
      writes = page < kPages ? &memory_[page * kPageSize] : discarded_.data();
      written = page;
    }
  }
  if (slot < 2) {
    const bool divmmc_ram = odd != 0 || divmmc_ram_for_rom_;
    if (boot_rom_in_) {
      reads = boot_rom_.data();
      writes = discarded_.data();
    } else if (multiface_in_) {
      reads = &memory_[(kMultifacePage + odd) * kPageSize];
      writes = odd != 0 ? &memory_[(kMultifacePage + odd) * kPageSize] : discarded_.data();
    } else if (divmmc_in_ && divmmc_ram) {
      const int page = odd != 0 ? divmmc_page_ : kDivMmcKeptPage;
      const bool fixed = odd == 0 || (divmmc_ram_for_rom_ && page == kDivMmcKeptPage);
      std::uint8_t* const ram = &memory_[(kDivMmcRamPage + static_cast<std::size_t>(page)) * kPageSize];
      reads = ram;
      writes = fixed ? discarded_.data() : ram;
    } else if (divmmc_in_) {
      reads = &memory_[kDivMmcRomPage * kPageSize];
      writes = discarded_.data();
    }
    if (boot_rom_in_ || multiface_in_ || divmmc_in_) {
      ram_page = -1;
      written = 0;
      rom3 = rom3 && !boot_rom_in_ && !multiface_in_; // divMMC itself still asks which ROM is behind it
    }
  }
  rom3_[at] = rom3;
  read_[at] = reads;
  write_[at] = writes;
  ram_page_[at] = ram_page;
  // the ULA and the tilemap read bank 5 and the lower half of bank 7
  shows_[at] = written == kFirstRamPage + 0x0A || written == kFirstRamPage + 0x0B || written == kFirstRamPage + 0x0E;
}

void Memory::sync_state(emu::StateArchive& archive) {
  archive.section("next_memory", 1, [&] {
    archive.sync_array("memory", std::span(memory_));
    archive.sync_array("pages", std::span(pages_));
    archive.sync("port_7ffd", port_7ffd_);
    archive.sync("port_dffd", port_dffd_);
    archive.sync("port_1ffd", port_1ffd_);
    archive.sync("port_eff7", port_eff7_);
    archive.sync("was_special", was_special_);
    archive.sync("mapping_mode", mapping_mode_);
    archive.sync("alternative_rom", alternative_rom_);
    archive.sync("machine", machine_);
    archive.sync("boot_rom_in", boot_rom_in_);
    archive.sync("config", config_);
    archive.sync("config_bank", config_bank_);
    archive.sync("divmmc_in", divmmc_in_);
    archive.sync("divmmc_ram_for_rom", divmmc_ram_for_rom_);
    archive.sync("divmmc_page", divmmc_page_);
    archive.sync("multiface_in", multiface_in_);
    archive.sync("layer2_port", layer2_port_);
    archive.sync("layer2_offset", layer2_offset_);
    archive.sync("layer2_bank", layer2_bank_);
    archive.sync("layer2_shadow_bank", layer2_shadow_bank_);
  });
  if (archive.is_reading()) {
    map();
  }
}

} // namespace vitrine::cores::specnext
