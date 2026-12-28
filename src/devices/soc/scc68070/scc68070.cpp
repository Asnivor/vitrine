// SPDX-License-Identifier: GPL-3.0-or-later AND BSD-3-Clause
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0 src/devices/machine/scc68070.cpp, Copyright (c) Ryan Holtz

#include "devices/soc/scc68070/scc68070.h"

#include <algorithm>

namespace vitrine::devices {

namespace {

// The UART's status.
constexpr std::uint8_t kReceived = 0x01;
constexpr std::uint8_t kReady = 0x04; // for the next character to send
constexpr std::uint8_t kSent = 0x08;
constexpr std::uint8_t kOverrun = 0x10;
constexpr std::uint8_t kErrors = 0xF0;

// The I2C bus's.
constexpr std::uint8_t kNotTaken = 0x01;
constexpr std::uint8_t kNoInterrupt = 0x10;
constexpr std::uint8_t kBusy = 0x20;
constexpr std::uint8_t kTransmits = 0x40;
constexpr std::uint8_t kMaster = 0x80;

constexpr std::uint8_t kDmaDone = 0x80;

constexpr std::uint8_t part(std::uint32_t value, unsigned shift) { return static_cast<std::uint8_t>(value >> shift); }

template <class Value>
void put(Value& value, unsigned shift, std::uint8_t byte) {
  const auto mask = static_cast<std::uint32_t>(0xFFU << shift);
  value = static_cast<Value>((value & ~mask) | static_cast<std::uint32_t>(byte) << shift);
}

} // namespace

void Scc68070::reset() {
  latched_ = 0;
  levels_1_ = 0;
  levels_2_ = 0;
  timer_interrupt_ = false;
  bus_interrupt_ = false;
  receive_interrupt_ = false;
  send_interrupt_ = false;
  timer_status_ = 0;
  timer_control_ = 0;
  reload_ = 0;
  timers_ = {};
  restart_timer();
  uart_mode_ = 0;
  uart_status_ = kReady | kSent;
  uart_clock_ = 0;
  uart_command_ = 0;
  received_ = 0;
  to_send_ = 0;
  sending_left_ = 0;
  bus_data_ = 0;
  bus_address_ = 0;
  bus_status_ = kNoInterrupt;
  bus_control_ = 0;
  bus_clock_ = 0;
  transfer_ = Transfer::None;
  transfer_left_ = 0;
  dma_ = {};
  mmu_control_ = 0;
  segments_ = {};
}

void Scc68070::run(int cycles) {
  timer_left_ -= cycles;
  while (timer_left_ <= 0) {
    timer_left_ += kTimerCycles * (0x10000 - reload_);
    timer_status_ |= 0x80;
    timer_interrupt_ = true;
  }
  if (sending_left_ > 0) {
    sending_left_ -= cycles;
    if (sending_left_ <= 0) {
      sending_left_ = 0;
      uart_status_ |= kSent;
      send();
    }
  }
  if (transfer_left_ > 0) {
    transfer_left_ -= cycles;
    if (transfer_left_ <= 0) {
      transfer_left_ = 0;
      end_transfer();
    }
  }
}

// ---- the interrupts ----

int Scc68070::level() const {
  int highest = 0;
  const auto add = [&highest](bool on, int level) {
    if (on) {
      highest = std::max(highest, level);
    }
  };
  constexpr std::array<int, 4> kLineLevels = {2, 4, 5, 7};
  for (std::size_t line = 0; line < lines_.size(); ++line) {
    add(lines_[line], kLineLevels[line]);
  }
  add((latched_ & 0x80) != 0, latched_ >> 4 & 7);
  add((latched_ & 0x08) != 0, latched_ & 7);
  add(timer_interrupt_, levels_1_ & 7);
  add(bus_interrupt_, levels_1_ >> 4 & 7);
  add(receive_interrupt_, levels_2_ >> 4 & 7);
  add(send_interrupt_, levels_2_ & 7);
  for (const DmaChannel& channel : dma_) {
    add((channel.status & kDmaDone) != 0 && (channel.control & 8) != 0, channel.control & 7);
  }
  return highest;
}

std::optional<std::uint8_t> Scc68070::acknowledge(int level) {
  constexpr int kOwnVectors = 0x38;
  const auto line = [level]() -> std::optional<Line> {
    switch (level) {
    case 2:
      return Line::In2;
    case 4:
      return Line::In4;
    case 5:
      return Line::In5;
    case 7:
      return Line::Nmi;
    default:
      return std::nullopt;
    }
  }();
  if (line && lines_[static_cast<std::size_t>(*line)]) {
    return std::nullopt;
  }
  if ((latched_ & 0x80) != 0 && level == (latched_ >> 4 & 7)) {
    latched_ &= 0x7F;
  } else if ((latched_ & 0x08) != 0 && level == (latched_ & 7)) {
    latched_ &= 0xF7;
  } else if (timer_interrupt_ && level == (levels_1_ & 7)) {
    timer_interrupt_ = false;
  } else if (receive_interrupt_ && level == (levels_2_ >> 4 & 7)) {
    receive_interrupt_ = false;
  } else if (send_interrupt_ && level == (levels_2_ & 7)) {
    send_interrupt_ = false;
  } else if (bus_interrupt_ && level == (levels_1_ >> 4 & 7)) {
    bus_interrupt_ = false;
  }
  return static_cast<std::uint8_t>(kOwnVectors + level);
}

// ---- the registers ----

std::uint8_t Scc68070::peek(std::uint32_t offset) const {
  switch (offset) {
  case 0x1001:
    return latched_ & 0x77;
  case 0x2001:
    return bus_data_;
  case 0x2003:
    return bus_address_;
  case 0x2005:
    return bus_status_;
  case 0x2007:
    return bus_control_;
  case 0x2009:
    return bus_clock_ | 0xE0;
  case 0x2011:
    return uart_mode_;
  case 0x2013:
    return uart_status_;
  case 0x2015:
    return uart_clock_ | 0x08;
  case 0x2017:
    return uart_command_ | 0x80;
  case 0x2019:
    return to_send_;
  case 0x201B:
    return received_;
  case 0x2045:
    return levels_1_;
  case 0x2047:
    return levels_2_;
  default:
    break;
  }
  if (offset >= 0x2020 && offset < 0x202A) {
    return peek_timer(offset - 0x2020);
  }
  if (offset >= 0x4000 && offset < 0x4080) {
    return peek_dma(offset - 0x4000);
  }
  if (offset >= 0x8000 && offset < 0x8080) {
    return peek_mmu(offset - 0x8000);
  }
  return 0;
}

std::uint8_t Scc68070::read(std::uint32_t offset) {
  const std::uint8_t value = peek(offset);
  if (offset == 0x201B) {
    receive_interrupt_ = false;
    uart_status_ &= static_cast<std::uint8_t>(~kReceived);
  } else if (offset == 0x2001) {
    bus_status_ |= kNoInterrupt;
    bus_interrupt_ = false;
    if ((bus_status_ & (kMaster | kTransmits | kBusy)) == (kMaster | kBusy)) {
      begin_transfer(Transfer::Receive, 9);
    }
  }
  return value;
}

void Scc68070::write(std::uint32_t offset, std::uint8_t value) {
  switch (offset) {
  case 0x1001: // bits 7 and 3 let go of what waits
    latched_ = static_cast<std::uint8_t>((latched_ & 0x88 & ~value) | (value & 0x77));
    return;
  case 0x2001:
    bus_data_ = value;
    if ((bus_status_ & (kMaster | kTransmits | kBusy)) == (kMaster | kTransmits | kBusy)) {
      bus_status_ |= kNoInterrupt;
      bus_interrupt_ = false;
      begin_transfer(Transfer::Send, 9);
    }
    return;
  case 0x2003:
    bus_address_ = value;
    return;
  case 0x2005:
    write_bus_status(value);
    return;
  case 0x2007:
    bus_control_ = value;
    if ((value & 8) == 0) {
      begin_transfer(Transfer::None, 0);
    }
    return;
  case 0x2009:
    bus_clock_ = value & 0x1F;
    return;
  case 0x2045:
    levels_1_ = value & 0x77;
    timer_interrupt_ = timer_interrupt_ && (value & 0x08) == 0;
    bus_interrupt_ = bus_interrupt_ && (value & 0x80) == 0;
    return;
  case 0x2047:
    levels_2_ = value & 0x77;
    send_interrupt_ = send_interrupt_ && (value & 0x08) == 0;
    receive_interrupt_ = receive_interrupt_ && (value & 0x80) == 0;
    return;
  default:
    break;
  }
  if (offset >= 0x2011 && offset <= 0x2019) {
    write_uart(offset - 0x2011, value);
  } else if (offset >= 0x2020 && offset < 0x202A) {
    write_timer(offset - 0x2020, value);
  } else if (offset >= 0x4000 && offset < 0x4080) {
    write_dma(offset - 0x4000, value);
  } else if (offset >= 0x8000 && offset < 0x8080) {
    write_mmu(offset - 0x8000, value);
  }
}

// ---- the timers: only the first one counts; the players leave the other two alone ----

std::uint8_t Scc68070::peek_timer(std::uint32_t offset) const {
  const unsigned shift = (offset & 1) != 0 ? 0 : 8;
  switch (offset >> 1) {
  case 0:
    return shift != 0 ? timer_status_ : timer_control_;
  case 1:
    return part(reload_, shift);
  case 2:
    return part(timer_now(), shift);
  default:
    return part(timers_[(offset >> 1) - 2], shift);
  }
}

void Scc68070::write_timer(std::uint32_t offset, std::uint8_t value) {
  const unsigned shift = (offset & 1) != 0 ? 0 : 8;
  switch (offset >> 1) {
  case 0:
    if (shift != 0) {
      timer_status_ &= static_cast<std::uint8_t>(~value);
    } else {
      timer_control_ = value;
    }
    break;
  case 1:
    put(reload_, shift, value);
    break;
  case 2:
    timers_[0] = timer_now();
    put(timers_[0], shift, value);
    restart_timer();
    break;
  default:
    put(timers_[(offset >> 1) - 2], shift, value);
    break;
  }
}

// ---- the DMA channels: a transfer is the device's to do, and it is over at once ----

std::uint8_t Scc68070::peek_dma(std::uint32_t offset) const {
  const DmaChannel& channel = dma_[offset >> 6 & 1];
  const std::uint32_t number = offset & 0x3F;
  const unsigned long_shift = (3 - (number & 3)) * 8;
  switch (number) {
  case 0x00:
    return channel.status;
  case 0x01:
    return channel.error;
  case 0x04:
    return channel.device_control;
  case 0x05:
    return channel.operation;
  case 0x06:
    return channel.sequence;
  case 0x07:
    return channel.control;
  case 0x0A:
  case 0x0B:
    return part(channel.count, long_shift);
  default:
    if (number >= 0x0C && number < 0x10) {
      return part(channel.memory, long_shift);
    }
    return number >= 0x14 && number < 0x18 ? part(channel.device, long_shift) : std::uint8_t{0};
  }
}

void Scc68070::write_dma(std::uint32_t offset, std::uint8_t value) {
  DmaChannel& channel = dma_[offset >> 6 & 1];
  const std::uint32_t number = offset & 0x3F;
  const unsigned long_shift = (3 - (number & 3)) * 8;
  switch (number) {
  case 0x00:
    channel.status &= static_cast<std::uint8_t>(~(value & 0xB0U));
    break;
  case 0x04:
    channel.device_control = value;
    break;
  case 0x05:
    channel.operation = value;
    break;
  case 0x06:
    channel.sequence = value;
    break;
  case 0x07:
    channel.control = value & 0x7F;
    if ((value & 0x80) != 0) {
      channel.status |= kDmaDone;
    }
    break;
  case 0x0A:
  case 0x0B:
    put(channel.count, long_shift, value);
    break;
  default:
    if (number >= 0x0C && number < 0x10) {
      put(channel.memory, long_shift, value);
    } else if (number >= 0x14 && number < 0x18) {
      put(channel.device, long_shift, value);
    }
    break;
  }
}

// ---- the memory manager: its registers can be written and read; the players never switch it on ----

std::uint8_t Scc68070::peek_mmu(std::uint32_t offset) const {
  const unsigned shift = (offset & 1) != 0 ? 0 : 8;
  if (offset < 0x40) {
    return offset == 1 ? mmu_control_ : std::uint8_t{0};
  }
  const Segment& segment = segments_[offset >> 3 & 7];
  switch (offset >> 1 & 3) {
  case 0:
    return part(segment.attributes, shift);
  case 1:
    return part(segment.length, shift);
  case 2:
    return shift == 0 ? part(segment.number, 0) : std::uint8_t{0};
  default:
    return part(segment.base, shift);
  }
}

void Scc68070::write_mmu(std::uint32_t offset, std::uint8_t value) {
  const unsigned shift = (offset & 1) != 0 ? 0 : 8;
  if (offset < 0x40) {
    if (offset == 1) {
      mmu_control_ = value;
    }
    return;
  }
  Segment& segment = segments_[offset >> 3 & 7];
  switch (offset >> 1 & 3) {
  case 0:
    put(segment.attributes, shift, value);
    break;
  case 1:
    put(segment.length, shift, value);
    break;
  case 2:
    if (shift == 0) {
      segment.number = value;
    }
    break;
  default:
    put(segment.base, shift, value);
    break;
  }
}

// ---- the UART ----

// The cycles of a character: a start bit, seven or eight, perhaps one for the parity, and one or two at the end.
int Scc68070::uart_character(unsigned speed) const {
  constexpr std::array<int, 8> kDivisors = {65'536, 32'768, 16'384, 4096, 2048, 1024, 512, 256};
  constexpr std::int64_t kOwnClock = 4'915'200;
  const int bits = 9 + (uart_mode_ & 1) + (uart_mode_ >> 3 & 1) + (uart_mode_ >> 1 & 1);
  const std::int64_t clocks = std::int64_t{kDivisors[speed & 7]} * bits;
  return static_cast<int>((uart_clock_ & 0x80) != 0 ? clocks * clock_hz_ / kOwnClock : clocks * 4);
}

void Scc68070::write_uart(unsigned number, std::uint8_t value) {
  switch (number) {
  case 0:
    uart_mode_ = value & 0xDF;
    break;
  case 4:
    uart_clock_ = value;
    break;
  case 6:
    command_uart(value);
    break;
  case 8:
    to_send_ = value;
    uart_status_ &= static_cast<std::uint8_t>(~(kReady | kSent));
    check_sender();
    send();
    break;
  default:
    break;
  }
}

void Scc68070::command_uart(std::uint8_t value) {
  uart_command_ = value;
  switch (value >> 4) {
  case 2:
    uart_status_ &= static_cast<std::uint8_t>(~kReceived);
    uart_command_ &= 0xFC;
    received_ = 0;
    receive_interrupt_ = false;
    break;
  case 3:
    uart_status_ |= kSent | kReady;
    uart_command_ &= 0xF3;
    to_send_ = 0;
    sending_left_ = 0;
    break;
  case 4:
    uart_status_ &= static_cast<std::uint8_t>(~kErrors);
    break;
  default:
    break;
  }
  send();
  check_sender();
}

// Takes the next character, if there is one and the last is out. It goes nowhere: nothing is plugged in.
void Scc68070::send() {
  if (!sends() || (uart_status_ & kReady) != 0 || sending_left_ > 0) {
    return;
  }
  sending_left_ = uart_character(uart_clock_ & 7U);
  uart_status_ = static_cast<std::uint8_t>((uart_status_ & ~kSent) | kReady);
  check_sender();
}

void Scc68070::check_sender() { send_interrupt_ = sends() && (uart_status_ & kReady) != 0; }

void Scc68070::receive(std::uint8_t value) {
  if ((uart_command_ & 3) != 1) {
    return;
  }
  if ((uart_status_ & kReceived) != 0) {
    uart_status_ |= kOverrun;
    return;
  }
  received_ = value;
  uart_status_ |= kReceived;
  receive_interrupt_ = true;
}

// ---- the I2C bus, on which nothing answers ----

void Scc68070::begin_transfer(Transfer transfer, int clocks) {
  constexpr std::array<int, 32> kDivisors = {1,    78,   90,   102,  126,  150,  174,  198,  246,    294,   342,
                                             390,  486,  582,  678,  774,  996,  1158, 1350, 1542,   1926,  2310,
                                             2694, 3078, 3846, 4614, 5382, 6150, 7686, 9222, 10'758, 12'294};
  transfer_ = transfer;
  transfer_left_ = clocks * kDivisors[bus_clock_ & 0x1F] * 2;
}

void Scc68070::write_bus_status(std::uint8_t value) {
  if ((value & (kNoInterrupt | kMaster)) != kMaster) {
    bus_interrupt_ = false;
  }
  if ((value & kMaster) == 0) {
    bus_status_ = value;
    begin_transfer(Transfer::None, 0);
    return;
  }
  const unsigned wanted = value & (kMaster | kTransmits | kBusy);
  const bool was_busy = (bus_status_ & kBusy) != 0;
  if (wanted == (kMaster | kTransmits | kBusy)) {
    if (!was_busy || (bus_status_ & kTransmits) == 0) {
      begin_transfer(Transfer::Address, 10);
    }
    bus_status_ = value;
  } else if (wanted == (kMaster | kTransmits) && was_busy) {
    bus_status_ = value | kBusy;
    begin_transfer(Transfer::Stop, 2);
  } else {
    const bool goes_on = (value & kNoInterrupt) != 0 && (bus_status_ & kNoInterrupt) == 0;
    bus_status_ = value;
    if (goes_on && wanted == (kMaster | kBusy)) {
      begin_transfer(Transfer::Receive, 9);
    }
  }
}

void Scc68070::end_transfer() {
  if (transfer_ == Transfer::Stop) {
    bus_status_ &= static_cast<std::uint8_t>(~kBusy);
  } else {
    bus_status_ |= kNotTaken;
  }
  if (transfer_ == Transfer::Address && (bus_data_ & 1) != 0) {
    bus_status_ &= static_cast<std::uint8_t>(~kTransmits); // the address asks for reading
  } else if (transfer_ == Transfer::Receive) {
    bus_data_ = 0xFF;
  }
  bus_status_ &= static_cast<std::uint8_t>(~kNoInterrupt);
  bus_interrupt_ = true;
  transfer_ = Transfer::None;
}

void Scc68070::sync_state(emu::StateArchive& archive) {
  archive.section("scc68070", 1, [&] {
    archive.sync_array("lines", std::span(lines_));
    archive.sync("int1", int1_);
    archive.sync("int2", int2_);
    archive.sync("latched", latched_);
    archive.sync("levels_1", levels_1_);
    archive.sync("levels_2", levels_2_);
    archive.sync("timer_interrupt", timer_interrupt_);
    archive.sync("bus_interrupt", bus_interrupt_);
    archive.sync("receive_interrupt", receive_interrupt_);
    archive.sync("send_interrupt", send_interrupt_);
    archive.sync("timer_status", timer_status_);
    archive.sync("timer_control", timer_control_);
    archive.sync("reload", reload_);
    archive.sync_array("timers", std::span(timers_));
    archive.sync("timer_left", timer_left_);
    archive.sync("uart_mode", uart_mode_);
    archive.sync("uart_status", uart_status_);
    archive.sync("uart_clock", uart_clock_);
    archive.sync("uart_command", uart_command_);
    archive.sync("received", received_);
    archive.sync("to_send", to_send_);
    archive.sync("sending_left", sending_left_);
    archive.sync("bus_data", bus_data_);
    archive.sync("bus_address", bus_address_);
    archive.sync("bus_status", bus_status_);
    archive.sync("bus_control", bus_control_);
    archive.sync("bus_clock", bus_clock_);
    archive.sync("transfer", transfer_);
    archive.sync("transfer_left", transfer_left_);
    for (DmaChannel& channel : dma_) {
      archive.sync("dma_status", channel.status);
      archive.sync("dma_error", channel.error);
      archive.sync("dma_device_control", channel.device_control);
      archive.sync("dma_operation", channel.operation);
      archive.sync("dma_sequence", channel.sequence);
      archive.sync("dma_control", channel.control);
      archive.sync("dma_count", channel.count);
      archive.sync("dma_memory", channel.memory);
      archive.sync("dma_device", channel.device);
    }
    archive.sync("mmu_control", mmu_control_);
    for (Segment& segment : segments_) {
      archive.sync("mmu_attributes", segment.attributes);
      archive.sync("mmu_length", segment.length);
      archive.sync("mmu_number", segment.number);
      archive.sync("mmu_base", segment.base);
    }
  });
}

} // namespace vitrine::devices
