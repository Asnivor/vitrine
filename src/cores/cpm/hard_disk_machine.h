// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "common/hash.h"
#include "cores/cpm/cpm_machine.h"
#include "emu/media_queue.h"
#include "emu/state_archive.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace vitrine::cores::cpm {

// A CP/M machine that may have a hard disk: its media slot, after the floppies'. Image is what the disk's controller
// takes (devices::DiskImage, devices::AtaImage).
template <class Derived, class Image>
class HardDiskMachine : public CpmMachine<Derived> {
  using Base = CpmMachine<Derived>;

protected:
  using Base::Base;
  using typename Base::Written;

  // Throws std::runtime_error, with a reason for the user, if it can't be used.
  [[nodiscard]] virtual std::shared_ptr<Image> open_hard_disk(std::vector<std::uint8_t> image) const = 0;
  // Another image is in the drive, or none (null).
  virtual void hard_disk_changed(Image* image) = 0;

  // After the floppies' slots.
  void add_hard_disk_slot(const std::vector<std::string>& extensions) {
    hard_disk_slot_ = this->media_slots_.size();
    this->media_slots_.push_back({"hard_disk", "Hard disk", extensions});
  }
  // The images; the controller's own state comes after them.
  void sync_hard_disks(emu::StateArchive& archive) {
    hard_disks_.sync_state(archive, "Hard disk");
    for (auto& entry : hard_disks_.entries()) {
      sync_writes(*entry.value, archive);
    }
    if (archive.is_reading()) {
      hard_disk_changed(hard_disk());
    }
  }

  std::size_t add(std::size_t slot, std::vector<std::uint8_t> image, std::string name) override {
    if (slot != hard_disk_slot_) {
      return Base::add(slot, std::move(image), std::move(name));
    }
    const auto hash = fnv1a64(std::as_bytes(std::span(image)));
    const auto index = hard_disks_.add(std::move(name), hash, open_hard_disk(std::move(image)));
    if (!hard_disks_.current()) {
      select(slot, index);
    }
    return index;
  }
  void select(std::size_t slot, std::optional<std::size_t> index) override {
    if (slot != hard_disk_slot_) {
      Base::select(slot, index);
      return;
    }
    this->self().catch_up_disks();
    hard_disks_.set_current(index);
    hard_disk_changed(hard_disk());
  }
  void remove(std::size_t slot, std::size_t index) override {
    if (slot != hard_disk_slot_) {
      Base::remove(slot, index);
      return;
    }
    if (hard_disks_.current() == index) {
      select(slot, std::nullopt);
    }
    hard_disks_.remove(index);
  }
  [[nodiscard]] std::vector<std::string> queue(std::size_t slot) const override {
    return slot == hard_disk_slot_ ? hard_disks_.names() : Base::queue(slot);
  }
  [[nodiscard]] std::optional<std::size_t> current(std::size_t slot) const override {
    return slot == hard_disk_slot_ ? hard_disks_.current() : Base::current(slot);
  }
  [[nodiscard]] std::optional<Written> written(std::size_t slot, std::size_t index) const override {
    if (slot != hard_disk_slot_) {
      return Base::written(slot, index);
    }
    if (index >= hard_disks_.size() || !has_writes(*hard_disks_.entries()[index].value)) {
      return std::nullopt;
    }
    const auto& entry = hard_disks_.entries()[index];
    const auto dot = entry.name.rfind('.');
    auto extension = dot != std::string::npos ? entry.name.substr(dot + 1) : std::string("img");
    const bool compressed = extension == "chd" || extension == "CHD";
    return Written{entry.value->contents(), compressed ? "img" : std::move(extension), compressed,
                   compressed ? "saved as a plain image: a CHD can't be written" : ""};
  }

private:
  static constexpr std::size_t kNone = SIZE_MAX;

  [[nodiscard]] Image* hard_disk() const {
    const auto* entry = hard_disks_.current_entry();
    return entry != nullptr ? entry->value.get() : nullptr;
  }
  [[nodiscard]] static bool has_writes(const Image& image) {
    if constexpr (requires { image.has_writes(); }) {
      return image.has_writes();
    } else {
      return image.written_sectors() != 0;
    }
  }
  static void sync_writes(Image& image, emu::StateArchive& archive) {
    if constexpr (requires { image.sync_writes(archive); }) {
      image.sync_writes(archive);
    } else {
      image.sync_state(archive);
    }
  }

  emu::MediaQueue<std::shared_ptr<Image>> hard_disks_;
  std::size_t hard_disk_slot_ = kNone;
};

} // namespace vitrine::cores::cpm
