// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "common/hash.h"
#include "cores/shared/slot_bay.h"
#include "devices/storage/tape/formats/hti/hti_tape.h"
#include "devices/storage/tape/hp1ma6/hp1ma6.h"
#include "emu/services.h"
#include "emu/state_archive.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace vitrine::cores::hp85 {

// A DC100 cartridge in the queue: the tape as it now is, and the file it came from.
struct Cartridge {
  devices::HtiTape tape;
  std::vector<std::uint8_t> original;
  bool changed = false; // written to or erased since it came
  bool write_protected = false;
  std::vector<std::uint8_t> kept; // the tape as a file, while `kept_valid`: a state needs it every time
  bool kept_valid = false;
};

// The HP-85's tape drive as a slot. The machine writes to its cartridges, so a state holds every changed one whole,
// and what was written comes back as an HTI file.
class TapeSlot final : public QueuedSlot<std::shared_ptr<Cartridge>> {
public:
  explicit TapeSlot(devices::Hp1ma6& unit)
      : QueuedSlot(emu::MediaSlot{"tape", "Tape cartridge", {"hti"}}), unit_(unit) {}

  std::size_t add(std::vector<std::uint8_t> image, std::string name) override {
    auto tape = devices::HtiTape::read(image);
    if (!tape) {
      throw std::runtime_error("Not a DC100 cartridge's image (HTI, as MAME writes it)");
    }
    const std::uint64_t hash = fnv1a64(std::as_bytes(std::span(image)));
    auto cartridge = std::make_shared<Cartridge>();
    cartridge->tape = std::move(*tape);
    cartridge->original = std::move(image);
    return enqueue(std::move(name), hash, std::move(cartridge));
  }

  [[nodiscard]] std::optional<emu::MediaBay::Written> written(std::size_t index) const override {
    if (index >= queue_.entries().size() || !queue_.entries()[index].value->changed) {
      return std::nullopt;
    }
    return emu::MediaBay::Written{queue_.entries()[index].value->tape.write(), "hti"};
  }
  [[nodiscard]] std::optional<bool> write_protected() const override {
    const auto* entry = queue_.current_entry();
    return entry != nullptr ? std::optional<bool>(entry->value->write_protected) : std::nullopt;
  }
  bool set_write_protected(bool on) override {
    auto* entry = queue_.current_entry();
    if (entry == nullptr) {
      return false;
    }
    entry->value->write_protected = on;
    unit_.set_write_protected(on);
    return true;
  }

  [[nodiscard]] bool loaded() const { return queue_.current_entry() != nullptr; }

  // Once a frame: what the unit wrote is the cartridge's to keep.
  void note_changes() {
    if (!unit_.take_changed()) {
      return;
    }
    if (auto* entry = queue_.current_entry()) {
      entry->value->changed = true;
      entry->value->kept_valid = false;
    }
  }

  // Before the unit's own state.
  void sync_state(emu::StateArchive& archive) {
    archive.section("slot_" + slot_.id, 1, [&] {
      sync_queue(archive);
      for (auto& entry : queue_.entries()) {
        Cartridge& cartridge = *entry.value;
        const bool was_changed = cartridge.changed;
        archive.sync("changed", cartridge.changed);
        archive.sync("write_protected", cartridge.write_protected);
        if (!archive.is_reading()) {
          if (cartridge.changed && !cartridge.kept_valid) {
            cartridge.kept = cartridge.tape.write();
            cartridge.kept_valid = true;
          }
          std::vector<std::uint8_t> none;
          archive.sync_vector("tape", cartridge.changed ? cartridge.kept : none);
          continue;
        }
        std::vector<std::uint8_t> image;
        archive.sync_vector("tape", image);
        if (cartridge.changed) {
          if (auto tape = devices::HtiTape::read(image)) {
            cartridge.tape = std::move(*tape);
          }
          cartridge.kept = std::move(image);
          cartridge.kept_valid = true;
        } else if (was_changed) {
          if (auto tape = devices::HtiTape::read(cartridge.original)) {
            cartridge.tape = std::move(*tape);
          }
          cartridge.kept_valid = false;
        }
      }
      if (archive.is_reading()) {
        const auto* entry = queue_.current_entry();
        unit_.reattach(entry != nullptr ? &entry->value->tape : nullptr);
      }
    });
  }

private:
  void changed(bool restored) override {
    auto* entry = queue_.current_entry();
    devices::HtiTape* tape = entry != nullptr ? &entry->value->tape : nullptr;
    if (restored) {
      unit_.reattach(tape);
    } else {
      unit_.insert(tape, entry != nullptr && entry->value->write_protected);
    }
  }

  devices::Hp1ma6& unit_;
};

} // namespace vitrine::cores::hp85
