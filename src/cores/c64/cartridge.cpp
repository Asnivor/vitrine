// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The CRT format and the cartridge types' banking as VICE's documentation describes them (vice/doc's "CRT" and
// cartridge notes) and the cartridges' own documentation (EasyFlash's programmer's guide). Vitrine's own code; the
// freezers' parts, derived from VICE, are in freezer.cpp.

#include "cores/c64/cartridge.h"

#include <algorithm>
#include <cstring>
#include <stdexcept>

namespace vitrine::cores::c64 {

namespace {

std::uint32_t be32(std::span<const std::uint8_t> d, std::size_t at) {
  return static_cast<std::uint32_t>(d[at]) << 24 | static_cast<std::uint32_t>(d[at + 1]) << 16 |
         static_cast<std::uint32_t>(d[at + 2]) << 8 | d[at + 3];
}
std::uint16_t be16(std::span<const std::uint8_t> d, std::size_t at) {
  return static_cast<std::uint16_t>(d[at] << 8 | d[at + 1]);
}

constexpr int kFastloadCycles = 512;  // the Epyx FastLoad's capacitor, in cycles (about half a millisecond)
// the flash's busy times are counted in the C64's cycles, taken as 1 MHz (the datasheet's are typical anyway)
constexpr std::uint32_t kFlashHz = 1'000'000;

void put_be16(std::vector<std::uint8_t>& out, std::size_t at, unsigned v) {
  out[at] = static_cast<std::uint8_t>(v >> 8);
  out[at + 1] = static_cast<std::uint8_t>(v);
}
void put_be32(std::vector<std::uint8_t>& out, std::size_t at, std::uint32_t v) {
  put_be16(out, at, v >> 16);
  put_be16(out, at + 2, v & 0xFFFF);
}

} // namespace

bool Cartridge::is_crt(std::span<const std::uint8_t> image) {
  return image.size() >= 0x40 && std::memcmp(image.data(), "C64 CARTRIDGE   ", 16) == 0;
}

Cartridge Cartridge::from_image(std::span<const std::uint8_t> image, bool for_max) {
  Cartridge c;
  if (!is_crt(image) && for_max) {
    c.load_max_rom(image);
  } else if (!is_crt(image)) {
    // a raw ROM: 8K at $8000, or 16K across ROML and ROMH
    if (image.size() != 0x2000 && image.size() != 0x4000 && image.size() != 0x2002 && image.size() != 0x4002) {
      throw std::runtime_error("Not a C64 cartridge (a CRT file, or an 8K or 16K ROM image)");
    }
    const std::size_t skip = image.size() % 0x2000;  // a load address in front
    c.name_ = "Cartridge";
    c.header_exrom_ = true;
    c.header_game_ = image.size() - skip == 0x4000;
    c.chips_.push_back({0, 0x8000, std::vector<std::uint8_t>(image.begin() + static_cast<std::ptrdiff_t>(skip), image.end())});
  } else {
    const std::size_t header = be32(image, 0x10);
    c.crt_header_.assign(image.begin(), image.begin() + static_cast<std::ptrdiff_t>(std::min(image.size(), std::max<std::size_t>(header, 0x40))));
    c.type_ = static_cast<Type>(be16(image, 0x16));
    c.header_exrom_ = image[0x18] == 0;  // the lines' levels: 0 pulls low
    c.header_game_ = image[0x19] == 0;
    c.name_.assign(reinterpret_cast<const char*>(image.data() + 0x20), 32);
    c.name_.erase(std::find(c.name_.begin(), c.name_.end(), '\0'), c.name_.end());
    for (std::size_t at = std::max<std::size_t>(header, 0x40); at + 16 <= image.size();) {
      if (std::memcmp(image.data() + at, "CHIP", 4) != 0) {
        break;
      }
      const std::size_t length = be32(image, at + 4);
      const std::size_t size = be16(image, at + 14);
      if (length < 16 || at + 16 + size > image.size()) {
        throw std::runtime_error("The CRT file's CHIP packets are cut short");
      }
      Chip chip;
      chip.bank = be16(image, at + 10);
      chip.address = be16(image, at + 12);
      chip.data.assign(image.begin() + static_cast<std::ptrdiff_t>(at + 16),
                       image.begin() + static_cast<std::ptrdiff_t>(at + 16 + size));
      c.chips_.push_back(std::move(chip));
      at += length;
    }
    switch (c.type_) {
      case Type::Normal:
      case Type::ActionReplay:
      case Type::AtomicPower:
      case Type::FinalCartridge3:
      case Type::SuperSnapshot5:
      case Type::SimonsBasic:
      case Type::Ocean:
      case Type::FunPlay:
      case Type::SuperGames:
      case Type::EpyxFastload:
      case Type::C64GameSystem:
      case Type::Dinamic:
      case Type::MagicDesk:
      case Type::EasyFlash:
      case Type::MaxBasic:
      case Type::MultiMax:
      case Type::RetroReplay: break;
      default:
        throw std::runtime_error("This CRT's cartridge type (" + std::to_string(static_cast<int>(c.type_)) +
                                 ") is not emulated yet");
    }
  }
  if (c.chips_.empty()) {
    throw std::runtime_error("The cartridge has no ROM in it");
  }
  for (auto& chip : c.chips_) {
    // a 4K ROM shows twice in its 8K
    if (chip.data.size() == 0x1000) {
      chip.data.resize(0x2000);
      std::copy_n(chip.data.begin(), 0x1000, chip.data.begin() + 0x1000);
      chip.address &= 0xE000;
    }
  }
  if (for_max && std::none_of(c.chips_.begin(), c.chips_.end(), [](const Chip& chip) {
        return chip.address == 0xE000 || chip.data.size() >= 0x4000;
      })) {
    throw std::runtime_error("This cartridge is a C64's: it has no ROM at $E000, where the MAX Machine starts");
  }
  if (c.type_ == Type::EasyFlash) {
    // its two 512K flash chips, the CRT's banks in them (the rest erased)
    c.flash_lo_ = std::make_unique<devices::Am29f040>(kFlashHz);
    c.flash_hi_ = std::make_unique<devices::Am29f040>(kFlashHz);
    for (const auto& chip : c.chips_) {
      const auto at = static_cast<std::uint32_t>(chip.bank & 0x3F) << 13;
      const std::span<const std::uint8_t> data(chip.data);
      if (chip.address == 0x8000) {
        c.flash_lo_->load(data.first(std::min<std::size_t>(data.size(), 0x2000)), at);
        if (data.size() > 0x2000) {
          c.flash_hi_->load(data.subspan(0x2000, std::min<std::size_t>(data.size() - 0x2000, 0x2000)), at);
        }
      } else if (chip.address == 0xA000 || chip.address == 0xE000) {
        c.flash_hi_->load(data.first(std::min<std::size_t>(data.size(), 0x2000)), at);
      }
    }
  }
  c.power_on();
  return c;
}

// A MAX Machine cartridge's ROM without a CRT's header: 4K or 8K at the top of memory, 12K or 16K with the lower part
// at $8000, or the MultiMAX's 64 banks of 16K.
void Cartridge::load_max_rom(std::span<const std::uint8_t> image) {
  constexpr std::size_t kHalf = 0x2000;
  constexpr std::size_t kMultiMaxBank = 0x4000;
  constexpr std::size_t kMultiMaxBytes = 0x100000;
  const auto part = [&image](std::size_t at, std::size_t size) {
    const auto bytes = image.subspan(at, size);
    return std::vector<std::uint8_t>(bytes.begin(), bytes.end());
  };
  name_ = "Cartridge";
  header_exrom_ = false;
  header_game_ = true;
  switch (image.size()) {
    case 0x1000:
    case kHalf: chips_.push_back({0, 0xE000, part(0, image.size())}); break;
    case 0x3000:
    case kMultiMaxBank:
      chips_.push_back({0, 0x8000, part(0, image.size() - kHalf)});
      chips_.push_back({0, 0xE000, part(image.size() - kHalf, kHalf)});
      // MAX BASIC (its ROM is marked, as the C64's is) has RAM with it
      if (std::memcmp(image.data() + 4, "CBMBASIC", 8) == 0) {
        type_ = Type::MaxBasic;
        name_ = "MAX BASIC";
      }
      break;
    case kMultiMaxBytes:
      type_ = Type::MultiMax;
      name_ = "MultiMAX";
      for (std::size_t bank = 0; bank < kMultiMaxBytes / kMultiMaxBank; ++bank) {
        chips_.push_back({static_cast<std::uint16_t>(bank), 0x8000, part(bank * kMultiMaxBank, kMultiMaxBank)});
      }
      break;
    default:
      throw std::runtime_error("Not a MAX Machine cartridge (a CRT file, a ROM image of 4K, 8K, 12K or 16K, or the "
                               "MultiMAX's 1 MB)");
  }
}

void Cartridge::max_write(std::uint8_t value) {
  if (type_ == Type::MultiMax) {
    control_ = value;
    select(value & 0x3F);
  }
}

std::string Cartridge::type_name() const {
  switch (type_) {
    case Type::Normal: return "Normal";
    case Type::ActionReplay: return "Action Replay";
    case Type::AtomicPower: return "Atomic Power";
    case Type::RetroReplay: return "Retro Replay";
    case Type::FinalCartridge3: return "Final Cartridge III";
    case Type::SuperSnapshot5: return "Super Snapshot 5";
    case Type::SimonsBasic: return "Simons' BASIC";
    case Type::Ocean: return "Ocean";
    case Type::FunPlay: return "Fun Play / Power Play";
    case Type::SuperGames: return "Super Games";
    case Type::EpyxFastload: return "Epyx FastLoad";
    case Type::C64GameSystem: return "C64 Game System / System 3";
    case Type::Dinamic: return "Dinamic";
    case Type::MagicDesk: return "Magic Desk / Domark / HES Australia";
    case Type::EasyFlash: return "EasyFlash";
    case Type::MaxBasic: return "MAX BASIC";
    case Type::MultiMax: return "MultiMAX";
  }
  return "?";
}

int Cartridge::banks() const {
  int n = 0;
  for (const auto& c : chips_) {
    n = std::max(n, c.bank + 1);
  }
  return n;
}

std::size_t Cartridge::rom_bytes() const {
  std::size_t n = 0;
  for (const auto& c : chips_) {
    n += c.data.size();
  }
  return n;
}

void Cartridge::select(int bank) {
  bank_ = bank;
  roml_ = nullptr;
  romh_ = nullptr;
  if (flash_lo_) {
    // the EasyFlash: every bank is there in the flash (erased ones read $FF)
    roml_ = flash_lo_->data() + flash_address(0);
    romh_ = flash_hi_->data() + flash_address(0);
    changed = true;
    return;
  }
  for (const auto& c : chips_) {
    if (c.bank != bank) {
      continue;
    }
    if (c.address == 0x8000) {
      roml_ = c.data.data();
      if (c.data.size() >= 0x4000) {
        romh_ = c.data.data() + 0x2000;
      }
    } else if (c.address == 0xA000 || c.address == 0xE000) {
      romh_ = c.data.data();
    }
  }
  if (type_ == Type::Ocean && romh_ == nullptr) {
    // a 256K Ocean cartridge keeps its $A000 halves as banks 16-31 (bank n's ROMH is chip n + 16); a 128K one in
    // 16K mode shows the same bank at both
    for (const auto& c : chips_) {
      if (c.bank == bank + 16 && c.address == 0xA000) {
        romh_ = c.data.data();
      }
    }
    if (romh_ == nullptr) {
      romh_ = roml_;
    }
  }
  changed = true;
}

void Cartridge::set_lines(bool exrom, bool game) {
  if (exrom != exrom_ || game != game_) {
    exrom_ = exrom;
    game_ = game;
    changed = true;
  }
}

void Cartridge::reset() {
  control_ = 0;
  ram_.fill(0);
  fastload_cycles_ = 0;
  select(0);
  switch (type_) {
    case Type::MaxBasic:
    case Type::MultiMax: set_lines(false, true); break;  // Ultimax
    case Type::EasyFlash:
      // the boot jumper: GAME low, EXROM high: Ultimax, from ROMH's reset vector
      set_lines(false, true);
      break;
    case Type::EpyxFastload:
      set_lines(true, false);  // charged at power on, and soon dropping unless read
      fastload_cycles_ = kFastloadCycles;
      break;
    case Type::SimonsBasic:
      set_lines(true, true);  // 16K
      break;
    case Type::ActionReplay:
    case Type::AtomicPower:
    case Type::FinalCartridge3:
    case Type::RetroReplay:
    case Type::SuperSnapshot5:
      freezer_reset();
      break;
    default:
      set_lines(header_exrom_, header_game_);
      break;
  }
  changed = true;
}

std::uint8_t Cartridge::peek_io1(std::uint16_t address, std::uint8_t bus) const {
  if (type_ == Type::RetroReplay) {
    return rr_peek_io(address & 0xFEFF, bus);  // ($DE00)
  }
  return freezer() ? freezer_peek_io1(address, bus) : bus;
}

std::uint8_t Cartridge::peek_io2(std::uint16_t address, std::uint8_t bus) const {
  address |= 0x0100;  // ($DF00 whatever the caller passed)
  switch (type_) {
    case Type::ActionReplay:
    case Type::AtomicPower:
    case Type::FinalCartridge3: return freezer_peek_io2(address, bus);
    case Type::RetroReplay: return rr_peek_io(address, bus);
    case Type::EasyFlash: return ram_[address & 0xFF];
    case Type::EpyxFastload: return roml_ != nullptr ? roml_[0x1F00 | (address & 0xFF)] : bus;
    default: return bus;
  }
}

std::uint8_t Cartridge::read_io1(std::uint16_t address, std::uint8_t bus) {
  switch (type_) {
    case Type::C64GameSystem: select(0); break;  // a read: bank 0
    case Type::Dinamic: select(address & 0x0F); break;
    case Type::SimonsBasic: set_lines(true, false); break;  // a read: 8K (BASIC's own ROM back at $A000)
    case Type::EpyxFastload:
      fastload_cycles_ = kFastloadCycles;
      set_lines(true, false);
      break;
    case Type::ActionReplay:
    case Type::AtomicPower:
    case Type::FinalCartridge3:
    case Type::SuperSnapshot5: return freezer_read_io1(address, bus);
    default: break;
  }
  return peek_io1(address, bus);
}

std::uint8_t Cartridge::read_io2(std::uint16_t address, std::uint8_t bus) { return peek_io2(address, bus); }

void Cartridge::write_io1(std::uint16_t address, std::uint8_t value) {
  switch (type_) {
    case Type::ActionReplay:
    case Type::AtomicPower:
    case Type::SuperSnapshot5: freezer_write_io1(address, value); break;
    case Type::RetroReplay: rr_write_io(address, value); break;
    case Type::Ocean: select(value & 0x3F); break;
    case Type::MultiMax:
      if ((control_ & 0x80) == 0) {  // (bit 7 shuts the register until a reset)
        control_ = value;
        select(value & 0x3F);
      }
      break;
    case Type::MagicDesk:
      select(value & 0x7F);
      set_lines((value & 0x80) == 0, false);  // bit 7: the cartridge off
      break;
    case Type::C64GameSystem: select(address & 0x3F); break;
    case Type::SimonsBasic: set_lines(true, true); break;  // a write: 16K
    case Type::FunPlay:
      if ((value & 0xC6) == 0x86) {
        set_lines(false, false);  // off
      } else {
        select(((value >> 3) & 7) | ((value & 1) << 3));
        set_lines(true, false);
      }
      break;
    case Type::EasyFlash:
      if ((address & 0x02) == 0) {
        select(value & 0x3F);  // $DE00: the bank
      } else {
        // $DE02: bit 0 GAME (when bit 2 says so; else the boot jumper's), bit 1 EXROM, bit 7 the LED
        control_ = value;
        const bool game = (value & 0x04) != 0 ? (value & 0x01) != 0 : true;
        set_lines((value & 0x02) != 0, game);
      }
      break;
    default: break;
  }
}

void Cartridge::write_io2(std::uint16_t address, std::uint8_t value) {
  switch (type_) {
    case Type::ActionReplay:
    case Type::AtomicPower:
    case Type::FinalCartridge3: freezer_write_io2(address, value); break;
    case Type::RetroReplay: rr_write_io(address, value); break;
    case Type::EasyFlash: ram_[address & 0xFF] = value; break;
    case Type::SuperGames:
      if ((control_ & 0x08) == 0) {  // (bit 3 locks the register until a reset)
        control_ = value;
        select(value & 0x03);
        if ((value & 0x04) != 0) {
          set_lines(false, false);
        } else {
          set_lines(true, true);
        }
      }
      break;
    default: break;
  }
}

void Cartridge::roml_read() {
  if (type_ == Type::EpyxFastload) {
    fastload_cycles_ = kFastloadCycles;
  }
}

std::uint8_t Cartridge::flash_read(bool romh, std::uint16_t address) {
  auto& chip = romh ? *flash_hi_ : *flash_lo_;
  const auto v = chip.read(flash_address(address));
  flash_update();
  return v;
}

void Cartridge::flash_tick() {
  flash_lo_->tick();
  flash_hi_->tick();
  flash_update();
}

void Cartridge::flash_update() {
  flash_busy_ = flash_lo_->busy() || flash_hi_->busy();
  flash_status_ = !flash_lo_->reads_array() || !flash_hi_->reads_array();
}

bool Cartridge::flash_written() const { return flash_lo_ && (flash_lo_->written() || flash_hi_->written()); }

// The CRT as it came in, its CHIP packets made again from the flash: every bank either chip holds anything in (an
// erased bank left out, as EasyFlash CRTs do), ROML's at $8000 and ROMH's at $A000.
std::vector<std::uint8_t> Cartridge::to_crt() const {
  std::vector<std::uint8_t> out = crt_header_;
  if (!flash_lo_) {
    return out;
  }
  for (int bank = 0; bank < 64; ++bank) {
    for (const auto* chip : {flash_lo_.get(), flash_hi_.get()}) {
      const std::uint8_t* d = chip->data() + (static_cast<std::size_t>(bank) << 13);
      if (std::all_of(d, d + 0x2000, [](std::uint8_t b) { return b == 0xFF; })) {
        continue;
      }
      const std::size_t at = out.size();
      out.resize(at + 0x10);
      std::memcpy(out.data() + at, "CHIP", 4);
      put_be32(out, at + 4, 0x2010);
      put_be16(out, at + 8, 2);  // flash
      put_be16(out, at + 10, static_cast<unsigned>(bank));
      put_be16(out, at + 12, chip == flash_lo_.get() ? 0x8000 : 0xA000);
      put_be16(out, at + 14, 0x2000);
      out.insert(out.end(), d, d + 0x2000);
    }
  }
  return out;
}

void Cartridge::sync_state(emu::StateArchive& ar) {
  ar.section("Cartridge", 5, [&] {
    int bank = bank_;
    ar.sync("bank", bank);
    ar.sync("exrom", exrom_);
    ar.sync("game", game_);
    ar.sync("control", control_);
    ar.sync_array("ram", std::span(ram_));
    ar.sync("fastload", fastload_cycles_);
    if (ar.section_version() >= 2) {
      // the freezers'
      ar.sync_vector("cart_ram", cart_ram_);
      ar.sync("export_ram", export_ram_);
      ar.sync("active", active_);
      ar.sync("register_visible", register_visible_);
      ar.sync("register", register_);
      ar.sync("nmi", nmi_);
      ar.sync("vic_off", vic_off_);
      ar.sync("freeze_cycles", freeze_cycles_);
    }
    if (ar.section_version() >= 3) {
      // the Retro Replay's
      ar.sync("frozen", frozen_);
      ar.sync("allow_bank", allow_bank_);
      ar.sync("no_freeze", no_freeze_);
      ar.sync("reu_mapping", reu_mapping_);
      ar.sync("write_once", write_once_);
    }
    if (ar.section_version() >= 4) {
      ar.sync("ram_at_a000", ram_at_a000_);  // the Atomic Power's
    }
    if (ar.section_version() >= 5 && flash_lo_) {
      // the EasyFlash's flash: what was written to it, and a command under way
      flash_lo_->sync_state(ar, "flash_roml");
      flash_hi_->sync_state(ar, "flash_romh");
      if (ar.is_reading()) {
        flash_update();
      }
    }
    if (ar.is_reading()) {
      if (freezer()) {
        const bool vic_off = vic_off_;
        set_mode(current_mode(), bank, export_ram_);
        vic_off_ = vic_off;
      } else {
        select(bank);
      }
    }
  });
}

} // namespace vitrine::cores::c64
