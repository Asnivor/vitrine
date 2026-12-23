// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/atarist/ports.h"

#include <format>

namespace vitrine::cores::atarist {

bool MidiPort::advance(int cycles, std::int64_t now, int frequency, devices::Mc6850& acia) {
  left_ = left_ > cycles ? left_ - cycles : 0;
  if (left_ != 0 || !acia.transmit_ready()) {
    return false;
  }
  constexpr std::array<int, 4> kDivide{1, 16, 64, 16};
  constexpr int kClock = 500000; // the ACIA's; 31,250 bits a second at a sixteenth
  constexpr int kBits = 10;      // with a start and a stop bit
  left_ = std::int64_t{frequency} * kBits * kDivide[acia.control() & 3] / kClock;
  const auto byte = acia.transmit();
  if (sent_.size() < kRoom) {
    sent_.push_back({static_cast<std::uint64_t>(now) * 1'000'000 / static_cast<std::uint64_t>(frequency), byte});
  }
  return true;
}

ParallelPort::ParallelPort(emu::ControllerDefinition& controller, const std::string& device)
    : device_(device == "printer"     ? Device::Printer
              : device == "joysticks" ? Device::Joysticks
                                      : Device::None) {
  if (device_ == Device::Joysticks) {
    for (std::size_t stick = 0; stick < 2; ++stick) {
      std::size_t index = 0;
      for (const auto* name : {"Up", "Down", "Left", "Right", "Fire"}) {
        buttons_[stick][index++] = controller.add_button(std::format("P{} {}", stick + 3, name), "Joystick");
      }
    }
  }
  if (device_ == Device::Printer) {
    printed_.reserve(kRoom);
  }
}

void ParallelPort::begin_frame(const emu::InputFrame& input) {
  printed_.clear();
  if (device_ != Device::Joysticks) {
    return;
  }
  for (std::size_t stick = 0; stick < 2; ++stick) {
    constexpr std::array<std::uint8_t, 5> kBits{1, 2, 4, 8, 0x80};
    sticks_[stick] = 0;
    for (std::size_t i = 0; i < kBits.size(); ++i) {
      sticks_[stick] |= input.pressed(buttons_[stick][i]) ? kBits[i] : 0;
    }
  }
}

void ParallelPort::port_a_written(std::uint8_t value, std::uint8_t data) {
  const bool strobe = (value & 0x20) == 0;
  if (strobe && !strobe_ && device_ == Device::Printer && printed_.size() < kRoom) {
    printed_.push_back(data);
  }
  strobe_ = strobe;
}

std::uint8_t ParallelPort::port_b() const {
  return static_cast<std::uint8_t>(~((sticks_[0] & 15) << 4 | (sticks_[1] & 15)));
}

bool ParallelPort::busy() const { return device_ != Device::Printer && !joystick_fire(0); }

} // namespace vitrine::cores::atarist
