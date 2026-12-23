// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/shared/cassette.h"

#include "devices/storage/tape/formats/tape_formats.h"

#include <stdexcept>
#include <utility>

namespace vitrine::cores {
namespace {

constexpr double kTapeHz = 3'500'000.0; // the tape formats' common clock
constexpr double kRunDown = 0.1;        // seconds a recorder takes to stop

constexpr const char* kButtonNames[] = {"Play Tape",       "Stop Tape",       "Rewind Tape",
                                        "Next Tape Block", "Prev Tape Block", "Record Tape"};

emu::MediaSlot tape_slot(std::vector<std::string> extensions, int number) {
  extensions.push_back("wav");
  extensions.push_back("csw");
  if (number == 1) {
    return {"tape", "Cassette", std::move(extensions), true};
  }
  const std::string suffix = std::to_string(number);
  return {"tape" + suffix, "Cassette " + suffix, std::move(extensions), true};
}

} // namespace

Cassette::Cassette(std::vector<std::string> extensions, Reader reader, const std::int64_t& clock, double clock_hz,
                   int number)
    : QueuedSlot(tape_slot(std::move(extensions), number)), reader_(std::move(reader)), number_(number), clock_(clock),
      run_down_(static_cast<std::int64_t>(clock_hz * kRunDown)), deck_(*this, clock_hz / kTapeHz) {}

std::string Cassette::button_name(Button button) const {
  const std::string name = kButtonNames[button];
  return number_ == 1 ? name : name + " " + std::to_string(number_);
}

void Cassette::add_buttons(emu::ControllerDefinition& controller) {
  for (std::size_t index = 0; index < buttons_.size(); ++index) {
    buttons_[index] = controller.add_button(button_name(static_cast<Button>(index)), "Tape");
  }
}

void Cassette::sample(const emu::InputFrame& input) {
  for (std::size_t index = 0; index < buttons_.size(); ++index) {
    const bool down = input.pressed(buttons_[index]);
    if (down && !held_[index]) {
      press(static_cast<Button>(index));
    }
    held_[index] = down;
  }
  if (deck_.recording() && has_motor_ && !motor_on_ && clock_ >= stops_at_) {
    deck_.stop(false);
  }
  if (deck_.playing()) {
    static_cast<void>(ear()); // the tape turns, and runs out, whether the machine listens or not
  }
}

void Cassette::press(Button button) {
  switch (button) {
  case kPlay:
    play_down_ = true;
    record_down_ = false;
    if (!has_motor_ || motor_on_) {
      deck_.play();
    }
    break;
  case kStop:
    play_down_ = false;
    record_down_ = false;
    deck_.stop();
    break;
  case kRewind:
    deck_.rewind();
    break;
  case kNext:
    deck_.skip_block(true);
    break;
  case kPrevious:
    deck_.skip_block(false);
    break;
  case kRecord:
    play_down_ = true;
    record_down_ = true;
    if (!has_motor_ || motor_on_) {
      deck_.record();
    }
    break;
  case kButtonCount:
    break;
  }
}

void Cassette::motor(bool on) {
  has_motor_ = true;
  if (motor_on_ == on) {
    return;
  }
  motor_on_ = on;
  if (!play_down_) {
    return;
  }
  if (!on && deck_.recording()) {
    // It slows down for a moment, or the last bit of a recording would be cut off.
    stops_at_ = clock_ + run_down_;
  } else if (!on) {
    deck_.stop(false);
  } else if (record_down_) {
    if (!deck_.recording()) {
      deck_.record();
    }
  } else {
    deck_.play();
  }
}

void Cassette::changed(bool /*restored*/) {
  deck_.eject();
  if (const auto* entry = queue_.current_entry()) {
    deck_.load(entry->value);
  }
}

std::size_t Cassette::add(std::vector<std::uint8_t> image, std::string name) {
  std::vector<devices::TapeBlock> blocks;
  try {
    if (devices::is_wav(image)) {
      blocks = devices::read_wav(image);
    } else if (devices::is_csw(image)) {
      blocks = devices::read_csw(image);
    } else {
      blocks = reader_(image, name);
    }
  } catch (const devices::TapeFormatError& error) {
    throw std::runtime_error(error.what());
  }
  if (amend_) {
    amend_(blocks);
  }
  const std::uint64_t hash = fnv1a64(std::as_bytes(std::span(image)));
  return enqueue(std::move(name), hash, std::move(blocks));
}

bool Cassette::seek(std::size_t position) {
  if (position >= deck_.blocks().size()) {
    return false;
  }
  deck_.set_current_block(static_cast<int>(position));
  return true;
}

std::optional<std::size_t> Cassette::position() const {
  if (!deck_.loaded()) {
    return std::nullopt;
  }
  return static_cast<std::size_t>(deck_.current_block());
}

std::optional<emu::MediaBay::Written> Cassette::written(std::size_t index) const {
  if (queue_.current() != index || !deck_.has_recordings()) {
    return std::nullopt;
  }
  return emu::MediaBay::Written{devices::write_csw(deck_.blocks()), "csw"};
}

std::optional<emu::TapeDeckStatus::BlankTape> Cassette::blank_tape() const {
  return BlankTape{devices::write_csw({}), "csw"};
}

std::vector<std::string> Cassette::blocks() const {
  std::vector<std::string> out;
  for (const auto& block : deck_.blocks()) {
    std::string title;
    for (const auto& [kind, value] : block.info) {
      if (kind == devices::TapeInfo::Title) {
        title = value;
      }
    }
    out.push_back(title.empty() ? devices::tape_block_type_name(block.type) : title);
  }
  return out;
}

double Cassette::position_seconds() const { return static_cast<double>(deck_.elapsed_tstates()) / kTapeHz; }
double Cassette::length_seconds() const { return static_cast<double>(deck_.length_tstates()) / kTapeHz; }

emu::TapeDeckStatus::Controls Cassette::controls() const {
  return {button_name(kPlay), button_name(kStop),     button_name(kRewind),
          button_name(kNext), button_name(kPrevious), button_name(kRecord)};
}

void Cassette::sync_state(emu::StateArchive& archive) {
  archive.section("cassette", 1, [&] {
    for (bool& held : held_) {
      archive.sync("held", held);
    }
    archive.sync("motor_on", motor_on_);
    archive.sync("stops_at", stops_at_);
    archive.sync("play_down", play_down_);
    archive.sync("record_down", record_down_);
    sync_queue(archive);
    deck_.sync_state(archive);
  });
}

} // namespace vitrine::cores
