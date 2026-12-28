// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 1995-2026 Bradford W. Mott, Stephen Anthony and the Stella Team (GPL-2.0-or-later)
// Derived from: Stella @ c0541eba79 src/emucore/Cart*.{cxx,hxx}
// Modifications: Copyright (C) 2026 Vitrine contributors: see cartridge.h.

#include "cores/atari2600/cartridge.h"

#include <algorithm>
#include <bit>

namespace vitrine::cores::atari2600 {
namespace {

constexpr std::size_t k1K = 0x400;
constexpr std::size_t k2K = 0x800;
constexpr std::size_t k4K = 0x1000;
constexpr std::uint16_t kCartridgeBit = 0x1000;
constexpr std::uint16_t kWindow = 0x0FFF;

constexpr std::array<KindInfo, 38> kKinds = {{
    {Kind::Plain, "4k", "Up to 4K"},
    {Kind::PlainRam, "4ksc", "4K with RAM"},
    {Kind::F8, "f8", "F8: Atari 8K"},
    {Kind::F8Sc, "f8sc", "F8SC: Atari 8K, Superchip"},
    {Kind::F6, "f6", "F6: Atari 16K"},
    {Kind::F6Sc, "f6sc", "F6SC: Atari 16K, Superchip"},
    {Kind::F4, "f4", "F4: Atari 32K"},
    {Kind::F4Sc, "f4sc", "F4SC: Atari 32K, Superchip"},
    {Kind::F0, "f0", "F0: Megaboy 64K"},
    {Kind::Ef, "ef", "EF: 64K"},
    {Kind::EfSc, "efsc", "EFSC: 64K, Superchip"},
    {Kind::Df, "df", "DF: 128K"},
    {Kind::DfSc, "dfsc", "DFSC: 128K, Superchip"},
    {Kind::Bf, "bf", "BF: 256K"},
    {Kind::BfSc, "bfsc", "BFSC: 256K, Superchip"},
    {Kind::Fa, "fa", "FA: CBS RAM Plus"},
    {Kind::Fa2, "fa2", "FA2: 24K to 28K, RAM Plus"},
    {Kind::Fc, "fc", "FC: Amiga"},
    {Kind::Jane, "jane", "Coleco 16K"},
    {Kind::E0, "e0", "E0: Parker Brothers"},
    {Kind::E7, "e7", "E7: M Network"},
    {Kind::Fe, "fe", "FE: Activision"},
    {Kind::Tigervision, "3f", "3F: Tigervision"},
    {Kind::TigervisionRam, "3e", "3E: Tigervision with RAM"},
    {Kind::ThreeEPlus, "3e+", "3E+: 1K banks and RAM"},
    {Kind::Ua, "ua", "UA Limited"},
    {Kind::UaSwapped, "uasw", "UA, banks swapped"},
    {Kind::Econobank, "0840", "0840: Econobanking"},
    {Kind::Fotomania, "0fa0", "0FA0: Fotomania"},
    {Kind::Brazil, "03e0", "03E0: Brazilian 8K"},
    {Kind::Superbank, "sb", "SB: Superbanking"},
    {Kind::X07, "x07", "X07: 64K"},
    {Kind::TvBoy, "tvboy", "TV Boy 512K"},
    {Kind::CommaVid, "cv", "CommaVid, with RAM"},
    {Kind::Wickstead, "wd", "Wickstead Design"},
    {Kind::FourA50, "4a50", "4A50: 128K and 32K of RAM"},
    {Kind::Dpc, "dpc", "DPC: Pitfall II"},
    {Kind::Supercharger, "ar", "Supercharger"},
}};

// The cartridges of 4K banks that an access to one of a row of addresses switches.
struct Row {
  std::uint16_t first = 0;
  std::uint16_t last = 0; // 0: not one of these
};
constexpr Row switch_row(Kind kind) {
  switch (kind) {
  case Kind::F8:
  case Kind::F8Sc:
  case Kind::Dpc:
    return {0xFF8, 0xFF9};
  case Kind::F6:
  case Kind::F6Sc:
    return {0xFF6, 0xFF9};
  case Kind::F4:
  case Kind::F4Sc:
    return {0xFF4, 0xFFB};
  case Kind::Fa:
    return {0xFF8, 0xFFA};
  case Kind::Fa2:
    return {0xFF5, 0xFFB};
  case Kind::Ef:
  case Kind::EfSc:
    return {0xFE0, 0xFEF};
  case Kind::Df:
  case Kind::DfSc:
    return {0xFC0, 0xFDF};
  case Kind::Bf:
  case Kind::BfSc:
    return {0xF80, 0xFBF};
  default:
    return {};
  }
}

constexpr std::size_t start_bank(Kind kind, std::size_t banks) {
  switch (kind) {
  case Kind::F8:
  case Kind::F8Sc:
  case Kind::Dpc:
  case Kind::Ef:
  case Kind::Bf:
  case Kind::Jane:
  case Kind::Fotomania:
    return 1;
  case Kind::Fa:
    return 2;
  case Kind::F0:
  case Kind::EfSc:
  case Kind::Df:
  case Kind::DfSc:
  case Kind::BfSc:
    return 15;
  case Kind::Superbank:
    return banks - 1;
  default:
    return 0;
  }
}

constexpr std::size_t superchip_size(Kind kind) {
  switch (kind) {
  case Kind::PlainRam:
  case Kind::F8Sc:
  case Kind::F6Sc:
  case Kind::F4Sc:
  case Kind::EfSc:
  case Kind::DfSc:
  case Kind::BfSc:
    return 0x80;
  case Kind::Fa:
  case Kind::Fa2:
    return 0x100;
  case Kind::Wickstead:
    return 0x40;
  case Kind::CommaVid:
    return k1K;
  default:
    return 0;
  }
}

// The bank's size as a power of two, of those that don't switch 4K at once.
constexpr std::size_t bank_shift(Kind kind) {
  switch (kind) {
  case Kind::E0:
  case Kind::Brazil:
  case Kind::Wickstead:
  case Kind::ThreeEPlus:
    return 10;
  case Kind::Tigervision:
  case Kind::TigervisionRam:
  case Kind::E7:
    return 11;
  default:
    return 12;
  }
}

// 3E and 3E+ have RAM to bank as well, numbered on from the ROM's banks.
constexpr bool banks_ram(Kind kind) { return kind == Kind::TigervisionRam || kind == Kind::ThreeEPlus; }

// E7: 1K in the first window, and four pages of 256 bytes for the second.
constexpr std::size_t kE7Pages = k1K;

// Which quarter of the Wickstead cartridge each window shows, for each of its eight settings.
constexpr std::array<std::array<std::uint8_t, 4>, 8> kWickstead = {{
    {0, 0, 1, 3},
    {0, 1, 2, 3},
    {4, 5, 6, 7},
    {7, 4, 2, 3},
    {0, 0, 6, 7},
    {0, 1, 7, 6},
    {2, 3, 4, 5},
    {6, 0, 5, 1},
}};
constexpr std::uint8_t kNonePending = 0xFF;

// ---- 4A50 ----
constexpr std::size_t k4a50Rom = 0x20000;
constexpr std::uint16_t kIsRam = 0x8000; // in a window's number, which otherwise counts 256 bytes

// ---- the DPC ----
constexpr std::size_t kDpcDisplay = 2 * k4K;
constexpr std::size_t kDpcDisplaySize = k2K;
constexpr std::int64_t kDpcPitch = 20000;     // its own oscillator, in Hz (Stella's measure of the cartridges)
constexpr std::int64_t kCpuClock = 1'193'182; // of the console it was made for

// ---- the Supercharger ----
constexpr std::size_t kLoadSize = 8448; // 6K, room for the program, and a page that tells of it
constexpr std::size_t kLoadData = 0x1800;
constexpr std::size_t kLoadHeader = 0x2000;
constexpr std::size_t kLoadNumber = 5; // in the header
constexpr std::size_t kPage = 0x100;
constexpr std::uint8_t kChecksum = 0x55;
constexpr std::uint8_t kSuperchargerRom = 3;
// Which 2K shows in each half, by three bits of the configuration.
constexpr std::array<std::array<std::uint8_t, 2>, 8> kSuperchargerBanks = {{
    {2, 3},
    {0, 3},
    {2, 0},
    {0, 2},
    {2, 3},
    {1, 3},
    {2, 1},
    {1, 2},
}};

// What a load without a header of its own is taken to be: all 24 pages in order, started at FA AC.
constexpr std::array<std::uint8_t, 8> kPlainHeader = {0xAC, 0xFA, 0x0F, 0x18, 0x62, 0x00, 0x24, 0x02};

// Our own stand-in for the Supercharger's 2K of program, which reads tapes. The programs on them enter it in two ways:
// by the reset, for load 0, and at F800h for another load, whose number they leave at FAh. It asks for the load by
// reading F850h (see supercharger_load), and starts it as the original does: from FAh, since the switch takes
// the program itself away, with the stack at its top.
constexpr std::array<std::uint8_t, 0x55> kProgram = {
    0xA5, 0xFA,       // F800  LDA $FA        another load
    0x85, 0x80,       //       STA $80
    0x4C, 0x14, 0xF8, //       JMP $F814
    0xFF, 0xFF, 0xFF, //
    0x78,             // F80A  SEI            the reset
    0xD8,             //       CLD
    0xA2, 0x00,       //       LDX #0
    0x8A,             //       TXA
    0x95, 0x00,       // F80F  STA $00,X
    0xE8,             //       INX
    0xD0, 0xFB,       //       BNE $F80F
    0xA2, 0x03,       // F814  LDX #3         the last two instructions, put in RAM
    0xBD, 0x4C, 0xF8, // F816  LDA $F84C,X
    0x95, 0xFA,       //       STA $FA,X
    0xCA,             //       DEX
    0x10, 0xF8,       //       BPL $F816
    0xAD, 0x50, 0xF8, //       LDA $F850      now it is loaded: FEh its start, 80h how it is switched
    0xA2, 0x1C,       //       LDX #$1C       the picture's and the sound's registers are left at rest
    0xA9, 0x00,       //       LDA #0
    0x95, 0x04,       // F825  STA $04,X
    0xCA,             //       DEX
    0x10, 0xFB,       //       BPL $F825
    0xA6, 0x80,       //       LDX $80
    0xDD, 0x00, 0xF0, //       CMP $F000,X
    0xA9, 0x9A,       //       LDA #$9A
    0xA2, 0xFF,       //       LDX #$FF
    0xA0, 0x00,       //       LDY #0
    0x9A,             //       TXS
    0x4C, 0xFA, 0x00, //       JMP $00FA
    0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, //
    0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF,       //
    0xCD, 0xF8, 0xFF, // F84C  CMP $FFF8      switches; it is followed by the start's address at FEh
    0x4C,             //       JMP
    0xFF, 0xFF, 0xFF, 0xFF, 0xFF,
};
constexpr std::uint16_t kAskForLoad = 0x1850;
constexpr std::uint16_t kSuperchargerReset = 0xF80A;

std::uint8_t sum(std::span<const std::uint8_t> bytes) {
  unsigned total = 0;
  for (const std::uint8_t byte : bytes) {
    total += byte;
  }
  return static_cast<std::uint8_t>(total);
}

} // namespace

std::span<const KindInfo> kinds() { return kKinds; }

Cartridge::Cartridge() = default;

// ---- the image ----

void Cartridge::eject() {
  rom_.clear();
  whole_.clear();
  games_ = 1;
  game_ = 0;
  kind_ = Kind::Plain;
}

void Cartridge::insert(std::span<const std::uint8_t> image, Kind kind, std::size_t games) {
  kind_ = kind;
  games_ = std::max<std::size_t>(games, 1);
  game_ = 0;
  started_ = false;
  shift_ = bank_shift(kind);
  ram_size_ = superchip_size(kind);
  ram_write_high_ = kind == Kind::CommaVid || kind == Kind::Wickstead;
  whole_.assign(image.begin(), image.end());
  if (kind == Kind::Supercharger) {
    const std::size_t loads = std::max<std::size_t>((image.size() + kLoadSize - 1) / kLoadSize, 1);
    whole_.resize(loads * kLoadSize, 0);
    if (image.size() <= kLoadHeader) {
      std::copy(kPlainHeader.begin(), kPlainHeader.end(), whole_.begin() + kLoadHeader);
      for (std::size_t page = 0; page < kLoadData / kPage; ++page) {
        const auto place = static_cast<std::uint8_t>((page % 8) << 2 | page / 8);
        const std::uint8_t data = sum(std::span(whole_).subspan(page * kPage, kPage));
        whole_[kLoadHeader + 16 + page] = place;
        whole_[kLoadHeader + 64 + page] = static_cast<std::uint8_t>(kChecksum - data - place);
      }
    }
    rom_.assign(k2K, 0xFF);
    std::copy(kProgram.begin(), kProgram.end(), rom_.begin());
    for (std::size_t vector = k2K - 4; vector < k2K; vector += 2) {
      rom_[vector] = static_cast<std::uint8_t>(kSuperchargerReset & 0xFF);
      rom_[vector + 1] = static_cast<std::uint8_t>(kSuperchargerReset >> 8);
    }
    // A tape goes on with other games, or tastes of them, each of which begins with a load 0.
    games_ = 0;
    for (std::size_t load = 0; load < loads; ++load) {
      games_ += whole_[load * kLoadSize + kLoadHeader + kLoadNumber] == 0 ? 1 : 0;
    }
    games_ = std::max<std::size_t>(games_, 1);
    return;
  }
  take_game();
}

void Cartridge::take_game() {
  if (kind_ == Kind::Supercharger) {
    return;
  }
  const std::size_t size = whole_.size() / games_;
  const auto first = whole_.begin() + static_cast<std::ptrdiff_t>(size * (game_ % games_));
  rom_.assign(first, first + static_cast<std::ptrdiff_t>(size));
  if (kind_ == Kind::Fa2 && rom_.size() >= 29 * k1K) {
    rom_.assign(rom_.begin() + k1K, rom_.begin() + 29 * k1K); // its first 1K is for the Harmony's processor
  }
  if (rom_.empty()) {
    return;
  }
  if (kind_ == Kind::FourA50 || rom_.size() < k4K) {
    // It repeats over the whole space
    const std::size_t full = kind_ == Kind::FourA50 ? k4a50Rom : k4K;
    const std::size_t piece = std::min(std::bit_ceil(rom_.size()), full);
    rom_.resize(full, 0);
    for (std::size_t offset = piece; offset < full; ++offset) {
      rom_[offset] = rom_[offset - piece];
    }
  }
}

void Cartridge::power_on() {
  if (started_ && games_ > 1) {
    game_ = static_cast<std::uint32_t>((game_ + 1) % games_);
    take_game();
  }
  started_ = true;
  ram_.fill(0);
  cycles_ = 0;
  latch_ = 0;
  watching_ = false;
  pending_bank_ = kNonePending;
  pending_since_ = 0;
  last_value_ = 0xFF;
  last_address_ = 0xFFFF;
  tops_.fill(0);
  bottoms_.fill(0);
  counters_.fill(0);
  flags_.fill(0);
  music_.fill(0);
  random_ = 1;
  music_at_ = 0;
  music_part_ = 0;
  accessed_ = 0;
  accesses_ = 0;
  held_at_ = 0;
  write_pending_ = false;
  banks_.fill(0);
  if (rom_.empty()) {
    return;
  }

  switch (kind_) {
  case Kind::E0:
  case Kind::Brazil:
    banks_ = {4, 5, 6, 7};
    break;
  case Kind::Wickstead:
    select(0, 0);
    break;
  case Kind::Tigervision:
  case Kind::TigervisionRam:
    banks_ = {0, static_cast<std::uint16_t>(rom_banks() - 1), 0, 0};
    break;
  case Kind::ThreeEPlus:
    break;
  case Kind::E7:
    banks_ = {0, static_cast<std::uint16_t>(rom_banks() - 1), 0, 0};
    break;
  case Kind::CommaVid:
    if (whole_.size() == k4K) {
      std::copy_n(whole_.begin(), k1K, ram_.begin()); // a dump with its RAM
    }
    break;
  case Kind::Supercharger:
    supercharger_banks(0);
    break;
  case Kind::FourA50:
    break;
  default:
    select(0, start_bank(kind_, rom_banks()));
    break;
  }
}

// ---- the banks ----

void Cartridge::select(std::size_t segment, std::size_t bank) {
  if (kind_ == Kind::Wickstead) {
    for (std::size_t window = 0; window < kSegments; ++window) {
      banks_[window] = kWickstead[bank % kWickstead.size()][window];
    }
    return;
  }
  const std::size_t rom = kind_ == Kind::Dpc ? 2 : std::max<std::size_t>(rom_banks(), 1);
  if (banks_ram(kind_) && bank >= rom) {
    const std::size_t ram_banks = kMostRam >> (shift_ - 1);
    bank = rom + (bank - rom) % ram_banks;
  } else {
    bank %= rom;
  }
  banks_[segment] = static_cast<std::uint16_t>(bank);
}

// What an access in the cartridge's own 4K switches.
void Cartridge::switch_by(std::uint16_t address, std::uint8_t value) {
  const std::uint16_t place = address & kWindow;
  if (const Row row = switch_row(kind_); row.last != 0) {
    if (place >= row.first && place <= row.last) {
      select(0, static_cast<std::size_t>(place - row.first));
    }
    return;
  }
  switch (kind_) {
  case Kind::F0:
    if (place == 0xFF0) {
      select(0, (banks_[0] + std::size_t{1}) & 0x0F);
    }
    break;
  case Kind::Fc:
    if (place == 0xFFC) {
      select(0, latch_);
    }
    break;
  case Kind::Jane:
    if (place == 0xFF0 || place == 0xFF1) {
      select(0, place & 1u);
    } else if (place == 0xFF8 || place == 0xFF9) {
      select(0, 2 + (place & 1u));
    }
    break;
  case Kind::E0:
    if (place >= 0xFE0 && place <= 0xFF7) {
      select(static_cast<std::size_t>((place - 0xFE0) >> 3), place & 7u);
    }
    break;
  case Kind::E7:
    if (place >= 0xFE0 && place <= 0xFE7) {
      constexpr std::array<std::uint8_t, 8> kOf12K = {0, 1, 0, 1, 2, 3, 4, 5};
      const std::size_t number = place & 7u;
      if (rom_banks() == 4) {
        if (number >= 4) {
          select(0, number - 4);
        }
      } else {
        select(0, rom_banks() == 6 ? kOf12K[number] : number);
      }
    } else if (place >= 0xFE8 && place <= 0xFEB) {
      banks_[2] = place & 3u;
    }
    break;
  case Kind::TvBoy:
    if (place >= 0x800 && place <= 0x87F && !watching_) {
      select(0, place & 0x7Fu);
      watching_ = banks_[0] != 0;
    }
    break;
  case Kind::Fe:
    if (watching_) {
      select(0, static_cast<std::size_t>((value >> 5) ^ 7));
      watching_ = false;
    }
    break;
  default:
    break;
  }
}

void Cartridge::watch(std::uint16_t address, std::uint8_t value, bool write) {
  count_access(address);
  switch (kind_) {
  case Kind::Fe:
    // A call or a return goes over 01FEh, and the address's high byte is the next thing on the bus
    if (watching_) {
      switch_by(address, value);
    } else {
      watching_ = address == 0x01FE;
    }
    break;
  case Kind::Tigervision:
    if (write && address <= 0x3F) {
      select(0, value % std::max<std::size_t>(rom_banks(), 1));
    }
    break;
  case Kind::TigervisionRam:
  case Kind::ThreeEPlus:
    if (write && (address == 0x3E || address == 0x3F)) {
      const bool quarters = kind_ == Kind::ThreeEPlus;
      const std::size_t bank = quarters ? value & 0x3Fu : value;
      const std::size_t segment = quarters ? value >> 6 : 0;
      if (address == 0x3E) {
        select(segment, rom_banks() + bank);
      } else {
        select(segment, bank % std::max<std::size_t>(rom_banks(), 1));
      }
    }
    break;
  case Kind::Ua:
  case Kind::UaSwapped:
    if ((address & 0x1260) == 0x0220 || (address & 0x1260) == 0x0240) {
      select(0, ((address & 0x40) != 0) != (kind_ == Kind::UaSwapped) ? 1 : 0);
    }
    break;
  case Kind::Econobank:
    if ((address & 0x1800) == 0x0800) {
      select(0, (address & 0x40) != 0 ? 1 : 0);
    }
    break;
  case Kind::Fotomania:
    if ((address & 0x16E0) == 0x06A0) {
      select(0, 0);
    } else if ((address & 0x16E0) == 0x06C0) {
      select(0, 1);
    }
    break;
  case Kind::Brazil:
    if (address >= 0x380 && address <= 0x3FF) {
      for (std::size_t segment = 0; segment < 3; ++segment) {
        if (((address >> (4 + segment)) & 1) == 0) {
          select(segment, address & 7u);
        }
      }
    }
    break;
  case Kind::Superbank:
    if ((address & 0x1800) == 0x0800) {
      select(0, address & (rom_banks() - 1));
    }
    break;
  case Kind::X07:
    if ((address & 0x180F) == 0x080D) {
      select(0, (address & 0xF0u) >> 4);
    } else if ((address & 0x1880) == 0 && (banks_[0] & 0x0E) == 0x0E) {
      select(0, ((address & 0x40u) >> 6) | 0x0Eu);
    }
    break;
  case Kind::Wickstead:
    if (!write && (address & 0xFF) >= 0x30 && (address & 0xFF) <= 0x3F) {
      pending_since_ = cycles_;
      pending_bank_ = address & 0x0F;
    }
    break;
  case Kind::FourA50:
    switch_4a50(address, value);
    end_4a50(address, value);
    break;
  default:
    break;
  }
}

// ---- reading and writing ----

Cartridge::RamPlace Cartridge::ram_place(std::uint16_t address) const {
  const std::size_t place = address & kWindow;
  if (banks_ram(kind_)) {
    const std::size_t segment = place >> shift_;
    const std::size_t bank = banks_[segment];
    if (bank < rom_banks()) {
      return {};
    }
    const std::size_t half = std::size_t{1} << (shift_ - 1);
    return {true, (place & half) != 0, ((bank - rom_banks()) * half + (place & (half - 1))) % kMostRam};
  }
  if (kind_ == Kind::E7) {
    if (banks_[0] == rom_banks() - 1 && place < k2K) {
      return {true, place < k1K, place & (k1K - 1)};
    }
    if (place >= 0x800 && place < 0xA00) {
      return {true, place < 0x900, (kE7Pages + banks_[2] * kPage + (place & (kPage - 1))) % kMostRam};
    }
    return {};
  }
  if (place < 2 * ram_size_) {
    return {true, (place >= ram_size_) == ram_write_high_, place & (ram_size_ - 1)};
  }
  return {};
}

std::uint8_t Cartridge::mapped(std::uint16_t address) const {
  const std::size_t place = address & kWindow;
  if (kind_ == Kind::FourA50) {
    constexpr std::size_t kLast = 0x1FF00;
    constexpr std::size_t kUpper = 0x10000;
    if (place >= 0xF00) {
      return rom_at(kLast + (place & 0xFF));
    }
    const std::size_t window = place < 0x800 ? 0 : place < 0xE00 ? 1 : 2;
    const std::size_t inside = window == 2 ? place & 0xFF : place & 0x7FF;
    const std::size_t from = std::size_t{banks_[window] & 0x7FFFu} * kPage + inside;
    if ((banks_[window] & kIsRam) != 0) {
      return ram_[from % kMostRam];
    }
    return rom_at((window == 0 ? from : from + kUpper) % k4a50Rom);
  }
  if (kind_ == Kind::Supercharger) {
    const std::size_t bank = banks_[place >> 11];
    const std::size_t inside = place & (k2K - 1);
    return bank == kSuperchargerRom ? rom_[inside] : ram_[(bank * k2K + inside) % kMostRam];
  }
  const std::size_t segment = place >> shift_;
  return rom_at((std::size_t{banks_[segment]} << shift_) + (place & ((std::size_t{1} << shift_) - 1)));
}

std::uint8_t Cartridge::peek(std::uint16_t address) const {
  if (rom_.empty()) {
    return 0xFF;
  }
  const RamPlace ram = ram_place(address);
  return ram.in_ram ? ram_[ram.offset] : mapped(address);
}

std::uint8_t Cartridge::read(std::uint16_t address, std::uint8_t bus) {
  if (rom_.empty()) {
    return bus;
  }
  count_access(address);
  if (kind_ == Kind::Supercharger) {
    if ((address & 0x1FFF) == kAskForLoad && banks_[1] == kSuperchargerRom) {
      supercharger_load(console_ram_ != nullptr ? console_ram_[0] : std::uint8_t{0});
      return mapped(address);
    }
    supercharger_access(address);
    return mapped(address);
  }
  if (kind_ == Kind::Dpc) {
    dpc_random();
    if ((address & kWindow) < 0x40) {
      return dpc_read(address);
    }
  }
  if (kind_ == Kind::Wickstead && pending_bank_ != kNonePending && cycles_ > pending_since_ + 3) {
    select(0, pending_bank_);
    pending_bank_ = kNonePending;
  }
  if (kind_ != Kind::Fe) {
    switch_by(address, bus);
  }
  if (const RamPlace ram = ram_place(address); ram.in_ram) {
    if (ram.write_port) {
      ram_[ram.offset] = bus; // the RAM is written whatever the CPU meant
      return bus;
    }
    return ram_[ram.offset];
  }
  const std::uint8_t value = mapped(address);
  if (kind_ == Kind::Fe) {
    switch_by(address, value);
  } else if (kind_ == Kind::FourA50) {
    end_4a50(address, value);
  }
  return value;
}

void Cartridge::write(std::uint16_t address, std::uint8_t value) {
  if (rom_.empty()) {
    return;
  }
  count_access(address);
  const std::uint16_t place = address & kWindow;
  switch (kind_) {
  case Kind::Supercharger:
    supercharger_access(address);
    return;
  case Kind::Dpc:
    dpc_random();
    if (place < 0x80) {
      dpc_write(address, value);
      return;
    }
    break;
  case Kind::Fc:
    if (place == 0xFF8) {
      latch_ = value & 3;
      return;
    }
    if (place == 0xFF9) {
      const std::size_t banks = rom_banks();
      const std::size_t high = std::size_t{value} << 2;
      latch_ = static_cast<std::uint8_t>(high < banks ? (latch_ + high) % banks : value % banks);
      return;
    }
    break;
  case Kind::FourA50:
    if (place < 0xF00) {
      const std::size_t window = place < 0x800 ? 0 : place < 0xE00 ? 1 : 2;
      if ((banks_[window] & kIsRam) != 0) {
        const std::size_t inside = window == 2 ? place & 0xFFu : place & 0x7FFu;
        ram_[(std::size_t{banks_[window] & 0x7FFFu} * kPage + inside) % kMostRam] = value;
      }
    }
    end_4a50(address, value);
    return;
  default:
    break;
  }
  switch_by(address, value);
  if (const RamPlace ram = ram_place(address); ram.in_ram && ram.write_port) {
    ram_[ram.offset] = value;
  }
}

// ---- 4A50, which switches in many ways ----

void Cartridge::switch_4a50(std::uint16_t address, std::uint8_t value) {
  const auto window = [this](std::size_t which, unsigned bank, unsigned size, bool ram) {
    banks_[which] = static_cast<std::uint16_t>(bank * size | (ram ? kIsRam : 0u));
  };
  const auto flip = [this](std::size_t which, unsigned bit) {
    banks_[which] = static_cast<std::uint16_t>(banks_[which] ^ bit);
  };
  constexpr unsigned k8Pages = 8;
  const unsigned low = address & 0xFFu;
  if ((last_value_ & 0xE0) == 0x60 && (last_address_ >= kCartridgeBit || last_address_ < 0x200)) {
    switch (address & 0x0F00) {
    case 0x0C00:
      window(2, low, 1, false);
      break;
    case 0x0D00:
      window(2, low & 0x7F, 1, true);
      break;
    case 0x0E00:
      window(0, (low & 0x40) == 0 ? low & 0x1F : low & 0x0F, k8Pages, (low & 0x40) != 0);
      break;
    case 0x0F00:
      if ((low & 0x40) == 0) {
        window(1, low & 0x1F, k8Pages, false);
      } else if ((low & 0x10) == 0) {
        window(1, low & 0x0F, k8Pages, true);
      }
      break;
    case 0x0400:
    case 0x0800:
      flip((address & 0x0800) != 0 ? 1 : 0, 0x08);
      break;
    case 0x0500:
    case 0x0900:
      flip((address & 0x0800) != 0 ? 1 : 0, 0x10);
      break;
    default:
      break;
    }
  }
  if ((address & 0x0F75) == 0x74) {
    window(2, value, 1, false);
  } else if ((address & 0x0F75) == 0x75) {
    window(2, value & 0x7Fu, 1, true);
  } else if ((address & 0x0F7C) == 0x78) {
    const unsigned bank = value & 0x0Fu;
    switch (value & 0xF0) {
    case 0x00:
      window(0, bank, k8Pages, false);
      break;
    case 0x40:
      window(0, bank, k8Pages, true);
      break;
    case 0x90:
      window(1, bank | 0x10, k8Pages, false);
      break;
    case 0xC0:
      window(1, bank, k8Pages, true);
      break;
    default:
      break;
    }
  }
}

void Cartridge::end_4a50(std::uint16_t address, std::uint8_t value) {
  if ((address & 0x1F00) == 0x1F00 && (last_value_ & 0xE0) == 0x60 &&
      (last_address_ >= kCartridgeBit || last_address_ < 0x200)) {
    // The last page is always the same, and an access in it can pick four bits of the page below
    banks_[2] =
        static_cast<std::uint16_t>((banks_[2] & 0xFFF0) | ((address & 0x08) != 0 ? 0x08 : 0) | ((address >> 4) & 0x07));
  }
  last_value_ = value;
  last_address_ = address & 0x1FFF;
}

// ---- the DPC ----

void Cartridge::dpc_random() {
  // Eight bits, whose next is the exclusive nor of four of them
  const unsigned taps = random_ & 0xB8u;
  random_ = static_cast<std::uint8_t>((random_ << 1) | (std::popcount(taps) % 2 == 0 ? 1 : 0));
}

void Cartridge::dpc_music() {
  music_part_ += (cycles_ - music_at_) * kDpcPitch;
  music_at_ = cycles_;
  const std::int64_t clocks = music_part_ / kCpuClock;
  music_part_ %= kCpuClock;
  if (clocks == 0) {
    return;
  }
  for (std::size_t voice = 0; voice < music_.size(); ++voice) {
    const std::size_t i = 5 + voice;
    if (music_[voice] == 0) {
      continue;
    }
    const std::int64_t period = tops_[i] + 1;
    std::int64_t low = 0;
    if (tops_[i] != 0) {
      low = (counters_[i] & 0xFF) - clocks % period;
      low += low < 0 ? period : 0;
    }
    if (low <= bottoms_[i]) {
      flags_[i] = 0;
    } else if (low <= tops_[i]) {
      flags_[i] = 0xFF;
    }
    counters_[i] = static_cast<std::uint16_t>((counters_[i] & 0x700) | (low & 0xFF));
  }
}

std::uint8_t Cartridge::dpc_read(std::uint16_t address) {
  const std::size_t i = address & 7u;
  if ((counters_[i] & 0xFF) == tops_[i]) {
    flags_[i] = 0xFF;
  } else if ((counters_[i] & 0xFF) == bottoms_[i]) {
    flags_[i] = 0;
  }
  const std::uint8_t data = rom_at(kDpcDisplay + kDpcDisplaySize - 1 - counters_[i]);
  std::uint8_t value = 0;
  switch ((address >> 3) & 7) {
  case 0:
    if (i < 4) {
      value = random_;
    } else {
      constexpr std::array<std::uint8_t, 8> kLevels = {0x00, 0x04, 0x05, 0x09, 0x06, 0x0A, 0x0B, 0x0F};
      dpc_music();
      std::size_t lit = 0;
      for (std::size_t voice = 0; voice < music_.size(); ++voice) {
        lit |= music_[voice] != 0 && flags_[5 + voice] != 0 ? std::size_t{1} << voice : 0;
      }
      value = kLevels[lit];
    }
    break;
  case 1:
    value = data;
    break;
  case 2:
    value = data & flags_[i];
    break;
  case 7:
    value = flags_[i];
    break;
  default:
    break;
  }
  if (i < 5 || music_[i - 5] == 0) {
    counters_[i] = static_cast<std::uint16_t>((counters_[i] - 1) & 0x7FF);
  }
  return value;
}

void Cartridge::dpc_write(std::uint16_t address, std::uint8_t value) {
  const std::uint16_t place = address & kWindow;
  if (place < 0x40) {
    return;
  }
  const std::size_t i = place & 7u;
  const bool plays = i >= 5 && music_[i - 5] != 0;
  switch ((place >> 3) & 7) {
  case 0:
    tops_[i] = value;
    flags_[i] = 0;
    break;
  case 1:
    bottoms_[i] = value;
    break;
  case 2:
    counters_[i] = static_cast<std::uint16_t>((counters_[i] & 0x700) | (plays ? tops_[i] : value));
    break;
  case 3:
    counters_[i] = static_cast<std::uint16_t>((value & 7) << 8 | (counters_[i] & 0xFF));
    if (i >= 5) {
      music_[i - 5] = value & 0x10;
    }
    break;
  case 6:
    random_ = 1;
    break;
  default:
    break;
  }
}

// ---- the Supercharger ----

void Cartridge::count_access(std::uint16_t address) {
  if (address != accessed_) {
    accessed_ = address;
    ++accesses_;
  }
}

void Cartridge::supercharger_banks(std::uint8_t configuration) {
  const auto& halves = kSuperchargerBanks[(configuration >> 2) & 7u];
  banks_[0] = halves[0];
  banks_[1] = halves[1];
  write_enabled_ = (configuration & 0x02) != 0;
}

// A write is made by reads: the value is the low half of an address in the first page, and the place is where the
// fifth access after that goes.
void Cartridge::supercharger_access(std::uint16_t address) {
  constexpr std::uint32_t kFifth = 5;
  const std::size_t place = address & kWindow;
  if (write_pending_ && accesses_ > held_at_ + kFifth) {
    write_pending_ = false;
  }
  if ((address & 0x0F00) == 0 && (!write_enabled_ || !write_pending_)) {
    latch_ = static_cast<std::uint8_t>(address & 0xFF);
    held_at_ = accesses_;
    write_pending_ = true;
  } else if (place == 0xFF8) {
    write_pending_ = false;
    supercharger_banks(latch_);
  } else if (write_enabled_ && write_pending_ && accesses_ == held_at_ + kFifth) {
    if (const std::size_t bank = banks_[place >> 11]; bank != kSuperchargerRom) {
      ram_[(bank * k2K + (place & (k2K - 1))) % kMostRam] = latch_;
    }
    write_pending_ = false;
  }
}

// Puts a load of the tape where its header says. It is looked for from the start of the game whose turn it is.
void Cartridge::supercharger_load(std::uint8_t number) {
  const std::size_t loads = whole_.size() / kLoadSize;
  std::size_t first = 0;
  for (std::size_t load = 0, game = 0; load < loads; ++load) {
    if (whole_[load * kLoadSize + kLoadHeader + kLoadNumber] == 0 && game++ == game_ % games_) {
      first = load;
      break;
    }
  }
  for (std::size_t count = 0; count < loads; ++count) {
    const std::size_t load = (first + count) % loads;
    const auto image = std::span(whole_).subspan(load * kLoadSize, kLoadSize);
    const auto header = image.subspan(kLoadHeader, kPage);
    if (header[kLoadNumber] != number) {
      continue;
    }
    const std::size_t pages = std::min<std::size_t>(header[3], kLoadData / kPage);
    for (std::size_t page = 0; page < pages; ++page) {
      const std::size_t bank = header[16 + page] & 3u;
      const std::size_t inside = (header[16 + page] >> 2) & 7u;
      if (bank != kSuperchargerRom) {
        const auto data = image.subspan(page * kPage, kPage);
        std::copy(data.begin(), data.end(), ram_.begin() + static_cast<std::ptrdiff_t>(bank * k2K + inside * kPage));
      }
    }
    if (console_ram_ != nullptr) {
      console_ram_[0x7E] = header[0];
      console_ram_[0x7F] = header[1];
      console_ram_[0x00] = header[2];
    }
    return;
  }
}

// ---- the state ----

void Cartridge::sync_state(emu::StateArchive& archive) {
  archive.section("cartridge", 1, [&] {
    archive.sync("game", game_);
    archive.sync("started", started_);
    archive.sync_array("ram", std::span(ram_));
    archive.sync_array("banks", std::span(banks_));
    archive.sync("cycles", cycles_);
    archive.sync("latch", latch_);
    archive.sync("watching", watching_);
    archive.sync("pending_since", pending_since_);
    archive.sync("pending_bank", pending_bank_);
    archive.sync("last_value", last_value_);
    archive.sync("last_address", last_address_);
    archive.sync_array("tops", std::span(tops_));
    archive.sync_array("bottoms", std::span(bottoms_));
    archive.sync_array("counters", std::span(counters_));
    archive.sync_array("flags", std::span(flags_));
    archive.sync_array("music", std::span(music_));
    archive.sync("random", random_);
    archive.sync("music_at", music_at_);
    archive.sync("music_part", music_part_);
    archive.sync("accessed", accessed_);
    archive.sync("accesses", accesses_);
    archive.sync("held_at", held_at_);
    archive.sync("write_pending", write_pending_);
    archive.sync("write_enabled", write_enabled_);
  });
  if (archive.is_reading()) {
    for (std::uint16_t& counter : counters_) {
      counter &= 0x7FF;
    }
    if (games_ > 1) {
      take_game();
    }
  }
}

} // namespace vitrine::cores::atari2600
