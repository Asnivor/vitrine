// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// What the MSX turbo R has beside an MSX2+: the S1990 (its processors' switch and system timer), the PCM converter,
// Panasonic's firmware mapper and the FS-A1GT's MIDI interface. Written from the MSX Assembly Page's port list and
// R800 manual, the machines' own BIOS, and MAME's msx_s1990.cpp, panasonic08r.cpp and music.cpp (BSD-3-Clause) for the
// registers. Times are cycles of 3.58 MHz since the machine was made, or, called `frame time`, since the frame began.

#pragma once

#include "devices/io/i8251/i8251.h"
#include "devices/io/i8253/i8253.h"
#include "devices/sound/synth/band_limited_synth.h"
#include "emu/services.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::cores::msx {

// The S1990, which stands between the processors and the machine: sixteen registers at &E4 (number) and &E5 (value),
// and a 16-bit counter at &E6 and &E7.
class S1990 {
public:
  void reset(std::int64_t now);

  void select(std::uint8_t value) { selected_ = value & 0x0F; }
  [[nodiscard]] std::uint8_t read() const;
  void write(std::uint8_t value) { registers_[selected_] = value; }
  // A byte written to memory: registers 14 and 15 hold the last two.
  void wrote(std::uint8_t value) {
    registers_[14] = registers_[15];
    registers_[15] = value;
  }

  [[nodiscard]] bool r800() const { return (registers_[6] & 0x20) == 0; }
  // The BIOS, sub-ROM and Kanji BASIC run from their copies at the top of the memory.
  [[nodiscard]] bool dram() const { return (registers_[6] & 0x40) == 0; }

  void restart_counter(std::int64_t now) { counter_start_ = now; }
  [[nodiscard]] std::uint8_t counter(int half, std::int64_t now) const;

  void sync_state(emu::StateArchive& archive);

  bool firmware_switch = false; // the switch over the keyboard that starts the built-in programs

private:
  std::array<std::uint8_t, 16> registers_{};
  std::uint8_t selected_ = 0;
  std::int64_t counter_start_ = 0;
};

// The 8-bit D/A converter at &A4 and &A5, with a comparator that makes it an A/D converter for the microphone. Nothing
// is plugged into the microphone's socket.
class Pcm {
public:
  void reset(std::int64_t now, std::int64_t frame_base, devices::StereoSynth& synth);
  // What was buffered reaches the converter, up to `now`.
  void run_to(std::int64_t now, std::int64_t frame_base, devices::StereoSynth& synth);

  void write_data(std::uint8_t value, std::int64_t now, std::int64_t frame_base, devices::StereoSynth& synth);
  void write_control(std::uint8_t value, std::int64_t now, std::int64_t frame_base, devices::StereoSynth& synth);
  [[nodiscard]] std::uint8_t counter(std::int64_t now) const;
  [[nodiscard]] std::uint8_t status() const;
  // Bit 1 of the control register low silences the whole machine.
  [[nodiscard]] bool muted() const { return (control_ & 0x02) == 0; }

  void set_volume(int percent) { gain_ = percent * 5 / 4; }

  void sync_state(emu::StateArchive& archive);

private:
  void convert(std::int64_t time, std::int64_t frame_base, devices::StereoSynth& synth);

  std::uint8_t data_ = 0x80, output_ = 0x80, control_ = 0;
  bool pending_ = false;
  std::int64_t written_ = 0; // the tick of the last write
  int level_ = 0;
  int gain_ = 94;
};

// Panasonic's mapper in slot 3-3: eight 8K windows on the 4 MB firmware ROM, the battery-backed RAM (banks &80-&83) and
// the machine's memory (from bank &180).
class FirmwareMapper {
public:
  static constexpr int kSram = 0x80, kRam = 0x180;

  void reset();
  [[nodiscard]] int bank(std::size_t window) const { return banks_[window]; }
  // A read at &6000-&7FFF that is one of the mapper's registers.
  [[nodiscard]] bool read(std::uint16_t address, std::uint8_t& value) const;
  // A write there; true if a window may have moved.
  bool write(std::uint16_t address, std::uint8_t value);
  void sync_state(emu::StateArchive& archive);

private:
  void set(std::size_t window, std::uint8_t value);

  std::array<std::uint16_t, 8> banks_{};
  std::uint8_t high_ = 0, control_ = 0;
};

// The FS-A1GT's MIDI interface: an 8251 at &E8 and &E9, an 8254 on 4 MHz at &EC-&EF whose counter 0 is the 8251's
// clock and whose counter 2 interrupts the machine, the interrupt cleared by a write to &EA.
class MidiInterface final : public emu::MidiOut {
public:
  MidiInterface() { sent_.reserve(kRoom); }

  void reset(std::int64_t now);
  void begin_frame() { sent_.clear(); }
  void run_to(std::int64_t now);
  // When the timer's interrupt may next change (cycles).
  [[nodiscard]] std::int64_t next_event() const;
  [[nodiscard]] bool interrupt() const;

  [[nodiscard]] std::uint8_t read(int port, std::int64_t now);
  void write(int port, std::uint8_t value, std::int64_t now);
  void sync_state(emu::StateArchive& archive);

  [[nodiscard]] std::span<const Byte> midi_sent() const override { return sent_; }
  [[nodiscard]] bool record_midi() const override { return record; }

  bool record = false; // a cosmetic setting

private:
  static constexpr std::size_t kRoom = 2048;
  void keep_sent();

  devices::I8251 usart_;
  devices::I8253 timer_{devices::I8253::Part::k8254};
  bool timer_latch_ = false;
  std::int64_t clock_ = 0;       // the 8254's clocks since the machine was made
  std::int64_t usart_clock_ = 0; // and the 8251's
  std::vector<Byte> sent_;
};

} // namespace vitrine::cores::msx
