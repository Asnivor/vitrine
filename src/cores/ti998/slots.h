// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "common/hash.h"
#include "cores/shared/slot_bay.h"
#include "cores/ti99/cartridge.h"
#include "cores/ti99/cassette.h"
#include "cores/ti99/disk_image.h"
#include "devices/storage/floppy/drives/floppy_drive.h"
#include "devices/storage/floppy/formats/flux/flux_tools.h"
#include "emu/services.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace vitrine::cores::ti998 {

// The TI-99/4A's command modules, and the Mini Memory's battery.
class ModuleSlot final : public QueuedSlot<ti99::Cartridge>, public emu::SaveRam {
public:
  explicit ModuleSlot(std::function<void()> inserted)
      : QueuedSlot({"cart", "Command module", {"c", "d", "g", "rpk"}}), inserted_(std::move(inserted)) {}

  // The module that is in, or null.
  [[nodiscard]] ti99::Cartridge* module() {
    auto* entry = queue_.current_entry();
    return entry != nullptr ? &entry->value : nullptr;
  }
  [[nodiscard]] const ti99::Cartridge* module() const {
    const auto* entry = queue_.current_entry();
    return entry != nullptr ? &entry->value : nullptr;
  }

  // A module may come as a file for each of its ROMs, one after another.
  std::size_t add(std::vector<std::uint8_t> image, std::string name) override {
    auto added = ti99::Cartridge::load(image, name);
    const bool completes = module() != nullptr && added.combine(*module());
    const std::uint64_t hash = added.hash();
    const std::size_t index = enqueue(std::move(name), hash, std::move(added));
    if (completes) {
      select(index);
    }
    return index;
  }
  void select(std::optional<std::size_t> index) override {
    if (index != queue_.current()) {
      keep_battery();
      QueuedSlot::select(index);
    }
  }
  [[nodiscard]] std::optional<std::vector<std::uint8_t>>
  merge_files(std::span<const emu::NamedFile> files) const override {
    return ti99::Cartridge::merge(files);
  }

  [[nodiscard]] std::string save_ram_name() const override { return "TI-99-Mini-Memory"; }
  [[nodiscard]] std::vector<std::uint8_t> save_ram() const override {
    const auto& bytes = module() != nullptr && module()->mini_ ? module()->ram_ : battery_;
    return {bytes.begin(), bytes.end()};
  }
  void load_save_ram(std::span<const std::uint8_t> bytes) override {
    if (bytes.size() == battery_.size()) {
      std::ranges::copy(bytes, battery_.begin());
      power_module();
    }
  }

  void sync_state(emu::StateArchive& archive) {
    archive.section("cartridge", 1, [&] {
      sync_queue(archive);
      for (auto& entry : queue_.entries()) {
        entry.value.sync_state(archive);
      }
      archive.sync_array("battery", std::span(battery_));
    });
  }

private:
  void changed(bool restored) override {
    if (!restored) {
      power_module();
      inserted_();
    }
  }
  void keep_battery() {
    if (module() != nullptr && module()->mini_) {
      battery_ = module()->ram_;
    }
  }
  void power_module() {
    if (module() != nullptr && module()->mini_) {
      module()->ram_ = battery_;
    }
  }

  std::function<void()> inserted_;
  std::array<std::uint8_t, 4096> battery_{};
};

// The TI-99/4A's cassette recorder. Its time is the 4A's, so the machine gives it in cycles of 3 MHz.
class TapeSlot final : public SlotDevice {
public:
  explicit TapeSlot(ti99::Cassette& recorder) : recorder_(recorder) {}

  [[nodiscard]] const emu::MediaSlot& slot() const override { return slot_; }
  std::size_t add(std::vector<std::uint8_t> image, std::string name) override {
    return recorder_.add(image, std::move(name));
  }
  void select(std::optional<std::size_t> index) override { recorder_.select(index); }
  void remove(std::size_t index) override { recorder_.remove(index); }
  [[nodiscard]] std::vector<std::string> names() const override { return recorder_.tapes_.names(); }
  [[nodiscard]] std::optional<std::size_t> current() const override { return recorder_.tapes_.current(); }
  [[nodiscard]] std::optional<emu::MediaBay::Written> written(std::size_t index) const override {
    return recorder_.written(index);
  }

private:
  ti99::Cassette& recorder_;
  emu::MediaSlot slot_{"cs1", "Cassette recorder CS1", {"wav", "csw"}};
};

// A drive of the HX5102's.
class DiskSlot final : public QueuedSlot<ti99::DiskMedium> {
public:
  DiskSlot(std::string id, std::string label, devices::FloppyDrive& drive)
      : QueuedSlot({std::move(id), std::move(label), ti99::disk_extensions()}), drive_(drive) {}

  std::size_t add(std::vector<std::uint8_t> image, std::string name) override {
    const std::uint64_t hash = fnv1a64(std::as_bytes(std::span(image)));
    return enqueue(std::move(name), hash, ti99::read_disk_image(image));
  }
  [[nodiscard]] std::optional<emu::MediaBay::Written> written(std::size_t index) const override {
    const auto& entry = queue_.entries().at(index);
    return ti99::written_disk_image(entry.value, entry.name);
  }
  [[nodiscard]] std::optional<std::vector<std::uint8_t>>
  merge_files(std::span<const emu::NamedFile> files) const override {
    return devices::merge_flux_streams(files);
  }

  void sync_state(emu::StateArchive& archive) {
    archive.section(slot().id.c_str(), 1, [&] {
      sync_queue(archive);
      for (auto& entry : queue_.entries()) {
        entry.value.disk->sync_writes(archive);
      }
    });
  }

private:
  void changed(bool /*restored*/) override {
    const auto* entry = queue_.current_entry();
    drive_.disk = entry != nullptr ? entry->value.disk : nullptr;
  }

  devices::FloppyDrive& drive_;
};

} // namespace vitrine::cores::ti998
