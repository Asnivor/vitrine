// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/atarist/ikbd_protocol.h"
#include "devices/cpu/m6801/m6801.h"
#include "devices/io/mc6850/mc6850.h"
#include "emu/core.h"

namespace vitrine::cores::atarist {

// The keyboard's Hitachi HD6301V1 runs keyboard.u1 at 1 MHz (4 MHz crystal).
// P1 scans columns, P3/P4 drive the rows and P2 carries the 7812.5 baud link.
// Without that ROM, IkbdProtocol answers in its place.
class Ikbd final : public emu::OnScreenKeyboard {
public:
  static constexpr bool kStartBitSync = true; // the ACIA has a clock of its own
  Ikbd(emu::ControllerDefinition& controller, const emu::CoreCreateParams& params);
  void reset();
  void update(const emu::InputFrame& input);
  void advance(int cycles, int frequency, devices::Mc6850& acia);
  void sync_state(emu::StateArchive& archive);
  static std::map<std::string, std::string> bindings();
  std::vector<emu::KeyboardRow> keyboard_layout() const override;
  emu::KeyboardStyle keyboard_style() const override { return {"atarist"}; }

  std::uint8_t read(std::uint16_t address);
  void write(std::uint16_t, std::uint8_t) {}
  void interrupt_taken(std::uint16_t) {}
  void instruction_start(std::uint16_t) {}
  void io_write(std::uint16_t, std::uint8_t) {}
  std::uint8_t port_in(int port) const;
  void port_out(int port, std::uint8_t value, std::uint8_t direction);

  [[nodiscard]] bool uses_rom() const { return use_rom_; }

private:
  void advance_protocol(int cycles, int frequency, devices::Mc6850& acia);
  void poll_protocol();
  std::uint8_t direction_pins() const;

  std::array<std::uint8_t, 4096> rom_{};
  std::array<std::uint8_t, 16> matrix_{};
  std::array<std::size_t, 128> buttons_{};
  std::array<std::size_t, 10> joystick_{};
  std::size_t left_ = 0;
  std::size_t right_ = 0;
  std::size_t horizontal_ = 0;
  std::size_t vertical_ = 0;
  bool mouse_;
  int dx_ = 0;
  int dy_ = 0;
  int x_ = 0;
  int y_ = 0;
  int movement_ = 0;
  int phase_ = 0;
  int serial_ = 0;
  int shift_ = 0;
  int bits_ = 0;
  int rows_ = 0xffff;
  std::uint8_t control_ = 0xff;
  std::uint8_t directions_ = 0xff;
  std::uint8_t switches_ = 0xff;
  devices::M6801<Ikbd, true> cpu_{*this};
  bool use_rom_ = false;
  IkbdProtocol protocol_;
  int sent_ = 0;
  int sent_bits_ = 0;
};
} // namespace vitrine::cores::atarist
