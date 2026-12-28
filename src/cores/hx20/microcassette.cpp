// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Curt Coder
// Derived from: MAME @ db241df3f0 src/devices/bus/hx20/mcass.cpp and mcass.h
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/hx20/microcassette.h"

#include "devices/storage/tape/formats/tape_formats.h"

#include <algorithm>
#include <span>
#include <stdexcept>
#include <utility>

namespace vitrine::cores::hx20 {
namespace {

// The command register: what each of its bits drives.
constexpr std::uint8_t kPlayMotor = 0x01;
constexpr std::uint8_t kRewindMotor = 0x08;
constexpr std::uint8_t kFastMotor = 0x10; // with kPlayMotor; with kRewindMotor it brakes
constexpr std::uint8_t kHeadMotor = 0x20;
constexpr std::uint8_t kHeadBrake = 0x40;
constexpr std::uint8_t kRecord = 0x80;

constexpr int kFraction = 256;                 // of a cycle, in positions
constexpr std::int64_t kPlaySeconds = 15 * 60; // a side of an MC-30, at 2.4 cm a second
constexpr std::int64_t kTapeEnd = kPlaySeconds * Microcassette::kClockHz * kFraction;
constexpr std::int64_t kTapeHz = 3'500'000; // the tape formats' common clock

constexpr int kHeadTurn = Microcassette::kClockHz * 6 / 10; // of the cam: off the tape and on again
constexpr int kWindingStep = 64;

// The reels, in nanometres. Their hubs and the tape's thickness are estimates.
constexpr std::int64_t kHubRadius = 5'000'000;
constexpr std::int64_t kTapeThickness = 12'000;
constexpr std::int64_t kNanometres = 1000; // in a micrometre
constexpr std::int64_t kCounterChanges = 4; // in a turn of the take-up reel

std::int64_t square_root(std::int64_t value) {
  std::int64_t root = value;
  std::int64_t next = (root + 1) / 2;
  while (next < root) {
    root = next;
    next = (root + value / root) / 2;
  }
  return root;
}

// The radius of a reel holding what plays in `position`.
std::int64_t reel_radius(std::int64_t position) {
  // 24,000 micrometres of tape pass in a second.
  const std::int64_t length = position / kFraction * 5 / 128;
  const std::int64_t area = length * (kTapeThickness / kNanometres); // square micrometres
  constexpr std::int64_t kPi = 3'141'593;                            // millionths
  return square_root(kHubRadius * kHubRadius + area * kNanometres * kNanometres / kPi * 1'000'000);
}

// How far the tape goes in some cycles of winding, by a reel that turns 7.5 times a second whatever is on it.
std::int64_t wound(std::int64_t radius, int cycles) { return radius / kNanometres * cycles * 5027 / 10'000; }

} // namespace

Microcassette::Microcassette() : QueuedSlot({"microcassette", "Microcassette", {"wav", "csw"}, true}) {}

void Microcassette::power_on() {
  stop_recording();
  winding_ = 0;
  command_ = 0;
  clock_level_ = false;
  command_data_ = false;
  power_ = false;
  write_level_ = false;
  find_edge();
}

void Microcassette::advance(int cycles) {
  if (!power_) {
    return;
  }
  if ((command_ & (kHeadMotor | kHeadBrake)) == kHeadMotor) {
    cam_ = (cam_ + cycles) % kHeadTurn;
  }
  if (tape_in()) {
    move(cycles);
  }
}

void Microcassette::move(int cycles) {
  switch (movement()) {
  case Movement::Stopped: return;
  case Movement::Play:
    position_ = std::min(position_ + std::int64_t{cycles} * kFraction, kTapeEnd);
    break;
  case Movement::Forward:
  case Movement::Rewind:
    winding_ += cycles;
    if (winding_ < kWindingStep) {
      return;
    }
    if (movement() == Movement::Forward) {
      position_ = std::min(position_ + wound(reel_radius(position_), winding_), kTapeEnd);
    } else {
      position_ = std::max(position_ - wound(reel_radius(kTapeEnd - position_), winding_), std::int64_t{0});
    }
    winding_ = 0;
    return;
  }
  const std::uint32_t now = play_time();
  if (!recording_) {
    while (edge_ < edges_.size() && edges_[edge_] <= now) {
      ++edge_;
    }
    return;
  }
  while (edge_ + overrun_ < edges_.size() && edges_[edge_ + overrun_] <= now) {
    ++overrun_;
    old_level_ = !old_level_;
  }
  if (position_ == kTapeEnd) {
    stop_recording();
  }
}

Microcassette::Movement Microcassette::movement() const {
  if (!power_) {
    return Movement::Stopped;
  }
  const bool fast = (command_ & kFastMotor) != 0;
  if ((command_ & kRewindMotor) != 0) {
    return fast ? Movement::Stopped : Movement::Rewind;
  }
  if ((command_ & kPlayMotor) != 0) {
    return fast ? Movement::Forward : Movement::Play;
  }
  return Movement::Stopped;
}

bool Microcassette::head_on() const { return cam_ >= kHeadTurn / 2; }

bool Microcassette::counter() const {
  const std::int64_t changes = (reel_radius(position_) - kHubRadius) * kCounterChanges / kTapeThickness;
  return (changes & 1) != 0;
}

bool Microcassette::counter_line() const { return power_ ? counter() : tape_in(); }
bool Microcassette::sense_line() const { return clock_level_ ? head_on() : power_ && counter(); }

bool Microcassette::data_line() const {
  if (clock_level_) {
    return tape_in() && !protected_;
  }
  // The amplifier inverts. Past the end of what is recorded there is silence.
  const bool playing = movement() == Movement::Play && tape_in() && !recording_ && head_on();
  return playing && edge_ < edges_.size() && (edge_ & 1) == 0;
}

std::uint32_t Microcassette::play_time() const { return static_cast<std::uint32_t>(position_ / kFraction); }
double Microcassette::position_seconds() const { return static_cast<double>(play_time()) / kClockHz; }

void Microcassette::set_clock(bool level) {
  if (level && !clock_level_) {
    command_ = static_cast<std::uint8_t>((command_ << 1) | (command_data_ ? 1 : 0));
  }
  if (level != clock_level_) {
    clock_level_ = level;
    command_changed();
  }
}

void Microcassette::set_power(bool on) {
  if (on != power_) {
    power_ = on;
    command_changed();
  }
}

void Microcassette::command_changed() {
  const bool record = tape_in() && !protected_ && movement() == Movement::Play && (command_ & kRecord) != 0 &&
                      position_ < kTapeEnd;
  if (!record) {
    stop_recording();
    find_edge();
    return;
  }
  if (recording_) {
    return;
  }
  find_edge();
  recording_ = true;
  recorded_ = true;
  overrun_ = 0;
  old_level_ = (edge_ & 1) != 0;
  if (write_level_ != old_level_) {
    write_edge();
  }
}

void Microcassette::set_write_data(bool level) {
  if (level == write_level_) {
    return;
  }
  write_level_ = level;
  if (recording_) {
    write_edge();
  }
}

void Microcassette::write_edge() {
  if (overrun_ > 0) {
    edges_[edge_] = play_time();
    --overrun_;
  } else {
    edges_.insert(edges_.begin() + static_cast<std::ptrdiff_t>(edge_), play_time());
  }
  ++edge_;
}

void Microcassette::stop_recording() {
  if (!recording_) {
    return;
  }
  // What the head passed goes, and what is left of the old signal carries on at its own level.
  if (((edge_ & 1) != 0) != old_level_) {
    write_edge();
  }
  const auto first = edges_.begin() + static_cast<std::ptrdiff_t>(edge_);
  edges_.erase(first, first + static_cast<std::ptrdiff_t>(overrun_));
  overrun_ = 0;
  recording_ = false;
}

void Microcassette::find_edge() {
  const auto next = std::upper_bound(edges_.begin(), edges_.end(), play_time());
  edge_ = static_cast<std::size_t>(next - edges_.begin());
}

std::size_t Microcassette::add(std::vector<std::uint8_t> image, std::string name) {
  std::vector<std::uint32_t> edges;
  try {
    std::vector<devices::TapeBlock> blocks;
    if (devices::is_wav(image)) {
      blocks = devices::read_wav(image);
    } else if (devices::is_csw(image)) {
      blocks = devices::read_csw(image);
    } else {
      throw std::runtime_error("A microcassette is a WAV or CSW recording");
    }
    std::int64_t time = 0;
    bool level = false;
    for (const auto& run : devices::tape_signal(blocks)) {
      const std::int64_t cycles = time * kClockHz / kTapeHz;
      if (cycles * kFraction >= kTapeEnd) {
        break;
      }
      if (run.level != level) {
        edges.push_back(static_cast<std::uint32_t>(cycles));
        level = run.level;
      }
      time += run.tstates;
    }
    const std::int64_t end = time * kClockHz / kTapeHz;
    if (level && end * kFraction < kTapeEnd) {
      edges.push_back(static_cast<std::uint32_t>(end));
    }
  } catch (const devices::TapeFormatError& error) {
    throw std::runtime_error(error.what());
  }
  const std::uint64_t hash = fnv1a64(std::as_bytes(std::span(image)));
  return enqueue(std::move(name), hash, std::move(edges));
}

void Microcassette::changed(bool /*restored*/) {
  recording_ = false;
  recorded_ = false;
  overrun_ = 0;
  position_ = 0;
  winding_ = 0;
  protected_ = false;
  edges_.clear();
  if (const auto* entry = queue_.current_entry()) {
    edges_ = entry->value;
  }
  find_edge();
}

std::optional<emu::MediaBay::Written> Microcassette::written(std::size_t index) const {
  if (queue_.current() != index || !recorded_) {
    return std::nullopt;
  }
  devices::TapeBlock block;
  block.type = devices::TapeBlockType::CswRecording;
  std::int64_t before = 0;
  bool level = false;
  const auto up_to = [&](std::uint32_t cycles) {
    constexpr std::int64_t kLongest = 1'000'000'000; // that a period can hold
    const std::int64_t time = std::int64_t{cycles} * kTapeHz / kClockHz;
    while (time - before > kLongest) {
      block.periods.push_back(static_cast<int>(kLongest));
      block.levels.push_back(level ? 1 : 0);
      before += kLongest;
    }
    block.periods.push_back(static_cast<int>(time - before));
    block.levels.push_back(level ? 1 : 0);
    before = time;
    level = !level;
  };
  for (std::size_t edge = 0; edge < edges_.size(); ++edge) {
    const bool passed = edge >= edge_ && edge < edge_ + overrun_;
    if (!passed) {
      up_to(edges_[edge]);
    }
  }
  return emu::MediaBay::Written{devices::write_csw({block}), "csw"};
}

std::optional<bool> Microcassette::write_protected() const {
  return tape_in() ? std::optional<bool>(protected_) : std::nullopt;
}

bool Microcassette::set_write_protected(bool on) {
  if (!tape_in()) {
    return false;
  }
  protected_ = on;
  return true;
}

void Microcassette::sync_state(emu::StateArchive& archive) {
  archive.section("microcassette", 1, [&] {
    const bool was_recorded = recorded_;
    sync_queue(archive);
    archive.sync("recorded", recorded_);
    if (recorded_) {
      auto count = static_cast<std::uint32_t>(edges_.size());
      archive.sync("count", count);
      if (archive.is_reading()) {
        constexpr std::uint32_t kMost = static_cast<std::uint32_t>(kPlaySeconds) * Microcassette::kClockHz / 10;
        if (count > kMost) {
          throw emu::StateError("state: the microcassette has too many changes");
        }
        edges_.resize(count);
      }
      archive.sync_array("edges", std::span(edges_));
    } else if (archive.is_reading() && was_recorded && queue_.current_entry() != nullptr) {
      edges_ = queue_.current_entry()->value;
    }
    auto edge = static_cast<std::uint32_t>(edge_);
    auto overrun = static_cast<std::uint32_t>(overrun_);
    archive.sync("edge", edge);
    archive.sync("overrun", overrun);
    if (archive.is_reading()) {
      edge_ = std::min<std::size_t>(edge, edges_.size());
      overrun_ = std::min<std::size_t>(overrun, edges_.size() - edge_);
    }
    archive.sync("old_level", old_level_);
    archive.sync("recording", recording_);
    archive.sync("protected", protected_);
    archive.sync("position", position_);
    archive.sync("winding", winding_);
    archive.sync("cam", cam_);
    archive.sync("command", command_);
    archive.sync("clock_level", clock_level_);
    archive.sync("command_data", command_data_);
    archive.sync("power", power_);
    archive.sync("write_level", write_level_);
  });
}

} // namespace vitrine::cores::hx20
