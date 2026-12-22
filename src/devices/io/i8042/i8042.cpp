// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/io/i8042/i8042.h"

#include "devices/io/i8042/scan_codes.h"

#include <span>

namespace vitrine::devices {

void I8042::reset() {
  ram_ = {};
  ram_[0] = 0x30; // both ports held off until the BIOS has tested the controller
  output_port_ = 0xCF;
  output_full_ = input_full_ = false;
  input_is_command_ = false;
  output_source_ = receiving_ = Source::kNone;
  command_pending_ = false;
  answer_count_ = 0;
  to_keyboard_ = false;
  break_code_ = false;
  auxiliary_in_full_ = auxiliary_out_full_ = false;
  reset_pulse_ = false;
  update_interrupts();
}

bool I8042::take_reset() {
  const bool result = reset_pulse_ || (output_port_ & 1) == 0;
  reset_pulse_ = false;
  return result;
}

std::uint8_t I8042::read_data() {
  output_full_ = false;
  update_interrupts();
  return output_;
}

void I8042::write_data(std::uint8_t value) {
  input_ = value;
  input_full_ = true;
  input_is_command_ = false;
  input_time_ = kCommandMicroseconds;
}

void I8042::write_command(std::uint8_t value) {
  input_ = value;
  input_full_ = true;
  input_is_command_ = true;
  input_time_ = kCommandMicroseconds;
}

std::uint8_t I8042::read_status() const {
  int value = output_full_ ? 0x01 : 0;
  value |= input_full_ ? 0x02 : 0;
  value |= ram_[0] & 0x04; // the system flag
  value |= input_is_command_ ? 0x08 : 0;
  value |= (input_port_ & 0x80) != 0 ? 0x10 : 0;
  value |= output_source_ == Source::kMouse ? 0x20 : 0;
  return static_cast<std::uint8_t>(value);
}

void I8042::update_interrupts() {
  const bool mouse = output_full_ && output_source_ == Source::kMouse;
  keyboard_interrupt_ = output_full_ && !mouse && (ram_[0] & 0x01) != 0;
  mouse_interrupt_ = mouse && (ram_[0] & 0x02) != 0;
}

void I8042::fill_output(std::uint8_t value, Source source) {
  output_ = value;
  output_source_ = source;
  output_full_ = true;
  update_interrupts();
}

void I8042::answer(std::uint8_t value, int delay) {
  answers_[static_cast<std::size_t>(answer_count_ < 2 ? answer_count_++ : 1)] = value;
  answer_time_ = delay;
}

void I8042::write_output_port(std::uint8_t value) { output_port_ = value; }

bool I8042::auxiliary_ready() const { return !auxiliary_in_full_ && !mouse_disabled(); }

void I8042::send_auxiliary(std::uint8_t value) {
  auxiliary_in_ = value;
  auxiliary_in_full_ = true;
}

bool I8042::take_auxiliary(std::uint8_t& value) {
  value = auxiliary_out_;
  const bool result = auxiliary_out_full_;
  auxiliary_out_full_ = false;
  return result;
}

// A break is F0h and the code in set 2, and the code with bit 7 set in set 1.
std::uint8_t I8042::translate(std::uint8_t code) {
  const std::uint8_t value = static_cast<std::uint8_t>(set1_from_set2(code) | (break_code_ ? 0x80 : 0));
  break_code_ = false;
  return value;
}

void I8042::execute_command(std::uint8_t value) {
  command_pending_ = false;
  if (value >= 0x20 && value < 0x40) {
    answer(ram_[value & 31]);
    return;
  }
  if (value >= 0xF0) { // pulses the low bits of the output port; bit 0 is the CPU's reset
    reset_pulse_ = reset_pulse_ || (value & 1) == 0;
    return;
  }
  const bool ps2 = kind_ == Kind::kPs2;
  switch (value) {
  case 0xA4: // is there a password? No.
    if (ps2) {
      answer(0xF1);
    }
    break;
  case 0xA7:
    ram_[0] |= ps2 ? 0x20 : 0;
    break;
  case 0xA8:
    ram_[0] &= ps2 ? 0xDF : 0xFF;
    break;
  case 0xA9: // the mouse's lines
    if (ps2) {
      answer(0x00);
    }
    break;
  case 0xAA:
    ram_[0] |= 0x30;
    answer(0x55, kSelfTestMicroseconds);
    break;
  case 0xAB:
    answer(0x00);
    break; // the keyboard's lines are neither stuck high nor low
  case 0xAD:
    ram_[0] |= 0x10;
    break;
  case 0xAE:
    ram_[0] &= 0xEF;
    break;
  case 0xC0:
    answer(input_port_);
    break;
  case 0xD0:
    // Bits 4 and 5 are the interrupts.
    answer(static_cast<std::uint8_t>((output_port_ & 0xCF) | (keyboard_interrupt_ ? 0x10 : 0) |
                                     (mouse_interrupt_ ? 0x20 : 0)));
    break;
  case 0xE0:
    answer(keyboard_disabled() ? 0x02 : 0x03);
    break; // the keyboard's clock and data
  default:
    if ((value >= 0x60 && value < 0x80) || value == 0xD1 || (ps2 && value >= 0xD2 && value <= 0xD4)) {
      pending_command_ = value;
      command_pending_ = true;
    }
    break;
  }
}

void I8042::execute_data(std::uint8_t value) {
  if (!command_pending_) { // it is for the keyboard, which is let go for it
    ram_[0] &= 0xEF;
    to_keyboard_ = true;
    sent_ = value;
    send_time_ = kByteMicroseconds;
    return;
  }
  command_pending_ = false;
  switch (pending_command_) {
  case 0xD1:
    write_output_port(value);
    break;
  case 0xD2:
    fill_output(value, Source::kKeyboard);
    break;
  case 0xD3:
    fill_output(value, Source::kMouse);
    break;
  case 0xD4:
    ram_[0] &= 0xDF;
    auxiliary_out_ = value;
    auxiliary_out_full_ = true;
    break;
  default:
    ram_[pending_command_ & 31] = value;
    update_interrupts();
    break;
  }
}

void I8042::advance(int microseconds) {
  keyboard_.advance(microseconds);
  if (input_full_) {
    input_time_ -= microseconds;
    if (input_time_ <= 0 && !to_keyboard_) {
      input_full_ = false;
      if (input_is_command_) {
        execute_command(input_);
      } else {
        execute_data(input_);
      }
      return;
    }
  }
  if (to_keyboard_) {
    send_time_ -= microseconds;
    if (send_time_ <= 0) {
      to_keyboard_ = false;
      break_code_ = false;
      keyboard_.receive(sent_);
    }
    return;
  }
  if (answer_count_ > 0) {
    answer_time_ -= microseconds;
    if (answer_time_ <= 0 && !output_full_) {
      fill_output(answers_[0], Source::kController);
      answers_[0] = answers_[1];
      --answer_count_;
      answer_time_ = kAnswerMicroseconds;
    }
    return;
  }

  if (receiving_ == Source::kNone) {
    if (output_full_ || input_full_) {
      return; // the controller holds both clocks while it has something to hand over
    }
    if (keyboard_.has_byte() && !keyboard_disabled()) {
      received_ = keyboard_.take_byte();
      receiving_ = Source::kKeyboard;
    } else if (auxiliary_in_full_ && !mouse_disabled()) {
      received_ = auxiliary_in_;
      auxiliary_in_full_ = false;
      receiving_ = Source::kMouse;
    }
    receive_time_ = kByteMicroseconds;
    return;
  }
  receive_time_ -= microseconds;
  if (receive_time_ > 0 || output_full_) {
    return;
  }
  const Source source = receiving_;
  receiving_ = Source::kNone;
  if (source == Source::kMouse) {
    fill_output(received_, source);
    return;
  }
  const bool translates = (ram_[0] & 0x40) != 0;
  if (translates && received_ == 0xF0) {
    break_code_ = true;
    return;
  }
  // The lock on the front keeps the keys out, but not the keyboard's answers; bit 3 of the command byte overrides it.
  const bool is_answer = received_ >= 0xED || (received_ == 0xAA && !break_code_);
  if ((input_port_ & 0x80) == 0 && (ram_[0] & 0x08) == 0 && !is_answer) {
    break_code_ = false;
    return;
  }
  fill_output(translates ? translate(received_) : received_, source);
}

void I8042::sync_state(emu::StateArchive& archive) {
  archive.section("I8042", 1, [&] {
    keyboard_.sync_state(archive);
    archive.sync_array("ram", std::span(ram_));
    archive.sync("input_port", input_port_);
    archive.sync("output_port", output_port_);
    archive.sync("output", output_);
    archive.sync("output_source", output_source_);
    archive.sync("output_full", output_full_);
    archive.sync("input", input_);
    archive.sync("input_full", input_full_);
    archive.sync("input_is_command", input_is_command_);
    archive.sync("input_time", input_time_);
    archive.sync("pending_command", pending_command_);
    archive.sync("command_pending", command_pending_);
    archive.sync_array("answers", std::span(answers_));
    archive.sync("answer_count", answer_count_);
    archive.sync("answer_time", answer_time_);
    archive.sync("receiving", receiving_);
    archive.sync("received", received_);
    archive.sync("receive_time", receive_time_);
    archive.sync("to_keyboard", to_keyboard_);
    archive.sync("sent", sent_);
    archive.sync("send_time", send_time_);
    archive.sync("break_code", break_code_);
    archive.sync("auxiliary_out", auxiliary_out_);
    archive.sync("auxiliary_in", auxiliary_in_);
    archive.sync("auxiliary_out_full", auxiliary_out_full_);
    archive.sync("auxiliary_in_full", auxiliary_in_full_);
    archive.sync("reset_pulse", reset_pulse_);
    update_interrupts();
  });
}

} // namespace vitrine::devices
