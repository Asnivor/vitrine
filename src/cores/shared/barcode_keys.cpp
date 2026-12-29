// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/shared/barcode_keys.h"

#include <algorithm>
#include <span>
#include <string_view>
#include <utility>

namespace vitrine::cores {

BarcodeKeys::BarcodeKeys(emu::ControllerDefinition& definition, emu::MessageSink message)
    : message_(std::move(message)) {
  for (std::size_t digit = 0; digit < kDigits; ++digit) {
    buttons_[digit] = definition.add_button("Barcode " + std::to_string(digit), "Barcode");
  }
  buttons_[kDigits] = definition.add_button("Barcode Swipe", "Barcode");
}

void BarcodeKeys::say(const std::string& text) const {
  if (message_) {
    message_(text);
  }
}

std::optional<devices::Barcode> BarcodeKeys::sample(const emu::InputFrame& input) {
  unsigned held = 0;
  for (std::size_t button = 0; button < buttons_.size(); ++button) {
    held |= input.pressed(buttons_[button]) ? 1U << button : 0U;
  }
  const unsigned pressed = held & ~static_cast<unsigned>(held_);
  held_ = static_cast<std::uint16_t>(held);
  for (std::size_t digit = 0; digit < kDigits; ++digit) {
    if ((pressed >> digit & 1U) != 0) {
      if (count_ == kMost) {
        count_ = 0; // that was another card's
      }
      typed_[count_++] = static_cast<char>('0' + digit);
      say("Barcode: " + std::string(typed_.data(), count_));
    }
  }
  if ((pressed >> kDigits & 1U) == 0) {
    return std::nullopt;
  }
  if (count_ != 0) {
    const auto code =
        devices::Barcode::from_digits(std::string_view(typed_.data(), std::exchange(count_, std::uint8_t{0})));
    if (!code) {
      say("A barcode has 8, 12 or 13 digits.");
      return std::nullopt;
    }
    last_ = *code;
    has_last_ = true;
  } else if (!has_last_) {
    say("Type a card's digits first.");
    return std::nullopt;
  }
  say("Card " + std::string(last_.digits()) + " goes through.");
  return last_;
}

void BarcodeKeys::sync_state(emu::StateArchive& archive) {
  archive.section("barcode_keys", 1, [&] {
    archive.sync("held", held_);
    archive.sync_array("typed", std::span(typed_));
    archive.sync("count", count_);
    last_.sync_state(archive);
    archive.sync("has_last", has_last_);
  });
  if (archive.is_reading()) {
    count_ = std::min<std::uint8_t>(count_, kMost);
    has_last_ = has_last_ && !last_.digits().empty();
  }
}

void BarcodeKeys::add_bindings(std::map<std::string, std::string>& bindings) {
  for (std::size_t digit = 0; digit < kDigits; ++digit) {
    bindings["Barcode " + std::to_string(digit)] = std::to_string(digit);
  }
  bindings["Barcode Swipe"] = "Insert";
}

} // namespace vitrine::cores
