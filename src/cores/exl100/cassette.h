// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/tape/deck/tape_deck.h"
#include "emu/core.h"
#include "emu/media_queue.h"

#include <array>

namespace vitrine::cores::exl100 {

// The EXL 100's cassette recorder: no motor control line, the cassette output bit (port B bit 3) goes to
// the audio circuit and the cassette input is read on port A bit 4. The transport is the shared TapeDeck;
// the Play/Stop/Rewind/Next/Previous/Record controls stand in for the recorder's own keys.
class Cassette final : public devices::TapeHost, public emu::TapeDeckStatus {
public:
  void configure(std::size_t slot, emu::ControllerDefinition& controller);
  void buttons(const emu::InputFrame& input);
  bool input(std::int64_t cycle);
  void output(bool level, std::int64_t cycle);
  void advance(std::int64_t cycle);
  void reset();
  void sync_state(emu::StateArchive& archive);

  std::size_t add(std::span<const std::uint8_t> image, std::string name);
  void select(std::optional<std::size_t> index);
  void remove(std::size_t index);
  bool seek(std::size_t position);
  [[nodiscard]] std::vector<std::string> names() const { return tapes_.names(); }
  [[nodiscard]] std::optional<std::size_t> current() const { return tapes_.current(); }
  [[nodiscard]] std::optional<emu::MediaBay::Written> written(std::size_t index) const;

  // TapeHost
  [[nodiscard]] std::int64_t total_cycles() const override { return clock_; }

  // TapeDeckStatus
  [[nodiscard]] std::size_t media_slot() const override { return slot_; }
  [[nodiscard]] bool loaded() const override { return deck_.loaded(); }
  [[nodiscard]] bool playing() const override { return deck_.playing(); }
  [[nodiscard]] bool tape_recording() const override { return deck_.recording(); }
  [[nodiscard]] int current_block() const override { return deck_.current_block(); }
  [[nodiscard]] std::vector<std::string> blocks() const override;
  [[nodiscard]] double position_seconds() const override { return static_cast<double>(deck_.elapsed_tstates()) / 3'500'000.0; }
  [[nodiscard]] double length_seconds() const override { return static_cast<double>(deck_.length_tstates()) / 3'500'000.0; }
  [[nodiscard]] Controls controls() const override;
  [[nodiscard]] std::optional<BlankTape> blank_tape() const override;

  emu::MediaQueue<std::vector<devices::TapeBlock>> tapes_;

private:
  void load();
  std::size_t slot_ = 0;
  std::int64_t clock_ = 0;
  devices::TapeDeck deck_{*this, 2'457'600.0 / 3'500'000.0};
  enum Button { kPlay, kStop, kRewind, kNext, kPrevious, kRecord, kCount };
  std::array<std::size_t, kCount> buttons_{};
  std::array<bool, kCount> held_{};
};

} // namespace vitrine::cores::exl100
