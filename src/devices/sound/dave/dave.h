// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright (c) Curt Coder (MAME)
// Derived from: MAME @ db241df3f0 src/mame/enterprise/dave.cpp, dave.h (Curt Coder), BSD-3-Clause: the interrupt
// controller, the paging and the ports
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#pragma once

#include "devices/sound/synth/band_limited_synth.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::devices {

// Dave, the Enterprise 64/128's custom chip: the 4 MB memory's paging, the interrupt controller, the keyboard
// and tape ports, and the sound.
//
// Ports (the core decodes A0-BF to it):
//   A0-A5  tone 0-2 period: 12 bits (low byte, then bits 8-11 in the next register's low nibble); the high
//          nibble selects the polynomial-counter distortion (none, 4, 5 or 7/17-bit), the high-pass filter
//          and the ring modulator
//   A6     noise: bits 0-1 its clock (31.25 kHz, or tone 0, 1 or 2); bits 2-3 the polynomial length
//          (17, 15, 11 or 9); bit 4 swaps the 7-bit and variable counters between tones and noise; bits
//          5-7 the low-pass filter, high-pass filter and ring modulator
//   A7     bits 0-2 hold tone 0-2 in sync (low, stopped); bit 3 the left output is A8's value (D/A); bit 4 the
//          right output is AC's; bits 5-6 the selectable interrupt: 1 kHz, 50 Hz, tone 0 or tone 1
//   A8-AB  left volumes (6 bits): tones 0-2 and noise; AC-AF the right's
//   B0-B3  the four 16 KB segments' pages (read back too)
//   B4     interrupts. Read: bit 0 the selectable source's level, 1 its latch, 2 the 1 Hz level, 3 its latch,
//          4 INT1 (Nick's video interrupt), 5 its latch, 6 INT2, 7 its latch. Write: bits 0, 2, 4, 6 enable
//          those sources, a 1 in bits 1, 3, 5, 7 clears that latch. The Z80's /INT is any enabled latch.
//   B5     write: keyboard row (bits 0-3), printer strobe (4), tape monitor (5), tape remotes (6, 7); read: the
//          row's eight keys (active low)
//   B6     read: the joysticks (bits 0-2, by the row in B5), the tape input (6, 7)
//   B7     write: serial/network and tape output (the core's)
//   BF     the system clock and wait-state configuration
// A level latches on its rising edge (MAME's dave_device). The time bases count the Z80's 4 MHz.
class Dave {
public:
  static constexpr int kPageSize = 0x4000;
  static constexpr int kPages = 256;
  static constexpr int kSegments = 4;
  static constexpr int kCpuHz = 4'000'000;

  // `ram_bytes` is the RAM fitted (64 KB to 4 MB); it occupies the top pages of the 4 MB space.
  void configure(int ram_bytes);
  void attach(StereoSynth* synth) { synth_ = synth; }

  // ---- the 4 MB memory, with the four 16 KB segments mapped by the page registers ----
  [[nodiscard]] bool present(int page) const {
    return page >= 0 && page < kPages && present_[static_cast<std::size_t>(page)];
  }
  void set_page(int segment, std::uint8_t page) { page_[static_cast<std::size_t>(segment & 3)] = page; }
  [[nodiscard]] std::uint8_t page(int segment) const { return page_[static_cast<std::size_t>(segment & 3)]; }
  [[nodiscard]] std::uint8_t read(std::uint16_t address) const;
  void write(std::uint16_t address, std::uint8_t value);
  [[nodiscard]] std::uint8_t read_physical(std::uint32_t address) const;
  void write_physical(std::uint32_t address, std::uint8_t value);
  // Nick's view: the top 64 KB (pages FC-FF) as one block, or nullptr if not fitted.
  [[nodiscard]] std::uint8_t* video_ram();
  [[nodiscard]] const std::uint8_t* video_ram() const;
  [[nodiscard]] std::span<std::uint8_t> ram() { return ram_; }
  [[nodiscard]] std::vector<std::uint8_t>& ram_vector() { return ram_; }
  [[nodiscard]] std::span<const std::uint8_t> ram() const { return ram_; }
  [[nodiscard]] int ram_bytes() const { return ram_bytes_; }
  // Wait states for an access in this segment: the video pages (FC-FF) share Nick's bus.
  [[nodiscard]] int wait_states(std::uint16_t address) const;

