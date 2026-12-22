// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/io/i8042/at_keyboard.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>

namespace vitrine::devices {

// The Intel 8042 as the PC AT's keyboard controller: what IBM's program in it does, not the processor. It is on ports
// 60h and 64h, turns the keyboard's scan codes into the PC's, and holds the A20 gate and the CPU's reset. Written from
// IBM's AT and PS/2 Technical References.
//
// The PS/2's has a second port, for a mouse. The machine moves its bytes: send_auxiliary() gives the controller one of
// the mouse's, and take_auxiliary() is what the system has sent.
class I8042 {
public:
  enum class Kind : std::uint8_t { kAt, kPs2 };

  explicit I8042(Kind kind = Kind::kAt) : kind_(kind) { reset(); }

  void reset();

  [[nodiscard]] AtKeyboard& keyboard() { return keyboard_; }
  void replace_keyboard(AtKeyboard::Model model) { keyboard_ = AtKeyboard(model); }

  // Port 60h, and port 64h.
  std::uint8_t read_data();
  void write_data(std::uint8_t value);
  [[nodiscard]] std::uint8_t read_status() const;
  void write_command(std::uint8_t value);

  void advance(int microseconds);

  // The pins.
  [[nodiscard]] bool keyboard_interrupt() const { return keyboard_interrupt_; } // IRQ 1
  [[nodiscard]] bool mouse_interrupt() const { return mouse_interrupt_; }       // IRQ 12
  [[nodiscard]] bool a20() const { return (output_port_ & kA20) != 0; }
  // True once for every pulse on the CPU's reset, or while the output port holds it down.
  bool take_reset();

  // The input port, P1. On an AT: bit 7 the lock's switch (1 is unlocked), bit 6 the display's (1 is monochrome), bit 5
  // the manufacturing jumper (1 is not fitted), bit 4 256K or more on the board.
  void set_input_port(std::uint8_t value) { input_port_ = value; }

  [[nodiscard]] bool auxiliary_ready() const;
  void send_auxiliary(std::uint8_t value);
  bool take_auxiliary(std::uint8_t& value);

  // For the debugger.
  [[nodiscard]] std::uint8_t command_byte() const { return ram_[0]; }
  [[nodiscard]] std::uint8_t output_port() const { return output_port_; }

  void sync_state(emu::StateArchive& archive);

private:
  enum class Source : std::uint8_t { kNone, kController, kKeyboard, kMouse };
  static constexpr std::uint8_t kA20 = 0x02;
  // The controller polls its input register between its other work; the keyboard sends 11 bits at about 12 kHz.
  static constexpr int kCommandMicroseconds = 20;
  static constexpr int kAnswerMicroseconds = 20;
  static constexpr int kByteMicroseconds = 900;
  static constexpr int kSelfTestMicroseconds = 5'000;

  void execute_command(std::uint8_t value);
  void execute_data(std::uint8_t value);
  void answer(std::uint8_t value, int delay = kAnswerMicroseconds);
  void fill_output(std::uint8_t value, Source source);
  void update_interrupts();
  void write_output_port(std::uint8_t value);
  [[nodiscard]] std::uint8_t translate(std::uint8_t code);
  [[nodiscard]] bool keyboard_disabled() const { return (ram_[0] & 0x10) != 0; }
  [[nodiscard]] bool mouse_disabled() const { return kind_ == Kind::kAt || (ram_[0] & 0x20) != 0; }

  Kind kind_;
  AtKeyboard keyboard_{AtKeyboard::Model::kAt};
  std::array<std::uint8_t, 32> ram_{}; // byte 0 is the command byte
  std::uint8_t input_port_ = 0xBF;
  std::uint8_t output_port_ = 0;
  std::uint8_t output_ = 0; // the output buffer, and who filled it
  Source output_source_ = Source::kNone;
  bool output_full_ = false;
  std::uint8_t input_ = 0; // the input buffer
  bool input_full_ = false;
  bool input_is_command_ = false; // the last write was to port 64h; it stays so after the byte is taken
  int input_time_ = 0;
  std::uint8_t pending_command_ = 0; // one that waits for its byte at port 60h
  bool command_pending_ = false;
  std::array<std::uint8_t, 2> answers_{};
  int answer_count_ = 0;
  int answer_time_ = 0;
  Source receiving_ = Source::kNone; // a byte on its way in
  std::uint8_t received_ = 0;
  int receive_time_ = 0;
  bool to_keyboard_ = false; // a byte on its way out
  std::uint8_t sent_ = 0;
  int send_time_ = 0;
  bool break_code_ = false; // the last code from the keyboard was F0h
  std::uint8_t auxiliary_out_ = 0, auxiliary_in_ = 0;
  bool auxiliary_out_full_ = false, auxiliary_in_full_ = false;
  bool keyboard_interrupt_ = false, mouse_interrupt_ = false;
  bool reset_pulse_ = false;
};

} // namespace vitrine::devices
