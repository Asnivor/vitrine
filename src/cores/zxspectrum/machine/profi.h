// SPDX-License-Identifier: MIT AND GPL-3.0-or-later
// Copyright (C) 2009 SAM style; Copyright (C) Andy Karpov and the Karabas-Pro authors
// Derived from: Xpeccy @ 87e5c3a803
//               src/libxpeccy/hardware/profi.c, video/video.c; Karabas-Pro firmware/src/fpga/profi/rtl
// (memory.vhd,
//   video/profi_video.vhd, video/video.vhd, karabas_pro.vhd)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#pragma once

#include "cores/zxspectrum/machine/spectrum_base.h"
#include "devices/rtc/mc146818/mc146818.h"
#include "devices/storage/ata/ata_device.h"

#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>

namespace vitrine::cores::zx {

// The Profi of Condor and Kramis (Moscow, 1991 on): a 128 with 1 MB, TR-DOS, and CP/M on a picture of 512 by 240 dots
// with its own colours for every eight of them (docs/zxspectrum.md, "The Profi").
class Profi final : public SpectrumBase {
public:
  explicit Profi(const MachineConfig& config);

  void init_rom(std::span<const std::uint8_t> image) override;
  void hard_reset() override;
  void soft_reset() override;
  void reset_line() override;
  void prepare_for_snapshot() override;
  [[nodiscard]] std::uint8_t read_bus(std::uint16_t addr) override;
  void write_bus(std::uint16_t addr, std::uint8_t value) override;
  [[nodiscard]] bool is_contended(std::uint16_t) const override { return false; }
  [[nodiscard]] bool contended_bank_paged() const override { return false; }
  [[nodiscard]] bool dos_at_reset() const override { return true; }
  [[nodiscard]] std::uint8_t fetch_screen_memory(std::uint16_t addr) override;
  void trap_trdos(std::uint16_t addr) override;
  void on_nmi() override;
  void rebuild_memory_map() override;
  [[nodiscard]] std::uint8_t read_port(std::uint16_t port) override;
  void write_port(std::uint16_t port, std::uint8_t value) override;
  void draw_picture(const Ula::Canvas& canvas, int from, int to) override;
  [[nodiscard]] devices::AtaDevice* ata() override { return &ata_; }

  void end_model_sound() override;
  // The keys of the PC keyboard's that a Spectrum hasn't: its controller presses the Spectrum's for them, and some with
  // a sixth line.
  struct PcKey {
    std::string_view control;
    std::string_view plain;
    std::string_view shifted; // with Symbol Shift held, which is a PC's Shift here
  };
  [[nodiscard]] static std::span<const PcKey> pc_keys();
  void start_extended_keys() override;
  void press_extended_key(const std::string& name) override;
  void finish_extended_keys() override;

  static constexpr int kPages = 64;

private:
  static constexpr std::size_t kColours = 16;

  // Port &DFFD.
  static constexpr std::uint8_t kHighPage = 0x07;
  static constexpr std::uint8_t kWindowAt4000 = 0x08; // the chosen page is at &4000, and page 7 at &C000
  static constexpr std::uint8_t kNoRom = 0x10;        // page 0 at &0000, and &7FFD can't be locked
  static constexpr std::uint8_t kCpm = 0x20;
  static constexpr std::uint8_t kPage6At8000 = 0x40;
  static constexpr std::uint8_t kWide = 0x80;

  [[nodiscard]] bool wide() const { return (port_dffd_ & kWide) != 0; }
  [[nodiscard]] bool cpm() const { return (port_dffd_ & kCpm) != 0; }
  // The clock, the hard disk and the disk controller's second set of ports are there.
  [[nodiscard]] bool extended_ports() const { return rom_paged != 0 ? cpm() : trdos_paged; }
  // The controller's own port, &1F to &7F or &FF, that `port` reaches as things are; 0 for none.
  [[nodiscard]] std::uint16_t disk_port(std::uint16_t port) const;
  void press(std::string_view keys);
  void reset_board();
  void reset_palette();
  void write_dffd(std::uint8_t value);
  void write_palette(std::uint16_t port);
  void slow_down();
  [[nodiscard]] std::uint8_t pixel(int half_dot, int line) const;
  void sync_model_state(emu::StateArchive& ar) override;

  std::uint8_t port_dffd_ = 0;
  std::uint16_t pc_keys_down_ = 0; // of the keys with two meanings, by their places in the table
  bool sixth_line_ = false;
  std::uint8_t ata_high_ = 0; // the drive's high data byte
  std::array<std::uint32_t, kColours> colours_{};
  std::int64_t slowed_to_ = 0; // the processor's clock, as far as it has been slowed for the wide picture
  int slow_rest_ = 0;
  devices::Mc146818 clock_;
  devices::AtaDevice ata_;
};

} // namespace vitrine::cores::zx
