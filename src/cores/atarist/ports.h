// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/io/mc6850/mc6850.h"
#include "emu/controller.h"
#include "emu/core.h"
#include "emu/services.h"

#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace vitrine::cores::atarist {

// The ST's MIDI OUT socket: the second ACIA's bytes, each as long on the line as its clock makes it, so that a program
// that sends by interrupt gets one for every byte.
class MidiPort final : public emu::MidiOut {
public:
  MidiPort() { sent_.reserve(kRoom); }

  void reset() { left_ = 0; }
  void begin_frame() { sent_.clear(); }
  // Time passes, up to `now` (CPU cycles since power-on); true if the ACIA took a byte off the program's hands.
  bool advance(int cycles, std::int64_t now, int frequency, devices::Mc6850& acia);
  void sync_state(emu::StateArchive& archive) { archive.sync("MidiLeft", left_); }

  [[nodiscard]] std::span<const Byte> midi_sent() const override { return sent_; }
  [[nodiscard]] bool record_midi() const override { return record; }

  bool record = false; // a cosmetic setting

private:
  static constexpr std::size_t kRoom = 2048;
  std::vector<Byte> sent_;
  std::int64_t left_ = 0; // cycles until the line is free
};

// What is plugged into the parallel port: the PSG's port B, its port A bit 5 (STROBE) and the MFP's BUSY input.
// Derived from: Hatari @ 7deb4ff4c4 src/psg.c and src/mfp.c (the four-player adapter's wiring), GPL-2.0-or-later
class ParallelPort final : public emu::Printer {
public:
  enum class Device : std::uint8_t { None, Printer, Joysticks };

  ParallelPort(emu::ControllerDefinition& controller, const std::string& device);

  [[nodiscard]] Device device() const { return device_; }
  void begin_frame(const emu::InputFrame& input);
  // The PSG's port A was written, with port B holding `data`.
  void port_a_written(std::uint8_t value, std::uint8_t data);
  [[nodiscard]] std::uint8_t port_a() const { return joystick_fire(1) ? 0xDF : 0xFF; }
  [[nodiscard]] std::uint8_t port_b() const;
  [[nodiscard]] bool busy() const; // the BUSY line, high with nothing there to pull it down
  void sync_state(emu::StateArchive& archive) { archive.sync("Strobe", strobe_); }

  [[nodiscard]] std::span<const std::uint8_t> printed() const override { return printed_; }

private:
  [[nodiscard]] bool joystick_fire(std::size_t stick) const { return (sticks_[stick] & 0x80) != 0; }

  static constexpr std::size_t kRoom = 32768;
  Device device_;
  std::array<std::array<std::size_t, 5>, 2> buttons_{};
  std::array<std::uint8_t, 2> sticks_{}; // up 1, down 2, left 4, right 8, fire 80: players 3 and 4
  bool strobe_ = false;
  std::vector<std::uint8_t> printed_;
};

} // namespace vitrine::cores::atarist
