// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/services.h"

#include <cstddef>
#include <functional>
#include <string>
#include <utility>
#include <vector>

namespace vitrine::cores {

// The tape panel's view of a drive without buttons, or of a tape kept only as its characters: the machine turns the tape
// itself, so the panel shows where it is and nothing more. The tape is one block.
class AutomaticTape final : public emu::TapeDeckStatus {
public:
  struct Now {
    bool loaded = false, playing = false, recording = false;
    double position = 0, length = 0; // in seconds
  };

  AutomaticTape(std::size_t slot, std::function<Now()> now) : slot_(slot), now_(std::move(now)) {}

  [[nodiscard]] std::size_t media_slot() const override { return slot_; }
  [[nodiscard]] bool loaded() const override { return now_().loaded; }
  [[nodiscard]] bool playing() const override { return now_().playing; }
  [[nodiscard]] bool tape_recording() const override { return now_().recording; }
  [[nodiscard]] int current_block() const override { return loaded() ? 0 : -1; }
  [[nodiscard]] std::vector<std::string> blocks() const override {
    return loaded() ? std::vector<std::string>{kTitle} : std::vector<std::string>{};
  }
  [[nodiscard]] double position_seconds() const override { return now_().position; }
  [[nodiscard]] double length_seconds() const override { return now_().length; }
  [[nodiscard]] Controls controls() const override { return {}; }
  [[nodiscard]] std::vector<Block> block_details() const override {
    if (!loaded()) {
      return {};
    }
    Block block;
    block.type = "Tape";
    block.title = kTitle;
    block.starts_program = true;
    block.length_seconds = length_seconds();
    return {block};
  }

private:
  static constexpr const char* kTitle = "The whole tape";

  std::size_t slot_;
  std::function<Now()> now_;
};

} // namespace vitrine::cores
