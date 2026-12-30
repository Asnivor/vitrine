// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/rc2014/modules.h"

#include <algorithm>
#include <span>

namespace vitrine::cores::rc2014 {

namespace {

constexpr std::uint8_t kMsxData = 0x98;
constexpr std::uint8_t kMsxControl = 0x99;
constexpr std::uint8_t kColecoData = 0xBE;
constexpr std::uint8_t kColecoControl = 0xBF;
constexpr std::uint8_t kAyRc2014Data = 0xD0;
constexpr std::uint8_t kAyRc2014Register = 0xD8;
constexpr std::uint8_t kAyMsxRegister = 0xA0;
constexpr std::uint8_t kAyMsxData = 0xA1;
constexpr std::uint8_t kAyMsxRead = 0xA2;

std::uint8_t to_bcd(int value) {
  return static_cast<std::uint8_t>(((value / 10) << 4) | (value % 10));
}

int from_bcd(std::uint8_t value) {
  return (value >> 4) * 10 + (value & 0x0F);
}

} // namespace

// ---- the TMS9918A card ----

void TmsCard::power_on() {
  vdp_.power_on();
  vdp_.set_palette(devices::Tms9918::Palette::Datasheet);
}

bool TmsCard::data_port(std::uint8_t port) const {
  return port == (ports_ == Ports::kMsx ? kMsxData : kColecoData);
}

bool TmsCard::control_port(std::uint8_t port) const {
  return port == (ports_ == Ports::kMsx ? kMsxControl : kColecoControl);
}

bool TmsCard::handles(std::uint8_t port) const { return data_port(port) || control_port(port); }

std::uint8_t TmsCard::read(std::uint8_t port, std::int64_t dot) {
  if (control_port(port)) {
    return vdp_.read_status(dot);
  }
  return vdp_.read_data(dot);
}

void TmsCard::write(std::uint8_t port, std::uint8_t value, std::int64_t dot) {
  if (control_port(port)) {
    vdp_.write_control(value, dot);
  } else {
    vdp_.write_data(value, dot);
  }
}

// ---- the sound card ----

void AyCard::configure(Ports ports, int host_clock_hz, int frame_length) {
  ports_ = ports;
  psg_.init(kChipClockHz, host_clock_hz, frame_length);
  psg_.set_variant(devices::Ay3891x::Variant::YM2149);
  psg_.set_pan(devices::Ay3891x::Pan::ABC);
}

void AyCard::power_on() { psg_.reset(); }

bool AyCard::read(std::uint8_t port, std::uint8_t& value) {
  if (ports_ == Ports::kRc2014) {
    if ((port & 0xF8) == kAyRc2014Data) {
      value = static_cast<std::uint8_t>(psg_.read());
      return true;
    }
    return false;
  }
  if (port == kAyMsxData || port == kAyMsxRead) {
    value = static_cast<std::uint8_t>(psg_.read());
    return true;
  }
  return false;
}

bool AyCard::write(std::uint8_t port, std::uint8_t value, std::uint32_t host_time, devices::StereoSynth& synth) {
  if (ports_ == Ports::kRc2014) {
    if ((port & 0xF8) == kAyRc2014Register) {
      psg_.select_register(value & 0x0F);
      return true;
    }
    if ((port & 0xF8) == kAyRc2014Data) {
      psg_.update(synth, static_cast<int>(host_time));
      psg_.write(value);
      return true;
    }
    return false;
  }
  if (port == kAyMsxRegister) {
    psg_.select_register(value & 0x0F);
    return true;
  }
  if (port == kAyMsxData) {
    psg_.update(synth, static_cast<int>(host_time));
    psg_.write(value);
    return true;
  }
  return false;
}

// ---- the digital I/O module ----

void DigitalIo::sync_state(emu::StateArchive& archive) {
  archive.section("digital_io", 1, [&] {
    archive.sync("switches", switches_);
    archive.sync("leds", leds_);
  });
}

// ---- the DS1302 real-time clock ----

void Ds1302::power_on(const Calendar& start, std::int64_t now) {
  calendar_ = start;
  last_ = now;
  sub_second_ = 0;
  halted_ = false;
  write_protect_ = false;
  ram_.fill(0);
  reset_interface();
}

void Ds1302::reset_interface() {
  ce_ = false;
  sclk_ = false;
  bit_count_ = 0;
  shift_ = 0;
  command_valid_ = false;
  is_read_ = false;
  is_ram_ = false;
  burst_ = false;
  reg_ = 0;
  data_bits_ = 0;
  data_ = 0;
  io_out_ = 1;
  read_bit_ = 0;
  read_value_ = 1;
  bytes_ = 0;
}

void Ds1302::run_to(std::int64_t now) {
  const std::int64_t elapsed = now - last_;
  last_ = now;
  if (halted_ || elapsed <= 0) {
    return;
  }
  sub_second_ += elapsed;
  while (sub_second_ >= kClockHz) {
    sub_second_ -= kClockHz;
    static_cast<void>(calendar_.count_second());
  }
}

std::uint8_t Ds1302::read_byte(int reg) const {
  if (is_ram_) {
    return ram_[static_cast<std::size_t>(reg % static_cast<int>(ram_.size()))];
  }
  switch (reg & 7) {
  case 0: return static_cast<std::uint8_t>(to_bcd(calendar_.second) | (halted_ ? 0x80 : 0));
  case 1: return to_bcd(calendar_.minute);
  case 2: return to_bcd(calendar_.hour);
  case 3: return to_bcd(calendar_.day);
  case 4: return to_bcd(calendar_.month);
  case 5: return static_cast<std::uint8_t>(calendar_.weekday % 7 + 1);
  case 6: return to_bcd(calendar_.year % 100);
  default: return write_protect_ ? 0x80 : 0;
  }
}

void Ds1302::write_byte(int reg, std::uint8_t value) {
  if (is_ram_) {
    ram_[static_cast<std::size_t>(reg % static_cast<int>(ram_.size()))] = value;
    return;
  }
  switch (reg & 7) {
  case 7: write_protect_ = (value & 0x80) != 0; return;
  case 0:
    if (write_protect_) {
      return;
    }
    halted_ = (value & 0x80) != 0;
    calendar_.second = static_cast<std::uint8_t>(std::clamp(from_bcd(static_cast<std::uint8_t>(value & 0x7F)), 0, 59));
    sub_second_ = 0;
    return;
  case 1:
    if (write_protect_) {
      return;
    }
    calendar_.minute = static_cast<std::uint8_t>(std::clamp(from_bcd(static_cast<std::uint8_t>(value & 0x7F)), 0, 59));
    return;
  case 2:
    if (write_protect_) {
      return;
    }
    if ((value & 0x80) != 0) {
      // 12-hour mode: bit 5 is PM
      int hour = from_bcd(static_cast<std::uint8_t>(value & 0x1F)) % 12;
      if ((value & 0x20) != 0) {
        hour += 12;
      }
      calendar_.hour = static_cast<std::uint8_t>(std::clamp(hour, 0, 23));
    } else {
      calendar_.hour = static_cast<std::uint8_t>(std::clamp(from_bcd(static_cast<std::uint8_t>(value & 0x3F)), 0, 23));
    }
    return;
  case 3:
    if (!write_protect_) {
      calendar_.day = static_cast<std::uint8_t>(std::clamp(from_bcd(static_cast<std::uint8_t>(value & 0x3F)), 1, 31));
    }
    return;
  case 4:
    if (!write_protect_) {
      calendar_.month = static_cast<std::uint8_t>(std::clamp(from_bcd(static_cast<std::uint8_t>(value & 0x1F)), 1, 12));
    }
    return;
  case 5:
    if (!write_protect_) {
      const std::uint8_t day = static_cast<std::uint8_t>(value & 0x07);
      calendar_.weekday = day == 0 ? 0 : static_cast<std::uint8_t>(day - 1);
    }
    return;
  case 6:
    if (!write_protect_) {
      calendar_.year = static_cast<std::uint16_t>(2000 + from_bcd(static_cast<std::uint8_t>(value & 0xFF)));
    }
    return;
  default: return; // trickle charge, which nothing here uses
  }
}

void Ds1302::write_control(std::uint8_t value) {
  const bool ce = (value & 0x10) != 0;
  const bool sclk = (value & 0x40) != 0;
  const bool driving = (value & 0x20) == 0;
  const bool in_bit = driving ? (value & 0x80) != 0 : true;
  if (!ce) {
    if (ce_) {
      reset_interface();
    }
    return;
  }
  if (!ce_) {
    reset_interface();
    ce_ = true;
  }
  const bool rising = sclk && !sclk_;
  const bool falling = !sclk && sclk_;
  sclk_ = sclk;
  if (rising) {
    if (bit_count_ < 8) {
      if (in_bit) {
        shift_ = static_cast<std::uint8_t>(shift_ | (1u << bit_count_));
      }
      ++bit_count_;
      if (bit_count_ == 8) {
        const std::uint8_t command = shift_;
        shift_ = 0;
        command_valid_ = (command & 0x01) != 0;
        is_ram_ = (command & 0x40) != 0;
        is_read_ = (command & 0x80) != 0;
        const int address = (command >> 1) & 0x1F;
        if (is_ram_) {
          burst_ = address == 31;
          reg_ = burst_ ? 0 : address;
          command_valid_ = command_valid_ && (burst_ || address < 31);
        } else {
          burst_ = address == 31;
          reg_ = burst_ ? 0 : (address & 7);
          command_valid_ = command_valid_ && (burst_ || address <= 8);
        }
        data_bits_ = 0;
        data_ = 0;
      }
    } else if (command_valid_ && !is_read_) {
      if (in_bit) {
        data_ = static_cast<std::uint8_t>(data_ | (1u << data_bits_));
      }
      ++data_bits_;
      if (data_bits_ == 8) {
        write_byte(reg_, data_);
        data_bits_ = 0;
        data_ = 0;
        ++bytes_;
        if (burst_ || is_ram_) {
          if (is_ram_ && !burst_) {
            command_valid_ = false; // a single RAM byte
          } else if (is_ram_) {
            reg_ = (reg_ + 1) % 31;
          } else {
            reg_ = (reg_ + 1) & 7;
          }
        } else {
          command_valid_ = false; // a single byte, and the rest is ignored until CE falls
        }
      }
    }
  }
  if (falling && command_valid_ && is_read_ && bit_count_ == 8) {
    if (read_bit_ == 0) {
      if (bytes_ == 0) {
        read_value_ = read_byte(reg_);
      } else if (burst_) {
        reg_ = is_ram_ ? (reg_ + 1) % 31 : (reg_ + 1) & 7;
        read_value_ = read_byte(reg_);
      }
    }
    io_out_ = ((read_value_ >> read_bit_) & 1) != 0 ? 1 : 0;
    ++read_bit_;
    if (read_bit_ == 8) {
      read_bit_ = 0;
      ++bytes_;
    }
  }
}

void Ds1302::sync_state(emu::StateArchive& archive) {
  archive.section("ds1302", 1, [&] {
    calendar_.sync_state(archive);
    archive.sync("last", last_);
    archive.sync("sub_second", sub_second_);
    archive.sync("halted", halted_);
    archive.sync("write_protect", write_protect_);
    archive.sync_array("ram", std::span(ram_));
    archive.sync("ce", ce_);
    archive.sync("sclk", sclk_);
    archive.sync("bit_count", bit_count_);
    archive.sync("shift", shift_);
    archive.sync("command_valid", command_valid_);
    archive.sync("is_read", is_read_);
    archive.sync("is_ram", is_ram_);
    archive.sync("burst", burst_);
    archive.sync("reg", reg_);
    archive.sync("data_bits", data_bits_);
    archive.sync("data", data_);
    archive.sync("io_out", io_out_);
    archive.sync("read_bit", read_bit_);
    archive.sync("read_value", read_value_);
    archive.sync("bytes", bytes_);
  });
}

} // namespace vitrine::cores::rc2014
