// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/ibmpc/serial_mouse.h"
#include "cores/ibmpc/time.h"
#include "devices/io/ins8250/ins8250.h"

#include <cstdint>
#include <optional>

namespace vitrine::cores::ibmpc {

// A serial port with its own crystal, and what is plugged into it: nothing, or a mouse.
class SerialPort {
public:
  explicit SerialPort(devices::Ins8250::Model model) : chip_(model) {}

  void plug_mouse(emu::ControllerDefinition& controller) { mouse_.emplace(controller); }
  void reset(std::int64_t time);
  void update(const emu::InputFrame& input);

  std::uint8_t read(int port, std::int64_t time);
  void write(int port, std::uint8_t value, std::int64_t time);
  void run_to(std::int64_t time);
  [[nodiscard]] std::int64_t next_event() const;
  // The chip's request, and whether its second output lets it out to the bus.
  [[nodiscard]] bool requests() const { return chip_.interrupt(); }
  [[nodiscard]] bool connected() const { return chip_.out2(); }

  void sync_state(emu::StateArchive& archive);

private:
  void update_lines(std::int64_t time);

  devices::Ins8250 chip_;
  std::optional<SerialMouse> mouse_;
  std::int64_t event_ = kNever;
  std::int64_t clocks_ = 0; // the chip has run to here, in its own clocks
};

} // namespace vitrine::cores::ibmpc
