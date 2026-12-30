// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) Sour
// Derived from: Mesen2 @ b9fa69ddc6 Core/WS/WsEeprom.cpp
// Modifications: Copyright (C) 2026 Vitrine contributors

#include "devices/soc/aswan/aswan_eeprom.h"

#include <bit>

namespace vitrine::devices {
namespace {

constexpr std::uint16_t kErased = 0xFFFF;

} // namespace

void AswanEeprom::power_on() {
  to_write_ = was_read_ = command_ = 0;
  open_ = false;
  read_done_ = true;
  locked_ = false;
  due_ = 0;
}

void AswanEeprom::skip_boot() { open_ = locked_ = true; }

AswanEeprom::Command AswanEeprom::command(bool small) const {
  const unsigned bits = is_small(small) ? command_ : command_ >> 4;
  switch (bits >> 6) {
  case 5:
    return Command::Write;
  case 6:
    return Command::Read;
  case 7:
    return Command::Erase;
  case 4: {
    constexpr Command kOthers[] = {Command::Shut, Command::WriteAll, Command::EraseAll, Command::Open};
    return kOthers[bits >> 4 & 3];
  }
  default:
    return Command::None;
  }
}

std::size_t AswanEeprom::address(bool small) const {
  const std::size_t words = is_small(small) ? kSmall / 2 : data_.size() / 2;
  return command_ & (words - 1);
}

void AswanEeprom::put(std::size_t word, std::uint16_t value) {
  constexpr std::size_t kLocked = 0x30;
  if (!open_ || (locked_ && word >= kLocked)) {
    return;
  }
  data_[word * 2] = static_cast<std::uint8_t>(value & 0xFF);
  data_[word * 2 + 1] = static_cast<std::uint8_t>(value >> 8);
}

void AswanEeprom::put_all(std::uint16_t value) {
  for (std::size_t word = 0; word < data_.size() / 2; ++word) {
    put(word, value);
  }
}

void AswanEeprom::catch_up(std::int64_t now, bool small) {
  if (due_ == 0 || now < due_ || data_.empty()) {
    return;
  }
  due_ = 0;
  const std::size_t word = address(small);
  switch (command(small)) {
  case Command::Read:
    was_read_ = static_cast<std::uint16_t>(data_[word * 2] | data_[word * 2 + 1] << 8);
    read_done_ = true;
    break;
  case Command::Write:
    put(word, to_write_);
    break;
  case Command::WriteAll:
    put_all(to_write_);
    break;
  case Command::Erase:
    put(word, kErased);
    break;
  case Command::EraseAll:
    put_all(kErased);
    break;
  default:
    break;
  }
}

std::uint8_t AswanEeprom::read(unsigned port, std::int64_t now, bool small) {
  catch_up(now, small);
  switch (port) {
  case 0:
    return static_cast<std::uint8_t>(was_read_ & 0xFF);
  case 1:
    return static_cast<std::uint8_t>(was_read_ >> 8);
  case 2:
    return static_cast<std::uint8_t>(command_ & 0xFF);
  case 3:
    return static_cast<std::uint8_t>(command_ >> 8);
  case 4:
    return static_cast<std::uint8_t>((read_done_ ? 0x01 : 0) | (due_ == 0 ? 0x02 : 0) | (locked_ ? 0x80 : 0));
  default:
    return 0;
  }
}

void AswanEeprom::write(unsigned port, std::uint8_t value, std::int64_t now, bool small) {
  constexpr std::int64_t kTakes = 11; // not measured: a real write takes milliseconds
  constexpr unsigned kRead = 0x10, kWrite = 0x20, kOther = 0x40, kLock = 0x80;
  catch_up(now, small);
  const auto put_half = [value](std::uint16_t& to, bool high) {
    to = static_cast<std::uint16_t>(high ? (to & 0x00FF) | value << 8 : (to & 0xFF00) | value);
  };
  if (port < 2) {
    put_half(to_write_, port == 1);
    return;
  }
  if (port < 4) {
    put_half(command_, port == 3);
    return;
  }
  const unsigned wish = value & 0xF0U;
  if (port != 4 || std::popcount(wish) != 1) {
    return;
  }
  if (wish == kLock && internal_) {
    locked_ = true;
    return;
  }
  if (due_ != 0) {
    return;
  }
  const Command what = command(small);
  if (wish == kRead && what == Command::Read) {
    // A cartridge's says all the while that it is done.
    read_done_ = read_done_ && !internal_;
    due_ = now + kTakes;
  } else if (wish == kWrite && (what == Command::Write || what == Command::WriteAll)) {
    read_done_ = false;
    due_ = now + kTakes;
  } else if (wish == kOther) {
    read_done_ = false;
    if (what == Command::Erase || what == Command::EraseAll) {
      due_ = now + kTakes;
    } else if (what == Command::Open || what == Command::Shut) {
      open_ = what == Command::Open;
    }
  }
}

void AswanEeprom::sync_state(emu::StateArchive& archive) {
  archive.section("aswan_eeprom", 1, [&] {
    archive.sync("to_write", to_write_);
    archive.sync("was_read", was_read_);
    archive.sync("command", command_);
    archive.sync("open", open_);
    archive.sync("read_done", read_done_);
    archive.sync("locked", locked_);
    archive.sync("due", due_);
  });
}

} // namespace vitrine::devices
