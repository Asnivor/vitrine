// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright (c) R. Belmont
// Derived from: MAME @ db241df3f0 src/mame/apple/macrtc.cpp, macrtc.h
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "devices/io/apple_rtc/apple_rtc.h"

namespace vitrine::devices {

namespace {

constexpr std::uint8_t kRead = 0x80;
// The register numbers of a command's bits 2-6.
constexpr unsigned kTestRegister = 12;
constexpr unsigned kWriteProtectRegister = 13;

constexpr unsigned register_of(std::uint8_t command) { return (command >> 2) & 0x1F; }
constexpr bool is_extended(std::uint8_t command) { return (command & 0x78) == 0x38; }

} // namespace

void AppleRtc::set_enabled(bool enabled) {
  if (enabled != enabled_) {
    enabled_ = enabled;
    expect_ = Expect::Command;
    output_ = 0;
  }
}

std::uint8_t AppleRtc::read_register() const {
  const unsigned number = register_of(command_);
  if (number < 8) { // bit 2 of the number is ignored
    return static_cast<std::uint8_t>(seconds_ >> ((number & 3) * 8));
  }
  if (number < 12 || number >= 16) { // the 20 bytes the first Macintoshes had: $08-$0B and $10-$1F of the RAM
    return ram_[number];
  }
  return 0;
}

void AppleRtc::write_register(std::uint8_t value) {
  const unsigned number = register_of(command_);
  if (write_protected_ && number != kWriteProtectRegister) {
    return;
  }
  if (number < 8) {
    const unsigned shift = (number & 3) * 8;
    seconds_ = (seconds_ & ~(0xFFu << shift)) | (static_cast<std::uint32_t>(value) << shift);
  } else if (number == kWriteProtectRegister) {
    write_protected_ = (value & 0x80) != 0;
  } else if (number != kTestRegister && (number < 12 || number >= 16)) {
    ram_[number] = value;
  }
}

void AppleRtc::command(std::uint8_t value) {
  command_ = value;
  if (is_extended(value)) {
    expect_ = Expect::ExtendedAddress;
  } else if ((value & kRead) != 0) {
    output_ = read_register();
  } else {
    expect_ = Expect::RegisterData;
  }
}

void AppleRtc::write_byte(std::uint8_t value) {
  if (!enabled_) {
    return;
  }
  switch (expect_) {
  case Expect::Command:
    command(value);
    break;
  case Expect::ExtendedAddress:
    address_ = static_cast<std::uint8_t>(((command_ & 7) << 5) | ((value & 0x7C) >> 2));
    if ((command_ & kRead) != 0) {
      output_ = ram_[address_];
      expect_ = Expect::Command;
    } else {
      expect_ = Expect::ExtendedData;
    }
    break;
  case Expect::RegisterData:
    write_register(value);
    expect_ = Expect::Command;
    break;
  case Expect::ExtendedData:
    if (!write_protected_) {
      ram_[address_] = value;
    }
    expect_ = Expect::Command;
    break;
  }
}

std::uint8_t AppleRtc::read_byte() { return enabled_ ? output_ : 0xFF; }

void AppleRtc::sync_state(emu::StateArchive& archive) {
  archive.section("AppleRtc", 1, [&] {
    archive.sync_array("Ram", std::span(ram_));
    archive.sync("Seconds", seconds_);
    archive.sync("Expect", expect_);
    archive.sync("Command", command_);
    archive.sync("Address", address_);
    archive.sync("Output", output_);
    archive.sync("Enabled", enabled_);
    archive.sync("WriteProtected", write_protected_);
  });
}

} // namespace vitrine::devices
