// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Sandro Ronco
// Derived from: MAME @ db241df3f0 src/devices/bus/kc/kc.cpp, ram.cpp, rom.cpp and d002.cpp (the module ids, the
//   control byte's bits, the MEI/MEO chain and D002's I/O dispatch)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/kc85/modules.h"

#include <algorithm>

namespace vitrine::cores::kc85 {

ModuleKind module_from_string(std::string_view id) {
  if (id == "m011") {
    return ModuleKind::M011;
  }
  if (id == "m022") {
    return ModuleKind::M022;
  }
  if (id == "m032") {
    return ModuleKind::M032;
  }
  if (id == "m034") {
    return ModuleKind::M034;
  }
  if (id == "m035") {
    return ModuleKind::M035;
  }
  if (id == "m036") {
    return ModuleKind::M036;
  }
  if (id == "m006") {
    return ModuleKind::M006;
  }
  if (id == "m012") {
    return ModuleKind::M012;
  }
  if (id == "m033") {
    return ModuleKind::M033;
  }
  if (id == "rom8") {
    return ModuleKind::Rom8;
  }
  if (id == "d002") {
    return ModuleKind::D002;
  }
  if (id == "d004") {
    return ModuleKind::D004;
  }
  return ModuleKind::None;
}

const char* module_name(ModuleKind kind) {
  switch (kind) {
  case ModuleKind::M011:
    return "M011";
  case ModuleKind::M022:
    return "M022";
  case ModuleKind::M032:
    return "M032";
  case ModuleKind::M034:
    return "M034";
  case ModuleKind::M035:
    return "M035";
  case ModuleKind::M036:
    return "M036";
  case ModuleKind::M006:
    return "M006";
  case ModuleKind::M012:
    return "M012";
  case ModuleKind::M033:
    return "M033";
  case ModuleKind::Rom8:
    return "8K ROM";
  case ModuleKind::D002:
    return "D002";
  case ModuleKind::D004:
    return "D004";
  case ModuleKind::None:
  default:
    return "none";
  }
}

// The module id byte each module returns at its XX80 port (MAME's kcbus_kc.h table and the module
// classes' module_id_r).
int module_id_byte(ModuleKind kind) {
  switch (kind) {
  case ModuleKind::M011:
    return 0xF6;
  case ModuleKind::M022:
    return 0xF4;
  case ModuleKind::M032:
    return 0x79;
  case ModuleKind::M034:
    return 0x7A;
  case ModuleKind::M035:
    return 0x7B;
  case ModuleKind::M036:
    return 0x78;
  case ModuleKind::M006:
    return 0xFC;
  case ModuleKind::M012:
    return 0xFB;
  case ModuleKind::M033:
    return 0x01;
  case ModuleKind::D004:
    return 0xA7;
  case ModuleKind::D002:
  case ModuleKind::Rom8:
  case ModuleKind::None:
  default:
    return 0xFF;
  }
}

bool Module::is_ram() const {
  return kind == ModuleKind::M011 || kind == ModuleKind::M022 || kind == ModuleKind::M032 || kind == ModuleKind::M034 ||
         kind == ModuleKind::M035 || kind == ModuleKind::M036;
}

bool Module::is_rom() const {
  return kind == ModuleKind::M006 || kind == ModuleKind::M012 || kind == ModuleKind::M033 || kind == ModuleKind::Rom8;
}

int Module::rom_size() const {
  switch (kind) {
  case ModuleKind::M006:
    return 0x4000;
  case ModuleKind::M012:
    return 0x2000;
  case ModuleKind::M033:
    return 0x4000;
  case ModuleKind::Rom8:
    return 0x2000;
  default:
    return 0;
  }
}

void Module::configure(ModuleKind new_kind) {
  kind = new_kind;
  enabled = false;
  write_enabled = false;
  mei = false;
  base = 0;
  segment = 0;
  bank = 0;
  ram.clear();
  rom.clear();
  switch (kind) {
  case ModuleKind::M011:
    ram.assign(0x10000, 0);
    break;
  case ModuleKind::M022:
    ram.assign(0x4000, 0);
    break;
  case ModuleKind::M032:
    ram.assign(0x40000, 0);
    break;
  case ModuleKind::M034:
    ram.assign(0x80000, 0);
    break;
  case ModuleKind::M035:
    ram.assign(0x100000, 0);
    break;
  case ModuleKind::M036:
    ram.assign(0x20000, 0);
    break;
  case ModuleKind::M006:
  case ModuleKind::M012:
  case ModuleKind::M033:
  case ModuleKind::Rom8:
    rom.assign(static_cast<std::size_t>(rom_size()), 0);
    break;
  default:
    break;
  }
}

void Module::reset() {
  enabled = false;
  write_enabled = false;
  mei = false;
  segment = 0;
  bank = 0;
  switch (kind) {
  case ModuleKind::M032:
  case ModuleKind::M034:
  case ModuleKind::M036:
    base = 0x4000;
    break;
  case ModuleKind::M035:
    base = 0x8000;
    break;
  default:
    base = 0;
    break;
  }
}

void Module::set_rom(const std::vector<std::uint8_t>& image) {
  if (!is_rom()) {
    return;
  }
  rom.assign(static_cast<std::size_t>(rom_size()), 0);
  const std::size_t count = std::min(rom.size(), image.size());
  std::copy_n(image.begin(), static_cast<std::ptrdiff_t>(count), rom.begin());
}

void Module::control_w(std::uint8_t data) {
  if (!mei) {
    return;
  }
  enabled = (data & 0x01) != 0;
  switch (kind) {
  case ModuleKind::M011:
    write_enabled = (data & 0x02) != 0;
    base = static_cast<std::uint16_t>((data & 0xC0) << 8);
    break;
  case ModuleKind::M022:
    write_enabled = (data & 0x02) != 0;
    base = static_cast<std::uint16_t>((data & 0xC0) << 8);
    break;
  case ModuleKind::M032:
    write_enabled = (data & 0x02) != 0;
    segment = (data >> 2) & 0x0F;
    base = (data & 0x80) != 0 ? 0x8000 : 0x4000;
    break;
  case ModuleKind::M034:
    write_enabled = (data & 0x02) != 0;
    segment = (data >> 2) & 0x1F;
    base = (data & 0x80) != 0 ? 0x8000 : 0x4000;
    break;
  case ModuleKind::M035:
    write_enabled = (data & 0x02) != 0;
    segment = (data >> 2) & 0x3F;
    break;
  case ModuleKind::M036:
    write_enabled = (data & 0x02) != 0;
    segment = (data >> 2) & 0x07;
    base = (data & 0x80) != 0 ? 0x8000 : 0x4000;
    break;
  case ModuleKind::M006:
    base = static_cast<std::uint16_t>((data & 0xC0) << 8);
    break;
  case ModuleKind::M012:
  case ModuleKind::Rom8:
    base = static_cast<std::uint16_t>((data & 0xE0) << 8);
    break;
  case ModuleKind::M033:
    base = static_cast<std::uint16_t>((data & 0xC0) << 8);
    bank = (data & 0x10) != 0 ? 1 : 0;
    break;
  default:
    break;
  }
}

bool Module::read(std::uint16_t offset, std::uint8_t& data, bool active) const {
  if (!enabled || !active || kind == ModuleKind::None) {
    return false;
  }
  switch (kind) {
  case ModuleKind::M011: {
    const std::uint16_t address = static_cast<std::uint16_t>(offset ^ base);
    data = ram[address];
    return true;
  }
  case ModuleKind::M022:
  case ModuleKind::M032:
  case ModuleKind::M034:
  case ModuleKind::M036: {
    if (offset < base || offset >= base + 0x4000) {
      return false;
    }
    const int segment_shift = kind == ModuleKind::M032   ? 0x0F
                              : kind == ModuleKind::M034 ? 0x1F
                              : kind == ModuleKind::M036 ? 0x07
                                                         : 0;
    if (segment_shift == 0) {
      data = ram[offset - base];
    } else {
      data = ram[static_cast<std::size_t>((offset - base) | (segment << 14)) & (ram.size() - 1)];
    }
    return true;
  }
  case ModuleKind::M035: {
    if (offset < 0x8000 || offset >= 0xC000) {
      return false;
    }
    data =
        ram[(static_cast<std::size_t>(offset - 0x8000) | (static_cast<std::size_t>(segment) << 14)) & (ram.size() - 1)];
    return true;
  }
  case ModuleKind::M006: {
    if (offset < base || offset >= base + 0x4000) {
      return false;
    }
    data = rom[offset - base];
    return true;
  }
  case ModuleKind::M012:
  case ModuleKind::Rom8: {
    if (offset < base || offset >= base + 0x2000) {
      return false;
    }
    data = rom[offset - base];
    return true;
  }
  case ModuleKind::M033: {
    if (offset < base || offset >= base + 0x2000) {
      return false;
    }
    data = rom[static_cast<std::size_t>((offset - base) | (bank << 13))];
    return true;
  }
  default:
    return false;
  }
}

bool Module::write(std::uint16_t offset, std::uint8_t data, bool active) {
  if (!enabled || !active || kind == ModuleKind::None) {
    return false;
  }
  auto store = [&](std::size_t index) {
    if (write_enabled) {
      ram[index] = data;
    }
  };
  switch (kind) {
  case ModuleKind::M011:
    store(static_cast<std::uint16_t>(offset ^ base));
    return true;
  case ModuleKind::M022:
  case ModuleKind::M032:
  case ModuleKind::M034:
  case ModuleKind::M036: {
    if (offset < base || offset >= base + 0x4000) {
      return false;
    }
    std::size_t index = static_cast<std::size_t>(offset - base);
    if (kind != ModuleKind::M022) {
      index = (index | (static_cast<std::size_t>(segment) << 14)) & (ram.size() - 1);
    }
    store(index);
    return true;
  }
  case ModuleKind::M035: {
    if (offset < 0x8000 || offset >= 0xC000) {
      return false;
    }
    store((static_cast<std::size_t>(offset - 0x8000) | (static_cast<std::size_t>(segment) << 14)) & (ram.size() - 1));
    return true;
  }
  default:
    return false;
  }
}

// ---- D002 ----

void D002::configure(std::uint8_t device_id, const std::array<ModuleKind, kSlots>& kinds) {
  id = device_id;
  for (int slot = 0; slot < kSlots; ++slot) {
    slots[slot].configure(kinds[slot]);
  }
}

void D002::reset() {
  for (auto& slot : slots) {
    slot.reset();
  }
}

bool D002::read(std::uint16_t offset, std::uint8_t& data, bool mei) const {
  bool chain = mei;
  bool answered = false;
  for (const auto& slot : slots) {
    if (!slot.is_none()) {
      if (slot.read(offset, data, chain)) {
        chain = false;
        answered = true;
      }
    }
  }
  return answered;
}

bool D002::write(std::uint16_t offset, std::uint8_t data, bool mei) {
  bool chain = mei;
  bool answered = false;
  for (auto& slot : slots) {
    if (!slot.is_none()) {
      if (slot.write(offset, data, chain)) {
        chain = false;
        answered = true;
      }
    }
  }
  return answered;
}

std::uint8_t D002::module_id_r(std::uint16_t slot) {
  const int index = (slot >> 2) & 3;
  if (index >= kSlots || slots[index].is_none()) {
    return 0xFF;
  }
  return static_cast<std::uint8_t>(module_id_byte(slots[index].kind));
}

void D002::control_w(std::uint16_t slot, std::uint8_t data) {
  const int index = (slot >> 2) & 3;
  if (index >= kSlots) {
    return;
  }
  // The slot's module sits first in its chain: its MEI follows the D002's own.
  slots[index].mei = true;
  slots[index].control_w(data);
}

bool D002::io_read(std::uint16_t offset, std::uint8_t& data) {
  if ((offset & 0xFF) == 0x80) {
    const std::uint8_t slot_id = static_cast<std::uint8_t>(offset >> 8);
    if ((slot_id & 0xF0) == id && (slot_id & 0x03) == 0) {
      data = module_id_r(slot_id);
      return true;
    }
    return false;
  }
  return false;
}

bool D002::io_write(std::uint16_t offset, std::uint8_t data) {
  if ((offset & 0xFF) == 0x80) {
    const std::uint8_t slot_id = static_cast<std::uint8_t>(offset >> 8);
    if ((slot_id & 0xF0) == id && (slot_id & 0x03) == 0) {
      control_w(slot_id, data);
      return true;
    }
  }
  return false;
}

} // namespace vitrine::cores::kc85
