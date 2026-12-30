// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The MSX's game cartridges, Vitrine's own, from the community's documentation of the mappers (the MSX Resource
// Center's and Grauw's MSX Assembly Page's mapper pages; openMSX's and blueMSX's names for them). See cartridge.h.

#include "cores/msx/cartridge.h"

#include "common/hash.h"
#include "common/sha1.h"

#include <algorithm>
#include <stdexcept>

namespace vitrine::cores::msx {

namespace {

constexpr std::size_t k8K = 0x2000, k16K = 0x4000;

struct MapperInfo {
  Mapper m;
  const char* key;
  const char* name;
};
constexpr MapperInfo kMappers[] = {
    {Mapper::Plain, "Plain", "Plain ROM"},
    {Mapper::Konami, "Konami", "Konami (no SCC)"},
    {Mapper::KonamiScc, "KonamiSCC", "Konami with SCC"},
    {Mapper::KonamiSoundSnatcher, "KonamiSoundSnatcher", "Konami Sound Cartridge (Snatcher)"},
    {Mapper::KonamiSoundSdSnatcher, "KonamiSoundSdSnatcher", "Konami Sound Cartridge (SD Snatcher)"},
    {Mapper::Ascii8, "ASCII8", "ASCII 8K"},
    {Mapper::Ascii16, "ASCII16", "ASCII 16K"},
    {Mapper::Ascii8Sram, "ASCII8SRAM", "ASCII 8K with 8K SRAM"},
    {Mapper::Ascii8Sram32, "ASCII8SRAM32", "ASCII 8K with 32K SRAM"},
    {Mapper::Ascii16Sram, "ASCII16SRAM", "ASCII 16K with 2K SRAM"},
    {Mapper::RType, "RType", "R-Type (Irem)"},
    {Mapper::CrossBlaim, "CrossBlaim", "Cross Blaim (dB-Soft)"},
    {Mapper::HarryFox, "HarryFox", "Harry Fox (Micro Cabin)"},
    {Mapper::FmPac, "FMPAC", "FM-PAC (FM music)"},
};

// ROMs whose mapper the guess gets wrong, by SHA-1 (found by running each TOSEC ROM the survey flagged with every
// mapper: see docs/msx.md).
struct KnownRom {
  const char* sha1;
  Mapper m;
};
constexpr KnownRom kKnownRoms[] = {
#include "cores/msx/known_roms.inc"
#include "cores/msx/sram_roms.inc"
    {"", Mapper::Plain}, // (the end)
};

// The smallest power of two at or above n (n >= 1).
int pow2_at_least(int n) {
  int p = 1;
  while (p < n) {
    p <<= 1;
  }
  return p;
}

// An "AB" header at `at` in the ROM, and its INIT address (0 if none).
bool header_at(std::span<const std::uint8_t> rom, std::size_t at) {
  return at + 4 <= rom.size() && rom[at] == 'A' && rom[at + 1] == 'B';
}
int init_of(std::span<const std::uint8_t> rom, std::size_t at) { return rom[at + 2] | (rom[at + 3] << 8); }

// Where a plain ROM goes in its slot, from its size and header (the community's rules): up to 16K at &4000, or
// &8000 if its header's INIT (or BASIC text pointer) is there; up to 32K at &4000 unless the header is 16K in
// (then from &0000); bigger from &0000 if a header is at 16K in, else &4000.
int plain_start(std::span<const std::uint8_t> rom) {
  const auto size = rom.size();
  if (size <= k16K) {
    if (header_at(rom, 0)) {
      const int init = init_of(rom, 0);
      const int text = rom.size() > 9 ? rom[8] | (rom[9] << 8) : 0;
      if ((init >= 0x8000 && init < 0xC000) || (init == 0 && text >= 0x8000 && text < 0xC000)) {
        return 0x8000;
      }
    }
    return 0x4000;
  }
  if (header_at(rom, 0)) {
    const int init = init_of(rom, 0);
    if (init != 0 && init < 0x4000 && size <= 0xC000) {
      return 0x0000;
    }
    return size > 0xC000 ? 0x0000 : 0x4000;
  }
  if (header_at(rom, k16K)) {
    // the header 16K in: from &4000 if its INIT is in &8000-&BFFF (the BIOS finds it at &8000: Eagle Fighter, Lot
    // Lot, Thunder Bolt), else from &0000 (it is at &4000)
    const int init = init_of(rom, k16K);
    return init >= 0x8000 && init < 0xC000 ? 0x4000 : 0x0000;
  }
  return size > 0xC000 ? 0x0000 : 0x4000;
}

} // namespace

const char* mapper_name(Mapper m) {
  for (const auto& i : kMappers) {
    if (i.m == m) {
      return i.name;
    }
  }
  return "?";
}

const char* mapper_key(Mapper m) {
  for (const auto& i : kMappers) {
    if (i.m == m) {
      return i.key;
    }
  }
  return "Plain";
}

bool mapper_from_key(std::string_view key, Mapper& out) {
  for (const auto& i : kMappers) {
    if (key == i.key) {
      out = i.m;
      return true;
    }
  }
  return false;
}

Mapper guess_mapper(std::span<const std::uint8_t> rom) {
  if (rom.size() >= 0x10000) {
    const auto sha1 = sha1_hex(std::as_bytes(rom));
    for (const auto& k : kKnownRoms) {
      if (*k.sha1 != '\0' && sha1 == k.sha1) {
        return k.m;
      }
    }
  }
  // an FM-PAC has the mark there that games look for
  if (constexpr std::string_view kMark = "PAC2OPLL";
      rom.size() == 0x10000 && std::equal(kMark.begin(), kMark.end(), rom.begin() + 0x18)) {
    return Mapper::FmPac;
  }
  // Irem's R-Type: 384K (no other MSX1 cartridge has that size)
  if (rom.size() == 0x60000) {
    return Mapper::RType;
  }
  int scc = 0, konami = 0, ascii8 = 0, ascii16 = 0;
  for (std::size_t i = 0; i + 2 < rom.size(); ++i) {
    if (rom[i] != 0x32) { // LD (nnnn),A
      continue;
    }
    switch (rom[i + 1] | (rom[i + 2] << 8)) {
    case 0x5000:
    case 0x9000:
    case 0xB000:
      ++scc;
      break;
    case 0x4000:
    case 0x8000:
    case 0xA000:
      ++konami;
      break;
    case 0x6800:
    case 0x7800:
      ++ascii8;
      break;
    case 0x6000:
      ++konami;
      ++ascii8;
      ++ascii16;
      break;
    case 0x7000:
      ++scc;
      ++ascii8;
      ++ascii16;
      break;
    case 0x77FF:
      ++ascii16;
      break;
    default:
      break;
    }
  }
  if (ascii8 > 0) {
    --ascii8; // (a lone &6000 or &7000 is as likely ASCII16's)
  }
  const int best = std::max({scc, konami, ascii8, ascii16});
  const bool megarom_header = rom.size() > 0x8000 && header_at(rom, 0) && init_of(rom, 0) >= 0x4000 &&
                              init_of(rom, 0) < 0x8000 && !header_at(rom, k16K);
  if (rom.size() <= 0x10000 && best < 4 && !megarom_header) {
    return Mapper::Plain; // (up to 64K a few stray writes don't make a MegaROM)
  }
  if (best == 0) {
    return rom.size() <= 0x10000 && !megarom_header ? Mapper::Plain : Mapper::Ascii16;
  }
  if (scc == best)
    return Mapper::KonamiScc;
  if (konami == best)
    return Mapper::Konami;
  if (ascii8 == best)
    return Mapper::Ascii8;
  return Mapper::Ascii16;
}

void Cartridge::load(std::vector<std::uint8_t> rom, Mapper mapper, std::string name) {
  const bool sound_cartridge =
      mapper == Mapper::KonamiSoundSnatcher || mapper == Mapper::KonamiSoundSdSnatcher;
  if (rom.empty() && !sound_cartridge) {
    throw std::runtime_error("The cartridge's ROM is empty");
  }
  if (rom.size() > (16u << 20)) {
    throw std::runtime_error("The cartridge's ROM is larger than any MSX mapper can reach (16M)");
  }
  if (mapper == Mapper::Plain && rom.size() > 0x10000) {
    throw std::runtime_error("A plain cartridge ROM is at most 64K; this one needs a mapper (see the slot's setting)");
  }
  // whole banks: a MegaROM padded with &FF to its bank size
  const std::size_t unit = mapper == Mapper::Ascii16 || mapper == Mapper::Ascii16Sram || mapper == Mapper::RType ||
                                   mapper == Mapper::CrossBlaim || mapper == Mapper::HarryFox || mapper == Mapper::FmPac
                               ? k16K
                               : k8K;
  if (rom.size() % unit != 0) {
    rom.resize((rom.size() / unit + 1) * unit, 0xFF);
  }
  hash_ = fnv1a64(std::as_bytes(std::span(rom)));
  rom_ = std::move(rom);
  loaded_ = true;
  name_ = std::move(name);
  mapper_ = mapper;
  sram_.clear();
  sram_size_ = 0;
  first_sram_bank_ = 0;
  sound_control_ = 0;
  if (mapper_ == Mapper::Plain) {
    plain_start_ = plain_start(rom_);
  } else if (mapper_ == Mapper::Ascii8Sram || mapper_ == Mapper::Ascii8Sram32) {
    sram_size_ = mapper_ == Mapper::Ascii8Sram32 ? 0x8000 : 0x2000;
    sram_.assign(sram_size_, 0xFF);
    first_sram_bank_ = pow2_at_least(static_cast<int>(rom_.size() / k8K));
  } else if (mapper_ == Mapper::Ascii16Sram) {
    sram_.assign(0x2000, 0xFF);
    sram_size_ = 0x800;
    first_sram_bank_ = pow2_at_least(static_cast<int>(rom_.size() / k16K));
  } else if (mapper_ == Mapper::FmPac) {
    sram_.assign(0x2000, 0xFF);
    sram_size_ = 0x2000;
  }
  if (sound_cartridge) {
    sound_ram_.fill(0);
  }
  scc_.set_k052539(sound_cartridge);
  scc_.reset();
  reset();
}

void Cartridge::eject() {
  loaded_ = false;
  rom_.clear();
  name_.clear();
  sram_.clear();
  sram_size_ = 0;
  hash_ = 0;
  scc_on_ = false;
  page_.fill(nullptr);
  sram_page_.fill(nullptr);
}

void Cartridge::load_sram(std::span<const std::uint8_t> data) {
  if (sram_size_ != 0 && data.size() == sram_size_) {
    for (std::size_t at = 0; at < sram_.size(); at += sram_size_) {
      std::copy(data.begin(), data.end(), sram_.begin() + static_cast<std::ptrdiff_t>(at));
    }
    remap();
  }
}

void Cartridge::reset() {
  sound_control_ = 0;
  switch (mapper_) {
  case Mapper::Konami:
  case Mapper::KonamiScc:
    bank_ = {0, 1, 2, 3};
    break;
  case Mapper::KonamiSoundSnatcher:
    bank_ = {0, 1, 2, 3};
    break;
  case Mapper::KonamiSoundSdSnatcher:
    bank_ = {8, 9, 10, 11};
    break;
  case Mapper::RType:
    bank_ = {0, 0, 0, 0};
    break;
  case Mapper::CrossBlaim:
    bank_ = {0, 1, 0, 0};
    break;
  case Mapper::HarryFox:
    bank_ = {0, 1, 0, 0};
    break;
  default:
    bank_ = {0, 0, 0, 0};
    break;
  }
  scc_on_ = false;
  scc_.reset();
  remap();
}

const std::uint8_t* Cartridge::bank8(int bank) const {
  const int banks = static_cast<int>(rom_.size() / k8K);
  if (banks == 0) {
    return nullptr;
  }
  return rom_.data() + static_cast<std::size_t>(bank % banks) * k8K;
}

const std::uint8_t* Cartridge::bank16(int bank, int half) const {
  const int banks = static_cast<int>(rom_.size() / k16K);
  if (banks == 0) {
    return nullptr;
  }
  return rom_.data() + static_cast<std::size_t>(bank % banks) * k16K + static_cast<std::size_t>(half) * k8K;
}

void Cartridge::remap() {
  page_.fill(nullptr);
  sram_page_.fill(nullptr);
  if (mapper_ == Mapper::KonamiSoundSnatcher || mapper_ == Mapper::KonamiSoundSdSnatcher) {
    for (std::size_t i = 0; i < 4; ++i) {
      const int number = bank_[i] & 0x0F;
      const bool in_range = mapper_ == Mapper::KonamiSoundSnatcher ? number <= 7
                                                                  : number >= 8 && number <= 15;
      if (in_range) {
        const int ram_bank = number & 7;
        page_[2 + i] = sound_ram_.data() + static_cast<std::size_t>(ram_bank) * k8K;
        const bool writable =
            ((sound_control_ & 0x10) != 0) ||
            (i < 2 && (sound_control_ & (1u << i)) != 0) ||
            (i == 2 && (sound_control_ & 0x04) != 0 && (sound_control_ & 0x20) != 0);
        if (writable) {
          sram_page_[2 + i] = sound_ram_.data() + static_cast<std::size_t>(ram_bank) * k8K;
        }
      }
    }
    page_[0] = page_[4];
    page_[1] = page_[5];
    page_[6] = page_[2];
    page_[7] = page_[3];
    sram_page_[0] = sram_page_[4];
    sram_page_[1] = sram_page_[5];
    sram_page_[6] = sram_page_[2];
    sram_page_[7] = sram_page_[3];
    return;
  }
  if (rom_.empty()) {
    return;
  }
  switch (mapper_) {
  case Mapper::KonamiSoundSnatcher:
  case Mapper::KonamiSoundSdSnatcher:
    return; // dealt with above
  case Mapper::Plain: {
    // the ROM's 8K pieces from its start; one of 8K shows twice in its 16K page (A13 not decoded)
    const auto pieces = std::max<std::size_t>(1, (rom_.size() + k8K - 1) / k8K);
    const auto first = static_cast<std::size_t>(plain_start_ / static_cast<int>(k8K));
    if (rom_.size() <= k8K) {
      const auto page = first & ~std::size_t{1};
      page_[page] = page_[page + 1] = rom_.data();
      break;
    }
    for (std::size_t i = 0; i < pieces && first + i < 8; ++i) {
      page_[first + i] = rom_.data() + i * k8K;
    }
    break;
  }
  case Mapper::Konami:
  case Mapper::KonamiScc:
    for (std::size_t i = 0; i < 4; ++i) {
      page_[2 + i] = bank8(bank_[i]);
    }
    // the windows show again at &0000-&3FFF (those of &8000-&BFFF) and &C000-&FFFF (those of &4000-&7FFF)
    page_[0] = page_[4];
    page_[1] = page_[5];
    page_[6] = page_[2];
    page_[7] = page_[3];
    break;
  case Mapper::Ascii8:
  case Mapper::Ascii8Sram:
  case Mapper::Ascii8Sram32:
    for (std::size_t i = 0; i < 4; ++i) {
      if (first_sram_bank_ != 0 && bank_[i] >= first_sram_bank_) {
        auto* ram = sram_.data() + bank_[i] % (sram_.size() / k8K) * k8K;
        page_[2 + i] = ram;
        if (i >= 2 || (i == 0 && mapper_ == Mapper::Ascii8Sram32)) {
          sram_page_[2 + i] = ram;
        }
      } else {
        page_[2 + i] = bank8(bank_[i]);
      }
    }
    break;
  case Mapper::Ascii16:
  case Mapper::Ascii16Sram:
    for (std::size_t w = 0; w < 2; ++w) {
      for (int half = 0; half < 2; ++half) {
        const auto p = 2 + w * 2 + static_cast<std::size_t>(half);
        if (first_sram_bank_ != 0 && bank_[w] >= first_sram_bank_) {
          // 2K, seen four times in each 8K
          page_[p] = sram_.data();
          if (w == 1) {
            sram_page_[p] = sram_.data();
          }
        } else {
          page_[p] = bank16(bank_[w], half);
        }
      }
    }
    break;
  case Mapper::CrossBlaim:
    page_[2] = bank16(0, 0);
    page_[3] = bank16(0, 1);
    page_[4] = bank16(bank_[1], 0);
    page_[5] = bank16(bank_[1], 1);
    break;
  case Mapper::HarryFox:
    page_[2] = bank16(bank_[0], 0);
    page_[3] = bank16(bank_[0], 1);
    page_[4] = bank16(bank_[1], 0);
    page_[5] = bank16(bank_[1], 1);
    break;
  case Mapper::FmPac: {
    const bool ram = bank_[2] == 0x4D && bank_[3] == 0x69;
    page_[2] = ram ? sram_.data() : bank16(bank_[0], 0);
    sram_page_[2] = ram ? sram_.data() : nullptr;
    if (ram) {
      fm_page_.fill(0xFF);
    } else {
      std::copy_n(bank16(bank_[0], 1), k8K, fm_page_.begin());
    }
    fm_page_[0x1FF6] = static_cast<std::uint8_t>(bank_[1]);
    fm_page_[0x1FF7] = static_cast<std::uint8_t>(bank_[0]);
    page_[3] = fm_page_.data();
    break;
  }
  case Mapper::RType: {
    // &4000-&7FFF the bank with the header (&0F on the 384K cartridge, &17 on one with its banks the other way)
    const int banks = static_cast<int>(rom_.size() / k16K);
    int fixed = banks > 0x17 && header_at(rom_, 0x17 * k16K) ? 0x17 : 0x0F;
    page_[2] = bank16(fixed, 0);
    page_[3] = bank16(fixed, 1);
    page_[4] = bank16(bank_[1], 0);
    page_[5] = bank16(bank_[1], 1);
    break;
  }
  }
}

void Cartridge::write(std::uint16_t a, std::uint8_t v, devices::StereoSynth& synth, std::uint32_t time) {
  if (mapper_ == Mapper::KonamiSoundSnatcher || mapper_ == Mapper::KonamiSoundSdSnatcher) {
    // The control register changes views and writability; it does not remap the bank registers.
    if (a == 0xBFFE || a == 0xBFFF) {
      sound_control_ = v;
      scc_.set_scc_plus((sound_control_ & 0x20) != 0);
      scc_on_ = scc_.scc_plus() ? ((bank_[3] & 0x80) != 0)
                                : ((bank_[2] & 0x3F) == 0x3F);
      remap();
      return;
    }
    if (scc_.scc_plus()) {
      if (scc_on_ && (a & 0xF800) == 0xB800) {
        scc_.write(static_cast<std::uint8_t>(a), v, synth, time);
        return;
      }
    } else if (scc_on_ && (a & 0xF800) == 0x9800) {
      scc_.write(static_cast<std::uint8_t>(a), v, synth, time);
      return;
    }
    if ((a & 0x1800) == 0x1000 && a >= 0x4000 && a < 0xC000) {
      const auto w = static_cast<std::size_t>((a >> 13) - 2);
      bank_[w] = v;
      scc_on_ = scc_.scc_plus() ? ((bank_[3] & 0x80) != 0)
                                : ((bank_[2] & 0x3F) == 0x3F);
      remap();
      return;
    }
    if (auto* ram = sram_page_[a >> 13]; ram != nullptr) {
      ram[a & 0x1FFF] = v;
      return;
    }
    return;
  }
  if (mapper_ == Mapper::FmPac) {
    switch (a) {
    case 0x5FFE:
    case 0x5FFF:
      bank_[a & 1 ? 3 : 2] = v;
      break;
    case 0x7FF6:
      bank_[1] = v & 0x11;
      break;
    case 0x7FF7:
      bank_[0] = v & 3;
      break;
    default:
      if (auto* ram = sram_page_[a >> 13]; ram != nullptr) {
        ram[a & 0x1FFF] = v;
      }
      return; // (&7FF4 and &7FF5 are the YM2413's, which the machine has)
    }
    remap();
    return;
  }
  if (const auto* ram = sram_page_[a >> 13]; ram != nullptr) {
    const auto page = static_cast<std::size_t>(ram - sram_.data());
    for (std::size_t at = (page + (a & 0x1FFF)) & (sram_size_ - 1); at < sram_.size(); at += sram_size_) {
      sram_[at] = v;
    }
    return;
  }
  switch (mapper_) {
  case Mapper::Plain:
  case Mapper::KonamiSoundSnatcher: // these three have been dealt with
  case Mapper::KonamiSoundSdSnatcher:
  case Mapper::FmPac:
    return;
  case Mapper::Konami:
    // &6000-&7FFF, &8000-&9FFF, &A000-&BFFF set windows 1-3 (the first is fixed)
    if (a >= 0x6000 && a < 0xC000) {
      bank_[(a >> 13) - 2] = v;
      remap();
    }
    return;
  case Mapper::KonamiScc:
    if (scc_on_ && (a & 0xF800) == 0x9800) {
      scc_.write(static_cast<std::uint8_t>(a), v, synth, time);
      return;
    }
    if ((a & 0x1800) == 0x1000 && a >= 0x4000 && a < 0xC000) {
      // &5000-&57FF, &7000-&77FF, &9000-&97FF, &B000-&B7FF
      const auto w = static_cast<std::size_t>((a >> 13) - 2);
      bank_[w] = v;
      if (w == 2) {
        scc_on_ = (v & 0x3F) == 0x3F;
      }
      remap();
    }
    return;
  case Mapper::Ascii8:
  case Mapper::Ascii8Sram:
  case Mapper::Ascii8Sram32:
    if (a >= 0x6000 && a < 0x8000) {
      bank_[(a >> 11) & 3] = v;
      remap();
    }
    return;
  case Mapper::Ascii16:
  case Mapper::Ascii16Sram:
    if (a >= 0x6000 && a < 0x6800) {
      bank_[0] = v;
      remap();
    } else if (a >= 0x7000 && a < 0x7800) {
      bank_[1] = v;
      remap();
    }
    return;
  case Mapper::RType:
    if (a >= 0x7000 && a < 0x8000) {
      bank_[1] = (v & 0x10) != 0 ? v & 0x17 : v & 0x1F;
      remap();
    }
    return;
  case Mapper::CrossBlaim:
    if (a == 0x4045) {
      bank_[1] = (v & 3) == 0 ? 1 : v & 3;
      remap();
    }
    return;
  case Mapper::HarryFox:
    if (a >= 0x6000 && a < 0x7000) {
      bank_[0] = 2 * (v & 1);
      remap();
    } else if (a >= 0x7000 && a < 0x8000) {
      bank_[1] = 2 * (v & 1) + 1;
      remap();
    }
    return;
  }
}

std::string Cartridge::describe_rom() const {
  if (rom_.empty()) {
    return {};
  }
  const auto k = std::to_string(rom_.size() / 1024) + "K";
  switch (mapper_) {
  case Mapper::Plain:
    return k + " at &" + std::to_string(plain_start_ / 0x1000) + "000";
  case Mapper::Ascii16:
  case Mapper::Ascii16Sram:
  case Mapper::RType:
  case Mapper::CrossBlaim:
  case Mapper::HarryFox:
    return k + ": " + std::to_string(rom_.size() / k16K) + " banks of 16K";
  default:
    return k + ": " + std::to_string(rom_.size() / k8K) + " banks of 8K";
  }
}

void Cartridge::sync_state(emu::StateArchive& ar) {
  ar.section("cartridge", 2, [&] {
    std::uint64_t h = hash_;
    ar.sync("hash", h);
    if (ar.is_reading() && h != hash_) {
      throw emu::StateError("this state has a different cartridge in a slot");
    }
    ar.sync_array("bank", std::span(bank_));
    if (ar.section_version() >= 2 &&
        (mapper_ == Mapper::KonamiSoundSnatcher || mapper_ == Mapper::KonamiSoundSdSnatcher)) {
      ar.sync("sound_control", sound_control_);
    }
    ar.sync("scc_on", scc_on_);
    if (sram_size_ != 0) {
      ar.sync_array("sram", std::span(sram_));
    }
    if (ar.section_version() >= 2 &&
        (mapper_ == Mapper::KonamiSoundSnatcher || mapper_ == Mapper::KonamiSoundSdSnatcher)) {
      ar.sync_array("sound_ram", std::span(sound_ram_));
    }
    scc_.sync_state(ar);
    if (ar.is_reading()) {
      remap();
    }
  });
}

} // namespace vitrine::cores::msx
