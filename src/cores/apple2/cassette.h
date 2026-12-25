// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/tape/formats/tape_formats.h"
#include "emu/state_archive.h"

#include <algorithm>
#include <limits>

namespace vitrine::cores::apple2 {

// Keep ROM output transitions in preallocated storage. Conversion to CSW happens
// when the host asks for the recording, outside the emulated frame.
struct Cassette {
  explicit Cassette(std::vector<devices::TapeBlock> blocks) : blocks(std::move(blocks)) { periods.reserve(kCapacity); }

  void start(std::uint64_t master, bool level) {
    periods.clear();
    from = master;
    initial_level = level;
  }

  bool edge(std::uint64_t master) {
    if (periods.size() == kCapacity)
      return false;
    // 3.5 MHz tape T-states at 157.5/11 MHz master ticks.
    const auto elapsed = (master - from) * 11 / 45;
    const auto duration = std::clamp<std::uint64_t>(elapsed, 1, std::numeric_limits<int>::max());
    periods.push_back(static_cast<int>(duration));
    from = master;
    return true;
  }

  [[nodiscard]] std::vector<std::uint8_t> export_csw() const { return devices::write_csw({recording()}); }
  // What the tape plays: the last recording made on it, or what it came with.
  [[nodiscard]] std::vector<devices::TapeBlock> playable() const {
    return periods.empty() ? blocks : std::vector{recording()};
  }

  [[nodiscard]] devices::TapeBlock recording() const {
    devices::TapeBlock block;
    block.type = devices::TapeBlockType::DirectRecording;
    block.initial_level = initial_level;
    bool level = initial_level;
    for (const auto period : periods) {
      block.add_period(period, level);
      level = !level;
    }
    return block;
  }

  void sync_state(emu::StateArchive& ar) {
    auto count = static_cast<std::uint32_t>(periods.size());
    ar.sync("RecordedPeriods", count);
    if (ar.is_reading()) {
      if (count > kCapacity)
        throw emu::StateError("Apple II cassette recording exceeds capacity");
      periods.resize(count);
    }
    ar.sync_array("Recording", std::span(periods));
    ar.sync("FirstLevel", initial_level);
    ar.sync("LastTransition", from);
  }

  std::vector<devices::TapeBlock> blocks;
  std::vector<int> periods;
  bool initial_level = false;
  std::uint64_t from = 0;
  // The largest single Monitor save fits even when every byte takes 16 edges.
  static constexpr std::size_t kCapacity = 1'060'000;
};

} // namespace vitrine::cores::apple2
