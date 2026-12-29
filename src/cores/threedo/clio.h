// SPDX-License-Identifier: GPL-3.0-or-later AND BSD-3-Clause
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0 src/mame/misc/3do_clio.{h,cpp} (the registers, the interrupts, the timers and the
// expansion bus), license BSD-3-Clause, copyright-holders Angelo Salese, Wilbert Pol

#pragma once

#include "devices/sound/dspp/dspp.h"
#include "devices/storage/optical/cr560b/cr560b.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <utility>

namespace vitrine::cores::threedo {

// Clio: the interrupts, the sixteen timers, the sound processor and the bus that the CD drive is on. The board tells it
// the time and does what it asks for: a reset of the processor, another bank of the ROM.
class Clio {
public:
  // Interrupts of the first word. Bit 31 stands for those of the second.
  static constexpr std::uint32_t kLineInterrupt = 1U << 1;
  static constexpr std::uint32_t kBusInterrupt = 1U << 2; // the drive has a status or data
  static constexpr std::uint32_t kSoundInterrupt = 1U << 11;
  static constexpr std::uint32_t kFirstOutputInterrupt = 1U << 12;
  static constexpr std::uint32_t kFirstInputInterrupt = 1U << 16;
  static constexpr std::uint32_t kTransferInterrupt = 1U << 29;
  static constexpr std::uint32_t kSecondWord = 1U << 31;
  // Of the second word.
  static constexpr std::uint32_t kPlayerInterrupt = 1U << 0;
  static constexpr std::uint32_t kDiscInterrupt = 1U << 1;

  devices::Dspp dspp;
  devices::Cr560b drive;

  void power_on();

  // An offset into its 16K; `mask` has the byte lanes in use. An access to a unit of the bus that isn't there sets
  // take_timeout().
  [[nodiscard]] std::uint32_t read(std::uint32_t offset);
  void write(std::uint32_t offset, std::uint32_t value, std::uint32_t mask);

  void raise(std::uint32_t first, std::uint32_t second = 0);
  [[nodiscard]] bool interrupting() const { return interrupting_; }

  // A new line; `field` is the second of a picture's two.
  void begin_line(int line, bool field);
  void set_dot(int dot) { dot_ = dot; }
  [[nodiscard]] int line() const { return line_; }
  // The timers count each time that this many ticks of 25 MHz have passed.
  [[nodiscard]] int timer_period() const { return static_cast<int>(slack_) + 64; }
  void tick_timers();
  // Looks at what the drive and the sound processor have to say.
  void look();

  // The transfer from the drive to memory.
  [[nodiscard]] bool transferring() const { return (enabled_ & 1U << 20) != 0 && (expansion_ & 1U << 11) != 0; }
  void end_transfer();

  [[nodiscard]] bool takes_kanji() const { return (outputs_ & 0x44) == 0x44; }
  [[nodiscard]] bool muted() const { return (outputs_ & 0x22) == 0x22; }
  [[nodiscard]] bool take_reset() { return std::exchange(reset_, false); }
  [[nodiscard]] bool take_timeout() { return std::exchange(timeout_, false); }
  [[nodiscard]] bool take_period_change() { return std::exchange(period_changed_, false); }

  void sync_state(emu::StateArchive& archive);

private:
  void update_interrupt();
  void write_status(std::uint32_t value, std::uint32_t mask);
  [[nodiscard]] std::uint32_t read_bus(std::uint32_t offset);
  void write_bus(std::uint32_t offset, std::uint32_t value, std::uint32_t mask);
  void write_sound(std::uint32_t offset, std::uint32_t value, std::uint32_t mask);
  void update_drive();

  std::uint32_t system_ = 0;
  std::uint32_t first_line_ = 0;
  std::uint32_t second_line_ = 0;
  std::uint32_t audio_in_ = 0;
  std::uint32_t audio_out_ = 0;
  std::uint32_t status_ = 1; // why it started: bit 0 the power came on, 6 a reset by the program
  std::uint32_t seed_ = 0;
  std::uint32_t h_delay_ = 0;
  std::uint32_t outputs_ = 0;
  std::uint32_t output_control_ = 0;
  std::array<std::uint32_t, 2> pending_{};
  std::array<std::uint32_t, 2> wanted_{};
  std::uint32_t mode_ = 0;
  std::uint32_t bad_bits_ = 0;
  bool interrupting_ = false;

  std::array<std::uint16_t, 16> counts_{};
  std::array<std::uint16_t, 16> reloads_{};
  std::uint64_t timer_control_ = 0;
  std::uint32_t slack_ = 336;

  std::uint32_t enabled_ = 0; // transfers
  std::uint32_t expansion_ = 0x80;
  std::uint32_t bus_type_ = 0;
  std::uint32_t transfer_count_ = 0;
  std::array<std::uint32_t, 2> new_discs_{};
  std::uint8_t unit_ = 0;
  std::uint8_t drive_poll_ = 0;
  std::uint8_t other_poll_ = 0;
  bool had_status_ = false;
  bool had_data_ = false;

  std::int32_t line_ = 0;
  bool field_ = false;
  std::int32_t dot_ = 0;
  bool reset_ = false;
  bool timeout_ = false;
  bool period_changed_ = false;
};

} // namespace vitrine::cores::threedo
