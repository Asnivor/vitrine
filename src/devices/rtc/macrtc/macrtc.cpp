// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright (C) R. Belmont
// Derived from: MAME @ db241df3f0 src/mame/apple/macrtc.cpp, BSD-3-Clause
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#include "devices/rtc/macrtc/macrtc.h"

#include <chrono>
#include <optional>

namespace vitrine::devices {
namespace {
constexpr std::uint8_t kRead = 0x80;
constexpr int kBits = 8;
// The register field of a command (bits 6-2).
constexpr int kSecondsLast = 7;       // 0-3, and 4-7 again
constexpr int kLowParameters = 8;     // 8-11
constexpr int kTest = 12;
constexpr int kWriteProtect = 13;
constexpr int kHighParameters = 16;   // 16-31

std::optional<std::uint32_t> seconds_since_1904(std::string_view text) {
  constexpr std::string_view kShape = "0000-00-00 00:00:00";
  if (text.size() != kShape.size()) {
    return std::nullopt;
  }
  for (std::size_t i = 0; i < text.size(); ++i) {
    const bool digit = text[i] >= '0' && text[i] <= '9';
    if (kShape[i] == '0' ? !digit : text[i] != kShape[i]) {
      return std::nullopt;
    }
  }
  const auto two = [&](std::size_t at) { return 10 * (text[at] - '0') + (text[at + 1] - '0'); };
  const int year = two(0) * 100 + two(2);
  const std::chrono::year_month_day date{std::chrono::year{year}, std::chrono::month{static_cast<unsigned>(two(5))},
                                         std::chrono::day{static_cast<unsigned>(two(8))}};
  constexpr int kFirstYear = 1904;
  constexpr int kLastYear = 2039;  // the counter runs out in February 2040
  if (!date.ok() || year < kFirstYear || year > kLastYear || two(11) > 23 || two(14) > 59 || two(17) > 59) {
    return std::nullopt;
  }
  const std::chrono::sys_days epoch{std::chrono::January / 1 / std::chrono::year{kFirstYear}};
  const auto days = (std::chrono::sys_days{date} - epoch).count();
  return static_cast<std::uint32_t>(((days * 24 + two(11)) * 60 + two(14)) * 60 + two(17));
}
} // namespace

bool MacRtc::valid_date(std::string_view date_time) { return seconds_since_1904(date_time).has_value(); }

bool MacRtc::start(std::string_view date_time) {
  const auto seconds = seconds_since_1904(date_time);
  if (seconds) {
    seconds_ = *seconds;
  }
  return seconds.has_value();
}

std::span<std::uint8_t> MacRtc::parameter_ram() {
  return std::span(ram_).first(model_ == Model::k3430040 ? kSmallBytes : kLargeBytes);
}
std::span<const std::uint8_t> MacRtc::parameter_ram() const {
  return std::span(ram_).first(model_ == Model::k3430040 ? kSmallBytes : kLargeBytes);
}

void MacRtc::end_transfer() {
  phase_ = Phase::kCommand;
  sending_ = false;
  data_out_ = false;
  shifter_ = 0;
  bits_ = 0;
}

void MacRtc::set_lines(bool enable_high, bool clock_high, bool data_high) {
  if (enable_high != enable_high_) {
    enable_high_ = enable_high;
    end_transfer();
  }
  const bool falling = clock_high_ && !clock_high;
  clock_high_ = clock_high;
  if (falling && !enable_high_) {
    shift(data_high);
  }
}

void MacRtc::shift(bool data) {
  if (sending_) {
    if (bits_ > 0) {
      --bits_;
      data_out_ = ((shifter_ >> bits_) & 1) != 0;
    }
    return;
  }
  shifter_ = static_cast<std::uint8_t>((shifter_ << 1) | (data ? 1 : 0));
  ++bits_;
  if (bits_ == kBits) {
    byte_received(shifter_);
  }
}

void MacRtc::expect(Phase phase) {
  phase_ = phase;
  shifter_ = 0;
  bits_ = 0;
}

void MacRtc::send(std::uint8_t value) {
  phase_ = Phase::kCommand;
  sending_ = true;
  shifter_ = value;
  bits_ = kBits;
}

void MacRtc::byte_received(std::uint8_t value) {
  switch (phase_) {
  case Phase::kCommand:
    command_ = value;
    if (model_ == Model::k3430042 && (value & 0x78) == 0x38) {
      expect(Phase::kExtendedAddress);
    } else if ((value & kRead) != 0) {
      send(read_register((value >> 2) & 0x1f));
    } else {
      expect(Phase::kData);
    }
    break;
  case Phase::kData:
    write_register((command_ >> 2) & 0x1f, value);
    expect(Phase::kCommand);
    break;
  case Phase::kExtendedAddress:
    // the sector in the command's low three bits, the byte in bits 6-2 of this one
    extended_address_ = static_cast<std::uint8_t>(((command_ & 7) << 5) | ((value & 0x7c) >> 2));
    if ((command_ & kRead) != 0) {
      send(ram_[extended_address_]);
    } else {
      expect(Phase::kExtendedData);
    }
    break;
  case Phase::kExtendedData:
    if (!write_protected_) {
      ram_[extended_address_] = value;
    }
    expect(Phase::kCommand);
    break;
  }
}

// Where a register's byte is in the parameter RAM, or -1. The sixteen are bytes 0-15 of the small chip, with the four
// after them; the large chip has them in its own map at 16-31 and 8-11.
int MacRtc::parameter_address(int reg) const {
  if (reg >= kHighParameters) {
    return model_ == Model::k3430040 ? reg - kHighParameters : reg;
  }
  if (reg >= kLowParameters && reg < kTest) {
    return model_ == Model::k3430040 ? reg - kLowParameters + 16 : reg;
  }
  return -1;
}

std::uint8_t MacRtc::read_register(int reg) const {
  if (reg <= kSecondsLast) {
    return static_cast<std::uint8_t>(seconds_ >> ((reg & 3) * 8));
  }
  const int address = parameter_address(reg);
  return address >= 0 ? ram_[static_cast<std::size_t>(address)] : std::uint8_t{0};
}

void MacRtc::write_register(int reg, std::uint8_t value) {
  if (reg == kWriteProtect) {
    write_protected_ = (value & 0x80) != 0;
    return;
  }
  if (write_protected_) {
    return;
  }
  if (reg <= kSecondsLast) {
    const int shift = (reg & 3) * 8;
    seconds_ = (seconds_ & ~(0xffu << shift)) | (static_cast<std::uint32_t>(value) << shift);
    return;
  }
  // (the test register, which makes the chip count its crystal instead of seconds, does nothing here)
  if (const int address = parameter_address(reg); address >= 0) {
    ram_[static_cast<std::size_t>(address)] = value;
  }
}

void MacRtc::sync_state(emu::StateArchive& archive) {
  archive.section("MacRtc", 1, [&] {
    archive.sync("Seconds", seconds_);
    archive.sync_array("ParameterRam", std::span(ram_));
    archive.sync("Enable", enable_high_);
    archive.sync("Clock", clock_high_);
    archive.sync("WriteProtected", write_protected_);
    archive.sync("Sending", sending_);
    archive.sync("DataOut", data_out_);
    archive.sync("Phase", phase_);
    archive.sync("Command", command_);
    archive.sync("ExtendedAddress", extended_address_);
    archive.sync("Shifter", shifter_);
    archive.sync("Bits", bits_);
  });
}

} // namespace vitrine::devices
