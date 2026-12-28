// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Antoine Mine
// Derived from: MAME @ db241df3f0 src/mame/thomson/to_kbd.cpp
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/thomson/key_link.h"

namespace vitrine::cores::thomson {
namespace {
constexpr int kCaps = 64, kControl = 56, kShift = 72;
constexpr int kIdle = -1, kRequest = -2, kWait = -3, kSignal = 0xfff;
constexpr int kReady = 2, kFull = 1, kParity = 0x40, kOverrun = 0x20, kIrq = 0x80;
enum Command { kReset = 0xf8, kCapsOn, kCapsOff, kPadOn, kPadOff, kMouseOn, kMouseOff };
// TO9 extended ASCII pairs from to9_kbd_code, unshifted then shifted.
constexpr int kCode[80][2] = {
    {145, 150}, {'_', '6'}, {'Y', 'Y'}, {'H', 'H'}, {11, 11},   {9, 9},      {30, 12},   {'N', 'N'}, {146, 151},
    {'(', '5'}, {'T', 'T'}, {'G', 'G'}, {'=', '+'}, {8, 8},     {28, 28},    {'B', 'B'}, {147, 152}, {'\'', '4'},
    {'R', 'R'}, {'F', 'F'}, {22, 22},   {155, 155}, {29, 127},  {'V', 'V'},  {148, 153}, {'"', '3'}, {'E', 'E'},
    {'D', 'D'}, {161, 161}, {158, 158}, {154, 154}, {'C', 'C'}, {144, 149},  {128, '2'}, {'Z', 'Z'}, {'S', 'S'},
    {162, 162}, {156, 156}, {164, 164}, {'X', 'X'}, {'#', '@'}, {'*', '1'},  {'A', 'A'}, {'Q', 'Q'}, {'[', '{'},
    {159, 159}, {160, 160}, {'W', 'W'}, {2, 2},     {129, '7'}, {'U', 'U'},  {'J', 'J'}, {' ', ' '}, {163, 163},
    {165, 165}, {',', '?'}, {0, 0},     {'!', '8'}, {'I', 'I'}, {'K', 'K'},  {'$', '&'}, {10, 10},   {']', '}'},
    {';', '.'}, {0, 0},     {130, '9'}, {'O', 'O'}, {'L', 'L'}, {'-', '\\'}, {132, '%'}, {13, 13},   {':', '/'},
    {0, 0},     {131, '0'}, {'P', 'P'}, {'M', 'M'}, {')', 134}, {'^', 133},  {157, 157}, {'>', '<'}};
} // namespace

int KeyLink::contact(const Matrix& keys) {
  for (int i = 79; i >= 0; --i) {
    if (i != kShift && i != kControl && (keys[i / 8] & (1 << (i % 8))) == 0) {
      return i;
    }
  }
  return -1;
}

int KeyLink::scan(const Matrix& keys, bool serial) {
  const int key = contact(keys);
  if (key != last_) {
    last_ = key;
    held_ = 0;
  } else {
    if (key < 0 || key == kCaps) {
      return -1;
    }
    held_ += serial ? 10 : 1;
    if (held_ < 800) {
      return -1;
    }
    held_ -= 70;
  }
  if (key < 0) {
    return -1;
  }
  if (key == kCaps) {
    caps_ = !caps_;
    return serial ? -1 : key | (caps_ ? 0x80 : 0);
  }
  const bool shift = (keys[9] & 1) == 0;
  const bool control = (keys[7] & 1) == 0;
  if (!serial) {
    return key | (shift ? 0x80 : 0) | (control ? 0x100 : 0);
  }
  int code = kCode[key][shift ? 1 : 0];
  if (!pad_ && code >= 154 && code <= 165) {
    code = code == 165 ? 13 : code == 164 ? '.' : '0' + code - 154;
  }
  if (!caps_ && !shift && code >= 'A' && code <= 'Z') {
    code += 'a' - 'A';
  }
  return control ? code & ~0x40 : code;
}

void KeyLink::acknowledge(bool level) {
  if (ack_ == level) {
    return;
  }
  ack_ = level;
  if (!level) {
    // Falling ACK accepts a pending key or requests a command synchronisation train.
    duration_ = 0;
    if (bit_ == kWait) {
      bit_ = 8;
    } else {
      word_ = kSignal;
      bit_ = 12;
    }
    high_ = false;
    delay_ = 400;
  } else {
    // to8_keyboard_device::set_ack measures the command after the first 2 ms.
    if (word_ == kSignal) {
      if (duration_ >= 2600 && duration_ <= 2800) {
        last_ = -1;
        caps_ = true;
      } else if (duration_ >= 3200 && duration_ <= 3400) {
        caps_ = true;
      } else if (duration_ >= 3800 && duration_ <= 4000) {
        caps_ = false;
      }
    }
    bit_ = kIdle;
    delay_ = 1000;
  }
}

void KeyLink::tick(const Matrix& keys, devices::Mc6846& timer, bool serial) {
  if (!ack_ && duration_ < 100000) {
    ++duration_;
  }
  if (--delay_ > 0) {
    return;
  }
  if (serial) {
    // Peripheral mode inserts three odd-parity bytes after each key.
    if (packet_ == 0) {
      const int key = scan(keys, true);
      if (key >= 0 || peripheral_) {
        receive(key < 0 ? 0 : key, false);
      }
    } else if (packet_ == 1) {
      receive(mouse_x_ - previous_x_, true);
      previous_x_ = mouse_x_;
    } else if (packet_ == 2) {
      receive(mouse_y_ - previous_y_, true);
      previous_y_ = mouse_y_;
    } else {
      receive(buttons_, true);
    }
    packet_ = peripheral_ ? (packet_ + 1) & 3 : 0;
    delay_ = !peripheral_ ? 10000 : packet_ == 0 ? 9100 : 300;
    return;
  }
  if (bit_ == kWait) {
    last_ = -1;
    bit_ = kIdle;
    timer.set_cp1(true);
    delay_ = 1000;
  } else if (bit_ == kIdle) {
    if (!ack_) {
      timer.set_cp1(false);
    }
    timer.set_cp1(true);
    word_ = scan(keys, false);
    delay_ = 1000;
    if (word_ >= 0) {
      bit_ = kRequest;
      delay_ = 100;
    }
  } else if (bit_ == kRequest) {
    timer.set_cp1(false);
    bit_ = kWait;
    delay_ = 100000;
  } else if (!high_) {
    timer.set_cp1(false);
    high_ = true;
    delay_ = 100;
  } else {
    timer.set_cp1(true);
    high_ = false;
    delay_ = (word_ & (1 << bit_)) != 0 ? 56 : 38;
    if (bit_-- == 0) {
      bit_ = kRequest;
    }
  }
}

bool KeyLink::irq() const {
  return ((control_ & 0x80) != 0 && (status_ & (kFull | kOverrun)) != 0) || (control_ & 0x60) == 0x20;
}

void KeyLink::receive(int value, bool odd) {
  if ((status_ & kFull) != 0) {
    overrun_ = true;
    return;
  }
  data_ = static_cast<std::uint8_t>(value);
  status_ = kReady | kFull;
  if ((control_ & 0x18) != 0x10 && odd != ((control_ & 4) != 0)) {
    status_ |= kParity;
  }
}

std::uint8_t KeyLink::read(bool data, bool effects) {
  if (!data) {
    return static_cast<std::uint8_t>(status_ | (irq() ? kIrq : 0));
  }
  if (effects) {
    status_ = overrun_ ? kReady | kFull | kOverrun : kReady;
    overrun_ = false;
  }
  return data_;
}

void KeyLink::write(bool data, std::uint8_t value) {
  if (!data) {
    control_ = value;
    if ((value & 3) == 3) {
      control_ = 0;
      status_ = kReady;
      overrun_ = false;
    }
    return;
  }
  switch (value) {
  case kReset:
    caps_ = true;
    pad_ = false;
    peripheral_ = false;
    packet_ = 0;
    break;
  case kCapsOn:
  case kCapsOff:
    caps_ = value == kCapsOn;
    break;
  case kPadOn:
  case kPadOff:
    pad_ = value == kPadOn;
    break;
  case kMouseOn:
  case kMouseOff:
    peripheral_ = value == kMouseOn;
    packet_ = 0;
    break;
  }
}

void KeyLink::sync_state(emu::StateArchive& archive) {
  archive.sync("caps", caps_);
  archive.sync("last", last_);
  archive.sync("held", held_);
  archive.sync("delay", delay_);
  archive.sync("word", word_);
  archive.sync("bit", bit_);
  archive.sync("duration", duration_);
  archive.sync("ack", ack_);
  archive.sync("high", high_);
  archive.sync("mouse_x", mouse_x_);
  archive.sync("mouse_y", mouse_y_);
  archive.sync("previous_x", previous_x_);
  archive.sync("previous_y", previous_y_);
  archive.sync("packet", packet_);
  archive.sync("peripheral", peripheral_);
  archive.sync("pad", pad_);
  archive.sync("overrun", overrun_);
  archive.sync("control", control_);
  archive.sync("status", status_);
  archive.sync("data", data_);
}
} // namespace vitrine::cores::thomson
