// SPDX-License-Identifier: GPL-3.0-or-later AND ISC
// Copyright (c) 2004-2025 ares team, Near et al
// Derived from: ares @ 620acad1fa ares/sfc/coprocessor/icd/*
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#pragma once

#include "cores/snes/divider.h"
#include "devices/soc/game_boy/cartridge.h"
#include "devices/soc/game_boy/game_boy_chip.h"
#include "devices/sound/synth/band_limited_synth.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::cores::snes {

// The Super Game Boy: a Game Boy's chip with a cartridge of its own, and Nintendo's ICD2 between it and the console.
// The ICD2 keeps the last four rows of the Game Boy's picture as tiles, gives it the buttons that the console's program
// puts there, and takes the messages of sixteen bytes that a game sends over the same lines.
class SuperGameBoyBoard final : private devices::GameBoyChip::Partner {
public:
  static constexpr std::size_t kBootRom = 0x100;

  // A step of the sound, at a time in the console's clocks since the power came on.
  struct Step {
    std::int64_t time = 0;
    std::int32_t left = 0;
    std::int32_t right = 0;
  };

  // The second one has a crystal of its own, the first takes the console's.
  SuperGameBoyBoard(bool second, std::span<const std::uint8_t> boot_rom, std::span<const std::uint8_t> game,
                    int crystal);
  ~SuperGameBoyBoard() override = default;
  SuperGameBoyBoard(const SuperGameBoyBoard&) = delete;
  SuperGameBoyBoard& operator=(const SuperGameBoyBoard&) = delete;

  void power_on();
  void run(int clocks);
  std::uint8_t read(std::uint32_t address, std::uint8_t open);
  void write(std::uint32_t address, std::uint8_t value);
  void sync_state(emu::StateArchive& archive);

  void set_volume(int percent) { chip_.set_volume(percent); }
  [[nodiscard]] std::span<std::uint8_t> kept() {
    return game_.has_battery() ? game_.battery_memory() : std::span<std::uint8_t>();
  }
  [[nodiscard]] std::vector<Step>& steps() { return steps_; }

private:
  using Chip = devices::GameBoyChip;
  static constexpr std::size_t kRow = 512; // of the picture's tiles, of which 320 bytes are used
  static constexpr std::size_t kRows = 4;
  static constexpr std::size_t kMessage = 16;
  static constexpr std::uint8_t kRuns = 0x80; // in the control register

  // ---- what the Game Boy's chip tells ----
  void line(std::span<const std::uint16_t, Chip::kWidth> pixels) override;
  void picture() override { line_ = 0; }
  unsigned choose_buttons(bool p14, bool p15) override;

  void restart();
  void collect(std::int64_t start);
  void write_control(std::uint8_t value);
  [[nodiscard]] unsigned button_lines() const;
  void take_bit(bool p14, bool p15);
  void owe_header();

  devices::GameBoyCartridge game_;
  devices::StereoSynth unheard_{1}; // the chip wants one, though its steps go elsewhere
  Chip chip_;
  std::vector<Chip::SoundStep> new_steps_;
  std::vector<Step> steps_;
  bool has_boot_rom_;
  int hz_;
  int crystal_;
  Divider divider_;
  std::int64_t time_ = 0;
  std::int32_t due_ = 0; // half clocks that the Game Boy hasn't had, or fewer than none

  // the picture
  std::array<std::uint8_t, kRow * kRows> tiles_{};
  std::uint8_t line_ = 0;
  std::uint8_t write_row_ = 0;
  std::uint8_t read_row_ = 0;
  std::uint16_t read_at_ = 0;

  // the buttons
  std::uint8_t control_ = 0;
  std::array<std::uint8_t, 4> pads_{};
  std::uint8_t player_ = 0;
  bool p14_ = true;
  bool p15_ = true;

  // the messages
  std::array<std::uint8_t, kMessage> message_{};
  bool message_ready_ = false;
  bool idle_ = true;       // no message has begun
  bool pulsed_ = false;    // the lines have to rise before the next bit
  bool wants_end_ = false; // all bits are there, but the last one that ends it
  std::uint8_t byte_ = 0;
  std::uint8_t bits_ = 0;
  std::uint8_t bytes_ = 0;
  std::uint8_t owed_ = 0; // messages that the first program would have sent
};

} // namespace vitrine::cores::snes
