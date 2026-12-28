// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders: Miodrag Milanovic
// Derived from: MAME @ db241df3f0
//               src/mame/sinclair/atm.cpp, atm.h (ports, memory manager, video modes and palette of the Turbo 2)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#pragma once

#include "cores/zxspectrum/machine/spectrum_base.h"
#include "devices/storage/ata/ata_device.h"

#include <array>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <vector>

namespace vitrine::cores::zx {

// MicroART's ATM Turbos (Moscow, 1991 on): Pentagon-like 128Ks with a 7 MHz CPU, up to 1 MB of RAM, a palette, and
// three video modes for CP/M and for pictures of the PC's shape (docs/zxspectrum.md, "The ATM Turbos"). What they
// share is here: the ROM image, the picture, the palette, the printer's port and the map as a snapshot wants it.
class AtmTurbo : public SpectrumBase {
public:
  explicit AtmTurbo(const MachineConfig& config);

  // The ROM's 16K pages, then the 2K character generator on a machine that has one.
  void init_rom(std::span<const std::uint8_t> image) override;
  [[nodiscard]] std::uint8_t read_bus(std::uint16_t addr) override;
  void write_bus(std::uint16_t addr, std::uint8_t value) override;
  [[nodiscard]] std::uint8_t fetch_screen_memory(std::uint16_t addr) override;
  [[nodiscard]] bool is_contended(std::uint16_t) const override { return false; }
  [[nodiscard]] bool contended_bank_paged() const override { return false; }
  [[nodiscard]] bool dos_at_reset() const override { return true; }
  void hard_reset() override;
  void soft_reset() override;
  void prepare_for_snapshot() override;
  void on_nmi() override { trdos_paged = true; rebuild_memory_map(); }
  void on_interrupt() override { ula_->end_interrupt(); }
  void draw_picture(const Ula::Canvas& canvas, int from, int to) override;

  static constexpr int kRomPage = 0x4000;
  static constexpr int kFontSize = 0x800;

protected:
  // The video modes, by port &77's low three bits.
  enum class Mode : std::uint8_t { Pairs320 = 0, HighResolution = 2, Spectrum = 3, Text = 6 };

  virtual void reset_paging() = 0;
  virtual void sync_paging(emu::StateArchive& ar) = 0;
  void sync_model_state(emu::StateArchive& ar) override;

  void map_rom(int window, int page);
  void map_ram(int window, int page);
  void set_turbo(bool on) { extra_clocks_per_cycle_ = on ? 0 : 1; }
  [[nodiscard]] bool turbo() const { return extra_clocks_per_cycle_ == 0; }
  // Port &7FFD as the Pentagon's; false when it is locked.
  bool write_7ffd(std::uint8_t value);
  // Port &FE and its kin: the border, whose bright colours have A3 low.
  void write_fe(std::uint16_t port, std::uint8_t value);
  [[nodiscard]] std::uint8_t read_keys(std::uint16_t port);
  // The palette entry of the border's colour.
  void write_palette(std::uint8_t value);
  // Port &7B: the printer's strobe, with the character.
  void print(std::uint8_t value);
  // The attribute the picture is at, or &FF in the border.
  [[nodiscard]] std::uint8_t attribute_now();
  [[nodiscard]] std::size_t rom_pages() const { return rom_image_.size() / kRomPage; }

  Mode mode_ = Mode::Spectrum;
  bool bright_border_ = false;

private:
  static constexpr std::size_t kColours = 16;

  // Which bits of the palette's byte light a gun.
  struct GunBits {
    int strong = 0;
    int weak = 0;
  };
  struct PaletteBits {
    GunBits red;
    GunBits green;
    GunBits blue;
  };
  [[nodiscard]] const PaletteBits& palette_bits() const;

  void reset_picture();
  void set_colour(std::size_t index);
  [[nodiscard]] std::uint8_t pixel(int half_dot, int line) const;

