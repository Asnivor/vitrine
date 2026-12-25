// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/io/i8042/at_keyboard.h"
#include "devices/rtc/mc146818/mc146818.h"
#include "emu/services.h"
#include "emu/state_archive.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine::cores::tsconf {

// "Mr Gluk's Reset Service": a clock with a battery, which the ZX Evolution's own microcontroller plays the part of. It
// has 240 registers where the MC146818 has 64, and puts the PC keyboard's codes and its own version in the last 16. Its
// ports only answer once port &EFF7 has opened them.
class GlukClock final : public emu::SaveRam {
public:
  GlukClock() { load_save_ram({}); }

  void reset() {
    open_ = false;
    extension_ = kVersion;
    clear_log();
  }
  // The same moment for every session: noon of 28 July 2024, a Sunday, the newer ROM's date.
  void set_start() { clock_.set_time(24, 7, 28, 1, 12, 0, 0); }

  void open(bool on) { open_ = on; }
  void select(std::uint8_t reg) {
    if (open_) {
      reg_ = reg;
    }
  }
  [[nodiscard]] std::uint8_t read() {
    if (!open_) {
      return 0xFF;
    }
    if (reg_ >= kExtended) {
      return read_extended();
    }
    if (reg_ == kShifts || reg_ == kOtherShifts) {
      return shifts_[reg_ - kShifts];
    }
    if (reg_ >= kUpper) {
      return upper_[reg_ - kUpper];
    }
    clock_.set_address(reg_);
    return clock_.read();
  }
  void write(std::uint8_t value) {
    if (!open_) {
      return;
    }
    if (reg_ >= kExtended) {
      extension_ = value;
    } else if (reg_ >= kUpper) {
      upper_[reg_ - kUpper] = value;
    } else if (reg_ == kControl) {
      if ((value & 1) != 0) {
        clear_log();
      }
    } else {
      clock_.set_address(reg_);
      clock_.write(value);
    }
  }

  void advance(int microseconds) { clock_.advance(microseconds); }

  // The PC keyboard's codes, and which of its shifts are down: left and right Ctrl, Alt and Shift, then F12; and the
  // Windows keys and Menu.
  void take_codes(devices::AtKeyboard& keyboard) {
    constexpr std::uint8_t kSelfTestPassed = 0xAA;
    while (keyboard.has_byte()) {
      const std::uint8_t code = keyboard.take_byte();
      if (code == kSelfTestPassed) {
        continue;
      }
      if (count_ < log_.size()) {
        log_[count_++] = code;
      } else {
        overflowed_ = true;
      }
    }
  }
  void set_shifts(std::uint8_t first, std::uint8_t second) { shifts_ = {first, second}; }

  // ---- emu::SaveRam ----
  [[nodiscard]] std::string save_ram_name() const override { return "TS-Conf-clock"; }
  [[nodiscard]] std::vector<std::uint8_t> save_ram() const override {
    const auto lower = clock_.ram();
    std::vector<std::uint8_t> out(lower.begin(), lower.end());
    out.insert(out.end(), upper_.begin(), upper_.end());
    return out;
  }
  void load_save_ram(std::span<const std::uint8_t> data) override {
    constexpr std::size_t kLower = devices::Mc146818::kRamSize;
    if (data.size() != kLower + upper_.size()) {
      data = {};
    }
    clock_.set_ram(data.first(data.empty() ? 0 : kLower));
    if (data.empty()) {
      choose_defaults();
    } else {
      std::ranges::copy(data.subspan(kLower), upper_.begin());
    }
  }

  void sync_state(emu::StateArchive& archive) {
    archive.section("gluk_clock", 1, [&] {
      clock_.sync_state(archive);
      archive.sync("register", reg_);
      archive.sync("open", open_);
      archive.sync("extension", extension_);
      archive.sync_array("upper", std::span(upper_));
      archive.sync_array("shifts", std::span(shifts_));
      archive.sync_array("log", std::span(log_));
      archive.sync("log_count", count_);
      archive.sync("log_overflowed", overflowed_);
    });
  }

private:
  // The ROM's choices for the start, as its own setup screen first has them, so that a new battery doesn't open it:
  // 3.5 MHz, the cache on, 128K at port &7FFD, and TR-DOS, or the SD card's boot.$c with Caps Shift held. Then a
  // checksum, CRC-CCITT without the first byte.
  void choose_defaults() {
    constexpr std::size_t kChoices = 0xB0 - kUpper;
    constexpr std::size_t kColours = kChoices + 0x16; // of the user's own palette: greys
    constexpr std::size_t kChecksum = kChoices + 0x36;
    constexpr std::uint8_t kSdBoot = 3;
    upper_.fill(0);
    upper_[kChoices + 3] = 1;
    upper_[kChoices + 6] = kSdBoot;
    upper_[kChoices + 8] = 1;
    upper_[kChoices + 12] = 1; // where the frame's interrupt is in its line
    for (std::size_t colour = 0; colour < 16; ++colour) {
      const std::size_t value = colour * 0x0842;
      upper_[kColours + colour * 2] = static_cast<std::uint8_t>(value);
      upper_[kColours + colour * 2 + 1] = static_cast<std::uint8_t>(value >> 8);
    }
    unsigned crc = 0xFFFF;
    for (std::size_t at = kChoices + 1; at < kChecksum; ++at) {
      crc ^= static_cast<unsigned>(upper_[at]) << 8;
      for (int bit = 0; bit < 8; ++bit) {
        crc = ((crc << 1) ^ ((crc & 0x8000) != 0 ? 0x1021u : 0u)) & 0xFFFF;
      }
    }
    upper_[kChecksum] = static_cast<std::uint8_t>(crc);
    upper_[kChecksum + 1] = static_cast<std::uint8_t>(crc >> 8);
  }

  static constexpr std::uint8_t kControl = 0x0C;
  static constexpr std::uint8_t kShifts = 0x0D;
  static constexpr std::uint8_t kOtherShifts = 0x0E;
  static constexpr std::uint8_t kUpper = 0x40;
  static constexpr std::uint8_t kExtended = 0xF0;
  // What the last 16 registers are.
  static constexpr std::uint8_t kVersion = 0;
  static constexpr std::uint8_t kKeyboardLog = 2;

  [[nodiscard]] std::uint8_t read_extended() {
    if (extension_ == kVersion) {
      static constexpr std::string_view kName = "Vitrine";
      const std::size_t at = reg_ & 15u;
      return at < kName.size() ? static_cast<std::uint8_t>(kName[at]) : std::uint8_t{0};
    }
    return extension_ == kKeyboardLog ? next_code() : std::uint8_t{0xFF};
  }
  // 0 when there is none, FF when some were lost.
  [[nodiscard]] std::uint8_t next_code() {
    if (overflowed_) {
      clear_log();
      return 0xFF;
    }
    if (count_ == 0) {
      return 0;
    }
    const std::uint8_t code = log_[0];
    for (std::size_t at = 1; at < count_; ++at) {
      log_[at - 1] = log_[at];
    }
    --count_;
    return code;
  }
  void clear_log() {
    count_ = 0;
    overflowed_ = false;
  }

  devices::Mc146818 clock_;
  std::uint8_t reg_ = 0;
  bool open_ = false;
  std::uint8_t extension_ = kVersion;
  std::array<std::uint8_t, kExtended - kUpper> upper_{};
  std::array<std::uint8_t, 2> shifts_{};
  std::array<std::uint8_t, 16> log_{};
  std::uint8_t count_ = 0;
  bool overflowed_ = false;
};

} // namespace vitrine::cores::tsconf
