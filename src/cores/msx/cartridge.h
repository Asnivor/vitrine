// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/sound/scc/scc.h"
#include "devices/sound/synth/band_limited_synth.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine::cores::msx {

// How a cartridge's ROM is mapped into its slot's 64K. Up to 64K a ROM is usually plain; past that a "MegaROM"
// switches banks when the program writes to set addresses. The kinds here are the common ones of the game
// cartridges (the MSX community's names, as openMSX and blueMSX use them):
//   - Plain: the ROM where its header says (up to 64K), no banks;
//   - Konami (Konami's games without the SCC, "Konami4"): four 8K windows at &4000-&BFFF, the first fixed, the
//     others set by writes to &6000, &8000 and &A000;
//   - KonamiScc (Konami's with the SCC, "Konami5"): the four set by writes to &5000, &7000, &9000 and &B000; bank
//     &3F at &8000 puts the SCC at &9800-&9FFF;
//   - KonamiSoundSnatcher/KonamiSoundSdSnatcher: the same bank registers over a 64K RAM cartridge; the 052539 SCC+
//     appears at &9800 in SCC mode or &B800 in SCC+ mode;
//   - Ascii8: four 8K windows set by writes to &6000, &6800, &7000 and &7800;
//   - Ascii16: two 16K windows set by writes to &6000 and &7000;
//   - Ascii8Sram, Ascii16Sram: the same with battery-backed RAM (8K and 2K) in the banks past the ROM's,
//     writable at &8000-&BFFF (Xanadu, Hydlide 2 and the like);
//   - Ascii8Sram32: Koei's, with four banks of RAM, writable at &4000-&5FFF as well;
//   - RType: Irem's R-Type: &4000-&7FFF fixed, 16K banks at &8000 set by writes to &7000-&7FFF;
//   - CrossBlaim: dB-Soft's Cross Blaim (64K): &4000-&7FFF fixed, the 16K at &8000 set by a write to &4045;
//   - HarryFox: Micro Cabin's Harry Fox games (64K): two 32K halves, &4000 from &6000's bit 0, &8000 from &7000's;
//   - FmPac: Panasoft's FM-PAC (64K), the FM music cartridge: one 16K bank at &4000 set by &7FF7, or its 8K of
//     battery-backed RAM there once &5FFE and &5FFF hold &4D and &69; &7FF6 bit 0 lets its YM2413 (at &7FF4 and &7FF5)
//     answer ports &7C and &7D too.
enum class Mapper : std::uint8_t {
  Plain,
  Konami,
  KonamiScc,
  KonamiSoundSnatcher,
  KonamiSoundSdSnatcher,
  Ascii8,
  Ascii16,
  Ascii8Sram,
  Ascii8Sram32,
  Ascii16Sram,
  RType,
  CrossBlaim,
  HarryFox,
  FmPac,
};

[[nodiscard]] const char* mapper_name(Mapper m);
// The setting's value for each, and back (an unknown value gives nullopt-like Plain: see the core).
[[nodiscard]] const char* mapper_key(Mapper m);
[[nodiscard]] bool mapper_from_key(std::string_view key, Mapper& out);

// The mapper a ROM most likely has: a known ROM's own (by its SHA-1, for the few the guess gets wrong); else
// plain up to 64K unless it writes to a bank register's addresses often (LD (nnnn),A at each kind's register
// addresses, counted, the community's usual guess) or its header is at its start with more than 32K (a plain ROM's
// header is in the 16K the BIOS scans, so a bigger one starting with it must switch banks); otherwise the kind whose
// registers it writes most.
[[nodiscard]] Mapper guess_mapper(std::span<const std::uint8_t> rom);

// A cartridge in one of the MSX's slots: its ROM, banking, SCC and battery RAM.
class Cartridge {
public:
  // Puts a ROM in (throws std::runtime_error, with a message for the user, if it can't be mapped). Empty ROM is
  // allowed for the two Sound Cartridge variants, which are RAM-only cartridges.
  void load(std::vector<std::uint8_t> rom, Mapper mapper, std::string name);
  void eject();
  [[nodiscard]] bool loaded() const { return loaded_; }
  [[nodiscard]] const std::string& name() const { return name_; }
  [[nodiscard]] Mapper mapper() const { return mapper_; }
  [[nodiscard]] std::span<const std::uint8_t> rom() const { return rom_; }
  [[nodiscard]] std::uint64_t hash() const { return hash_; }

