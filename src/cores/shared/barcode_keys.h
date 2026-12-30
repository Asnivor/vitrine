// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/io/barcode/barcode.h"
#include "emu/controller.h"
#include "emu/core.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <string>

namespace vitrine::cores {

// Cards with barcodes, for a console with a reader: the player types a card's number and then draws it through. Drawing
// again without typing takes the same card.
class BarcodeKeys {
public:
  BarcodeKeys(emu::ControllerDefinition& definition, emu::MessageSink message);

  // Once a frame, while there is a reader: the card that goes through now.
  std::optional<devices::Barcode> sample(const emu::InputFrame& input);

  void sync_state(emu::StateArchive& archive);
  static void add_bindings(std::map<std::string, std::string>& bindings);

private:
  static constexpr std::size_t kDigits = 10;
  static constexpr std::size_t kMost = 13;

  void say(const std::string& text) const;

  std::array<std::size_t, kDigits + 1> buttons_{}; // the last one draws the card through
  emu::MessageSink message_;
  std::uint16_t held_ = 0;
  std::array<char, kMost> typed_{};
  std::uint8_t count_ = 0;
  devices::Barcode last_;
  bool has_last_ = false;
};

} // namespace vitrine::cores
