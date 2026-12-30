// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/rc2014/memory.h"

#include <algorithm>
#include <charconv>
#include <stdexcept>
#include <string_view>

namespace vitrine::cores::rc2014 {

namespace {

constexpr std::size_t k32K = 0x8000;
constexpr std::size_t k64K = 0x10000;
constexpr std::size_t k512K = 0x80000;
constexpr std::uint8_t kRamBank = 0x20; // Zed: a page register's bit 5
constexpr std::uint8_t kPageUnused = 0xFF;

} // namespace

Memory::Memory(Machine machine, std::size_t rom_bank, std::vector<std::uint8_t> rom)
    : machine_(machine), rom_(std::move(rom)), rom_bank_(rom_bank) {
  const std::size_t ram_size = machine_ == Machine::kZed ? k512K : is_32k() ? k32K : k64K;
  ram_.assign(ram_size, kPageUnused);
  page_.fill(0);
}

void Memory::power_on() {
  std::fill(ram_.begin(), ram_.end(), kPageUnused);
  reset_paging();
}

void Memory::reset_paging() {
  rom_paged_out_ = false;
  page_.fill(0);
  page_enabled_ = false;
}

void Memory::prepare_program() {
  if (machine_ == Machine::kMiniCpm || machine_ == Machine::kPro) {
    rom_paged_out_ = true;
  } else if (machine_ == Machine::kZed) {
    page_enabled_ = true;
    page_ = {0x20, 0x21, 0x22, 0x23}; // the RAM's first four 16K banks
  }
}

void Memory::set_rom(std::vector<std::uint8_t> rom) { rom_ = std::move(rom); }

std::uint8_t Memory::read(std::uint16_t address) const {
  switch (machine_) {
  case Machine::kClassic:
  case Machine::kMini:
    if (address < 0x2000) {
      return rom_byte(rom_bank_ * 0x2000 + address);
    }
    return address >= k32K ? ram_[address - k32K] : kPageUnused;
  case Machine::kMiniCpm:
  case Machine::kPro:
    if (!rom_paged_out_ && address < 0x4000) {
      return rom_byte((rom_bank_ & 3) * 0x4000 + address);
    }
    return ram_[address];
  case Machine::kZed: {
    const std::size_t window = address >> 14;
    const std::size_t offset = address & 0x3FFF;
    if (!page_enabled_) {
      return rom_byte(window * 0x4000 + offset);
    }
    const std::uint8_t page = page_[window];
    if ((page & kRamBank) != 0) {
      return ram_[(static_cast<std::size_t>(page & 0x1F) << 14) + offset];
    }
    return rom_byte((static_cast<std::size_t>(page & 0x3F) << 14) + offset);
  }
  }
  return kPageUnused;
}

void Memory::write(std::uint16_t address, std::uint8_t value) {
  switch (machine_) {
  case Machine::kClassic:
  case Machine::kMini:
    if (address >= k32K) {
      ram_[address - k32K] = value;
    }
    break;
  case Machine::kMiniCpm:
  case Machine::kPro:
    ram_[address] = value; // under the ROM too, as the module takes writes while handing out the ROM's reads
    break;
  case Machine::kZed: {
    if (!page_enabled_) {
      break; // the flash, which this doesn't write
    }
    const std::size_t window = address >> 14;
    const std::uint8_t page = page_[window];
    if ((page & kRamBank) != 0) {
      ram_[(static_cast<std::size_t>(page & 0x1F) << 14) + (address & 0x3FFF)] = value;
    }
    break;
  }
  }
}

bool Memory::port_write(std::uint16_t port, std::uint8_t value) {
  switch (machine_) {
  case Machine::kMiniCpm:
  case Machine::kPro:
    // The pageable ROM module decodes A6-A3 only: 30 puts the ROM back, 38 toggles it out.
    if ((port & 0x78) == 0x38) {
      rom_paged_out_ = !rom_paged_out_;
      return true;
    }
    if ((port & 0x78) == 0x30) {
      rom_paged_out_ = false;
      return true;
    }
    return false;
  case Machine::kZed:
    // The 512K ROM/RAM module decodes A7-A4, A2 and (for the page registers) ignores A3: RomWBW addresses the
    // registers at 78-7B and the enable at 7C.
    if ((port & 0x00F4) == 0x0070) {
      page_[port & 3] = static_cast<std::uint8_t>(value & 0x3F);
      return true;
    }
    if ((port & 0x00F4) == 0x0074) {
      page_enabled_ = (value & 1) != 0;
      return true;
    }
    return false;
  default:
    return false;
  }
}

void Memory::poke_ram(std::uint16_t address, std::uint8_t value) {
  if (machine_ == Machine::kZed) {
    ram_[address & (k512K - 1)] = value;
    return;
  }
  if (is_32k()) {
    if (address >= k32K) {
      ram_[address - k32K] = value;
    }
    return;
  }
  ram_[address] = value;
}

void Memory::sync_state(emu::StateArchive& archive) {
  archive.section("memory", 1, [&] {
    archive.sync_array("ram", std::span(ram_));
    archive.sync("paged_out", rom_paged_out_);
    archive.sync_array("page", std::span(page_));
    archive.sync("page_enabled", page_enabled_);
  });
}

std::vector<std::uint8_t> read_hex_image(std::span<const std::uint8_t> text) {
  const std::string_view all(reinterpret_cast<const char*>(text.data()), text.size());
  std::vector<std::uint8_t> image;
  std::uint32_t upper = 0;
  std::size_t at = 0;
  while (at < all.size()) {
    std::size_t end = all.find_first_of("\r\n", at);
    if (end == std::string_view::npos) {
      end = all.size();
    }
    const std::string_view line = all.substr(at, end - at);
    at = end + 1;
    if (!line.starts_with(':')) {
      continue;
    }
    std::vector<std::uint8_t> bytes;
    for (std::size_t i = 1; i + 1 < line.size(); i += 2) {
      int value = -1;
      if (std::from_chars(line.data() + i, line.data() + i + 2, value, 16).ptr != line.data() + i + 2) {
        throw std::runtime_error("A ROM in Intel's hexadecimal format has a damaged line.");
      }
      bytes.push_back(static_cast<std::uint8_t>(value));
    }
    if (bytes.size() < 5 || bytes.size() != static_cast<std::size_t>(bytes[0]) + 5) {
      throw std::runtime_error("A ROM in Intel's hexadecimal format has a damaged line.");
    }
    int sum = 0;
    for (const std::uint8_t byte : bytes) {
      sum += byte;
    }
    if ((sum & 0xFF) != 0) {
      throw std::runtime_error("A ROM in Intel's hexadecimal format has a wrong checksum.");
    }
    if ((bytes[3] == 2 || bytes[3] == 4) && bytes[0] != 2) {
      throw std::runtime_error("A ROM in Intel's hexadecimal format has a damaged line.");
    }
    const std::uint32_t address = upper + ((static_cast<std::uint32_t>(bytes[1]) << 8) | bytes[2]);
    switch (bytes[3]) {
    case 0: {
      if (address + bytes[0] > 0x1000000) {
        throw std::runtime_error("A ROM in Intel's hexadecimal format is too large.");
      }
      if (image.size() < address + bytes[0]) {
        image.resize(address + bytes[0], 0xFF);
      }
      for (std::size_t i = 0; i < bytes[0]; ++i) {
        image[address + i] = bytes[4 + i];
      }
      break;
    }
    case 1: break;
    case 2: upper = ((static_cast<std::uint32_t>(bytes[4]) << 8) | bytes[5]) << 4; break;
    case 4: upper = ((static_cast<std::uint32_t>(bytes[4]) << 8) | bytes[5]) << 16; break;
    case 5: break;
    default: break;
    }
  }
  if (image.empty()) {
    throw std::runtime_error("Not a ROM in Intel's hexadecimal format.");
  }
  return image;
}

} // namespace vitrine::cores::rc2014
