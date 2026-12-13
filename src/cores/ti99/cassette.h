// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/tape/deck/tape_deck.h"
#include "emu/core.h"
#include "emu/media_queue.h"

#include <array>

namespace vitrine::cores::ti99 {

// CS1 remote motor, magnetic input and output (Console and PEB Technical
// Data p.11). Pulses run at CPU speed while the motor relay is closed.
class Cassette final : public devices::TapeHost, public emu::TapeDeckStatus {
public:
  void configure(std::size_t slot, emu::ControllerDefinition& controller);
  void buttons(const emu::InputFrame& input);
  void motor(bool value, std::int64_t cycle);
  bool input(std::int64_t cycle);
  void output(bool value, std::int64_t cycle);
  void advance(std::int64_t cycle);
  void reset();
  void sync_state(emu::StateArchive& archive);
  std::size_t add(std::span<const std::uint8_t> image, std::string name);
  void select(std::optional<std::size_t> index);
  void remove(std::size_t index);
  std::optional<emu::MediaBay::Written> written(std::size_t index) const;
  std::size_t media_slot() const override { return slot_; }
  std::int64_t total_cycles() const override { return clock_; }
  bool loaded() const override { return deck_.loaded(); }
  bool playing() const override { return deck_.playing(); }
  bool tape_recording() const override { return deck_.recording(); }
  int current_block() const override { return deck_.current_block(); }
  std::vector<std::string> blocks() const override;
  double position_seconds() const override { return deck_.elapsed_tstates() / 3500000.0; }
  double length_seconds() const override { return deck_.length_tstates() / 3500000.0; }
  Controls controls() const override;
  std::optional<BlankTape> blank_tape() const override;
  emu::MediaQueue<std::vector<devices::TapeBlock>> tapes_;

private:
  std::size_t slot_ = 0;
  std::int64_t clock_ = 0;
  devices::TapeDeck deck_{*this, 3000000.0 / 3500000.0};
  enum Button { kPlay, kStop, kRewind, kNext, kPrevious, kRecord, kCount };
  std::array<std::size_t, kCount> buttons_{};
  std::array<bool, kCount> held_{};
  bool motor_ = false, armed_ = true, record_ = false;
  void load();
};

} // namespace vitrine::cores::ti99
