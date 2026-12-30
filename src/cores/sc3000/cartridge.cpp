// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Curt Coder
// Derived from: MAME @ db241df3f0
//               src/devices/bus/sega8/sega8_slot.cpp and rom.cpp and src/mame/sega/sg1000.cpp (the cartridge boards and
// their RAM maps)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/sc3000/cartridge.h"

#include <algorithm>

namespace vitrine::cores::sc3000 {

Mapper mapper_from_key(std::string_view key) {
  if (key == "BasicL3") {
    return Mapper::BasicL3;
  }
  if (key == "MusicEditor") {
    return Mapper::MusicEditor;
  }
  if (key == "Ram4K") {
    return Mapper::Ram4K;
  }
  if (key == "Ram8K") {
    return Mapper::Ram8K;
  }
  if (key == "Ram32K") {
    return Mapper::Ram32K;
  }
  if (key == "Othello") {
    return Mapper::Othello;
  }
  if (key == "TerebiOekaki") {
    return Mapper::TerebiOekaki;
  }
  return Mapper::Plain;
}

const char* mapper_key(Mapper mapper) {
  switch (mapper) {
  case Mapper::BasicL3:
    return "BasicL3";
  case Mapper::MusicEditor:
    return "MusicEditor";
  case Mapper::Ram4K:
    return "Ram4K";
  case Mapper::Ram8K:
    return "Ram8K";
  case Mapper::Ram32K:
    return "Ram32K";
  case Mapper::Othello:
    return "Othello";
  case Mapper::TerebiOekaki:
    return "TerebiOekaki";
  default:
    return "Plain";
  }
}

const char* mapper_name(Mapper mapper) {
  switch (mapper) {
  case Mapper::BasicL3:
    return "SC-3000 BASIC Level III (32K RAM)";
  case Mapper::MusicEditor:
    return "Sega Music Editor (32K RAM)";
  case Mapper::Ram4K:
    return "4K RAM cartridge";
  case Mapper::Ram8K:
    return "8K RAM cartridge";
  case Mapper::Ram32K:
    return "32K RAM cartridge";
  case Mapper::Othello:
    return "Othello (RAM at &8000)";
  case Mapper::TerebiOekaki:
    return "Terebi Oekaki";
  default:
    return "Plain ROM";
  }
}

Mapper guess_mapper(std::span<const std::uint8_t> image) {
  const auto at = [&](std::size_t i) { return i < image.size() ? image[i] : std::uint8_t{0}; };
  if (image.size() == 0x8000 && at(0) == 0xC3 && at(1) == 0x00 && at(2) == 0x68) {
    return Mapper::BasicL3; // BASIC Level III and III (English)
  }
  if (image.size() == 0x8000 && at(0) == 0xC3 && at(1) == 0x75 && at(2) == 0x00) {
    return Mapper::MusicEditor; // Sega Music Editor
  }
  if (image.size() == 0x8000 && at(0) == 0xF3 && at(1) == 0xED && at(2) == 0x56 && at(3) == 0xC3 &&
      at(4) == 0x68 && at(5) == 0x00 && at(0x6800) == 0xCD && at(0x6801) == 0x00 && at(0x6802) == 0x6A) {
    return Mapper::Othello;
  }
  if (image.size() == 0x2000 && at(0) == 0xF3 && at(1) == 0xED && at(2) == 0x56 && at(3) == 0x31 &&
      at(4) == 0xFF && at(5) == 0xC3 && at(6) == 0xCD && at(7) == 0x0D && at(8) == 0x02 && at(9) == 0xC3 &&
      at(10) == 0x68 && at(11) == 0x00) {
    return Mapper::TerebiOekaki;
  }
  return Mapper::Plain;
}

void Cartridge::load(std::vector<std::uint8_t> image, std::string name, Mapper mapper) {
  rom_ = std::move(image);
  name_ = std::move(name);
  mapper_ = mapper;
  switch (mapper) {
  case Mapper::BasicL3:
  case Mapper::MusicEditor:
  case Mapper::Ram32K:
    ram_.assign(0x8000, 0);
    break;
  case Mapper::Ram8K:
    ram_.assign(0x2000, 0);
    break;
  case Mapper::Ram4K:
    ram_.assign(0x1000, 0);
    break;
  case Mapper::Othello:
    ram_.assign(0x4000, 0);
    break;
  default:
    ram_.clear();
    break;
  }
}

void Cartridge::eject() {
  rom_.clear();
  ram_.clear();
  name_.clear();
  mapper_ = Mapper::Plain;
}

void Cartridge::power_on() {
  std::fill(ram_.begin(), ram_.end(), std::uint8_t{0});
  terebi_latch_ = 0;
  terebi_value_ = 0;
}

std::uint8_t Cartridge::read_low(std::uint16_t address) const {
  const auto a = static_cast<std::size_t>(address);
  switch (mapper_) {
  case Mapper::BasicL3:
  case Mapper::MusicEditor:
    if (a < 0x8000) {
      return a < rom_.size() ? rom_[a] : 0xFF;
    }
    return a < 0x8000 + ram_.size() ? ram_[a - 0x8000] : 0xFF;
  case Mapper::Ram32K:
    if (a < 0x8000) {
      return a < rom_.size() ? rom_[a] : 0xFF;
    }
    return ram_[a - 0x8000];
  case Mapper::Ram8K:
  case Mapper::Ram4K:
    if (a < 0x8000) {
      return a < rom_.size() ? rom_[a] : 0xFF;
    }
    if (a - 0x8000 < ram_.size()) {
      return ram_[a - 0x8000];
    }
    return 0xFF;
  case Mapper::Othello:
    if (a < 0x8000) {
      return a < rom_.size() ? rom_[a] : 0xFF;
    }
    if (a < 0xC000) {
      return ram_[a - 0x8000];
    }
    return 0xFF;
  case Mapper::TerebiOekaki:
    if (a < rom_.size()) {
      return rom_[a];
    }
    // The Graphic Board's converter: &8000 bit 7 is busy (clear when the sample is ready), &A000 the
    // sample; without a tablet the pen rests at the centre of the digitizer.
    if (a == 0x8000) {
      return 0x00;
    }
    if (a == 0xA000) {
      return terebi_value_;
    }
    return 0xFF;
  case Mapper::Plain:
  default:
    return a < rom_.size() ? rom_[a] : 0xFF;
  }
}

void Cartridge::write_low(std::uint16_t address, std::uint8_t value) {
  const auto a = static_cast<std::size_t>(address);
  switch (mapper_) {
  case Mapper::BasicL3:
  case Mapper::MusicEditor:
    if (a >= 0x8000 && a - 0x8000 < ram_.size()) {
      ram_[a - 0x8000] = value;
    }
    break;
  case Mapper::Ram32K:
    if (a >= 0x8000 && a - 0x8000 < ram_.size()) {
      ram_[a - 0x8000] = value;
    }
    break;
  case Mapper::Ram8K:
  case Mapper::Ram4K:
    if (a >= 0x8000 && a - 0x8000 < ram_.size()) {
      ram_[a - 0x8000] = value;
    }
    break;
  case Mapper::Othello:
    if (a >= 0x8000 && a < 0xC000) {
      ram_[a - 0x8000] = value;
    }
    break;
  case Mapper::TerebiOekaki:
    if (a == 0x6000) {
      terebi_latch_ = static_cast<std::uint8_t>(value & 1);
    } else if (a == 0xA000) {
      terebi_value_ = value;
    }
    break;
  default:
    break;
  }
}

bool Cartridge::maps_upper_ram() const {
  return mapper_ == Mapper::BasicL3 || mapper_ == Mapper::MusicEditor || mapper_ == Mapper::Ram32K;
}

std::uint8_t Cartridge::read_upper(std::uint16_t address) const {
  const auto a = static_cast<std::size_t>(address);
  return a >= 0x8000 && a - 0x8000 < ram_.size() ? ram_[a - 0x8000] : 0xFF;
}

void Cartridge::write_upper(std::uint16_t address, std::uint8_t value) {
  const auto a = static_cast<std::size_t>(address);
  if (a >= 0x8000 && a - 0x8000 < ram_.size()) {
    ram_[a - 0x8000] = value;
  }
}

void Cartridge::sync_state(emu::StateArchive& ar) {
  ar.section("cartridge", 1, [&] {
    ar.sync_vector("ram", ram_);
    ar.sync("terebi_latch", terebi_latch_);
    ar.sync("terebi_value", terebi_value_);
  });
}

} // namespace vitrine::cores::sc3000
