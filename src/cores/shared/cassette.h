// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/slot_bay.h"
#include "devices/storage/tape/deck/tape_deck.h"
#include "emu/core.h"

#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace vitrine::cores {

// A machine's cassette recorder: the tape slot, the deck, its six transport buttons, the status the tape panel draws
// and the tape written back as CSW after a recording. The machine reads ear() and reports its output to output(); a
// machine with a motor relay sets motor(), and the tape then moves only while Play is down and the relay is closed.
class Cassette final : public QueuedSlot<std::vector<devices::TapeBlock>>,
                       public emu::TapeDeckStatus,
                       public emu::DriveLight,
                       private devices::TapeHost {
public:
  // Reads a tape image by its contents and name; throws devices::TapeFormatError.
  using Reader =
      std::function<std::vector<devices::TapeBlock>(std::span<const std::uint8_t> image, std::string_view name)>;

  // `extensions` are the machine's own formats: WAV and CSW are always taken. `clock` is the machine's running cycle
  // count at `clock_hz`, read when the deck needs the time. A machine's second recorder has 2 as its `number`: its slot
  // and its buttons are named so.
  Cassette(std::vector<std::string> extensions, Reader reader, const std::int64_t& clock, double clock_hz,
           int number = 1);

  // The transport buttons, in the "Tape" group.
  void add_buttons(emu::ControllerDefinition& controller);
  // The buttons pressed this frame.
  void sample(const emu::InputFrame& input);

  // Something to do to each tape as it is read, whatever its format.
  using Amend = std::function<void(std::vector<devices::TapeBlock>&)>;
  void amend_with(Amend amend) { amend_ = std::move(amend); }

  // Several files that are one tape: see emu::MediaBay::merge_files.
  using Merge = std::function<std::optional<std::vector<std::uint8_t>>(std::span<const emu::NamedFile> files)>;
  void merge_with(Merge merge) { merge_ = std::move(merge); }
  [[nodiscard]] std::optional<std::vector<std::uint8_t>>
  merge_files(std::span<const emu::NamedFile> files) const override {
    return merge_ ? merge_(files) : std::nullopt;
  }

  [[nodiscard]] bool ear() { return deck_.ear_bit(clock_); }
  void output(bool level) { deck_.record_level(level, clock_); }
  void motor(bool on);
  [[nodiscard]] bool play_down() const { return play_down_; } // the Play button, whatever the motor does
  [[nodiscard]] devices::TapeDeck& deck() { return deck_; }
  [[nodiscard]] const devices::TapeDeck& deck() const { return deck_; }
  // The slot number the bay gave it, for the tape panel.
  void set_slot_number(std::size_t number) { slot_number_ = number; }

  void sync_state(emu::StateArchive& archive);

  // ---- SlotDevice ----
  std::size_t add(std::vector<std::uint8_t> image, std::string name) override;
  bool seek(std::size_t position) override;
  [[nodiscard]] std::optional<std::size_t> position() const override;
  [[nodiscard]] std::optional<emu::MediaBay::Written> written(std::size_t index) const override;

  // ---- emu::TapeDeckStatus ----
  [[nodiscard]] std::size_t media_slot() const override { return slot_number_; }
  [[nodiscard]] bool loaded() const override { return deck_.loaded(); }
  [[nodiscard]] bool playing() const override { return deck_.playing(); }
  [[nodiscard]] bool tape_recording() const override { return deck_.recording(); }
  [[nodiscard]] std::optional<BlankTape> blank_tape() const override;
  [[nodiscard]] int current_block() const override { return deck_.current_block(); }
  [[nodiscard]] std::vector<std::string> blocks() const override;
  [[nodiscard]] double position_seconds() const override;
  [[nodiscard]] double length_seconds() const override;
  [[nodiscard]] Controls controls() const override;

  // ---- emu::DriveLight ----
  [[nodiscard]] bool light_on() const override { return deck_.playing() || deck_.recording(); }
  [[nodiscard]] std::string light_label() const override { return "Tape"; }

private:
  enum Button { kPlay, kStop, kRewind, kNext, kPrevious, kRecord, kButtonCount };

  void changed(bool restored) override;
  void press(Button button);
  [[nodiscard]] std::int64_t total_cycles() const override { return clock_; }
  [[nodiscard]] std::string button_name(Button button) const;

  Reader reader_;
  Amend amend_;
  Merge merge_;
  int number_;
  const std::int64_t& clock_;
  std::int64_t run_down_;     // how long the motor takes to stop
  std::int64_t stops_at_ = 0; // when it will have, during a recording
  devices::TapeDeck deck_;
  std::size_t slot_number_ = 0;
  std::array<std::size_t, kButtonCount> buttons_{};
  std::array<bool, kButtonCount> held_{};
  bool has_motor_ = false;   // the machine drives a motor relay
  bool motor_on_ = false;    // and it is closed
  bool play_down_ = false;   // PLAY is down, waiting for the relay or playing
  bool record_down_ = false; // RECORD too
};

} // namespace vitrine::cores
