// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders: Andrei I. Holub
// Derived from: MAME @ db241df3f0
//               src/mame/sinclair/byte.cpp (the ports, the ROM's corrections, the keyboard's matrix)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#include "cores/zxspectrum/machine/pevm_byte.h"

#include <algorithm>

namespace vitrine::cores::zx {
namespace {

constexpr std::size_t kBasicBytes = 0x4000;
constexpr std::size_t kPlacesBytes = 0x200; // DD66: where the ROM is corrected, for each position of the button
constexpr std::size_t kBytesBytes = 0x800;  // DD71: with what
constexpr std::size_t kPart = 0x80;         // the bytes corrected together

// The ports as the board's decoder has them: &FE; the joystick's; the synthesizer's four at &8E, &AE, &CE and &EE.
constexpr std::uint16_t kUlaMask = 0x35;
constexpr std::uint16_t kUlaPort = 0x34;
constexpr std::uint16_t kJoystickMask = 0x75;
constexpr std::uint16_t kJoystickPort = 0x15;
constexpr std::uint16_t kSynthesizerMask = 0x15;
constexpr std::uint16_t kSynthesizerPort = 0x04;
constexpr int kControl = 3;

// What the KR580VI53 does with nobody's having told it: a square wave on each output, 5602 clocks long.
constexpr int kPowerOnCount = 5602;

constexpr std::size_t kCapsRow = 0;
constexpr std::size_t kSymbolRow = 7;

constexpr PevmByte::ExtraKey kExtraKeys[] = {
    {"Key PF6", 0, 0x80},     {"Key Lat", 1, 0x20}, {"Key PF4", 1, 0x80}, {"Key Rus", 4, 0x20}, {"Key PF2", 4, 0x80},
    {"Key Rus Lat", 5, 0x20}, {"Key PF1", 5, 0x80}, {"Key PF3", 6, 0x80}, {"Key PF5", 7, 0x80},
};

} // namespace

std::span<const PevmByte::ExtraKey> PevmByte::extra_keys() { return kExtraKeys; }

// ---- the ROM ----

void PevmByte::init_rom(std::span<const std::uint8_t> image) {
  Clone48::init_rom(image.first(std::min(image.size(), kBasicBytes)));
  rom[1] = rom[0];
  if (image.size() >= kBasicBytes + kPlacesBytes + kBytesBytes) {
    const auto places = image.subspan(kBasicBytes, kPlacesBytes);
    const auto bytes = image.subspan(kBasicBytes + kPlacesBytes, kBytesBytes);
    for (std::size_t part = 0; part < kBasicBytes / kPart; ++part) {
      constexpr std::uint8_t kBasicStays = 0x10;
      const auto place = places[part | (config_.compatible ? 0U : 0x100U)];
      if ((place & kBasicStays) == 0) {
        std::ranges::copy(bytes.subspan((place & 0x0FU) * kPart, kPart),
                          rom[1].begin() + static_cast<std::ptrdiff_t>(part * kPart));
      }
    }
  }
  rebuild_memory_map();
}

std::uint8_t PevmByte::read_bus(std::uint16_t addr) {
  return addr < kBasicBytes ? rom[rom_corrected_ ? 1 : 0][addr] : Clone48::read_bus(addr);
}

void PevmByte::rebuild_memory_map() {
  Clone48::rebuild_memory_map();
  read_map_[0] = rom[rom_corrected_ ? 1 : 0].data();
}

void PevmByte::correct_rom(bool on) {
  if (on != rom_corrected_) {
    rom_corrected_ = on;
    rebuild_memory_map();
  }
}

// ---- resets ----

void PevmByte::reset_line() {
  Clone48::reset_line();
  correct_rom(false);
}

// (the synthesizer hums until BASIC silences it)
void PevmByte::hard_reset() {
  Clone48::hard_reset();
  correct_rom(false);
  synthesizer_.reset();
  synthesizer_time_ = 0;
  for (int voice = 0; voice < kVoices; ++voice) {
    synthesizer_.gate(voice, true);
    synthesizer_.write(kControl, static_cast<std::uint8_t>(voice << 6 | 0x36)); // two bytes, mode 3
    synthesizer_.write(voice, kPowerOnCount & 0xFF);
    synthesizer_.write(voice, kPowerOnCount >> 8);
  }
}

void PevmByte::soft_reset() {
  Clone48::soft_reset();
  correct_rom(false);
}

// ---- sound ----

void PevmByte::set_volumes(int ear, int tape, int ay) {
  Clone48::set_volumes(ear, tape, ay);
  for (auto& voice : voices_) {
    voice.set_volume(ear); // four equal resistors: the three voices and the speaker's bit
  }
}

// The synthesizer counts the processor's clock.
void PevmByte::run_synthesizer(std::int64_t to) {
  if (to <= synthesizer_time_) {
    return;
  }
  for (int voice = 0; voice < kVoices; ++voice) {
    auto& speaker = voices_[static_cast<std::size_t>(voice)];
    auto at = synthesizer_time_;
    while (at < to) {
      const auto quiet = std::min<std::int64_t>(to - at, synthesizer_.quiet_clocks(voice));
      synthesizer_.skip(voice, static_cast<int>(quiet));
      at += quiet;
      if (at < to) {
        synthesizer_.clock(voice);
        ++at;
        speaker.set_level(synth_, static_cast<std::uint32_t>(at), synthesizer_.output(voice));
      }
    }
  }
  synthesizer_time_ = to;
}

void PevmByte::end_model_sound() {
  const std::int64_t frame = ula_->frame_length();
  run_synthesizer(frame);
  synthesizer_time_ -= frame;
}

// ---- ports ----

void PevmByte::press_extended_key(const std::string& name) {
  const auto* key = std::ranges::find(kExtraKeys, std::string_view(name), &ExtraKey::control);
  if (key != std::end(kExtraKeys)) {
    extra_rows_[key->row] = static_cast<std::uint8_t>(extra_rows_[key->row] & ~key->mask);
  } else if (name == "Key Colon") {
    extra_rows_[kSymbolRow] = static_cast<std::uint8_t>(extra_rows_[kSymbolRow] & ~0x02); // Symbol Shift and Z
    extra_rows_[kCapsRow] = static_cast<std::uint8_t>(extra_rows_[kCapsRow] & ~0x02);
  } else {
    keyboard_.press_extended(name);
  }
}

std::uint8_t PevmByte::read_port(std::uint16_t port) {
  std::uint8_t result = 0xFF;
  if ((port & kUlaMask) == kUlaPort) {
    result = Clone48::read_port(port);
    for (std::size_t row = 0; row < extra_rows_.size(); ++row) {
      if ((port & (0x100U << row)) == 0) {
        result &= extra_rows_[row];
      }
    }
  } else if ((port & kJoystickMask) == kJoystickPort) {
    correct_rom(true);
    input_read_ = true;
    if (const auto* joystick = kempston()) {
      result = static_cast<std::uint8_t>(joystick->line());
    }
  } else if ((port & kSynthesizerMask) == kSynthesizerPort) {
    run_synthesizer(current_frame_cycle());
    result = synthesizer_.read((port >> 5) & 0x03);
  }
  return result;
}

void PevmByte::write_port(std::uint16_t port, std::uint8_t value) {
  if ((port & kSynthesizerMask) != kSynthesizerPort) {
    if ((port & kUlaMask) == kUlaPort) {
      Clone48::write_port(port, value);
    }
    return;
  }
  const auto now = current_frame_cycle();
  run_synthesizer(now);
  synthesizer_.write((port >> 5) & 0x03, value);
  for (int voice = 0; voice < kVoices; ++voice) { // a control word may move an output at once
    voices_[static_cast<std::size_t>(voice)].set_level(synth_, static_cast<std::uint32_t>(now),
                                                       synthesizer_.output(voice));
  }
}

void PevmByte::sync_model_state(emu::StateArchive& ar) {
  ar.section("pevm_byte", 1, [&] {
    synthesizer_.sync_state(ar);
    for (auto& voice : voices_) {
      voice.sync_state(ar);
    }
    ar.sync("synthesizer_time", synthesizer_time_);
    ar.sync("rom_corrected", rom_corrected_);
    ar.sync_array("extra_rows", std::span(extra_rows_));
  });
}

} // namespace vitrine::cores::zx
