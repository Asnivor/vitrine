// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The memory map, the ports, the keyboard's flags and the lengths of the click and the bell are described by MAME's
// terminal logic board (src/devices/bus/heathzenith/h19/tlbbase.cpp, BSD-3-Clause, Mark Garlanger). The places of the
// keys were read off the keyboard ROM itself.

#include "devices/terminal/h19/h19.h"

#include <algorithm>
#include <stdexcept>

namespace vitrine::devices {
namespace {

constexpr int kRepeatClocks = H19Terminal::kClockHz / 40;
constexpr int kClickClocks = H19Terminal::kClockHz / 1000 * 6;
constexpr int kBellClocks = H19Terminal::kClockHz / 1000 * 200;

std::vector<std::uint8_t> rom_of(std::span<const std::uint8_t> data, std::size_t size) {
  if (data.size() != size) {
    throw std::invalid_argument("An H19's ROM of the wrong size");
  }
  return {data.begin(), data.end()};
}

} // namespace

void H19Terminal::set_roms(std::span<const std::uint8_t> program, std::span<const std::uint8_t> font,
                           std::span<const std::uint8_t> keys) {
  program_ = rom_of(program, kProgramSize);
  font_ = rom_of(font, kFontSize);
  key_rom_ = rom_of(keys, kKeyRomSize);
}

void H19Terminal::power_on() {
  scratch_.fill(0);
  display_.fill(0);
  crtc_.hard_reset();
  std::ranges::fill(drawn_, std::uint8_t{0});
  std::ranges::fill(shown_, std::uint8_t{0});
  reset();
}

void H19Terminal::reset() {
  cpu_.Reset();
  cpu_.FlagI = false;
  crtc_.reset();
  uart_.reset();
  key_waiting_ = false;
  key_down_ = false;
  picture_interrupt_ = false;
  tone_end_ = 0;
  schedule_uart();
}

void H19Terminal::run_to(std::int64_t clock) {
  while (clock_ < clock) {
    cpu_.ExecuteOne();
    clock_ += kCpuClocks;
    while (next_character_ <= clock_) {
      draw_character();
      crtc_.clock();
      next_character_ += kCharacterClocks;
    }
    if (next_uart_ <= clock_) {
      run_uart();
    }
    if (key_down_ && lines_.repeat && next_repeat_ <= clock_) {
      next_repeat_ = clock_ + kRepeatClocks;
      send_key();
    }
    update_interrupt();
  }
}

// ---- the keyboard ----

void H19Terminal::press(Key key) {
  key_ = key;
  key_down_ = true;
  next_repeat_ = clock_ + kRepeatClocks;
  send_key();
}

void H19Terminal::send_key() {
  constexpr int kShifted = 0x100;
  constexpr int kControlled = 0x080;
  const int address = key_ | (lines_.control ? kControlled : 0) | (lines_.shift ? kShifted : 0);
  key_code_ = key_rom_[static_cast<std::size_t>(address)];
  key_waiting_ = true;
}

// All but SHIFT are low for a key that is down, and so is bit 7 while a character waits.
std::uint8_t H19Terminal::key_flags() const {
  const auto up = [](bool down, int bit) { return down ? 0 : bit; };
  return static_cast<std::uint8_t>((lines_.shift ? 0x01 : 0) | up(lines_.caps_lock, 0x02) | up(lines_.break_key, 0x04) |
                                   up(lines_.off_line, 0x08) | up(lines_.control, 0x10) | up(lines_.shift, 0x20) |
                                   up(lines_.repeat, 0x40) | up(key_waiting_, 0x80));
}

// ---- the serial line ----

void H19Terminal::run_uart() {
  const std::int64_t now = clock_ / kUartClocks;
  if (now > uart_clock_) {
    uart_.clock(now - uart_clock_);
    uart_clock_ = now;
  }
  schedule_uart();
}

void H19Terminal::schedule_uart() {
  next_uart_ = (uart_clock_ + std::max<std::int64_t>(1, uart_.next_event())) * kUartClocks;
}

void H19Terminal::receive(std::uint8_t value) {
  run_uart();
  uart_.receive(value);
  schedule_uart();
}

void H19Terminal::set_modem_lines(const ModemLines& lines) {
  Ins8250::ModemInputs inputs;
  inputs.clear_to_send = lines.clear_to_send;
  inputs.data_set_ready = lines.data_set_ready;
  inputs.carrier_detect = lines.carrier_detect;
  uart_.set_modem_inputs(inputs);
}

// ---- memory and ports ----

std::uint8_t H19Terminal::read_memory(std::uint16_t address) const {
  switch (address >> 14) {
  case 0:
    return program_[address % kProgramSize];
  case 1:
    return scratch_[address % scratch_.size()];
  case 3:
    return display_[address % display_.size()];
  default:
    return 0xFF;
  }
}

void H19Terminal::write_memory(std::uint16_t address, std::uint8_t value) {
  switch (address >> 14) {
  case 1:
    scratch_[address % scratch_.size()] = value;
    break;
  case 3:
    display_[address % display_.size()] = value;
    break;
  default:
    break;
  }
}

// The top three bits of a port's address choose the part.
std::uint8_t H19Terminal::read_port(std::uint8_t port) {
  constexpr int kPictureInterrupt = 0x04;
  switch (port >> 5) {
  case 0:
    return s401_;
  case 1:
    return s402_;
  case 2: {
    run_uart();
    const std::uint8_t value = uart_.read(port & 7);
    schedule_uart();
    return value;
  }
  case 3:
    picture_interrupt_ = (port & kPictureInterrupt) != 0;
    return (port & 1) != 0 ? static_cast<std::uint8_t>(crtc_.read_data()) : std::uint8_t{0xFF};
  case 4:
    key_waiting_ = false;
    return key_code_;
  case 5:
    return key_flags();
  default:
    return 0xFF;
  }
}

void H19Terminal::write_port(std::uint8_t port, std::uint8_t value) {
  constexpr int kPictureInterrupt = 0x04;
  switch (port >> 5) {
  case 2:
    run_uart();
    uart_.write(port & 7, value);
    schedule_uart();
    break;
  case 3:
    picture_interrupt_ = (port & kPictureInterrupt) != 0; // the address line itself lets the NMI through
    if ((port & 1) != 0) {
      crtc_.write_data(value);
    } else {
      crtc_.write_index(value);
    }
    break;
  case 6:
    tone_end_ = std::max(tone_end_, clock_ + kClickClocks);
    break;
  case 7:
    tone_end_ = std::max(tone_end_, clock_ + kBellClocks);
    break;
  default:
    break;
  }
}

// ---- the picture ----

void H19Terminal::draw_character() {
  if (!crtc_.disptmg() || line_ >= kHeight || column_ >= kColumns) {
    return;
  }
  constexpr std::uint8_t kReverse = 0x80;
  const std::uint8_t character = display_[static_cast<std::size_t>(crtc_.vma()) % display_.size()];
  const std::size_t shape =
      static_cast<std::size_t>(character & 0x7F) * 16 + static_cast<std::size_t>(crtc_.ra() & 0x0F);
  const bool reversed = ((character & kReverse) != 0) != crtc_.cudisp();
  const auto dots = static_cast<std::uint8_t>(font_[shape] ^ (reversed ? 0xFF : 0));
  std::uint8_t* out =
      drawn_.data() + static_cast<std::ptrdiff_t>(line_) * kWidth + static_cast<std::ptrdiff_t>(column_) * 8;
  for (int dot = 0; dot < 8; ++dot) {
    out[dot] = (dots >> (7 - dot)) & 1;
  }
  ++column_;
}

void H19Terminal::end_line() {
  if (column_ != 0) {
    ++line_;
  }
  column_ = 0;
}

void H19Terminal::end_picture() {
  if (line_ < kHeight) { // the 25th line is off
    std::fill(drawn_.begin() + static_cast<std::ptrdiff_t>(line_) * kWidth, drawn_.end(), std::uint8_t{0});
  }
  std::ranges::copy(drawn_, shown_.begin());
  line_ = 0;
  if (picture_interrupt_) {
    cpu_.SetNonMaskableInterrupt(true);
  }
}

void H19Terminal::sync_state(emu::StateArchive& archive) {
  archive.section("h19", 1, [&] {
    archive.sync_array("scratch", std::span(scratch_));
    archive.sync_array("display", std::span(display_));
    archive.sync("shift", lines_.shift);
    archive.sync("control", lines_.control);
    archive.sync("caps_lock", lines_.caps_lock);
    archive.sync("break_key", lines_.break_key);
    archive.sync("off_line", lines_.off_line);
    archive.sync("repeat", lines_.repeat);
    archive.sync("key", key_);
    archive.sync("key_down", key_down_);
    archive.sync("key_code", key_code_);
    archive.sync("key_waiting", key_waiting_);
    archive.sync("next_repeat", next_repeat_);
    archive.sync("picture_interrupt", picture_interrupt_);
    archive.sync("tone_end", tone_end_);
    archive.sync("clock", clock_);
    archive.sync("next_character", next_character_);
    archive.sync("uart_clock", uart_clock_);
    archive.sync("next_uart", next_uart_);
    archive.sync("line", line_);
    archive.sync("column", column_);
    archive.sync_array("drawn", std::span(drawn_));
    archive.sync_array("shown", std::span(shown_));
    cpu_.sync_state(archive);
    crtc_.sync_state(archive);
    uart_.sync_state(archive);
  });
}

} // namespace vitrine::devices
