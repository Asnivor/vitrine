// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstdint>

namespace vitrine::devices {

// Motorola's MC6854 advanced data-link controller: HDLC frames with three-byte queues either way, and the loop mode, in
// which a station passes on what it hears until the line falls idle and it has something to send. Vitrine's own, from
// Motorola's data sheet.
//
// It works a byte at a time: a line carries one Symbol each eight bits, and the check bytes are only counted, as no
// line here loses a bit. The bits stuffed into the data aren't timed.
class Mc6854 {
public:
  enum class Kind : std::uint8_t { Idle, Flag, Data, Check, Abort };
  struct Symbol {
    Kind kind = Kind::Idle;
    std::uint8_t value = 0;
  };

  void reset();

  // Four registers.
  std::uint8_t read(int reg);
  [[nodiscard]] std::uint8_t peek(int reg) const;
  void write(int reg, std::uint8_t value);

  // One byte's time. A station on a loop answers what comes in; two at the ends of a line send, then receive.
  Symbol relay(Symbol in);
  Symbol send();
  void receive(Symbol in);

  // The program's request to send, active when true.
  [[nodiscard]] bool request_to_send() const { return (control2_ & kRequest) != 0; }
  [[nodiscard]] bool interrupt() const;

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr int kDepth = 3;

  struct Entry {
    std::uint8_t value = 0;
    bool first = false;
    bool last = false;
  };
  struct Queue {
    std::array<Entry, kDepth> entries{};
    int count = 0;

    void push(const Entry& entry) { entries[static_cast<std::size_t>(count++)] = entry; }
    Entry pop();
    [[nodiscard]] bool full() const { return count == kDepth; }
    void sync_state(emu::StateArchive& archive, const char* name);
  };
  enum class Sending : std::uint8_t { Nothing, Frame, FirstCheck, SecondCheck, Closing };

  // Control register 1.
  static constexpr std::uint8_t kAlternate = 0x01; // registers 3 and 4 in the places of 2 and the last byte
  static constexpr std::uint8_t kReceiveInterrupt = 0x02;
  static constexpr std::uint8_t kSendInterrupt = 0x04;
  static constexpr std::uint8_t kDiscontinue = 0x20;
  static constexpr std::uint8_t kReceiveReset = 0x40;
  static constexpr std::uint8_t kSendReset = 0x80;
  // Register 2.
  static constexpr std::uint8_t kPrioritised = 0x01;
  static constexpr std::uint8_t kTwoBytes = 0x02;
  static constexpr std::uint8_t kFlagsWhenIdle = 0x04;
  static constexpr std::uint8_t kFrameComplete = 0x08;
  static constexpr std::uint8_t kLast = 0x10;
  static constexpr std::uint8_t kClearReceive = 0x20;
  static constexpr std::uint8_t kClearSend = 0x40;
  static constexpr std::uint8_t kRequest = 0x80;
  // Registers 3 and 4.
  static constexpr std::uint8_t kLoop = 0x20;
  static constexpr std::uint8_t kOnline = 0x80;
  static constexpr std::uint8_t kSendAbort = 0x20;
  // Status register 2.
  static constexpr std::uint8_t kAddress = 0x01;
  static constexpr std::uint8_t kFrameValid = 0x02;
  static constexpr std::uint8_t kInactive = 0x04;
  static constexpr std::uint8_t kAborted = 0x08;
  static constexpr std::uint8_t kOverrun = 0x40;
  static constexpr std::uint8_t kDataReady = 0x80;

  [[nodiscard]] bool in_loop() const { return (control3_ & (kLoop | kOnline)) == (kLoop | kOnline); }
  [[nodiscard]] bool data_ready() const;
  [[nodiscard]] bool room() const;
  [[nodiscard]] std::uint8_t status1() const;
  [[nodiscard]] std::uint8_t status2() const;
  void write_control1(std::uint8_t value);
  void write_control2(std::uint8_t value);
  void end_frame();
  void queue(std::uint8_t value);
  void expose();
  void received(bool last);

  std::uint8_t control1_ = 0;
  std::uint8_t control2_ = 0;
  std::uint8_t control3_ = 0;
  std::uint8_t control4_ = 0;

  Queue out_;
  Sending sending_ = Sending::Nothing;
  bool underrun_ = false;
  bool complete_ = false;

  Queue in_;
  bool exposed_ = false;   // the oldest byte is where the program can read it
  std::uint8_t flags_ = 0; // status register 2's latches
  std::uint8_t seen_ = 0;  // of them, those the program has read
  Entry held_{};           // the last byte in, until it's known whether the frame ends with it
  bool holding_ = false;
  bool in_frame_ = false;
  bool first_ = false;
  bool discarding_ = false;
  int idle_ = 0;
};

} // namespace vitrine::devices
