// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/controller.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>

namespace vitrine::cores::pcw16 {

// The PcW16's serial mouse, with Mouse Systems' protocol: five bytes of eight bits at 1200 baud, whenever it moves or a
// button changes. The first byte has the buttons, a clear bit for each that is down; then the movement twice, the
// second time what has come since the first.
class SerialMouse {
public:
  explicit SerialMouse(emu::ControllerDefinition& controller);

  void update(const emu::InputFrame& input);
  // The next byte for the port, if there is one. The caller spaces them.
  [[nodiscard]] std::optional<std::uint8_t> take();
  void reset();
  void sync_state(emu::StateArchive& archive);

private:
  static constexpr int kPacket = 5;

  std::size_t left_;
  std::size_t middle_;
  std::size_t right_;
  std::size_t axis_x_;
  std::size_t axis_y_;
  int x_ = 0;
  int y_ = 0;
  std::uint8_t buttons_ = 0;
  std::uint8_t reported_ = 0;
  int sending_ = 0; // the next byte's place in the packet; 0 between packets
};

} // namespace vitrine::cores::pcw16