  std::vector<std::uint8_t> rom_image_;
  std::array<std::uint8_t, kFontSize> font_{};
  std::array<std::uint8_t, kColours> palette_{};  // as written
  std::array<std::uint32_t, kColours> colours_{};
};

// The ATM Turbo (1991): an extra port for its 512K, and CP/M's map chosen by the address of port &FE.
class AtmTurbo1 final : public AtmTurbo {
public:
  explicit AtmTurbo1(const MachineConfig& config) : AtmTurbo(config) {}

  void rebuild_memory_map() override;
  void prepare_for_snapshot() override;
  void trap_trdos(std::uint16_t addr) override;
  [[nodiscard]] std::uint8_t read_port(std::uint16_t port) override;
  void write_port(std::uint16_t port, std::uint8_t value) override;

protected:
  void reset_paging() override;
  void sync_paging(emu::StateArchive& ar) override;

private:
  bool system_ = true;     // CPSYS: the CP/M ROM is in, and the disk controller answers
  bool user_map_ = false;  // RAM from &0000, for CP/M's programs
  std::uint8_t high_page_ = 0;  // port &FDFD
};

// The ATM Turbo 2 (1992) and 2+ (1993): a memory manager that puts any page in any of the four windows, a text mode, an
// IDE interface, and on the 2+ a microcontroller for a PC's keyboard.
class AtmTurbo2 final : public AtmTurbo {
public:
  explicit AtmTurbo2(const MachineConfig& config) : AtmTurbo(config) {}

  void rebuild_memory_map() override;
  void reset_line() override;
  void prepare_for_snapshot() override;
  void trap_trdos(std::uint16_t addr) override;
  [[nodiscard]] std::uint8_t read_port(std::uint16_t port) override;
  void write_port(std::uint16_t port, std::uint8_t value) override;
  [[nodiscard]] devices::AtaDevice* ata() override { return &ata_; }

protected:
  void reset_paging() override;
  void sync_paging(emu::StateArchive& ar) override;
  void start_extended_keys() override;
  void press_extended_key(const std::string& name) override;
  void finish_extended_keys() override;

private:
  static constexpr int kWindows = 4;
  static constexpr std::size_t kKeys = 72;

  // What the keyboard's controller answers a read of port &FE with.
  enum class KeyMode : std::uint8_t { Matrix = 0, Code = 1, CodeAndFlags = 2, Direct = 3 };

  [[nodiscard]] bool dos_active() const { return cpm_ || trdos_paged; }
  void write_control(std::uint16_t port, std::uint8_t value);
  [[nodiscard]] std::uint8_t read_keyboard(std::uint16_t port);
  [[nodiscard]] std::uint8_t keyboard_command(std::uint16_t port);
  [[nodiscard]] std::uint8_t take_key_code();
  void strike(std::size_t key);

  std::array<std::uint8_t, 2 * kWindows> pages_{};  // as written to port &F7: ROM 128's four, then ROM 48's
  bool manager_on_ = false;       // PEN: off, the last ROM page is in every window
  bool cpm_ = true;               // /CPM low
  bool palette_locked_ = false;   // PEN2: port &FF is the disk controller's, not the palette's
  std::uint8_t control_ = 0;      // port &77
  std::uint8_t ata_high_ = 0;     // the drive's high data byte
  devices::AtaDevice ata_;

  // The 2+'s keyboard controller.
  KeyMode key_mode_ = KeyMode::Matrix;
  bool command_next_ = false;
  bool argument_next_ = false;
  std::uint8_t command_ = 0;
  std::uint8_t key_code_ = 0;
  std::uint8_t last_key_ = 0;
  bool caps_lock_ = false;
  bool russian_ = false;
  std::uint8_t repeat_frames_ = 0;
  std::uint8_t repeating_ = 0;  // the key held, plus one
  std::array<bool, kKeys> keys_{};
  std::array<bool, kKeys> keys_before_{};
};

[[nodiscard]] std::unique_ptr<SpectrumBase> make_atm_machine(const MachineConfig& config);

} // namespace vitrine::cores::zx
