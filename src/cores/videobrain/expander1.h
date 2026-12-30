// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/cassette.h"
#include "cores/shared/slot_bay.h"
#include "devices/cpu/f8/f8.h"
#include "devices/io/mk3870_timer/mk3870_timer.h"
#include "emu/controller.h"
#include "emu/services.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace vitrine::cores::videobrain {

// The Expander 1, a box on the ACCESSORY socket: an MK3870 (an F8 in one chip) with a program of its own, two cassette
// recorders that it starts and stops, and two serial sockets. The console speaks to it a bit at a time over two lines,
// and its third line is the console's external interrupt.
//
//   Port 0:  bit 0 PLAYBACK's motor, bit 1 RECORD's, bits 2 and 3 a pulse up or down for RECORD, bit 7 from PLAYBACK
//   Port 1:  bits 0 and 7 the console's two lines, bit 1 its interrupt
//   Port 4:  the printer, bit 0 out and bit 7 in
//   Port 5:  the modem, the same
//
// The wiring is documented by MAME (src/devices/bus/vidbrain/expander1.cpp, BSD-3-Clause, Curt Coder).
class Expander1 final : public emu::TapeDeckStatus, public emu::DriveLight {
public:
  static constexpr std::size_t kRomSize = 0x800;
  // Half the crystal of 3.579545 MHz, which is the console's colour clock too.
  static constexpr int kClockDivider = 2;

  // `interrupt` hears when the line changes. `colour_hz` is the console's clock.
  Expander1(std::span<const std::uint8_t> rom, double colour_hz, std::function<void(bool)> interrupt);

  // The two recorders: their slots and their buttons.
  void attach(SlotBay& bay, emu::ControllerDefinition& controller);
  void sample(const emu::InputFrame& input);

  // The clock goes on from where it was.
  void power_on();
  // Master Control resets it too, for as long as it is down.
  void reset();

  // Up to a time in the console's colour clock.
  void run_to(std::int64_t colour_clock);

  // The two lines, as bits 0 and 1: what the console puts on them, and what the box does.
  void set_lines(std::uint8_t lines) { console_lines_ = lines; }
  [[nodiscard]] std::uint8_t lines() const {
    return static_cast<std::uint8_t>((port1_ & 1) | (port1_ >> 7) << 1);
  }

  void sync_state(emu::StateArchive& archive);

  // ---- emu::TapeDeckStatus ----
  // The tape panel draws one deck: the one in use.
  [[nodiscard]] std::size_t media_slot() const override { return shown().media_slot(); }
  [[nodiscard]] bool loaded() const override { return shown().loaded(); }
  [[nodiscard]] bool playing() const override { return shown().playing(); }
  [[nodiscard]] bool tape_recording() const override { return shown().tape_recording(); }
  [[nodiscard]] std::optional<BlankTape> blank_tape() const override { return shown().blank_tape(); }
  [[nodiscard]] int current_block() const override { return shown().current_block(); }
  [[nodiscard]] std::vector<std::string> blocks() const override { return shown().blocks(); }
  [[nodiscard]] double position_seconds() const override { return shown().position_seconds(); }
  [[nodiscard]] double length_seconds() const override { return shown().length_seconds(); }
  [[nodiscard]] Controls controls() const override;

  // ---- emu::DriveLight ----
  [[nodiscard]] bool light_on() const override { return playback_.light_on() || record_.light_on(); }
  [[nodiscard]] std::string light_label() const override { return playback_.light_label(); }

private:
  struct Link {
    Expander1* box_;
    std::uint8_t read(std::uint16_t address) { return box_->rom_[address % kRomSize]; }
    void write(std::uint16_t /*address*/, std::uint8_t /*value*/) {}
    std::uint8_t input(std::uint8_t port) { return box_->read_port(port); }
    void output(std::uint8_t port, std::uint8_t value) { box_->write_port(port, value); }
    std::uint16_t interrupt_vector() { return box_->timer_.acknowledge(); }
    void instruction_start(std::uint16_t /*pc*/, bool /*interrupt*/) {}
  };

  [[nodiscard]] std::uint8_t read_port(std::uint8_t port);
  void write_port(std::uint8_t port, std::uint8_t value);
  void clear_ports();
  // PLAYBACK with a tape in it, unless RECORD's buttons are down.
  [[nodiscard]] const Cassette& shown() const {
    return playback_.loaded() && !record_.play_down() ? playback_ : record_;
  }

  std::array<std::uint8_t, kRomSize> rom_{};
  std::function<void(bool)> interrupt_;
  Link link_{this};
  devices::F8<Link> cpu_{link_};
  devices::Mk3870Timer timer_;
  std::int64_t clock_ = 0;  // the processor's, at the instruction
  std::int64_t access_ = 0; // the same at its last port access, for the recorders
  Cassette playback_;
  Cassette record_;

  std::uint8_t port0_ = 0;
  std::uint8_t port1_ = 0;
  std::uint8_t port4_ = 0;
  std::uint8_t port5_ = 0;
  std::uint8_t console_lines_ = 0;
};

} // namespace vitrine::cores::videobrain
