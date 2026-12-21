// SPDX-License-Identifier: BSD-3-Clause
// Copyright-holders: Frank Palazzolo, Aaron Giles, Jonathan Gevaryahu, Raphael Nabet, Couriersud, Michael Zapf
// Derived from: MAME src/devices/sound/tms5220.cpp @ d0f1c15a0f6df2dd51a754cb46e6175b7079c8f2,
//   tms5220.h, and the TMS5220's and TMS5200/CD2501E's tables in tms5110r.hxx
//   @ 2d5bb2dc20176f765a5fb7f1e59ff4e27a41e34e
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/sound/tms6100/tms6100.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <vector>

namespace vitrine::devices {

// Texas Instruments' TMS5220 and TMS5200/CD2501E voice synthesis processors (README.md): linear-predictive
// speech, a frame of energy, pitch and ten reflection coefficients every 25 ms, interpolated eight times a
// frame and run through a ten-stage lattice filter, from a TMS6100 speech ROM (Speak) or from a 16-byte FIFO
// the host fills (Speak External). One sample every 80 chip clocks: 8 kHz at the BBC's and TI-99's 640 kHz.
//
// The host side: /RS and /WS (active low), the data bus, and two outputs, /READY and /INT. A read or write
// starts when its line falls; /READY goes high again 16 chip clocks later, when the byte has been taken or
// the status latched (io_clock() counts them). The machine runs the chip's clock and takes each sample.
class Tms5220 {
public:
  static constexpr int kClockDivider = 80;  // chip clocks per output sample

  // The chip's coefficient set. The TMS5220 (the BBC Micro's speech system, the default) and the
  // TMS5200/CD2501E (the TI-99/4A Speech Synthesizer; MAME treats CD2501E as TMS5200) share the energy,
  // chirp, interpolation, frame format and host interface; only their pitch and K tables differ (MAME
  // tms5110r.hxx: TI_5220_PITCH and TI_5110_5220_LPC against TI_2501E_PITCH and TI_2801_2501E_LPC).
  enum class Variant {
    kTms5220,
    kTms5200,
  };

  explicit Tms5220(std::vector<std::uint8_t> vsm_rom, Variant variant = Variant::kTms5220);

  // The frame last parsed, with its energy, pitch and K indices looked up in the selected chip's tables
  // (before the chip's silence and unvoiced zeroing). For tests and debugging.
  struct DecodedFrame {
    std::int16_t energy = 0;
    std::int16_t pitch = 0;
    std::array<std::int16_t, 10> k{};
  };
  [[nodiscard]] DecodedFrame decoded_frame() const;

  void reset();

  // /RS (bit 1) and /WS (bit 0), active low, as the machine drives them.
  void set_lines(std::uint8_t rs_ws);
  // The data bus while /WS is low: the byte the chip takes when /READY rises.
  void data_w(std::uint8_t data);
  // The data bus while /RS is low: the status (or a Read Byte's data) latched when /READY rose.
  [[nodiscard]] std::uint8_t status_r() const;
  [[nodiscard]] bool ready_low() const { return !ready_read(); }  // /READY
  [[nodiscard]] bool int_low() const { return irq_pin_; }          // /INT

  // One chip clock of the host interface (the /READY timer).
  void io_clock() {
    if (io_timer_ > 0 && --io_timer_ == 0) {
      io_ready_fired();
    }
  }
  [[nodiscard]] bool io_pending() const { return io_timer_ > 0; }
  // One output sample (every kClockDivider chip clocks), -32768 to 32767; -1 when silent.
  std::int16_t sample();
  [[nodiscard]] bool talking() const { return talk_status() || talkd_; }

  void sync_state(emu::StateArchive& ar);

private:
  static constexpr unsigned kFifoSize = 16;
  static constexpr std::uint8_t kNoCommand = 0xFF;

  void vsm_write(bool rc, bool m0, bool m1, std::uint8_t addr);
  void vsm_write_addr(std::uint8_t addr);
  bool vsm_read();
  void vsm_read_and_branch();
  void perform_dummy_read();
  void data_write(std::uint8_t data);
  void update_fifo_status_and_ints();
  int read_bits(int count);
  std::uint8_t status_read(bool clear_int);
  [[nodiscard]] bool ready_read() const;
  void process_command(std::uint8_t cmd);
  void parse_frame();
  void set_interrupt_state(bool state);
  void io_ready_fired();
  void clear_new_frame();
  [[nodiscard]] std::int32_t lattice_filter();
  [[nodiscard]] static std::int16_t clip_analog(std::int16_t clip);
  [[nodiscard]] static std::int32_t matrix_multiply(std::int32_t a, std::int32_t b);

  [[nodiscard]] bool talk_status() const { return spen_ || talkd_; }
  [[nodiscard]] bool new_frame_stop_flag() const { return new_energy_ == 0x0F; }
  [[nodiscard]] bool new_frame_silence_flag() const { return new_energy_ == 0; }
  [[nodiscard]] bool new_frame_unvoiced_flag() const { return new_pitch_ == 0; }

  Tms6100 vsm_;
  Variant variant_ = Variant::kTms5220;
  bool schedule_dummy_read_ = false;
  std::uint8_t read_byte_register_ = 0;
  bool rdb_flag_ = false;

  std::array<std::uint8_t, kFifoSize> fifo_{};
  std::uint8_t fifo_head_ = 0, fifo_tail_ = 0, fifo_count_ = 0, fifo_bits_taken_ = 0;

  bool previous_talk_status_ = false, spen_ = false, ddis_ = false, talk_ = false, talkd_ = false;
  bool buffer_low_ = true, buffer_empty_ = true, irq_pin_ = false;
  std::uint8_t command_register_ = kNoCommand;
  bool data_latched_ = false;

  bool olde_ = true, oldp_ = true;
  std::uint8_t new_energy_ = 0, new_pitch_ = 0;
  std::array<std::uint8_t, 10> new_k_{};
  std::int16_t current_energy_ = 0, current_pitch_ = 0;
  std::array<std::int16_t, 10> current_k_{};
  std::uint16_t previous_energy_ = 0;
  std::uint8_t subcycle_ = 0, subc_reload_ = 1, pc_ = 0, ip_ = 0;
  bool inhibit_ = true, uv_zpar_ = false, zpar_ = false, pitch_zero_ = false;
  std::uint16_t pitch_count_ = 0;
  std::array<std::int32_t, 11> u_{};
  std::array<std::int32_t, 10> x_{};
  std::uint16_t rng_ = 0x1FFF;
  std::int16_t excitation_ = 0;

  bool io_ready_ = true;
  bool true_timing_ = false;
  std::uint8_t rs_ws_ = 0x03;
  std::uint8_t read_latch_ = 0xFF, write_latch_ = 0;
  int io_timer_ = 0;  // chip clocks to /READY rising; 0 when none is due
};

} // namespace vitrine::devices
