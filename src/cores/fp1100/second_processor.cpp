// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The memory map and the ports are as MAME's driver has them (src/mame/casio/fp1100.cpp, BSD-3-Clause, Angelo Salese),
// checked against the listing of its ROMs.

#include "cores/fp1100/second_processor.h"

#include <algorithm>

namespace vitrine::cores::fp1100 {
namespace {

constexpr std::uint16_t kVideoMemory = 0x2000;
constexpr std::uint16_t kRegisters = 0xE000; // every &400
constexpr std::uint16_t kCharacters = 0xF000;
constexpr std::uint16_t kInnerRam = 0xFF80;

constexpr std::uint8_t kFloating = 0xFF;
constexpr std::uint8_t kInterruptingKey = 0x80;
constexpr std::size_t kKeyLines = 13;

// Lines that light a key's lamp instead.
constexpr int kCapsLight = 13;
constexpr int kKanaLight = 14;
constexpr int kNoLight = 15;

// The ROM's loops that wait for the tape. In two it waits for the serial port's eighth bit, in the last for the serial
// clock to fall and rise; the addresses are those at which nothing it has seen is still to be used.
constexpr std::uint16_t kFirstByteLoop = 0x0D54;
constexpr std::uint16_t kFirstByteLoopEnd = 0x0D58;
constexpr std::uint16_t kByteLoop = 0x0D89;
constexpr std::uint16_t kByteLoopEnd = 0x0D8D;
constexpr std::uint16_t kClockLoop = 0x0DD6;
constexpr std::uint16_t kClockLoopEnd = 0x0DE5;

} // namespace

void SecondProcessor::power_on() {
  ram_.fill(0);
  tape_.reset();
  received_ = 0;
  sent_ = 0;
  reset();
}

void SecondProcessor::reset() {
  cpu_.reset();
  video_.reset();
  tape_.set_control(0);
  cassette_.motor(false);
  key_select_ = 0;
  port_c_ = 0;
  lights_ = 0;
  waiting_ = false;
  serial_out_ = false;
}

void SecondProcessor::scan_keys() {
  std::uint16_t down = 0;
  for (std::size_t line = 1; line < kKeyLines; ++line) {
    if ((keyboard_.line(line) & kInterruptingKey) != 0) {
      down |= static_cast<std::uint16_t>(1u << line);
    }
  }
  if ((down & ~interrupting_) != 0) {
    cpu_.set_int0(true);
  }
  interrupting_ = down;
}

void SecondProcessor::tape_tick() {
  tape_.tick(cassette_.ear());
  cpu_.set_serial_in(tape_.data());
  cpu_.set_serial_clock(tape_.clock());
  if (tape_.saving()) {
    cassette_.output(tape_.output(serial_out_));
  }
}

bool SecondProcessor::can_hurry_tape() const {
  constexpr std::array<std::uint8_t, 5> kWaitForByte = {0x55, 0xDE, 0x80, 0x96, 0x48}; // OFFIW, CALT, SKIT
  constexpr std::array<std::uint8_t, 8> kWaitForFall = {0x55, 0xDE, 0x80, 0x96, 0x64, 0xDA, 0x04, 0xF8};
  const auto holds = [this](std::uint16_t at, std::span<const std::uint8_t> code) {
    return std::equal(code.begin(), code.end(), inner_rom_.begin() + at);
  };
  return holds(kFirstByteLoop, kWaitForByte) && holds(kByteLoop, kWaitForByte) && holds(kClockLoop, kWaitForFall);
}

void SecondProcessor::hurry_tape() {
  if (!cassette_.playing() || tape_.saving()) {
    return;
  }
  constexpr std::uint8_t kTicksToSeeChange = 4; // a round of its loop is 59 states, 2.3 ticks
  if (tape_.clock() != seen_clock_) {
    seen_clock_ = tape_.clock();
    unhurried_ = kTicksToSeeChange;
  }
  if (unhurried_ > 0) {
    --unhurried_;
  }
  const std::uint16_t pc = cpu_.pc;
  if ((pc >= kFirstByteLoop && pc <= kFirstByteLoopEnd) || (pc >= kByteLoop && pc <= kByteLoopEnd)) {
    constexpr int kMostTicks = 600;
    for (int tick = 0; tick < kMostTicks && (cpu_.requests() & Cpu::kIntS) == 0; ++tick) {
      run_tape_on();
    }
    seen_clock_ = tape_.clock();
  } else if (pc >= kClockLoop && pc <= kClockLoopEnd && unhurried_ == 0) {
    constexpr int kMostTicks = 200;
    for (int tick = 0; tick < kMostTicks && tape_.clock() == seen_clock_; ++tick) {
      run_tape_on();
    }
    if (tape_.clock() != seen_clock_) {
      seen_clock_ = tape_.clock();
      unhurried_ = kTicksToSeeChange;
    }
  }
}

std::vector<std::string> SecondProcessor::lit_keys() const {
  std::vector<std::string> lit;
  if ((lights_ & 1) != 0) {
    lit.emplace_back("Key Caps");
  }
  if ((lights_ & 2) != 0) {
    lit.emplace_back("Key Kana");
  }
  return lit;
}

std::uint8_t SecondProcessor::peek(std::uint16_t address) const {
  if (address < kInnerRomSize) {
    return inner_rom_[address];
  }
  if (address < kVideoMemory) {
    return rom_[address - kInnerRomSize];
  }
  if (address < kRegisters) {
    const auto at = static_cast<std::size_t>(address - kVideoMemory);
    return at < video_.memory_size() ? video_.memory()[at] : kFloating;
  }
  if (address >= kInnerRam) {
    return ram_[address - kInnerRam];
  }
  return address >= kCharacters ? character_rom_[address - kCharacters] : kFloating;
}

std::uint8_t SecondProcessor::read(std::uint16_t address) {
  if (address >= kVideoMemory && address < kRegisters) {
    touch_picture();
  }
  if (address < kRegisters || address >= kCharacters) {
    return peek(address);
  }
  switch (address >> 10 & 3) {
  case 0:
    return video_.read_crtc(address);
  case 1:
    return switches_;
  case 2:
    return received_;
  default:
    return kFloating;
  }
}

void SecondProcessor::write(std::uint16_t address, std::uint8_t value) {
  if (address >= kInnerRam) {
    ram_[address - kInnerRam] = value;
    return;
  }
  if (address < kVideoMemory) {
    return;
  }
  if (address < kRegisters) {
    touch_picture();
    if (const auto at = static_cast<std::size_t>(address - kVideoMemory); at < video_.memory_size()) {
      video_.memory()[at] = static_cast<std::uint8_t>(~value);
    }
    return;
  }
  switch (address >> 10 & 7) {
  case 0:
    video_.write_crtc(address, value);
    break;
  case 1: {
    key_select_ = value;
    const int line = value & kKeyLine;
    if (line == kCapsLight) {
      lights_ |= 1;
    } else if (line == kKanaLight) {
      lights_ |= 2;
    } else if (line == kNoLight) {
      lights_ = 0;
    }
    break;
  }
  case 2:
    sent_ = value;
    break;
  case 3:
    cpu_.set_int0(false);
    break;
  case 4:
    video_.set_colours(value);
    break;
  default:
    break;
  }
}

std::uint8_t SecondProcessor::read_port(Cpu::Port port) {
  if (port == Cpu::kPortB) {
    const std::size_t line = key_select_ & kKeyLine;
    if ((key_select_ & kReadKeys) == 0 || line >= kKeyLines) {
      return 0;
    }
    polled_ = true;
    return static_cast<std::uint8_t>(keyboard_.line(line));
  }
  if (port == Cpu::kPortC) {
    return static_cast<std::uint8_t>(kPrinterFine | (tape_.clock() ? kSerialClock : 0) |
                                     (tape_.data() ? kSerialData : 0));
  }
  return kFloating;
}

void SecondProcessor::write_port(Cpu::Port port, std::uint8_t value) {
  switch (port) {
  case Cpu::kPortA:
    video_.set_control(value);
    tape_.set_control(value);
    break;
  case Cpu::kPortB:
    printer_.data(value);
    break;
  case Cpu::kPortC: {
    port_c_ = value;
    cassette_.motor((value & kTapeRelay) != 0);
    const bool strobe = (value & kPrinterStrobe) == 0;
    printer_.strobe(strobe);
    cpu_.set_int1(!strobe); // the printer's /ACK, at once
    break;
  }
  }
}

void SecondProcessor::sync_state(emu::StateArchive& archive) {
  archive.section("second_processor", 1, [&] {
    archive.sync_array("ram", std::span(ram_));
    archive.sync("received", received_);
    archive.sync("sent", sent_);
    archive.sync("key_select", key_select_);
    archive.sync("port_c", port_c_);
    archive.sync("lights", lights_);
    archive.sync("interrupting", interrupting_);
    archive.sync("waiting", waiting_);
    archive.sync("serial_out", serial_out_);
    archive.sync("seen_clock", seen_clock_);
    archive.sync("unhurried", unhurried_);
    cpu_.sync_state(archive);
    tape_.sync_state(archive);
  });
}

} // namespace vitrine::cores::fp1100
