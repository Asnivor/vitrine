// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: Altirra 4.40 src/ATAudio/source/pokeytables.cpp (the polynomial counters) and
//   src/ATAudio/source/pokey.cpp (the measured mixing curve), GPL-2.0-or-later, Copyright (C) 2008-2018 Avery Lee

#pragma once

#include "devices/sound/synth/band_limited_synth.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>

namespace vitrine::devices {

// Atari's POKEY (C012294): four audio channels with their timers, the polynomial noise counters and RANDOM,
// the serial port, the keyboard scan, eight pot (paddle) counters and the IRQs for all of these. Stepped one
// machine cycle at a time (1.79 MHz NTSC, 1.77 MHz PAL), from the Altirra Hardware Reference Manual's account
// of the chip (README.md):
//
// - **Timers:** AUDF+1 ticks of the 64 kHz (every 28 cycles) or 15 kHz (every 114) clock; AUDF+4 cycles for
//   channels 1 and 3 at 1.79 MHz, AUDF+7 when one is the low half of a linked 16-bit pair. Linked, the low
//   timer stops reloading itself and clocks the high one; the high one's underflow reloads both.
// - **Audio:** each underflow clocks the channel's output (gated by the 5-bit counter unless AUDC bit 7):
//   a square wave toggles, noise samples the 4- or 9/17-bit counter (each channel a cycle later than the one
//   before). Channels 1 and 2 pass through their high-pass flip-flops (clocked by 3 and 4); volume-only mode
//   forces the output on. The four outputs mix through the chip's measured, saturating DAC curve.
// - **Serial port:** SKCTL bits 4-6 pick the clocks; the output shifter loads SEROUT on the clock's rising
//   edge (IRQ bit 4) and sends start, eight data and stop bits; the input shifter samples the serial input
//   line, in asynchronous mode with timers 3+4 held until a start bit. A finished output byte is offered to
//   the machine (take_sent_byte), which plays the SIO bus.
// - **Keyboard:** the 6-bit scan counter steps at 15 kHz through the 64 key codes with the four-state
//   debounce machine; Shift and Control latch at codes $10 and $00, Break at $30.
// - **Pots:** POTGO starts the count (each 15 kHz tick, or each cycle in fast mode); a pot's register stops
//   when the count reaches its position, and everything stops at 228.
// - **Initialization mode** (SKCTL bits 0-1 clear) holds the 15/64 kHz clocks, the noise counters and the
//   serial and keyboard logic in reset; leaving it starts the clocks at their measured offsets.
class Pokey {
public:
  Pokey() { reset(); }

  // Power-on (POKEY has no reset pin: this is a cold start's state, IRQs off).
  void reset();

  // One machine cycle; `time` is the cycle in the frame, for the synth's level changes.
  void tick(StereoSynth& out, std::uint32_t time);

  [[nodiscard]] std::uint8_t read(int reg);
  [[nodiscard]] std::uint8_t peek(int reg) const;
  void write(int reg, std::uint8_t value, StereoSynth& out, std::uint32_t time);

  // The IRQ line (true: asserted).
  [[nodiscard]] bool irq() const {
    return (irqst_ & irqen_ & 0xF7) != 0 || ((irqen_ & 0x08) != 0 && !tx_busy_);
  }

  // ---- inputs ----
  // The keyboard as the scan sees it: bit n set while the key with scan code n is down.
  void set_keys(std::uint64_t keys) { keys_ = keys; }
  void set_shift(bool down) { shift_ = down; }
  void set_control(bool down) { control_ = down; }
  void set_break(bool down) { break_ = down; }
  // Where each pot's count stops (0-228; 228: nothing connected).
  void set_pot(int pot, std::uint8_t position) { pot_target_[static_cast<std::size_t>(pot & 7)] = position; }
  // The SIO DATA IN line (true: mark, the idle level).
  void set_serial_in(bool level) { serial_in_ = level; }

  // ---- outputs ----
  // A byte the output shifter has finished sending (its stop bit out), once.
  [[nodiscard]] bool take_sent_byte(std::uint8_t& byte) {
    if (!sent_ready_) {
      return false;
    }
    sent_ready_ = false;
    byte = sent_byte_;
    return true;
  }
  // The SIO DATA OUT line as driven: the output shifter's bit, or two-tone mode's tone.
  [[nodiscard]] bool serial_out() const;
  [[nodiscard]] bool keyboard_scanned() const { return (skctl_ & 0x02) != 0; }

  // Registers as last written, for tools.
  [[nodiscard]] std::uint8_t audf(int ch) const { return audf_[static_cast<std::size_t>(ch & 3)]; }
  [[nodiscard]] std::uint8_t audc(int ch) const { return audc_[static_cast<std::size_t>(ch & 3)]; }
  [[nodiscard]] std::uint8_t audctl() const { return audctl_; }
  [[nodiscard]] std::uint8_t skctl() const { return skctl_; }
  [[nodiscard]] std::uint8_t irqen() const { return irqen_; }

