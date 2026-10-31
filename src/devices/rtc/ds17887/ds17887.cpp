// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/rtc/ds17887/ds17887.h"

namespace vitrine::devices {

Ds17887::Ds17887() {
  rtc_.set_address(kRegA);
  rtc_.write(reg_a_);  // the oscillator on, bank 0
  set_time(0x19, 90, 1, 1, 2, 0, 0, 0);  // 1990-01-01, a Monday (day 2, Sunday being 1)
}

void Ds17887::set_time(int century, int year, int month, int day_of_month, int day_of_week, int hours, int minutes,
                       int seconds) {
  century_ = static_cast<std::uint8_t>(century);
  rtc_.set_time(year, month, day_of_month, day_of_week, hours, minutes, seconds);
}

// Dallas's CRC over the model byte and the serial number: x^8 + x^5 + x^4 + 1, the bits taken low first
std::uint8_t Ds17887::crc() const {
  std::uint8_t c = 0;
  const auto add = [&](std::uint8_t byte) {
    for (int i = 0; i < 8; ++i) {
      const bool mix = ((c ^ byte) & 1) != 0;
      c = static_cast<std::uint8_t>(c >> 1);
      if (mix) {
        c ^= 0x8C;
      }
      byte = static_cast<std::uint8_t>(byte >> 1);
    }
  };
  add(kModel);
  for (const auto b : serial_) {
    add(b);
  }
  return c;
}

// The extended RAM's data register: the byte at the address registers, which count on after each access in burst
// mode (control A's BME). Beyond the RAM, reads give &FF and writes are lost.
std::uint8_t Ds17887::ram_data(bool write, std::uint8_t value) {
  std::uint8_t v = 0xFF;
  if (ram_addr_ < kExtendedRamSize) {
    if (write) {
      ram_[ram_addr_] = value;
    }
    v = ram_[ram_addr_];
  }
  if ((control_a_ & 0x20) != 0) {
    ram_addr_ = static_cast<std::uint16_t>(ram_addr_ + 1);
  }
  return v;
}

std::uint8_t Ds17887::read() {
  if (addr_ < kBankBase) {
    // the clock, its control registers and the 50 bytes both banks share
    rtc_.set_address(addr_);
    return rtc_.read();
  }
  if (!bank1()) {
    return bank0_upper_[addr_ - kBankBase];
  }
  switch (addr_) {
  case kModelReg: return kModel;
  case kCrc: return crc();
  case kCentury: return century_;
  case kDateAlarm: return date_alarm_;
  case kControlA: return control_a_;
  case kControlB: return control_b_;
  case kRamAddrLo: return static_cast<std::uint8_t>(ram_addr_ & 0xFF);
  case kRamAddrHi: return static_cast<std::uint8_t>(ram_addr_ >> 8);
  case kRamData: return ram_data(false, 0);
  default:
    if (addr_ >= kSerial && addr_ < kSerial + 6) {
      return serial_[addr_ - kSerial];
    }
    return 0xFF;
  }
}

void Ds17887::write(std::uint8_t value) {
  if (addr_ < kBankBase) {
    if (addr_ == kRegA) {
      reg_a_ = value;
    }
    rtc_.set_address(addr_);
    rtc_.write(value);
    return;
  }
  if (!bank1()) {
    bank0_upper_[addr_ - kBankBase] = value;
    return;
  }
  switch (addr_) {
  case kCentury: century_ = value; break;
  case kDateAlarm: date_alarm_ = value; break;
  case kControlA: control_a_ = value; break;
  case kControlB: control_b_ = value; break;
  case kRamAddrLo: ram_addr_ = static_cast<std::uint16_t>((ram_addr_ & 0xFF00) | value); break;
  case kRamAddrHi: ram_addr_ = static_cast<std::uint16_t>((ram_addr_ & 0x00FF) | value << 8); break;
  case kRamData: ram_data(true, value); break;
  default: break;  // the model, serial number and CRC are in ROM
  }
}

void Ds17887::sync_state(emu::StateArchive& ar) {
  ar.section("DS17887", 1, [&] {
    rtc_.sync_state(ar);
    ar.sync("addr", addr_);
    ar.sync("reg_a", reg_a_);
    ar.sync_array("bank0_upper", std::span(bank0_upper_));
    ar.sync("century", century_);
    ar.sync("date_alarm", date_alarm_);
    ar.sync("control_a", control_a_);
    ar.sync("control_b", control_b_);
    ar.sync("ram_addr", ram_addr_);
    ar.sync_array("ram", std::span(ram_));
  });
}

} // namespace vitrine::devices