  // ---- interrupts ----
  [[nodiscard]] std::uint8_t interrupt_status() const { return irq_status_; }
  [[nodiscard]] bool irq() const { return (irq_status_ & (irq_enable_ << 1) & kLatches) != 0; }
  void set_int1(bool level);  // Nick's VINT
  void set_int2(bool level);  // the expansion bus's

  // Runs the time bases and the sound for `tstates` Z80 cycles, ending at `now` (the frame's cycle count).
  void tick(int tstates, std::uint32_t now);

  // ---- the keyboard and tape ports ----
  void set_key(int row, int column, bool down);
  // The joysticks in the CONTROL sockets share bit 0 of B6, a switch for each row that B5 selects: 0-4 the first's
  // fire, up, down, left and right, 5-9 the second's (EXOS 2.1 reads them so at 0x2FBC).
  void set_joystick(int row, bool down);
  void set_tape_ear(bool level) { tape_ear_ = level; }
  [[nodiscard]] std::uint8_t read_port(std::uint8_t port);
  void write_port(std::uint8_t port, std::uint8_t value);
  [[nodiscard]] std::uint8_t keyboard_control() const { return b5_; }
  [[nodiscard]] std::uint8_t b7() const { return b7_; }

  void reset();
  void sync_state(emu::StateArchive& ar);

  // Direct register view for tests and tools.
  [[nodiscard]] const std::array<std::uint8_t, 16>& registers() const { return regs_; }
  // The channels' outputs as the mixer sees them (tone 0-2 and the noise), after distortion, filters and
  // ring modulation, for tests.
  [[nodiscard]] int tone_output(int channel) const { return final_[static_cast<std::size_t>(channel & 3)]; }
  [[nodiscard]] int noise_output() const { return final_[3]; }
  // The state of the polynomial counter currently feeding the noise channel (17 bits at most).
  [[nodiscard]] std::uint32_t noise_polynomial() const;

  static constexpr std::uint8_t kSelLevel = 0x01, kSelLatch = 0x02, k1HzLevel = 0x04, k1HzLatch = 0x08,
                                kInt1Level = 0x10, kInt1Latch = 0x20, kInt2Level = 0x40, kInt2Latch = 0x80,
                                kLatches = 0xAA;

private:
  void sound_tick(std::uint32_t at);
  void selectable_edge();
  void selectable_tone_overflow();
  [[nodiscard]] int tone_period(int channel) const;
  void output(std::uint32_t at);
  // One clock of a maximal-length polynomial counter: the register shifts left, the new bit 0 is the
  // XOR of the two taps, and that bit is the counter's output. A zero state is reloaded with all ones.
  static void clock_polynomial(std::uint32_t& state, int bits, int tap_a, int tap_b);
  [[nodiscard]] std::uint32_t& noise_counter();

  std::vector<std::uint8_t> ram_;
  std::array<bool, kPages> present_{};
  std::array<std::uint8_t, kSegments> page_{};
  int ram_bytes_ = 0;

  std::uint8_t irq_status_ = 0, irq_enable_ = 0;
  std::int64_t one_hz_count_ = 0, sel_count_ = 0;
  int sound_sub_ = 0;  // Z80 cycles towards the next 250 kHz tick

  std::array<std::uint8_t, 10> keys_{};  // active low, 10 rows of 8
  std::uint8_t b5_ = 0, b7_ = 0, bf_ = 0;
  std::uint16_t joy_ = 0; // a bit for each row, set while its switch is closed
  bool tape_ear_ = false;

  std::array<std::uint8_t, 16> regs_{};  // A0-AF
  std::array<int, 3> tone_count_{};
  std::array<int, 3> tone_level_{};   // each tone's flip-flop (or sampled polynomial bit)
  int noise_count_ = 0;
  std::uint32_t poly4_ = 0, poly5_ = 0, poly7_ = 0, polyvar_ = 0;  // the polynomial counters
  int noise_level_ = 0;                                            // the noise's sample-and-hold
  std::array<int, 4> final_{};       // tone 0-2 and noise, after filters and ring modulation
  std::array<int, 4> last_final_{};  // their value at the previous 250 kHz tick
  std::array<bool, 4> falling_{};    // a one-tick edge marker for the filters and clocks
  std::array<int, 2> out_{};
  StereoSynth* synth_ = nullptr;
};

} // namespace vitrine::devices
