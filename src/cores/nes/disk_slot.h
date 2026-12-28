// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "common/hash.h"
#include "cores/nes/disk_system.h"
#include "cores/shared/slot_bay.h"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace vitrine::cores::nes {

// The Disk System's drive as a slot. A file has all sides of a game; the console's "Disk Side" turns the disk.
class DiskSlot final : public QueuedSlot<std::shared_ptr<DiskCard>> {
public:
  using Put = std::function<void(std::shared_ptr<DiskCard> disk)>;

  DiskSlot(emu::MediaSlot slot, Put put) : QueuedSlot(std::move(slot)), put_(std::move(put)) {}

  std::size_t add(std::vector<std::uint8_t> image, std::string name) override {
    auto disk = std::make_shared<DiskCard>(image);
    const std::uint64_t hash = fnv1a64(std::as_bytes(std::span(image)));
    return enqueue(std::move(name), hash, std::move(disk));
  }
  [[nodiscard]] std::optional<emu::MediaBay::Written> written(std::size_t index) const override {
    if (index >= queue_.entries().size() || !queue_.entries()[index].value->has_writes()) {
      return std::nullopt;
    }
    emu::MediaBay::Written out;
    out.extension = slot_.extensions.front();
    if (auto file = queue_.entries()[index].value->file()) {
      out.image = std::move(*file);
    } else {
      out.note = "The disk was written to in a way that a .fds file can't hold.";
    }
    return out;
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
    return true;
  }

  void sync_state(emu::StateArchive& archive) {
    archive.section("slot_" + slot_.id, 1, [&] {
      sync_queue(archive);
      for (auto& entry : queue_.entries()) {
        entry.value->sync_writes(archive);
      }
    });
  }

private:
  void changed(bool /*restored*/) override {
    const auto* entry = queue_.current_entry();
    put_(entry != nullptr ? entry->value : nullptr);
  }

  Put put_;
};

} // namespace vitrine::cores::nes
