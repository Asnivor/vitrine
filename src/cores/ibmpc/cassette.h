// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/ibmpc/time.h"
#include "devices/storage/tape/deck/tape_deck.h"
#include "emu/controller.h"
#include "emu/media_queue.h"
#include "emu/services.h"

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace vitrine::cores::ibmpc {

// The PC's cassette recorder. The computer only has its motor, through a relay, so the recorder's own keys stand for
// the rest: a tape put in has PLAY down, and moves when the computer lets it.
class Cassette final : public devices::TapeHost, public emu::TapeDeckStatus {
public:
  Cassette(std::size_t slot, emu::ControllerDefinition& controller);

  void reset();
  void update(const emu::InputFrame& input);
  void set_motor(bool on, std::int64_t time);
  // The level on the way in, and on the way out.
  bool input(std::int64_t time);
  void output(bool level, std::int64_t time);
  [[nodiscard]] bool motor() const { return motor_; }

  // The media bay's side of its slot.
  std::size_t add(std::span<const std::uint8_t> image, std::string name);
  void select(std::optional<std::size_t> index);
  void remove(std::size_t index);
  [[nodiscard]] std::vector<std::string> names() const { return tapes_.names(); }
  [[nodiscard]] std::optional<std::size_t> current() const { return tapes_.current(); }
  [[nodiscard]] std::optional<emu::MediaBay::Written> written(std::size_t index) const;

  void sync_state(emu::StateArchive& archive);

  [[nodiscard]] std::int64_t total_cycles() const override { return clock_; }

  [[nodiscard]] std::size_t media_slot() const override { return slot_; }
  [[nodiscard]] bool loaded() const override { return deck_.loaded(); }
  [[nodiscard]] bool playing() const override { return deck_.playing(); }
  [[nodiscard]] bool tape_recording() const override { return deck_.recording(); }
  [[nodiscard]] int current_block() const override { return deck_.current_block(); }
  [[nodiscard]] std::vector<std::string> blocks() const override;
  [[nodiscard]] double position_seconds() const override;
  [[nodiscard]] double length_seconds() const override;
  [[nodiscard]] Controls controls() const override;
  [[nodiscard]] std::optional<BlankTape> blank_tape() const override;

private:
  enum Button { kPlay, kStop, kRewind, kNext, kPrevious, kRecord, kButtons };
  enum class Key : std::uint8_t { kNone, kPlay, kRecord };

  void load();
  void run();

  std::size_t slot_;
  emu::MediaQueue<std::vector<devices::TapeBlock>> tapes_;
  devices::TapeDeck deck_;
  std::array<std::size_t, kButtons> buttons_{};
  std::array<bool, kButtons> held_{};
  std::int64_t clock_ = 0; // in the processor's clocks
  Key key_ = Key::kNone;   // the one that is down
  bool motor_ = false;
};

} // namespace vitrine::cores::ibmpc
