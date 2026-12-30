// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/calendar.h"
#include "devices/sound/ay3891x/ay3891x.h"
#include "devices/sound/synth/band_limited_synth.h"
#include "devices/video/tms9918/tms9918.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>

namespace vitrine::cores::rc2014 {

// The optional TMS9918A video card, at the MSX's ports (98 data, 99 control) or the ColecoVision's (BE data, BF
// control). The chip is devices::Tms9918, a TMS9918A with 16K of VRAM; time is its dot clock.
class TmsCard {
public:
  enum class Ports : std::uint8_t { kMsx, kColeco };

  void configure(Ports ports) { ports_ = ports; }
  void power_on();
  [[nodiscard]] bool handles(std::uint8_t port) const;
  [[nodiscard]] std::uint8_t read(std::uint8_t port, std::int64_t dot);
  void write(std::uint8_t port, std::uint8_t value, std::int64_t dot);
  void run_to(std::int64_t dot) { vdp_.run_to(dot); }
  [[nodiscard]] std::int64_t next_event() const { return vdp_.next_event(); }
  [[nodiscard]] bool interrupt() const { return vdp_.interrupt(); }
  [[nodiscard]] const std::uint32_t* pixels() const { return vdp_.pixels(); }
  [[nodiscard]] static int width() { return devices::Tms9918::kVisibleWidth; }
  [[nodiscard]] int height() const { return vdp_.visible_lines(); }
  void sync_state(emu::StateArchive& archive) { vdp_.sync_state(archive); }

private:
  [[nodiscard]] bool data_port(std::uint8_t port) const;
  [[nodiscard]] bool control_port(std::uint8_t port) const;

  Ports ports_ = Ports::kMsx;
  devices::Tms9918 vdp_{devices::Tms9918::Model::Tms9918A, 16384};
};

// The optional YM2149 / AY-3-8910 sound card: Ed Brindley's RC2014 card, whose register port is D8 and data port D0,
// or the MSX's ports (A0 register, A1 data). The chip is devices::Ay3891x, clocked at the card's 1.8432 MHz (the
// backplane's 7.3728 MHz divided by four).
class AyCard {
public:
  enum class Ports : std::uint8_t { kRc2014, kMsx };
  static constexpr int kChipClockHz = 1'843'200;

  void configure(Ports ports, int host_clock_hz, int frame_length);
  void power_on();
  void set_volume(int volume) { psg_.set_volume(volume); }
  // A port read or write: true if the card answered. `host_time` is the T-states into the frame.
  bool read(std::uint8_t port, std::uint8_t& value);
  bool write(std::uint8_t port, std::uint8_t value, std::uint32_t host_time, devices::StereoSynth& synth);
  void end_frame(devices::StereoSynth& synth) { psg_.end_frame(synth); }
  void sync_state(emu::StateArchive& archive) { psg_.sync_state(archive); }

private:
  Ports ports_ = Ports::kRc2014;
  devices::Ay3891x psg_;
};

// The optional digital I/O module: eight switches read at port 0 and eight lights written there.
class DigitalIo {
public:
  void power_on() { switches_ = 0; leds_ = 0; }
  [[nodiscard]] std::uint8_t read() const { return switches_; }
  void write(std::uint8_t value) { leds_ = value; }
  void set_switches(std::uint8_t value) { switches_ = value; }
  [[nodiscard]] std::uint8_t leds() const { return leds_; }
  void sync_state(emu::StateArchive& archive);

private:
  std::uint8_t switches_ = 0;
  std::uint8_t leds_ = 0;
};

// The optional DS1302 real-time clock at port C0 (write: bit 4 CE, bit 6 SCLK, bit 5 = 1 releases the data line to
// the chip, bit 7 the data when bit 5 is 0; read: bit 0 is the chip's data). Its calendar counts emulated seconds
// from the "Clock start" setting, never the host's clock.
class Ds1302 {
public:
  static constexpr int kClockHz = 7'372'800;

  void power_on(const Calendar& start, std::int64_t now);
  void run_to(std::int64_t now);
  void write_control(std::uint8_t value);
  [[nodiscard]] std::uint8_t read_control() const { return io_out_ ? 0x01 : 0x00; }
  void sync_state(emu::StateArchive& archive);

private:
  [[nodiscard]] std::uint8_t read_byte(int reg) const;
  void write_byte(int reg, std::uint8_t value);
  void reset_interface();

  Calendar calendar_;
  std::int64_t last_ = 0;
  std::int64_t sub_second_ = 0;
  bool halted_ = false;
  bool write_protect_ = false;
  std::array<std::uint8_t, 31> ram_{};
  // the three-wire interface
  bool ce_ = false;
  bool sclk_ = false;
  int bit_count_ = 0;
  std::uint8_t shift_ = 0;
  bool command_valid_ = false;
  bool is_read_ = false;
  bool is_ram_ = false;
  bool burst_ = false;
  int reg_ = 0;
  int data_bits_ = 0;
  std::uint8_t data_ = 0;
  std::uint8_t io_out_ = 1;
  int read_bit_ = 0;
  std::uint8_t read_value_ = 0;
  int bytes_ = 0;
};

} // namespace vitrine::cores::rc2014
