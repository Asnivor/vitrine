// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/ibmpc/cassette.h"

#include "common/hash.h"
#include "devices/storage/tape/formats/tape_formats.h"

namespace vitrine::cores::ibmpc {
namespace {

constexpr double kTapeHz = 3'500'000.0;
constexpr std::int64_t kProcessorTicks = 3 * kDotTicks;
constexpr double kProcessorHz = static_cast<double>(kTicksPerSecond) / static_cast<double>(kProcessorTicks);
constexpr std::array<const char*, 6> kNames{"Play Tape",       "Stop Tape",           "Rewind Tape",
                                            "Next Tape Block", "Previous Tape Block", "Record Tape"};

} // namespace

Cassette::Cassette(std::size_t slot, emu::ControllerDefinition& controller)
    : slot_(slot), deck_(*this, kProcessorHz / kTapeHz) {
  for (std::size_t i = 0; i < kButtons; ++i) {
    buttons_[i] = controller.add_button(kNames[i], "Tape");
  }
}

void Cassette::reset() {
  motor_ = false;
  run();
}

// The tape moves while a key is down and the computer's relay is closed.
void Cassette::run() {
  const bool moving = motor_ && deck_.loaded();
  if (moving && key_ == Key::kPlay && !deck_.playing()) {
    deck_.play();
  } else if (moving && key_ == Key::kRecord && !deck_.recording()) {
    deck_.record();
  } else if ((!moving || key_ == Key::kNone) && (deck_.playing() || deck_.recording())) {
    deck_.stop(false);
  }
}

void Cassette::update(const emu::InputFrame& input) {
  for (std::size_t i = 0; i < kButtons; ++i) {
    const bool down = input.pressed(buttons_[i]);
    const bool pressed = down && !held_[i];
    held_[i] = down;
    if (!pressed) {
      continue;
    }
    switch (i) {
    case kPlay:
      key_ = Key::kPlay;
      break;
    case kRecord:
      key_ = Key::kRecord;
      break;
    case kStop:
      key_ = Key::kNone;
      break;
    case kRewind:
      deck_.rewind();
      break;
    default:
      deck_.skip_block(i == kNext);
      break;
    }
    run();
  }
}

void Cassette::set_motor(bool on, std::int64_t time) {
  if (on != motor_) {
    clock_ = time / kProcessorTicks;
    motor_ = on;
    run();
  }
}

bool Cassette::input(std::int64_t time) {
  clock_ = time / kProcessorTicks;
  return deck_.playing() && deck_.ear_bit(clock_);
}

void Cassette::output(bool level, std::int64_t time) {
  if (deck_.recording()) {
    clock_ = time / kProcessorTicks;
    deck_.record_level(level, clock_);
  }
}

// ---- the tape in it ----

std::size_t Cassette::add(std::span<const std::uint8_t> image, std::string name) {
  const std::size_t index = tapes_.add(std::move(name), fnv1a64(std::as_bytes(image)), devices::read_tape(image));
  if (!tapes_.current()) {
    select(index);
  }
  return index;
}

void Cassette::load() {
  deck_.eject();
  if (const auto* entry = tapes_.current_entry()) {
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
  key_ = index ? Key::kPlay : Key::kNone;
  run();
}

void Cassette::remove(std::size_t index) {
  if (index == tapes_.current()) {
    select(std::nullopt);
  }
  tapes_.remove(index);
}

std::optional<emu::MediaBay::Written> Cassette::written(std::size_t index) const {
  if (index == tapes_.current() && deck_.has_recordings()) {
    return emu::MediaBay::Written{devices::write_csw(deck_.blocks()), "csw"};
  }
  return std::nullopt;
}

std::vector<std::string> Cassette::blocks() const {
  std::vector<std::string> result;
  for (const devices::TapeBlock& block : deck_.blocks()) {
    result.emplace_back(devices::tape_block_type_name(block.type));
  }
  return result;
}

double Cassette::position_seconds() const { return static_cast<double>(deck_.elapsed_tstates()) / kTapeHz; }

double Cassette::length_seconds() const { return static_cast<double>(deck_.length_tstates()) / kTapeHz; }

emu::TapeDeckStatus::Controls Cassette::controls() const {
  return {kNames[kPlay], kNames[kStop], kNames[kRewind], kNames[kNext], kNames[kPrevious], kNames[kRecord]};
}

std::optional<emu::TapeDeckStatus::BlankTape> Cassette::blank_tape() const {
  return BlankTape{devices::write_csw({}), "csw"};
}

void Cassette::sync_state(emu::StateArchive& archive) {
  archive.section("cassette", 1, [&] {
    const auto before = tapes_.current();
    tapes_.sync_state(archive, "Cassette");
    if (before != tapes_.current()) {
      load();
    }
    archive.sync("clock", clock_);
    archive.sync_array("held", std::span(held_));
    archive.sync("key", key_);
    archive.sync("motor", motor_);
    deck_.sync_state(archive);
  });
}

} // namespace vitrine::cores::ibmpc
