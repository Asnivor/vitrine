// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/serial_file.h"
#include "cores/shared/slot_bay.h"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace vitrine::cores {

// A SerialFile as a slot of a machine's SlotBay. `plugged` is called when a computer comes on the cable or goes.
class SerialFileSlot final : public SlotDevice {
public:
  explicit SerialFileSlot(std::function<void()> plugged = [] {}) : plugged_(std::move(plugged)) {}

  [[nodiscard]] const emu::MediaSlot& slot() const override { return slot_; }
  std::size_t add(std::vector<std::uint8_t> image, std::string name) override {
    const std::size_t index = file_.add(image, std::move(name));
    plugged_();
    return index;
  }
  void select(std::optional<std::size_t> index) override {
    file_.select(index);
    plugged_();
  }
  void remove(std::size_t index) override {
    file_.remove(index);
    plugged_();
  }
  [[nodiscard]] std::vector<std::string> names() const override { return file_.names(); }
  [[nodiscard]] std::optional<std::size_t> current() const override { return file_.current(); }

  [[nodiscard]] SerialFile& file() { return file_; }
  [[nodiscard]] const SerialFile& file() const { return file_; }

private:
  const emu::MediaSlot slot_ = SerialFile::slot();
  SerialFile file_;
  const std::function<void()> plugged_;
};

} // namespace vitrine::cores