  // Mixing: the chip's measured saturating curve (true) or a plain sum.
  void set_nonlinear(bool on) { nonlinear_ = on; }
  // Each channel's share of what is heard (0-100), for a player's display; not state.
  void set_channel_mute(int ch, bool muted) { mute_[static_cast<std::size_t>(ch & 3)] = muted; }

  void sync_state(emu::StateArchive& ar);

private:
  [[nodiscard]] bool init_mode() const { return (skctl_ & 0x03) == 0; }
  [[nodiscard]] bool fast(int ch) const { return ch == 0 ? (audctl_ & 0x40) != 0 : ch == 2 ? (audctl_ & 0x20) != 0 : false; }
  [[nodiscard]] bool linked_low(int ch) const { return ch == 0 ? (audctl_ & 0x10) != 0 : ch == 2 ? (audctl_ & 0x08) != 0 : false; }
  [[nodiscard]] bool linked_high(int ch) const { return ch == 1 ? (audctl_ & 0x10) != 0 : ch == 3 ? (audctl_ & 0x08) != 0 : false; }
  void reload(int ch);
  void fire(int ch);
  void audio_clock(int ch);
  void update_output(StereoSynth& out, std::uint32_t time);
  void assert_irq(std::uint8_t bit) { irqst_ |= static_cast<std::uint8_t>(bit & irqen_); }
  void keyboard_step();
  void pot_step();
  void serial_out_clock();
  void serial_in_clock();
  [[nodiscard]] bool held_by_async(int ch) const { return (ch >= 2) && (skctl_ & 0x10) != 0 && !rx_busy_; }
  [[nodiscard]] bool noise_bit(int ch) const;
  [[nodiscard]] bool poly5_bit(int ch) const;

  // registers
  std::array<std::uint8_t, 4> audf_{}, audc_{};
  std::array<std::uint8_t, 4> audf_seen_{}, audf_prev_{};  // AUDF as the reloads see it (a cycle late)
  std::uint8_t audctl_ = 0, skctl_ = 0, irqen_ = 0;
  std::uint8_t irqst_ = 0;  // pending, active high (the register reads inverted)
  std::uint8_t kbcode_ = 0xFF, serin_ = 0xFF, serout_ = 0;
  std::uint8_t skstat_ = 0xFF;  // bits 7, 6, 5 (the sticky errors); the rest made on reading

  // timers and audio
  std::array<int, 4> counter_{};
  std::array<int, 4> borrow_{};
  int stimer_delay_ = 0;
  int tt_delay_ = 0;  // cycles until two-tone mode's reset  // cycles until STIMER's reset  // a linked high channel's borrow, cycles to go
  std::array<std::uint8_t, 4> ff_{};  // each channel's output flip-flop
  std::array<std::uint8_t, 2> hp_{1, 1};  // the high-pass flip-flops of channels 1 and 2
  std::array<bool, 4> fired_{};
  int t15_ = 114, t64_ = 28;  // cycles to the next 15 kHz and 64 kHz pulse
  bool pulse15_ = false, pulse64_ = false;
  int last_level_ = 0;
  bool nonlinear_ = true;
  std::array<bool, 4> mute_{};  // (not state)

  // noise counters: positions in their patterns
  std::uint32_t p4_ = 0, p5_ = 0, p9_ = 0, p17_ = 0;

  // serial output
  bool serout_pending_ = false;
  bool tx_busy_ = false;
  std::uint16_t tx_shift_ = 0;
  int tx_bits_ = 0;
  std::uint8_t tx_byte_ = 0;
  bool tx_level_ = true;   // the bit on SIO DATA OUT
  bool out_clock_ = false; // the output clock's divide-by-two
  bool two_tone_ff_ = false;
  bool sent_ready_ = false;
  std::uint8_t sent_byte_ = 0;
  // serial input
  bool serial_in_ = true;
  bool rx_busy_ = false;
  int rx_half_ = 0;  // timer 4 periods since the start bit began
  std::uint16_t rx_shift_ = 0;
  bool in_clock_ = false;

  // keyboard
  std::uint64_t keys_ = 0;
  bool shift_ = false, control_ = false, break_ = false;
  bool shift_latch_ = false, control_latch_ = false, break_latch_ = false;
  std::uint8_t kb_counter_ = 0, kb_compare_ = 0, kb_state_ = 0;

  // pots
  std::array<std::uint8_t, 8> pot_{};
  std::array<std::uint8_t, 8> pot_target_{228, 228, 228, 228, 228, 228, 228, 228};
  std::uint8_t allpot_ = 0;
  std::uint8_t pot_count_ = 0;
  bool pot_scanning_ = false;
  bool poly_hold_ = false;
  int init_age_ = 100;  // cycles since initialization mode was entered (to 11)
};

}  // namespace vitrine::devices
