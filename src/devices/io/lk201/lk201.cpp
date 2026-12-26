// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/io/lk201/lk201.h"

#include <algorithm>
#include <cstddef>
#include <span>

namespace vitrine::devices {
namespace {

constexpr int milliseconds(int count) { return Lk201::kBitsPerSecond * count / 1000; }

constexpr int kCharacterBits = 10;
constexpr int kScanBits = Lk201::kBitsPerSecond / 120; // every 8.33 ms
constexpr int kTestBits = milliseconds(65);            // the manual promises 70 at most

constexpr int kControl = 0xAF;
constexpr int kShift = 0xAE;
constexpr int kAllUps = 0xB3;
constexpr int kMetronome = 0xB4;
constexpr int kOutputError = 0xB5;
constexpr int kInputError = 0xB6;
constexpr int kLockedAnswer = 0xB7;
constexpr int kTestAnswer = 0xB8;
constexpr int kModeAnswer = 0xBA;

constexpr int kLockLamp = 4;
constexpr int kLoudest = 8;
constexpr int kDefaultVolume = 2; // 0 is the loudest

struct Division {
  int first;
  int last;
  int number;
};
constexpr Division kDivisionCodes[] = {
    {0x56, 0x62, 10}, {0x63, 0x6E, 11}, {0x6F, 0x7A, 12}, {0x7B, 0x7D, 13}, {0x7E, 0x87, 14},
    {0x88, 0x90, 9},  {0x91, 0xA5, 2},  {0xA6, 0xA8, 7},  {0xA9, 0xAC, 8},  {0xAD, 0xAF, 6},
    {0xB0, 0xB2, 5},  {0xBC, 0xBC, 3},  {0xBD, 0xBE, 4},  {0xBF, 0xFF, 1},
};

} // namespace

int Lk201::division(int code) {
  const auto* found = std::ranges::find_if(
      kDivisionCodes, [code](const Division& entry) { return code >= entry.first && code <= entry.last; });
  return found != std::end(kDivisionCodes) ? found->number : 0;
}

void Lk201::set_defaults() {
  using enum Mode;
  modes_ = {kDown,   kRepeat, kRepeat, kRepeat, kDown,   kDown,   kDownUp, kRepeat,
            kRepeat, kDownUp, kDownUp, kDownUp, kDownUp, kDownUp, kDownUp};
  buffers_ = {0, 0, 0, 1, 0, 0, 0, 1, 1, 0, 0, 0, 0, 0, 0};
  timeouts_ = {100, 60, 100, 60};
  intervals_ = {30, 30, 40, 40};
  repeat_on_ = true;
  clicks_ = true;
  control_clicks_ = false;
  click_volume_ = kDefaultVolume;
  bell_volume_ = kDefaultVolume;
}

void Lk201::power_on() {
  const Keys down = down_;
  *this = Lk201();
  down_ = down;
  set_defaults();
  test_bits_ = kTestBits;
}

void Lk201::clock() {
  if (sound_bits_ > 0) {
    --sound_bits_;
  }
  if (test_bits_ > 0) {
    if (--test_bits_ == 0) {
      queue_ = {0x01, 0x00, 0x00, 0x00}; // its number, two bytes, and no errors
      queued_ = kQueue;
    }
    return;
  }
  if (bits_left_ > 0 && --bits_left_ == 0) {
    sent_ = sending_;
  }
  if (bits_left_ == 0 && queued_ > 0 && !locked_) {
    sending_ = queue_[0];
    std::ranges::copy(std::span(queue_).subspan(1), queue_.begin());
    --queued_;
    bits_left_ = kCharacterBits;
  }
  if (!locked_ && queued_ != 0) {
    return;
  }
  if (lost_ && !locked_) {
    lost_ = false;
    send(kOutputError);
  }
  if (++scan_bits_ >= kScanBits) {
    scan_bits_ = 0;
    scan();
  }
  if (repeating_ != 0 && !locked_) {
    repeat();
  }
}

int Lk201::take_sent() {
  const int value = sent_;
  sent_ = -1;
  return value;
}

bool Lk201::take_scanned() {
  const bool scanned = scanned_;
  scanned_ = false;
  return scanned;
}

// ---- keys ----

void Lk201::scan() {
  scanned_ = true;
  if (down_ == seen_) {
    return;
  }
  const Keys changed = down_ ^ seen_;
  for (int code = 0; code < static_cast<int>(changed.size()); ++code) {
    const auto at = static_cast<std::size_t>(code);
    if (!changed[at]) {
      continue;
    }
    if (queued_ == kQueue && !locked_) {
      return; // it comes at the next scan
    }
    seen_[at] = down_[at];
    if (down_[at]) {
      press(code);
    } else {
      release(code);
    }
  }
}

void Lk201::press(int code) {
  click(code);
  send(code);
  if (mode(code) == Mode::kRepeat) {
    hold(code);
  } else {
    resend_ = repeating_ != 0;
  }
}

void Lk201::release(int code) {
  if (mode(code) == Mode::kDownUp) {
    bool others = false;
    for (std::size_t other = 0; other < seen_.size() && !others; ++other) {
      others = seen_[other] && mode(static_cast<int>(other)) == Mode::kDownUp;
    }
    send(others ? code : kAllUps);
    resend_ = repeating_ != 0;
    return;
  }
  if (code != repeating_) {
    return;
  }
  repeating_ = 0;
  // Another that is still down goes on from here.
  for (std::size_t other = 0; other < seen_.size(); ++other) {
    if (seen_[other] && mode(static_cast<int>(other)) == Mode::kRepeat) {
      send(static_cast<int>(other));
      hold(static_cast<int>(other));
      return;
    }
  }
}

void Lk201::hold(int code) {
  repeating_ = code;
  repeat_silenced_ = false;
  resend_ = false;
  const std::size_t buffer = buffers_[static_cast<std::size_t>(division(code))];
  repeat_bits_ = std::max(milliseconds(timeouts_[buffer] * 5), 1);
}

void Lk201::repeat() {
  if (--repeat_bits_ > 0) {
    return;
  }
  constexpr int kSlowest = 12;
  const std::size_t buffer = buffers_[static_cast<std::size_t>(division(repeating_))];
  repeat_bits_ = kBitsPerSecond / std::max<int>(intervals_[buffer], kSlowest);
  if (!repeat_on_ || repeat_silenced_) {
    return;
  }
  click(repeating_);
  send(resend_ ? repeating_ : kMetronome);
  resend_ = false;
}

void Lk201::send(int code) {
  if (queued_ == kQueue) {
    lost_ = true;
    return;
  }
  queue_[static_cast<std::size_t>(queued_++)] = static_cast<std::uint8_t>(code);
}

// ---- its sounder ----

void Lk201::click(int code) {
  if (clicks_ && code != kShift && (code != kControl || control_clicks_)) {
    sound(milliseconds(2), click_volume_);
  }
}

void Lk201::sound(int bits, int volume) {
  if (sound_bits_ <= bits) {
    sound_bits_ = bits;
    loudness_ = kLoudest - volume;
  }
}

// ---- commands ----

void Lk201::receive(std::uint8_t value) {
  constexpr int kLast = 0x80;
  constexpr int kPeripheral = 0x01;
  if (test_bits_ > 0) {
    return;
  }
  if (command_ < 0) {
    if ((value & kLast) != 0) {
      if ((value & kPeripheral) != 0) {
        peripheral(value);
      } else {
        set_mode(value);
      }
    } else {
      command_ = value;
      first_parameter_ = -1;
    }
    return;
  }
  const int parameter = value & 0x7F;
  if ((value & kLast) == 0) {
    first_parameter_ = parameter;
    return;
  }
  const auto command = static_cast<std::uint8_t>(command_);
  command_ = -1;
  switch (command) {
  case 0x11:
    lamps_ &= ~parameter;
    return;
  case 0x13:
    lamps_ |= parameter & 0x0F;
    return;
  case 0x1B:
    clicks_ = true;
    click_volume_ = parameter & 7;
    return;
  case 0x23:
    bell_volume_ = parameter & 7;
    return;
  default:
    break;
  }
  constexpr int kRates = 0x78;
  if ((command & kPeripheral) != 0) {
    send(kInputError);
    return;
  }
  if ((command & kRates) == kRates) {
    const auto buffer = static_cast<std::size_t>(command >> 1 & 3);
    timeouts_[buffer] = static_cast<std::uint8_t>(std::max(first_parameter_, 1));
    intervals_[buffer] = static_cast<std::uint8_t>(parameter);
    send(kModeAnswer);
    return;
  }
  const auto which = static_cast<std::size_t>(command >> 3 & 0x0F);
  if (which <= kDivisions) {
    buffers_[which] = static_cast<std::uint8_t>(parameter & 3);
  }
  set_mode(command);
}

void Lk201::set_mode(std::uint8_t command) {
  const auto which = static_cast<std::size_t>(command >> 3 & 0x0F);
  if (which == 0 || which > kDivisions) {
    send(kInputError);
    return;
  }
  switch (command >> 1 & 3) {
  case 0:
    modes_[which] = Mode::kDown;
    break;
  case 1:
    modes_[which] = Mode::kRepeat;
    break;
  case 3:
    modes_[which] = Mode::kDownUp;
    break;
  default:
    send(kInputError);
    return;
  }
  send(kModeAnswer);
}

void Lk201::peripheral(std::uint8_t command) {
  switch (command) {
  case 0x8B: // go on
    locked_ = false;
    lamps_ &= ~kLockLamp;
    break;
  case 0x89: // stop
    lamps_ |= kLockLamp;
    locked_ = true;
    sending_ = kLockedAnswer;
    bits_left_ = kCharacterBits;
    break;
  case 0x99:
    clicks_ = false;
    break;
  case 0x9F:
    sound(milliseconds(2), click_volume_);
    break;
  case 0xA1:
    bell_volume_ = kLoudest;
    break;
  case 0xA7:
    sound(milliseconds(125), bell_volume_);
    break;
  case 0xAB:
    send(0x01);
    send(0x00);
    break;
  case 0xB9:
    control_clicks_ = false;
    break;
  case 0xBB:
    control_clicks_ = true;
    break;
  case 0xC1:
    repeat_silenced_ = true;
    break;
  case 0xCB:
    send(kTestAnswer);
    break;
  case 0xD3:
    set_defaults();
    break;
  case 0xD9:
    std::ranges::replace(modes_, Mode::kRepeat, Mode::kDown);
    repeating_ = 0;
    break;
  case 0xE1:
    repeat_on_ = false;
    break;
  case 0xE3:
    repeat_on_ = true;
    break;
  case 0xFD:
    power_on();
    break;
  default:
    send(kInputError);
    break;
  }
}

void Lk201::sync_state(emu::StateArchive& archive) {
  archive.section("lk201", 1, [&] {
    const auto sync_keys = [&](const char* name, Keys& keys) {
      std::array<std::uint8_t, 32> bytes{};
      for (std::size_t code = 0; code < keys.size(); ++code) {
        bytes[code / 8] = static_cast<std::uint8_t>(bytes[code / 8] | (keys[code] ? 1 << (code % 8) : 0));
      }
      archive.sync_array(name, std::span(bytes));
      for (std::size_t code = 0; code < keys.size(); ++code) {
        keys[code] = (bytes[code / 8] >> (code % 8) & 1) != 0;
      }
    };
    sync_keys("down", down_);
    sync_keys("seen", seen_);
    for (Mode& mode : modes_) {
      archive.sync("mode", mode);
    }
    archive.sync_array("buffers", std::span(buffers_));
    archive.sync_array("timeouts", std::span(timeouts_));
    archive.sync_array("intervals", std::span(intervals_));
    archive.sync("repeating", repeating_);
    archive.sync("repeat_bits", repeat_bits_);
    archive.sync("repeat_silenced", repeat_silenced_);
    archive.sync("repeat_on", repeat_on_);
    archive.sync("resend", resend_);
    archive.sync_array("queue", std::span(queue_));
    archive.sync("queued", queued_);
    archive.sync("sending", sending_);
    archive.sync("bits_left", bits_left_);
    archive.sync("sent", sent_);
    archive.sync("locked", locked_);
    archive.sync("lost", lost_);
    archive.sync("command", command_);
    archive.sync("first_parameter", first_parameter_);
    archive.sync("lamps", lamps_);
    archive.sync("click_volume", click_volume_);
    archive.sync("bell_volume", bell_volume_);
    archive.sync("clicks", clicks_);
    archive.sync("control_clicks", control_clicks_);
    archive.sync("sound_bits", sound_bits_);
    archive.sync("loudness", loudness_);
    archive.sync("scan_bits", scan_bits_);
    archive.sync("test_bits", test_bits_);
    archive.sync("scanned", scanned_);
  });
}

} // namespace vitrine::devices
