// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/io/mc6854/mc6854.h"

#include <algorithm>
#include <string>

namespace vitrine::devices {

Mc6854::Entry Mc6854::Queue::pop() {
  const Entry entry = entries[0];
  std::shift_left(entries.begin(), entries.end(), 1);
  --count;
  return entry;
}

void Mc6854::reset() {
  control1_ = kReceiveReset | kSendReset;
  control2_ = 0;
  control3_ = 0;
  control4_ = 0;
  out_.count = 0;
  sending_ = Sending::Nothing;
  underrun_ = false;
  complete_ = false;
  in_.count = 0;
  exposed_ = false;
  flags_ = 0;
  seen_ = 0;
  holding_ = false;
  in_frame_ = false;
  discarding_ = false;
  idle_ = 0;
}

// ---- the registers ----

bool Mc6854::data_ready() const {
  // With priorities on, a byte that comes with news shows only that until it is read.
  const bool news = (flags_ & (kAddress | kFrameValid)) != 0;
  return exposed_ && !((control2_ & kPrioritised) != 0 && news);
}

bool Mc6854::room() const {
  if ((control2_ & kFrameComplete) != 0) {
    return complete_;
  }
  return (control2_ & kTwoBytes) != 0 ? out_.count <= kDepth - 2 : !out_.full();
}

std::uint8_t Mc6854::status2() const { return static_cast<std::uint8_t>(flags_ | (data_ready() ? kDataReady : 0)); }

std::uint8_t Mc6854::status1() const {
  constexpr int kSecondRequest = 0x02;
  constexpr int kLoopStatus = 0x04;
  constexpr int kUnderrun = 0x20;
  constexpr int kRoom = 0x40;
  constexpr int kInterrupt = 0x80;
  int value = data_ready() ? 1 : 0;
  value |= flags_ != 0 ? kSecondRequest : 0;
  value |= in_loop() ? kLoopStatus : 0;
  value |= underrun_ ? kUnderrun : 0;
  value |= room() ? kRoom : 0;
  value |= interrupt() ? kInterrupt : 0;
  return static_cast<std::uint8_t>(value);
}

bool Mc6854::interrupt() const {
  const bool receive = (control1_ & kReceiveInterrupt) != 0 && (data_ready() || flags_ != 0);
  const bool send = (control1_ & kSendInterrupt) != 0 && (room() || underrun_);
  return receive || send;
}

std::uint8_t Mc6854::peek(int reg) const {
  switch (reg & 3) {
  case 0:
    return status1();
  case 1:
    return status2();
  default:
    return in_.entries[0].value;
  }
}

std::uint8_t Mc6854::read(int reg) {
  const std::uint8_t value = peek(reg);
  if ((reg & 3) == 1) {
    seen_ = static_cast<std::uint8_t>(seen_ | flags_);
  } else if ((reg & 3) >= 2 && exposed_) {
    in_.pop();
    exposed_ = false;
    flags_ = static_cast<std::uint8_t>(flags_ & ~kAddress);
    expose();
  }
  return value;
}

void Mc6854::write(int reg, std::uint8_t value) {
  switch (reg & 3) {
  case 0:
    write_control1(value);
    break;
  case 1:
    if ((control1_ & kAlternate) != 0) {
      control3_ = value;
    } else {
      write_control2(value);
    }
    break;
  case 2:
    queue(value);
    break;
  default:
    if ((control1_ & kAlternate) != 0) {
      control4_ = value;
      if ((value & kSendAbort) != 0) {
        out_.count = 0;
      }
    } else {
      queue(value);
      end_frame();
    }
    break;
  }
}

void Mc6854::write_control1(std::uint8_t value) {
  control1_ = value;
  if ((value & kSendReset) != 0) {
    out_.count = 0;
    sending_ = Sending::Nothing;
    underrun_ = false;
    complete_ = false;
  }
  if ((value & kReceiveReset) != 0) {
    in_.count = 0;
    exposed_ = false;
    flags_ = 0;
    seen_ = 0;
    holding_ = false;
    in_frame_ = false;
    discarding_ = false;
  }
  if ((value & kDiscontinue) != 0) {
    // The rest of the frame is of no interest.
    discarding_ = in_frame_;
    in_.count = 0;
    exposed_ = false;
    holding_ = false;
    flags_ = static_cast<std::uint8_t>(flags_ & ~(kAddress | kFrameValid));
  }
}

void Mc6854::write_control2(std::uint8_t value) {
  control2_ = static_cast<std::uint8_t>(value & ~(kLast | kClearReceive | kClearSend));
  if ((value & kLast) != 0) {
    end_frame();
  }
  if ((value & kClearReceive) != 0) {
    flags_ = static_cast<std::uint8_t>(flags_ & ~seen_);
    seen_ = 0;
    expose();
  }
  if ((value & kClearSend) != 0) {
    underrun_ = false;
    complete_ = false;
  }
}

// ---- sending ----

void Mc6854::queue(std::uint8_t value) {
  if (!out_.full() && (control1_ & kSendReset) == 0) {
    out_.push({value, false, false});
  }
}

void Mc6854::end_frame() {
  if (out_.count > 0) {
    out_.entries[static_cast<std::size_t>(out_.count - 1)].last = true;
  } else if (sending_ == Sending::Frame) {
    sending_ = Sending::FirstCheck;
  }
}

Mc6854::Symbol Mc6854::send() {
  switch (sending_) {
  case Sending::Nothing:
    if (out_.count == 0) {
      return {(control2_ & kFlagsWhenIdle) != 0 ? Kind::Flag : Kind::Idle, 0};
    }
    sending_ = Sending::Frame;
    return {Kind::Flag, 0};
  case Sending::Frame: {
    if (out_.count == 0) {
      underrun_ = true;
      sending_ = Sending::Nothing;
      return {Kind::Abort, 0};
    }
    const Entry entry = out_.pop();
    if (entry.last) {
      sending_ = Sending::FirstCheck;
    }
    return {Kind::Data, entry.value};
  }
  case Sending::FirstCheck:
    sending_ = Sending::SecondCheck;
    return {Kind::Check, 0};
  case Sending::SecondCheck:
    sending_ = Sending::Closing;
    return {Kind::Check, 0};
  case Sending::Closing:
    break;
  }
  sending_ = Sending::Nothing;
  complete_ = true;
  return {Kind::Flag, 0};
}

Mc6854::Symbol Mc6854::relay(Symbol in) {
  const bool go = sending_ != Sending::Nothing || (in.kind == Kind::Idle && out_.count > 0);
  const Symbol out = !in_loop() || go ? send() : in;
  receive(in);
  return out;
}

// ---- receiving ----

void Mc6854::receive(Symbol in) {
  constexpr int kInactiveAfter = 2; // fifteen ones
  if (in.kind == Kind::Idle) {
    in_frame_ = false;
    holding_ = false;
    discarding_ = false;
    if (idle_ < kInactiveAfter && ++idle_ == kInactiveAfter && (control1_ & kReceiveReset) == 0) {
      flags_ |= kInactive;
    }
    return;
  }
  idle_ = 0;
  if ((control1_ & kReceiveReset) != 0) {
    return;
  }
  switch (in.kind) {
  case Kind::Flag:
    received(true);
    in_frame_ = true;
    first_ = true;
    discarding_ = false;
    break;
  case Kind::Data:
    received(false);
    if (in_frame_ && !discarding_) {
      held_ = {in.value, first_, false};
      holding_ = true;
      first_ = false;
    }
    break;
  case Kind::Abort:
    if (in_frame_ && !first_ && !discarding_) {
      flags_ |= kAborted;
    }
    holding_ = false;
    in_frame_ = false;
    discarding_ = false;
    break;
  default:
    break;
  }
}

// The byte before the one coming in goes to the queue.
void Mc6854::received(bool last) {
  if (!holding_) {
    return;
  }
  holding_ = false;
  if (in_.full()) {
    flags_ |= kOverrun;
    return;
  }
  held_.last = last;
  in_.push(held_);
  expose();
}

// The oldest byte moves to where the program reads, but not past the end of a frame it hasn't acknowledged.
void Mc6854::expose() {
  if (exposed_ || in_.count == 0 || (flags_ & kFrameValid) != 0) {
    return;
  }
  exposed_ = true;
  const Entry& entry = in_.entries[0];
  flags_ = static_cast<std::uint8_t>(flags_ | (entry.first ? kAddress : 0) | (entry.last ? kFrameValid : 0));
}

void Mc6854::Queue::sync_state(emu::StateArchive& archive, const char* name) {
  archive.section(name, 1, [&] {
    archive.sync("count", count);
    for (Entry& entry : entries) {
      archive.sync("value", entry.value);
      archive.sync("first", entry.first);
      archive.sync("last", entry.last);
    }
  });
}

void Mc6854::sync_state(emu::StateArchive& archive) {
  archive.section("mc6854", 1, [&] {
    archive.sync("control1", control1_);
    archive.sync("control2", control2_);
    archive.sync("control3", control3_);
    archive.sync("control4", control4_);
    out_.sync_state(archive, "out");
    archive.sync("sending", sending_);
    archive.sync("underrun", underrun_);
    archive.sync("complete", complete_);
    in_.sync_state(archive, "in");
    archive.sync("exposed", exposed_);
    archive.sync("flags", flags_);
    archive.sync("seen", seen_);
    archive.sync("held_value", held_.value);
    archive.sync("held_first", held_.first);
    archive.sync("holding", holding_);
    archive.sync("in_frame", in_frame_);
    archive.sync("first", first_);
    archive.sync("discarding", discarding_);
    archive.sync("idle", idle_);
  });
}

} // namespace vitrine::devices
