// SPDX-License-Identifier: GPL-3.0-or-later AND BSD-3-Clause
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0 src/devices/bus/nes/ (what some of the boards' registers do), copyright-holders Fabio
// Priuli

#pragma once

#include "cores/nes/disk_system.h"
#include "cores/nes/image.h"
#include "devices/io/barcode/barcode.h"
#include "devices/nvram/i2c_eeprom/i2c_eeprom.h"
#include "devices/nvram/x24c01/x24c01.h"
#include "devices/sound/ay3891x/ay3891x.h"
#include "devices/sound/n163/n163.h"
#include "devices/sound/rp2a03/rp2a03.h"
#include "devices/sound/synth/band_limited_synth.h"
#include "devices/sound/vrc6/vrc6.h"
#include "devices/sound/vrc7/vrc7.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::cores::nes {

// What the picture chip does at the moment, which the MMC5 works out from its bus.
struct PictureState {
  std::int64_t dot = 0; // since the start
  int line = 0;
  int column = 0; // the dot in the line
  bool drawing = false;
  bool sprites = false; // it fetches those
  bool tall = false;
};

// A cartridge with whichever board: the ROMs, the RAMs, the registers that choose their banks, the interrupts and the
// sound chips. A board is told by its number in the iNES format. Every bank follows from the registers alone: map()
// works them all out anew after a write, so that a state has the registers and not the banks.
class Cartridge {
public:
  static constexpr std::size_t kNamesSize = 0x800; // the console's own memory for two pages of names

  Cartridge();

  // Whether there is a board for it.
  [[nodiscard]] static bool knows(int mapper);
  void insert(Game game);
  void eject();
  [[nodiscard]] bool inserted() const { return inserted_; }
  [[nodiscard]] const Game& game() const { return game_; }
  // The Famicom's Disk System plugs in as a cartridge, with a number of its own.
  static constexpr int kDiskSystem = 20;
  [[nodiscard]] DiskSystem& disk_system() { return disk_system_; }
  [[nodiscard]] const DiskSystem& disk_system() const { return disk_system_; }

  void power_on(int host_clock_hz);
  void reset(); // the reset button, which some boards of several games feel

  // ---- the processor's side: 4020h to FFFFh ----
  // `open` is what the bus has anyway.
  std::uint8_t read(std::uint16_t address, std::uint8_t open) {
    const std::uint8_t* const page = read_page_[address >> 12];
    if (watches_reads_ || page == nullptr) {
      return read_special(address, open);
    }
    return page[address & 0xFFF];
  }
  [[nodiscard]] std::uint8_t peek(std::uint16_t address, std::uint8_t open) const {
    const std::uint8_t* const page = read_page_[address >> 12];
    return page != nullptr ? page[address & 0xFFF] : open;
  }
  void write(std::uint16_t address, std::uint8_t value);
  // A cycle of the processor's, for the counters that count them.
  void tick() {
    ++cycle_;
    if (counts_cycles_) {
      count_cycle();
    }
  }
  [[nodiscard]] bool interrupt() const { return interrupt_; }

  // ---- Bandai's Datach, whose adapter reads cards with barcodes ----
  [[nodiscard]] bool reads_cards() const { return mapper_ == 157; }
  void swipe(const devices::Barcode& card) {
    card_ = card;
    card_start_ = cycle_;
  }
  [[nodiscard]] bool card_is_light() const;

  // ---- the picture's side: 0000h to 3EFFh ----
  std::uint8_t ppu_read(std::uint16_t address, const PictureState& now) {
    if (watch_ == Watch::Latches || watch_ == Watch::Mmc5) {
      return ppu_read_special(address, now);
    }
    return ppu_peek(address);
  }
  [[nodiscard]] std::uint8_t ppu_peek(std::uint16_t address) const {
    if (address < 0x2000) {
      return chr_page_[address >> 10][address & 0x3FF];
    }
    return names_page_[address >> 10 & 3][address & 0x3FF];
  }
  void ppu_write(std::uint16_t address, std::uint8_t value);
  void ppu_address(std::uint16_t address, const PictureState& now) {
    if (watch_ == Watch::A12) {
      const bool high = (address & 0x1000) != 0;
      if (high != a12_) {
        a12_moves(high, now.dot);
      }
    } else if (watch_ == Watch::Names) {
      watch_names(address);
    }
  }

  // ---- sound ----
  // A cycle of the processor's, for the chips that make their own; what they put out, in the units of
  // Rp2a03Sound::level().
  [[nodiscard]] bool has_sound() const { return sound_ != Sound::None; }
  [[nodiscard]] int tick_sound();
  // The chips that write into the synth themselves.
  void run_sound(int time, devices::StereoSynth& synth);
  void end_sound_frame(int time, devices::StereoSynth& synth);
  void set_sound_volume(int percent);

  // ---- for the batteries and the debugger ----
  [[nodiscard]] std::span<std::uint8_t> prg() { return game_.prg; }
  [[nodiscard]] std::span<std::uint8_t> chr() { return game_.chr.empty() ? std::span(chr_ram_) : std::span(game_.chr); }
  [[nodiscard]] std::span<std::uint8_t> ram() { return ram_; }
  [[nodiscard]] std::span<std::uint8_t> names() { return names_; }
  // What the battery keeps, or nothing. An EEPROM's bytes are copied by the two below.
  [[nodiscard]] std::span<std::uint8_t> kept();
  void store_kept();
  void restore_kept();

  void sync_state(emu::StateArchive& archive);

private:
  enum class Watch : std::uint8_t { None, A12, Latches, Mmc5, Names };
  enum class Sound : std::uint8_t { None, Vrc6, Vrc7, N163, Fme7, Mmc5, Disk };
  enum class Mirror : std::uint8_t { Horizontal, Vertical, Low, High, Four };

  // What several boards count with, each in its own way.
  struct Counter {
    std::int32_t count = 0;
    std::int32_t latch = 0;
    std::int32_t part = 0; // a divider before it
    bool on = false;
    bool again = false; // on after an answer, or to be loaded
    std::uint8_t mode = 0;
  };

  // ---- the banks (cartridge.cpp) ----
  void map();
  [[nodiscard]] int prg_banks(int size) const { return static_cast<int>(game_.prg.size()) / size; }
  // Slot 0 is at 8000h; a bank below 0 counts from the end.
  void prg(int size, int slot, int bank);
  void prg8(int slot, int bank) { prg(0x2000, slot, bank); }
  void prg16(int slot, int bank) { prg(0x4000, slot, bank); }
  void prg32(int bank) { prg(0x8000, 0, bank); }
  void prg_at(int page, int bank4k); // a page of 4K anywhere
  // The RAM, 8K at a time; slot -1 is at 6000h.
  void ram8(int slot, int bank, bool readable = true, bool writable = true);
  void chr(int size, int slot, int bank);
  void chr1(int slot, int bank) { chr(0x400, slot, bank); }
  void chr2(int slot, int bank) { chr(0x800, slot, bank); }
  void chr4(int slot, int bank) { chr(0x1000, slot, bank); }
  void chr8(int bank) { chr(0x2000, 0, bank); }
  void chr_ram1(int slot, int bank);
  void mirror(Mirror how);
  void mirror_bit(bool horizontal) { mirror(horizontal ? Mirror::Horizontal : Mirror::Vertical); }
  void mirror_two(unsigned bits);     // vertical, horizontal, low, high
  void names(int page, int which);    // of the console's memory
  void names_rom(int page, int bank); // of the cartridge's
  [[nodiscard]] std::uint8_t conflict(std::uint16_t address, std::uint8_t value) const; // with the ROM's byte
  void solder_mirror();

  // ---- the boards, by family: each has its writes and its banks; false if the board isn't its own ----
  bool write_nintendo(std::uint16_t address, std::uint8_t value);
  bool map_nintendo();
  bool write_mmc3(std::uint16_t address, std::uint8_t value);
  bool map_mmc3();
  bool write_konami(std::uint16_t address, std::uint8_t value);
  bool map_konami();
  bool write_makers(std::uint16_t address, std::uint8_t value);
  bool map_makers();
  bool write_latches(std::uint16_t address, std::uint8_t value);
  bool map_latches();
  bool write_mmc5(std::uint16_t address, std::uint8_t value);
  void map_mmc5();
  std::uint8_t read_mmc5(std::uint16_t address, std::uint8_t open);
  std::uint8_t ppu_read_mmc5(std::uint16_t address, const PictureState& now);

  void write_mmc1(std::uint16_t address, std::uint8_t value);
  void map_mmc1();
  [[nodiscard]] unsigned vrc_register(std::uint16_t address) const;
  void write_vrc_counter(unsigned reg, std::uint8_t value);

  void read_maxi(std::uint16_t address, std::uint8_t value);
  std::uint8_t read_special(std::uint16_t address, std::uint8_t open);
  std::uint8_t ppu_read_special(std::uint16_t address, const PictureState& now);
  void a12_moves(bool high, std::int64_t dot);
  void watch_names(std::uint16_t address);
  void clock_mmc3();
  void clock_rambo();
  void count_cycle();
  void set_up();

  bool inserted_ = false;
  Game game_;
  int mapper_ = 0;
  int submapper_ = 0;
  std::vector<std::uint8_t> ram_;
  std::vector<std::uint8_t> chr_ram_;
  std::vector<std::uint8_t> kept_; // an EEPROM's bytes, or a chip's
  std::array<std::uint8_t, kNamesSize> names_{};
  std::array<std::uint8_t, kNamesSize> more_names_{}; // of the cartridge, for four pages

  // The banks, made by map().
  std::array<std::uint8_t*, 16> read_page_{};
  std::array<std::uint8_t*, 16> write_page_{};
  std::array<std::uint8_t*, 8> chr_page_{};
  std::array<bool, 8> chr_writable_{};
  std::array<std::uint8_t*, 4> names_page_{};
  std::array<bool, 4> names_writable_{};
  std::array<std::uint8_t, 0x2000> nothing_{};

  // What the board is, set up when it goes in.
  Watch watch_ = Watch::None;
  Sound sound_ = Sound::None;
  bool counts_cycles_ = false;
  bool watches_reads_ = false;

  // The state.
  std::array<std::uint8_t, 32> reg_{};   // each board's own
  std::array<std::uint16_t, 12> wide_{}; // banks of more than eight bits
  Counter counter_;
  bool interrupt_ = false;
  std::int64_t cycle_ = 0;
  std::int64_t last_write_ = -2; // to the MMC1
  bool a12_ = false;
  std::int64_t a12_low_since_ = 0;
  std::array<std::uint8_t, 0x400> ex_ram_{}; // the MMC5's, or a small one of another chip
  std::array<std::uint8_t, 2> latches_{};    // the MMC2's and 4's

  struct Mmc5 {
    std::int32_t line = -1;
    bool in_picture = false;
    bool pending = false;
    std::uint8_t ex_byte = 0;
    std::uint8_t pcm = 0;
    bool pcm_reads = false;
    std::int32_t quarter = 0;
    bool odd = false;
    bool split = false;
    std::int32_t split_row = 0;
  } mmc5_;

  devices::ApuPulse extra_first_{devices::ApuPulse::Kind::NoSweep};
  devices::ApuPulse extra_second_{devices::ApuPulse::Kind::NoSweep};
  devices::Vrc6 vrc6_;
  devices::N163 n163_;
  devices::Ay3891x fme7_;
  devices::Vrc7 vrc7_;
  devices::I2cEeprom eeprom_{256};
  devices::X24c01 small_eeprom_;
  devices::Barcode card_; // of a Datach
  std::int64_t card_start_ = 0;
  bool second_eeprom_ = false;
  DiskSystem disk_system_;
};

} // namespace vitrine::cores::nes
