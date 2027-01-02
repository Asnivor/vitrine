// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 1995-2026 Bradford W. Mott, Stephen Anthony and the Stella Team (GPL-2.0-or-later)
// Derived from: Stella @ c0541eba79 src/emucore/{Joystick,Paddles,Keyboard,Driving,Genesis,BoosterGrip,PointingDevice,
// MindLink,QuadTari,SaveKey}.cxx and {TrakBall,AtariMouse,AmigaMouse}.hxx (what each does to its pins) Modifications:
// Copyright (C) 2026 Vitrine contributors.

#pragma once

#include "cores/atari2600/recognise.h"
#include "cores/shared/matrix_keyboard.h"
#include "devices/nvram/i2c_eeprom/i2c_eeprom.h"
#include "devices/video/tia/tia.h"
#include "emu/controller.h"
#include "emu/services.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace vitrine::cores::atari2600 {

// The console's switches, as the player has them.
struct Switches {
  bool select = false;
  std::array<bool, 2> expert{}; // difficulty A, of the left and the right player
  bool colour = true;
};

// The two ports, what is plugged into them and who holds it.
//
// Four players have a stick, three buttons and a turning control each, and are given to what is plugged in by turns,
// from the left port on: one for a joystick, two for a pair of paddles, whose stick's left and right turn it. The
// keypads have keys of their own. The second joysticks of QuadTaris are given out last, so that two of these have the
// players as their games do: left, right, left, right.
class Controllers {
public:
  static constexpr std::size_t kPorts = 2;
  static constexpr std::size_t kPlayers = 4;
  static constexpr std::size_t kSaveKeyBytes = 0x8000;

  // `mice`: the ports that get the host's mouse, as a trak-ball or a mouse chosen for them does.
  explicit Controllers(emu::ControllerDefinition& controller, std::array<bool, kPorts> mice = {});

  // `swap_ports`: the first player has the right-hand port. `swap_paddles`: and the second paddle of a pair.
  void plug(std::array<Controller, kPorts> kinds, bool swap_ports, bool swap_paddles);
  void sample(const emu::InputFrame& input);
  // True once for each time a switch that stays as it is put has been moved.
  bool move_switches(Switches& switches);

  // What hangs on the machine's time and outputs. `cycle`: how far the frame is, for a ball or a mouse, which turn
  // evenly through it. `dumped`: the paddle inputs are held low, by which a QuadTari shows its second joysticks.
  void follow(std::int32_t cycle, bool dumped) {
    cycle_ = cycle;
    second_ = dumped;
  }
  void end_frame(std::int32_t cycles) { frame_cycles_ = cycles > 0 ? cycles : 1; }
  // Whether the pins change by themselves as the frame goes on.
  [[nodiscard]] bool turning() const { return turning_; }
  // The program has changed the outputs of port A; `written` by its data register, and not the one of the directions.
  void drive(std::uint8_t driven, bool written);

  // The SaveKey's memory; empty when none was ever plugged in.
  [[nodiscard]] std::vector<std::uint8_t> save_ram() const;
  void load_save_ram(std::span<const std::uint8_t> data);

  // The pins of port A, where the console's own outputs are `driven` (a keypad's rows).
  [[nodiscard]] std::uint8_t port_a(std::uint8_t driven) const;
  [[nodiscard]] bool trigger(std::size_t port, std::uint8_t driven) const;
  [[nodiscard]] devices::Tia::Pot pot(std::size_t index, std::uint8_t driven) const;

  [[nodiscard]] std::vector<emu::KeyboardRow> layout() const;
  // For every control that there can be.
  [[nodiscard]] static std::map<std::string, std::string> bindings();

  void sync_state(emu::StateArchive& archive);

private:
  struct Controls {
    std::size_t up = 0, down = 0, left = 0, right = 0;
    std::array<std::size_t, 3> buttons{};
    std::size_t turn = 0;
  };
  struct Player {
    bool up = false, down = false, left = false, right = false;
    std::array<bool, 3> buttons{};
    std::int32_t position = 0; // of a paddle, 0 the leftmost
    std::int32_t axis_at = 0;
    std::int32_t wheel = 0; // of a driving controller
  };

  // One of the two ways that a ball or a mouse turns.
  struct Wheel {
    std::int32_t count = 0; // where it was when the frame began
    std::int32_t steps = 0; // which it makes in this frame
    std::int32_t part = 0;  // of a step, in fifths, that is left over
    bool forward = false;   // the way of its last step
  };
  struct Mouse { // the host's
    std::array<std::size_t, 2> axes{};
    std::array<std::size_t, 2> buttons{};
  };
  struct Ball {
    std::array<Wheel, 2> wheels{};
    bool pressed = false;
  };
  void turn(std::size_t port, const emu::InputFrame& input);
  [[nodiscard]] std::uint32_t count(const Wheel& wheel) const;
  [[nodiscard]] unsigned ball_pins(std::size_t port) const;

  [[nodiscard]] const Player& player(std::size_t port, std::size_t which = 0) const {
    return players_[owners_[port][which]];
  }
  // The columns of a keypad that a pressed key ties to a row held low, a bit each.
  [[nodiscard]] unsigned columns(std::size_t port, std::uint8_t driven) const;

  std::array<Controls, kPlayers> controls_{};
  MatrixKeyboard keys_;
  std::array<Player, kPlayers> players_{};
  std::array<Controller, kPorts> kinds_{};
  std::array<std::array<std::size_t, 2>, kPorts> owners_{};
  std::uint32_t switches_before_ = 0;
  std::array<std::optional<Mouse>, kPorts> mice_{}; // which the host's mouse turns
  std::array<Ball, kPorts> balls_{};
  std::int32_t cycle_ = 0;
  std::int32_t frame_cycles_ = 1;
  bool turning_ = false;
  bool second_ = false;
  // The MindLink sends its place by 16 bits, one for each write
  std::array<std::uint32_t, kPorts> thought_{};
  std::array<bool, kPorts> thought_bit_{};
  devices::I2cEeprom memory_{kSaveKeyBytes};
  bool memory_used_ = false;
};

} // namespace vitrine::cores::atari2600
