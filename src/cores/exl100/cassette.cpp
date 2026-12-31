// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/exl100/cassette.h"

#include "common/hash.h"
#include "cores/exl100/k7_format.h"
#include "devices/storage/tape/formats/tape_formats.h"

#include <algorithm>
#include <cctype>

namespace vitrine::cores::exl100 {
namespace {
constexpr const char* kNames[] = {"Play Tape",       "Stop Tape",
                                  "Rewind Tape",     "Next Tape Block",
                                  "Previous Tape Block", "Record Tape"};
}

void Cassette::configure(std::size_t slot, emu::ControllerDefinition& controller) {
  slot_ = slot;
  for (int i = 0; i < kCount; ++i) {
    buttons_[static_cast<std::size_t>(i)] = controller.add_button(kNames[i], "Tape");
  }
}

emu::TapeDeckStatus::Controls Cassette::controls() const {
  return {kNames[kPlay], kNames[kStop], kNames[kRewind], kNames[kNext], kNames[kPrevious], kNames[kRecord]};
}

void Cassette::buttons(const emu::InputFrame& input) {
  for (int i = 0; i < kCount; ++i) {
    const bool down = input.pressed(buttons_[static_cast<std::size_t>(i)]);
    if (down && !held_[static_cast<std::size_t>(i)]) {
      if (i == kPlay) {
        if (deck_.loaded()) {
          deck_.play();
        }
      } else if (i == kStop) {
        deck_.stop(false);
      } else if (i == kRewind) {
        deck_.rewind();
      } else if (i == kNext || i == kPrevious) {
        deck_.skip_block(i == kNext);
      } else if (i == kRecord) {
        if (deck_.loaded()) {
          deck_.record();
        }
      }
    }
    held_[static_cast<std::size_t>(i)] = down;
  }
}

bool Cassette::input(std::int64_t cycle) {
  clock_ = cycle;
  return deck_.ear_bit(clock_);
}

void Cassette::output(bool level, std::int64_t cycle) {
  clock_ = cycle;
  if (deck_.recording()) {
    deck_.record_level(level, cycle);
  }
}

void Cassette::advance(std::int64_t cycle) {
  clock_ = cycle;
  if (deck_.playing()) {
    (void)deck_.ear_bit(clock_);
  }
}

void Cassette::reset() {
  deck_.stop(false);
  clock_ = 0;
  held_.fill(false);
}

std::vector<std::string> Cassette::blocks() const {
  std::vector<std::string> result;
  for (const auto& block : deck_.blocks()) {
    result.push_back(devices::tape_block_type_name(block.type));
  }
  return result;
}

std::size_t Cassette::add(std::span<const std::uint8_t> image, std::string name) {
  // K7 is Exelvision's own byte-stream format; the shared readers cover the WAV and CSW images.
  auto blocks = is_exelvision_k7(image) ? read_exelvision_k7(image) : devices::read_tape(image);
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
}

void Cassette::remove(std::size_t index) {
  if (index == tapes_.current()) {
    select(std::nullopt);
  }
  tapes_.remove(index);
}

bool Cassette::seek(std::size_t position) {
  if (position >= deck_.blocks().size()) {
    return false;
  }
  deck_.set_current_block(static_cast<int>(position));
  return true;
}

std::optional<emu::TapeDeckStatus::BlankTape> Cassette::blank_tape() const {
  return BlankTape{devices::write_csw({}), "csw"};
}

std::optional<emu::MediaBay::Written> Cassette::written(std::size_t index) const {
  if (index == tapes_.current() && deck_.has_recordings()) {
    if (tapes_.current_entry() != nullptr) {
      const auto& name = tapes_.current_entry()->name;
      const auto dot = name.rfind('.');
      if (dot != std::string::npos) {
        std::string ext = name.substr(dot + 1);
        std::transform(ext.begin(), ext.end(), ext.begin(),
                       [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        if (ext == "k7") {
          if (const auto image = write_exelvision_k7(deck_.blocks())) {
            return emu::MediaBay::Written{*image, "k7"};
          }
        }
      }
    }
    return emu::MediaBay::Written{devices::write_csw(deck_.blocks()), "csw"};
  }
  return std::nullopt;
}

void Cassette::sync_state(emu::StateArchive& archive) {
  archive.section("cassette", 1, [&] {
    const auto before = tapes_.current();
    tapes_.sync_state(archive, "exl100/tape");
    if (before != tapes_.current()) {
      load();
    }
    archive.sync("clock", clock_);
    archive.sync_array("held", std::span(held_));
    deck_.sync_state(archive);
  });
}

} // namespace vitrine::cores::exl100