  // The slot's /RESET: the banks back to their power-on values, the SCC off.
  void reset();

  [[nodiscard]] std::uint8_t read(std::uint16_t a) const {
    if (scc_on_ && !scc_.scc_plus() && (a & 0xF800) == 0x9800) [[unlikely]] {
      return scc_.read(static_cast<std::uint8_t>(a));
    }
    if (scc_on_ && scc_.scc_plus() && (a & 0xF800) == 0xB800) [[unlikely]] {
      return scc_.read(static_cast<std::uint8_t>(a));
    }
    const auto* p = page_[a >> 13];
    return p != nullptr ? p[a & 0x1FFF] : 0xFF;
  }
  // `time`: CPU cycles into the frame (the SCC's).
  void write(std::uint16_t a, std::uint8_t v, devices::StereoSynth& synth, std::uint32_t time);

  // The SCC (plain Konami SCC or a Konami Sound Cartridge).
  [[nodiscard]] bool has_scc() const {
    return mapper_ == Mapper::KonamiScc || mapper_ == Mapper::KonamiSoundSnatcher ||
           mapper_ == Mapper::KonamiSoundSdSnatcher;
  }
  [[nodiscard]] devices::Scc& scc() { return scc_; }
  [[nodiscard]] const devices::Scc& scc() const { return scc_; }
  [[nodiscard]] bool scc_enabled() const { return scc_on_; }

  // An FM-PAC, whose YM2413 the machine has (one for all its FM music).
  [[nodiscard]] bool has_fm() const { return loaded_ && mapper_ == Mapper::FmPac; }
  [[nodiscard]] bool fm_ports() const { return has_fm() && (bank_[1] & 1) != 0; }

  // Battery-backed RAM (empty without).
  [[nodiscard]] bool has_sram() const { return sram_size_ != 0; }
  [[nodiscard]] std::size_t sram_size() const { return sram_size_; }
  [[nodiscard]] std::vector<std::uint8_t> sram() const {
    return {sram_.begin(), sram_.begin() + static_cast<std::ptrdiff_t>(sram_size_)};
  }
  void load_sram(std::span<const std::uint8_t> data);

  // The 8K window each region of the slot shows (&0000, &2000 ... &E000): its bank, or -1 (nothing, or RAM).
  [[nodiscard]] std::array<int, 4> banks() const { return bank_; }
  [[nodiscard]] std::uint8_t sound_control() const { return sound_control_; }
  [[nodiscard]] std::string describe_rom() const;

  void sync_state(emu::StateArchive& ar);

private:
  void remap();
  [[nodiscard]] const std::uint8_t* bank8(int bank) const;
  [[nodiscard]] const std::uint8_t* bank16(int bank, int half) const;

  std::vector<std::uint8_t> rom_;
  std::string name_;
  std::uint64_t hash_ = 0;
  Mapper mapper_ = Mapper::Plain;
  bool loaded_ = false;
  int plain_start_ = 0x4000; // where a plain ROM begins in the slot
  // the bank registers: four 8K (Konami, ASCII8) or two 16K (ASCII16, R-Type) windows at &4000-&BFFF
  std::array<int, 4> bank_{};
  std::uint8_t sound_control_ = 0;
  bool scc_on_ = false;
  devices::Scc scc_;
  std::array<std::uint8_t, 0x10000> sound_ram_{};
  std::vector<std::uint8_t> sram_; // 8K: a smaller RAM is repeated through it, as the address lines it ignores show it
  std::size_t sram_size_ = 0;
  int first_sram_bank_ = 0;                    // the RAM answers to this bank number and those above it
  std::array<std::uint8_t, 0x2000> fm_page_{}; // an FM-PAC's &6000-&7FFF, with its registers to be read
  std::array<const std::uint8_t*, 8> page_{};
  std::array<std::uint8_t*, 8> sram_page_{}; // where the RAM is writable
};

} // namespace vitrine::cores::msx
