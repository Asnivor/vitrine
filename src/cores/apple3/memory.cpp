// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright (c) Nathan Woods, R. Belmont
// Derived from: MAME @ db241df3f0 src/mame/apple/apple3_m.cpp, apple3_v.cpp and apple3.cpp (BSD-3-Clause)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#include "cores/apple3/memory.h"

#include <algorithm>

namespace vitrine::cores::apple3 {
namespace {

constexpr std::uint16_t kSwitched = 0x2000;    // the bank's place
constexpr std::uint16_t kSwitchedEnd = 0xA000;
constexpr std::uint16_t kDevices = 0xC000;
constexpr std::uint16_t kSlotSpace = 0xC100;
constexpr std::uint16_t kSlotSpaceEnd = 0xC500; // the four slots' pages; there is always RAM from here to C800
constexpr std::uint16_t kSlotRom = 0xC800;
constexpr std::uint16_t kHighRam = 0xD000;
constexpr std::uint16_t kRom = 0xF000;
constexpr std::uint16_t kRamUnderRom = 0xFFC0; // sixteen bytes that are RAM even with the ROM there
constexpr std::uint16_t kVia0 = 0xFFD0;
constexpr std::uint16_t kVia1 = 0xFFE0;
constexpr std::uint16_t kViasEnd = 0xFFF0;

// The zero page's register: which pages are the system bank's, and which are the switched one's.
constexpr std::uint8_t kSwitchedPages = 0x20;
constexpr std::uint8_t kSwitchedPagesEnd = 0xA0;
// The pages whose pointers have an X byte, and where that is: 0C00 away, in pages 10 to 17.
constexpr std::uint8_t kPointerPages = 0x18;
constexpr std::uint8_t kPointerPagesEnd = 0x20;
constexpr std::size_t kXByteDistance = 0x0C00;
constexpr std::uint8_t kXByteBits = 0x8F;
constexpr std::uint8_t kWholeMachine = 0x8F; // an X byte: the memory as it is, with bank 0 and no devices

} // namespace

void Memory::power_on() {
  std::fill(ram_.begin(), ram_.end(), std::uint8_t{0});
  set_registers(0xFF, 0xFF, 0xFF);
  x_byte_ = 0;
}

void Memory::set_registers(std::uint8_t environment, std::uint8_t zero_page, std::uint8_t bank) {
  environment_ = environment;
  zero_page_ = zero_page;
  bank_ = bank;
}

// Banks that aren't fitted repeat those that are. The system bank can't be switched in: bank 2 answers for it.
std::size_t Memory::in_bank(std::size_t bank, std::size_t offset) const {
  const std::size_t banks = ram_.size() / kBank;
  bank %= banks;
  if (bank == banks - 1) {
    bank = 2;
  }
  return (bank * kBank + offset) % ram_.size();
}

std::size_t Memory::in_zero_page(std::uint8_t page, std::size_t offset) const {
  const std::size_t address = static_cast<std::size_t>(page) * 0x100 + offset;
  if (page < kSwitchedPages) {
    return in_system(address);
  }
  return page < kSwitchedPagesEnd ? in_bank(bank_, address - kSwitched) : in_system(address - kBank);
}

std::size_t Memory::through_x_byte(std::uint16_t address) const {
  if (x_byte_ != kWholeMachine) {
    return in_bank(x_byte_, address);
  }
  if (address < kSwitched) {
    return in_system(address);
  }
  return address < kSwitchedEnd ? static_cast<std::size_t>(address) - kSwitched : in_system(address - kBank);
}

std::size_t Memory::place(std::uint16_t address) const {
  if (address < 0x100) {
    return in_zero_page(zero_page_, address);
  }
  if (address < 0x200) {
    const std::size_t offset = address & 0xFF;
    return (environment_ & kPlainStack) != 0 ? in_system(address)
                                             : in_zero_page(static_cast<std::uint8_t>(zero_page_ ^ 1), offset);
  }
  if (address < kSwitched) {
    return in_system(address);
  }
  return address < kSwitchedEnd ? in_bank(bank_, address - kSwitched) : in_system(address - kBank);
}

bool Memory::from_rom(std::uint16_t address) const {
  return address >= kRom && (environment_ & kRomEnabled) != 0 && (address < kRamUnderRom || address >= kVia0);
}

Memory::Device Memory::mapped_device(std::uint16_t address) const {
  if (address < kDevices) {
    return Device::kNone;
  }
  if (address < kHighRam) {
    if ((environment_ & kIoEnabled) == 0) {
      return Device::kNone;
    }
    if (address < kSlotSpace) {
      return Device::kIo;
    }
    return address < kSlotSpaceEnd || address >= kSlotRom ? Device::kSlots : Device::kNone;
  }
  if (address < kVia0 || address >= kViasEnd || emulating()) {
    return Device::kNone;
  }
  return address < kVia1 ? Device::kVia0 : Device::kVia1;
}

Memory::Device Memory::device_at(std::uint16_t address, bool opcode_fetch) const {
  return !opcode_fetch && (x_byte_ & kExtended) != 0 ? Device::kNone : mapped_device(address);
}

std::uint8_t Memory::read(std::uint16_t address, bool opcode_fetch) {
  if (opcode_fetch) {
    x_byte_ = 0;
  }
  if ((x_byte_ & kExtended) != 0 && address >= 0x100) {
    return ram_[through_x_byte(address)];
  }
  if (address < 0x100 && !opcode_fetch && zero_page_ >= kPointerPages && zero_page_ < kPointerPagesEnd) {
    const std::size_t pointer = static_cast<std::size_t>(zero_page_) * 0x100 + address;
    x_byte_ = ram_[in_system(pointer ^ kXByteDistance)] & kXByteBits;
  }
  return peek(address);
}

void Memory::write(std::uint16_t address, std::uint8_t value) {
  if ((x_byte_ & kExtended) != 0 && address >= 0x100) {
    ram_[through_x_byte(address)] = value;
  } else if (address < kDevices || (environment_ & kWriteProtect) == 0) {
    ram_[place(address)] = value;
  }
}

std::uint8_t Memory::peek(std::uint16_t address) const {
  return from_rom(address) ? rom_[address - kRom] : ram_[place(address)];
}

void Memory::poke(std::uint16_t address, std::uint8_t value) {
  if (mapped_device(address) == Device::kNone && !from_rom(address)) {
    ram_[place(address)] = value;
  }
}

void Memory::sync_state(emu::StateArchive& archive) {
  archive.section("Apple3Memory", 1, [&] {
    archive.sync_array("ram", std::span(ram_));
    archive.sync("environment", environment_);
    archive.sync("zero_page", zero_page_);
    archive.sync("bank", bank_);
    archive.sync("x_byte", x_byte_);
  });
}

} // namespace vitrine::cores::apple3
