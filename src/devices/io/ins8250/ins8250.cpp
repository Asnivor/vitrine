// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/io/ins8250/ins8250.h"

#include <algorithm>
#include <span>

namespace vitrine::devices {

namespace {

constexpr std::uint8_t kReceivedInterrupt = 0x01; // the interrupt enable register
constexpr std::uint8_t kTransmitterInterrupt = 0x02;
constexpr std::uint8_t kLineInterrupt = 0x04;
constexpr std::uint8_t kModemInterrupt = 0x08;
constexpr std::uint8_t kDataReady = 0x01; // the line status register
constexpr std::uint8_t kOverrun = 0x02;
constexpr std::uint8_t kHoldingEmpty = 0x20;
constexpr std::uint8_t kTransmitterEmpty = 0x40;
constexpr std::uint8_t kFifoError = 0x80;
constexpr std::uint8_t kDivisorLatch = 0x80; // DLAB, of the line control register
constexpr std::uint8_t kNoInterrupt = 0x01;
constexpr int kClocksPerBit = 16;
constexpr int kTimeoutCharacters = 4;
constexpr std::int64_t kNever = std::int64_t{1} << 40;

} // namespace

void Ins8250::Fifo::push(std::uint8_t value, std::uint8_t error) {
  const auto at = static_cast<std::size_t>((first + count) % kFifoSize);
  values[at] = value;
  errors[at] = error;
  ++count;
}

std::uint8_t Ins8250::Fifo::pop() {
  const std::uint8_t value = values[static_cast<std::size_t>(first)];
  first = (first + 1) % kFifoSize;
  --count;
  return value;
}

// MR leaves the divisor, the scratch register and the receiver buffer alone.
void Ins8250::reset() {
  received_.clear();
  waiting_.clear();
  interrupt_enable_ = 0;
  fifo_control_ = 0;
  line_control_ = 0;
  modem_control_ = 0;
  line_errors_ = 0;
  transmitter_interrupt_ = false;
  receive_timeout_ = false;
  timeout_clocks_ = 0;
  shifting_ = false;
  shift_clocks_ = 0;
  sent_ = false;
  update_modem_status();
  modem_status_ &= 0xF0;
}

std::int64_t Ins8250::character_clocks() const {
  const int data_bits = 5 + (line_control_ & 3);
  const int parity_bits = (line_control_ & 0x08) != 0 ? 1 : 0;
  // Two stop bits, or one and a half with five data bits.
  int half_stop_bits = 2;
  if ((line_control_ & 0x04) != 0) {
    half_stop_bits = data_bits == 5 ? 3 : 4;
  }
  const int half_bits = (1 + data_bits + parity_bits) * 2 + half_stop_bits;
  return static_cast<std::int64_t>(half_bits) * kClocksPerBit / 2 * divisor_;
}

int Ins8250::receive_trigger() const {
  constexpr std::array<int, 4> kTriggers{1, 4, 8, 14};
  return fifos_on() ? kTriggers[fifo_control_ >> 6] : 1;
}

// The sources in the order of their priority.
std::uint8_t Ins8250::interrupt_id() const {
  if ((interrupt_enable_ & kLineInterrupt) != 0 && line_errors_ != 0) {
    return 0x06;
  }
  if ((interrupt_enable_ & kReceivedInterrupt) != 0) {
    if (received_.count >= receive_trigger()) {
      return 0x04;
    }
    if (receive_timeout_) {
      return 0x0C;
    }
  }
  if ((interrupt_enable_ & kTransmitterInterrupt) != 0 && transmitter_interrupt_) {
    return 0x02;
  }
  if ((interrupt_enable_ & kModemInterrupt) != 0 && (modem_status_ & 0x0F) != 0) {
    return 0x00;
  }
  return kNoInterrupt;
}

std::uint8_t Ins8250::line_status() const {
  std::uint8_t status = line_errors_;
  if (received_.count > 0) {
    status |= kDataReady;
  }
  if (waiting_.count == 0) {
    status |= kHoldingEmpty;
    if (!shifting_) {
      status |= kTransmitterEmpty;
    }
  }
  if (fifos_on()) {
    for (int i = 0; i < received_.count; ++i) {
      if (received_.errors[static_cast<std::size_t>((received_.first + i) % kFifoSize)] != 0) {
        status |= kFifoError;
      }
    }
  }
  return status;
}

std::uint8_t Ins8250::peek(int address) const {
  const bool divisor_latch = (line_control_ & kDivisorLatch) != 0;
  switch (address & 7) {
  case 0:
    if (divisor_latch) {
      return static_cast<std::uint8_t>(divisor_);
    }
    return received_.count > 0 ? received_.values[static_cast<std::size_t>(received_.first)] : last_received_;
  case 1:
    return divisor_latch ? static_cast<std::uint8_t>(divisor_ >> 8) : interrupt_enable_;
  case 2: {
    std::uint8_t fifo_bits = 0;
    if (fifos_on()) {
      fifo_bits = model_ == Model::k16550A ? 0xC0 : 0x80;
    }
    return static_cast<std::uint8_t>(interrupt_id() | fifo_bits);
  }
  case 3:
    return line_control_;
  case 4:
    return modem_control_;
  case 5:
    return line_status();
  case 6:
    return modem_status_;
  default:
    return model_ == Model::k8250 ? std::uint8_t{0xFF} : scratch_; // the 8250 has no scratch register
  }
}

std::uint8_t Ins8250::read(int address) {
  const std::uint8_t value = peek(address);
  switch (address & 7) {
  case 0:
    if ((line_control_ & kDivisorLatch) == 0) {
      if (received_.count > 0) {
        last_received_ = received_.pop();
        show_first_errors();
      }
      receive_timeout_ = false;
      timeout_clocks_ = 0;
    }
    break;
  case 2:
    // Asking is what ends the transmitter's interrupt, if that is the one told of.
    if ((value & 0x0F) == 0x02) {
      transmitter_interrupt_ = false;
    }
    break;
  case 5:
    line_errors_ = 0;
    break;
  case 6:
    modem_status_ &= 0xF0;
    break;
  default:
    break;
  }
  return value;
}

void Ins8250::write(int address, std::uint8_t value) {
  switch (address & 7) {
  case 0:
    if ((line_control_ & kDivisorLatch) != 0) {
      divisor_ = static_cast<std::uint16_t>((divisor_ & 0xFF00) | value);
    } else {
      write_transmitter(value);
    }
    break;
  case 1:
    if ((line_control_ & kDivisorLatch) != 0) {
      divisor_ = static_cast<std::uint16_t>((divisor_ & 0x00FF) | (value << 8));
    } else {
      // Enabled while the holding register is empty, the transmitter's interrupt comes at once.
      if ((value & ~interrupt_enable_ & kTransmitterInterrupt) != 0 && waiting_.count == 0) {
        transmitter_interrupt_ = true;
      }
      interrupt_enable_ = value & 0x0F;
    }
    break;
  case 2:
    if (model_ >= Model::k16550) {
      write_fifo_control(value);
    }
    break;
  case 3:
    line_control_ = value;
    break;
  case 4:
    modem_control_ = value & 0x1F;
    update_modem_status();
    break;
  case 5:
    // National's 8250 lets its status registers be written "for factory testing", and the PCjr's BIOS tests the
    // interrupts by it: a set bit asks for its interrupt as the event would.
    if (model_ == Model::k8250) {
      line_errors_ = value & 0x1E;
      if ((value & kDataReady) != 0 && received_.count == 0) {
        received_.push(last_received_, 0);
      }
    }
    break;
  case 6:
    if (model_ == Model::k8250) {
      modem_status_ = static_cast<std::uint8_t>((modem_status_ & 0xF0) | (value & 0x0F));
    }
    break;
  case 7:
    scratch_ = value;
    break;
  default: // the interrupt identification is for reading
    break;
  }
}

void Ins8250::write_fifo_control(std::uint8_t value) {
  // Turned on or off, the FIFOs are emptied. The other bits only count with bit 0 set.
  if (((value ^ fifo_control_) & 1) != 0) {
    received_.clear();
    waiting_.clear();
    receive_timeout_ = false;
  }
  if ((value & 1) == 0) {
    fifo_control_ = 0;
    return;
  }
  if ((value & 2) != 0) {
    received_.clear();
    receive_timeout_ = false;
  }
  if ((value & 4) != 0 && waiting_.count > 0) {
    waiting_.clear();
    transmitter_interrupt_ = true;
  }
  fifo_control_ = value & 0xC9;
}

void Ins8250::write_transmitter(std::uint8_t value) {
  transmitter_interrupt_ = false;
  if (fifos_on()) {
    if (waiting_.count == kFifoSize) {
      return;
    }
  } else {
    waiting_.clear(); // a character not yet on its way is lost
  }
  waiting_.push(value, 0);
}

void Ins8250::start_transmission() {
  shift_value_ = static_cast<std::uint8_t>(waiting_.pop() & (0xFF >> (3 - (line_control_ & 3))));
  shifting_ = true;
  shift_clocks_ += character_clocks();
  if (waiting_.count == 0) {
    transmitter_interrupt_ = true;
  }
}

void Ins8250::finish_transmission() {
  shifting_ = false;
  if (loopback()) {
    const bool sends_break = (line_control_ & 0x40) != 0;
    store_received(sends_break ? std::uint8_t{0} : shift_value_, sends_break ? kBreak | kFramingError : 0);
  } else {
    sent_ = true;
    sent_value_ = shift_value_;
  }
}

void Ins8250::clock(std::int64_t clocks) {
  if (divisor_ == 0) {
    return;
  }
  if (fifos_on() && received_.count > 0 && !receive_timeout_) {
    timeout_clocks_ += clocks;
    receive_timeout_ = timeout_clocks_ >= kTimeoutCharacters * character_clocks();
  }
  if (!shifting_ && waiting_.count > 0) {
    shift_clocks_ = 0;
    start_transmission();
  }
  if (!shifting_) {
    return;
  }
  shift_clocks_ -= clocks;
  while (shifting_ && shift_clocks_ <= 0) {
    finish_transmission();
    if (waiting_.count > 0) {
      start_transmission();
    }
  }
}

std::int64_t Ins8250::next_event() const {
  if (divisor_ == 0) {
    return kNever;
  }
  std::int64_t next = kNever;
  if (shifting_) {
    next = shift_clocks_;
  } else if (waiting_.count > 0) {
    next = 1;
  }
  if (fifos_on() && received_.count > 0 && !receive_timeout_) {
    next = std::min(next, kTimeoutCharacters * character_clocks() - timeout_clocks_);
  }
  return std::max<std::int64_t>(next, 1);
}

bool Ins8250::take_sent(std::uint8_t& value) {
  if (!sent_) {
    return false;
  }
  sent_ = false;
  value = sent_value_;
  return true;
}

void Ins8250::receive(std::uint8_t value, std::uint8_t errors) {
  if (!loopback()) { // the receiver isn't connected to SIN then
    store_received(static_cast<std::uint8_t>(value & (0xFF >> (3 - (line_control_ & 3)))),
                   errors & (kParityError | kFramingError | kBreak));
  }
}

void Ins8250::store_received(std::uint8_t value, std::uint8_t errors) {
  timeout_clocks_ = 0;
  if (fifos_on()) {
    if (received_.count == kFifoSize) {
      line_errors_ |= kOverrun; // the FIFO keeps what it has
      return;
    }
  } else if (received_.count > 0) {
    line_errors_ |= kOverrun; // the new character takes the old one's place
    received_.clear();
  }
  received_.push(value, errors);
  if (received_.count == 1) {
    show_first_errors();
  }
}

// A character's errors show in the line status when it is the next to be read.
void Ins8250::show_first_errors() {
  if (received_.count > 0) {
    std::uint8_t& errors = received_.errors[static_cast<std::size_t>(received_.first)];
    line_errors_ |= errors;
    errors = 0;
  }
}

void Ins8250::set_modem_inputs(const ModemInputs& inputs) {
  inputs_ = inputs;
  update_modem_status();
}

void Ins8250::update_modem_status() {
  std::uint8_t levels = 0;
  if (loopback()) { // the chip's own outputs: RTS, DTR, OUT1 and OUT2
    levels = static_cast<std::uint8_t>(((modem_control_ & 0x02) << 3) | ((modem_control_ & 0x01) << 5) |
                                       ((modem_control_ & 0x0C) << 4));
  } else {
    levels = static_cast<std::uint8_t>((inputs_.clear_to_send ? 0x10 : 0) | (inputs_.data_set_ready ? 0x20 : 0) |
                                       (inputs_.ring_indicator ? 0x40 : 0) | (inputs_.carrier_detect ? 0x80 : 0));
  }
  const int changed = (levels ^ modem_status_) & 0xF0;
  const int ring_ended = changed & modem_status_ & 0x40; // the ring only counts when it stops
  const int deltas = ((changed & 0xB0) | ring_ended) >> 4;
  modem_status_ = static_cast<std::uint8_t>(levels | (modem_status_ & 0x0F) | deltas);
}

void Ins8250::sync_state(emu::StateArchive& archive) {
  archive.section("Ins8250", 1, [&] {
    archive.sync("clear_to_send", inputs_.clear_to_send);
    archive.sync("data_set_ready", inputs_.data_set_ready);
    archive.sync("ring_indicator", inputs_.ring_indicator);
    archive.sync("carrier_detect", inputs_.carrier_detect);
    for (Fifo* fifo : {&received_, &waiting_}) {
      archive.sync_array("fifo_values", std::span(fifo->values));
      archive.sync_array("fifo_errors", std::span(fifo->errors));
      archive.sync("fifo_first", fifo->first);
      archive.sync("fifo_count", fifo->count);
    }
    archive.sync("last_received", last_received_);
    archive.sync("interrupt_enable", interrupt_enable_);
    archive.sync("fifo_control", fifo_control_);
    archive.sync("line_control", line_control_);
    archive.sync("modem_control", modem_control_);
    archive.sync("line_errors", line_errors_);
    archive.sync("modem_status", modem_status_);
    archive.sync("scratch", scratch_);
    archive.sync("divisor", divisor_);
    archive.sync("transmitter_interrupt", transmitter_interrupt_);
    archive.sync("receive_timeout", receive_timeout_);
    archive.sync("timeout_clocks", timeout_clocks_);
    archive.sync("shifting", shifting_);
    archive.sync("shift_value", shift_value_);
    archive.sync("shift_clocks", shift_clocks_);
    archive.sync("sent", sent_);
    archive.sync("sent_value", sent_value_);
  });
}

} // namespace vitrine::devices
