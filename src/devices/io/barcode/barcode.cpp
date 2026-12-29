// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/io/barcode/barcode.h"

#include <algorithm>
#include <span>
#include <string>

namespace vitrine::devices {
namespace {

constexpr std::size_t kLong = 13;
constexpr std::size_t kShort = 8;
constexpr int kDigitWidth = 7;
constexpr int kEdge = 3;   // dark, light, dark
constexpr int kMiddle = 5; // light, dark, light, dark, light

// The digits of the left half, a 1 for a dark place, the first one uppermost. Those of the right half are the same with
// dark and light exchanged, and those of the left half's other kind are the right ones backwards.
constexpr std::array<std::uint8_t, 10> kLeft{0x0D, 0x19, 0x13, 0x3D, 0x23, 0x31, 0x2F, 0x3B, 0x37, 0x0B};
// Which digits of the left half are of the other kind says what the thirteenth, the first, is.
constexpr std::array<std::uint8_t, 10> kOtherKind{0x00, 0x0B, 0x0D, 0x0E, 0x13, 0x19, 0x1C, 0x15, 0x16, 0x1A};

// Three for every second digit from the end on, one for the others.
char check_digit(std::string_view digits) {
  int sum = 0;
  int weight = 3;
  for (auto digit = digits.rbegin(); digit != digits.rend(); ++digit) {
    sum += (*digit - '0') * weight;
    weight = 4 - weight;
  }
  return static_cast<char>('0' + (10 - sum % 10) % 10);
}

} // namespace

std::optional<Barcode> Barcode::from_digits(std::string_view digits) {
  if (std::ranges::any_of(digits, [](char letter) { return letter < '0' || letter > '9'; })) {
    return std::nullopt;
  }
  std::string whole(digits);
  if (whole.size() == kLong - 1 && check_digit(digits.substr(0, kLong - 2)) == whole.back()) {
    whole.insert(whole.begin(), '0'); // UPC-A
  }
  if (whole.size() == kLong || whole.size() == kShort) {
    whole.pop_back();
  } else if (whole.size() != kLong - 1 && whole.size() != kShort - 1) {
    return std::nullopt;
  }
  whole += check_digit(whole);
  Barcode code;
  std::ranges::copy(whole, code.digits_.begin());
  code.count_ = static_cast<std::uint8_t>(whole.size());
  return code;
}

int Barcode::width() const {
  const int shown = count_ == kLong ? static_cast<int>(kLong) - 1 : static_cast<int>(count_);
  return shown == 0 ? 0 : shown * kDigitWidth + 2 * kEdge + kMiddle;
}

bool Barcode::dark(int place) const {
  if (place < 0 || place >= width()) {
    return false;
  }
  const std::size_t first = count_ == kLong ? 1 : 0; // the first digit of thirteen has no bars of its own
  const std::size_t half = (count_ - first) / 2;
  const int half_width = static_cast<int>(half) * kDigitWidth;
  const int middle = kEdge + half_width;
  if (place < kEdge || place >= width() - kEdge) {
    return (place < kEdge ? place : place - (width() - kEdge)) != 1;
  }
  if (place >= middle && place < middle + kMiddle) {
    return ((place - middle) & 1) != 0;
  }
  const bool right = place > middle;
  const int within = right ? place - middle - kMiddle : place - kEdge;
  const auto index = static_cast<std::size_t>(within / kDigitWidth);
  const int bar = within % kDigitWidth;
  const unsigned bars = kLeft[digit(first + index + (right ? half : 0))];
  if (right) {
    return (bars >> (kDigitWidth - 1 - bar) & 1U) == 0;
  }
  const bool other = first != 0 && (kOtherKind[digit(0)] >> (half - 1 - index) & 1U) != 0;
  return other ? (bars >> bar & 1U) == 0 : (bars >> (kDigitWidth - 1 - bar) & 1U) != 0;
}

void Barcode::sync_state(emu::StateArchive& archive) {
  archive.sync_array("digits", std::span(digits_));
  archive.sync("count", count_);
  if (archive.is_reading()) {
    const bool good = (count_ == kLong || count_ == kShort) &&
                      std::ranges::all_of(digits(), [](char letter) { return letter >= '0' && letter <= '9'; });
    count_ = good ? count_ : std::uint8_t{0};
  }
}

// ---- the lead ----
void BarcodeBattlerLine::send(const Barcode& code, std::int64_t now) {
  constexpr std::string_view kEnd = "EPOCH\r\n";
  letters_.fill(' '); // before a short code
  std::ranges::copy(kEnd, letters_.end() - kEnd.size());
  std::ranges::copy(code.digits(), letters_.begin() + (kLong - code.digits().size()));
  start_ = now;
  sends_ = true;
}

bool BarcodeBattlerLine::active(std::int64_t now, std::int64_t bit_time) const {
  constexpr std::int64_t kFrame = 10; // bits for a letter
  const std::int64_t bit = (now - start_) / bit_time;
  if (!sends_ || now < start_ || bit >= kFrame * static_cast<std::int64_t>(kLetters)) {
    return false;
  }
  const std::int64_t part = bit % kFrame;
  if (part == 0) {
    return true;
  }
  const auto letter = static_cast<unsigned char>(letters_[static_cast<std::size_t>(bit / kFrame)]);
  return part != kFrame - 1 && (letter >> (part - 1) & 1) == 0;
}

void BarcodeBattlerLine::sync_state(emu::StateArchive& archive) {
  archive.sync_array("letters", std::span(letters_));
  archive.sync("start", start_);
  archive.sync("sends", sends_);
}

} // namespace vitrine::devices
