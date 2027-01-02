// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/slot_bay.h"

#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace vitrine::cores::poly88 {

// A cassette kept as its characters (.cas), and its recorder. What the machine records goes after what is on the tape
// already: the recorder has no keys here, and nothing that is there is to be lost.
class CharacterTape final : public QueuedSlot<std::vector<std::uint8_t>> {
public:
  CharacterTape() : QueuedSlot({"tape", "Cassette", {"cas"}, false}) {}

  // ---- SlotDevice ----
  std::size_t add(std::vector<std::uint8_t> image, std::string name) override {
    if (image.empty()) {
      throw std::runtime_error("The tape is empty.");
    }
    const std::uint64_t hash = fnv1a64(std::as_bytes(std::span(image)));
    return enqueue(std::move(name), hash, std::move(image));
  }
  bool seek(std::size_t position) override { // its one block is the whole tape
    if (position != 0 || tape_.empty()) {
      return false;
    }
    at_ = 0;
    return true;
  }
  [[nodiscard]] std::optional<emu::MediaBay::Written> written(std::size_t index) const override {
    return index == queue_.current() && tape_.size() > original_ ? std::optional(emu::MediaBay::Written{tape_, "cas"})
                                                                 : std::nullopt;
  }

  // ---- the recorder ----
  [[nodiscard]] bool loaded() const { return !tape_.empty(); }
  [[nodiscard]] bool at_end() const { return at_ >= tape_.size(); }
  [[nodiscard]] std::uint8_t next() { return tape_[at_++]; }
  void record(std::uint8_t character) {
    if (loaded()) {
      tape_.push_back(character);
      at_ = tape_.size();
    }
  }
  [[nodiscard]] std::size_t at() const { return at_; }
  [[nodiscard]] std::size_t size() const { return tape_.size(); }

  // Where the tape is was a part of the machine's state in its first version, which recorded nothing.
  void sync_state(emu::StateArchive& archive, bool records) {
    archive.section("slot_" + slot_.id, 1, [&] { sync_queue(archive); });
    archive.sync("tape_at", at_);
    if (!records) {
      return;
    }
    auto recorded = static_cast<std::uint32_t>(tape_.size() - original_);
    archive.sync("recorded", recorded);
    if (archive.is_reading()) {
      tape_.resize(original_ + recorded);
    }
    archive.sync_array("recording", std::span(tape_).subspan(original_));
  }

private:
  void changed(bool restored) override {
    const auto* entry = queue_.current_entry();
    tape_ = entry != nullptr ? entry->value : std::vector<std::uint8_t>{};
    original_ = tape_.size();
    if (!restored) {
      at_ = 0;
    }
  }

  std::vector<std::uint8_t> tape_; // the one that is in, with what was recorded on it
  std::size_t original_ = 0;       // the characters it came with
  std::size_t at_ = 0;
};

} // namespace vitrine::cores::poly88
