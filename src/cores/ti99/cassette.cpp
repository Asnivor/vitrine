// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/ti99/cassette.h"

#include "common/hash.h"
#include "devices/storage/tape/formats/tape_formats.h"

namespace vitrine::cores::ti99 {
namespace {
constexpr const char* kNames[] = {"Play Tape",       "Stop Tape",           "Rewind Tape",
                                  "Next Tape Block", "Previous Tape Block", "Record Tape"};
}

void Cassette::configure(std::size_t slot, emu::ControllerDefinition& controller) {
  slot_ = slot;
  for (int i = 0; i < kCount; ++i) {
    buttons_[i] = controller.add_button(kNames[i], "Tape");
  }
}

emu::TapeDeckStatus::Controls Cassette::controls() const {
  return {kNames[kPlay], kNames[kStop], kNames[kRewind], kNames[kNext], kNames[kPrevious], kNames[kRecord]};
}

void Cassette::buttons(const emu::InputFrame& input) {
  for (int i = 0; i < kCount; ++i) {
    const bool down = input.pressed(buttons_[i]);
    if (down && !held_[i]) {
      deck_.stop(false);
      armed_ = i == kPlay || i == kRecord;
      record_ = i == kRecord;
      if (i == kRewind) {
        deck_.rewind();
      }
      if (i == kNext || i == kPrevious) {
        deck_.skip_block(i == kNext);
      }
      if (motor_ && record_) {
        deck_.record();
      } else if (motor_ && armed_) {
        deck_.play();
      }
    }
    held_[i] = down;
  }
}

void Cassette::advance(std::int64_t cycle) {
  clock_ = cycle;
  if (deck_.playing()) {
    deck_.ear_bit(clock_);
  }
}

void Cassette::reset() {
  deck_.stop(false);
  motor_ = false;
  clock_ = 0;
}

void Cassette::motor(bool value, std::int64_t cycle) {
  advance(cycle);
  if (motor_ == value) {
    return;
  }
  motor_ = value;
  if (!motor_) {
    deck_.stop(false);
  } else if (record_) {
    deck_.record();
  } else if (armed_) {
    deck_.play();
  }
}

bool Cassette::input(std::int64_t cycle) {
  advance(cycle);
  return deck_.ear_level();
}

void Cassette::output(bool value, std::int64_t cycle) {
  if (motor_ && deck_.recording()) {
    deck_.record_level(value, cycle);
  }
}

std::vector<std::string> Cassette::blocks() const {
  std::vector<std::string> result;
  for (const auto& block : deck_.blocks()) {
    result.push_back(devices::tape_block_type_name(block.type));
  }
  return result;
}

std::size_t Cassette::add(std::span<const std::uint8_t> image, std::string name) {
  auto blocks = devices::read_tape(image);
  const auto index = tapes_.add(std::move(name), fnv1a64(std::as_bytes(image)), std::move(blocks));
  if (!tapes_.current()) {
    select(index);
  }
  return index;
}

void Cassette::load() {
  deck_.eject();
  if (auto* entry = tapes_.current_entry()) {
    deck_.load(entry->value);
  }
}

void Cassette::select(std::optional<std::size_t> index) {
  if (index == tapes_.current()) {
    return;
  }
  deck_.stop(false);
  if (auto* entry = tapes_.current_entry()) {
    entry->value = deck_.blocks();
  }
  tapes_.set_current(index);
  load();
  armed_ = true;
  record_ = false;
  if (motor_) {
    deck_.play();
  }
}

void Cassette::remove(std::size_t index) {
  if (index == tapes_.current()) {
    select(std::nullopt);
  }
  tapes_.remove(index);
}

std::optional<emu::TapeDeckStatus::BlankTape> Cassette::blank_tape() const {
  return BlankTape{devices::write_csw({}), "csw"};
}

std::optional<emu::MediaBay::Written> Cassette::written(std::size_t index) const {
  if (index == tapes_.current() && deck_.has_recordings()) {
    return emu::MediaBay::Written{devices::write_csw(deck_.blocks()), "csw"};
  }
  return std::nullopt;
}

void Cassette::sync_state(emu::StateArchive& archive) {
  archive.section("cs1", 1, [&] {
    const auto before = tapes_.current();
    tapes_.sync_state(archive, "ti99/cs1");
    if (before != tapes_.current()) {
      load();
    }
    archive.sync("clock", clock_);
    archive.sync("motor", motor_);
    archive.sync("armed", armed_);
    archive.sync("record", record_);
    archive.sync_array("held", std::span(held_));
    deck_.sync_state(archive);
  });
}
} // namespace vitrine::cores::ti99
