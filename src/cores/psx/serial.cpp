// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
#include "cores/psx/serial.h"
#include "cores/psx/ports.h"

#include <algorithm>

namespace vitrine::cores::psx {

unsigned Serial::period() const {
  constexpr unsigned kFactors[] = {1, 1, 16, 64};
  return std::max(1u, baud_ * kFactors[mode_ & 3]);
}

void Serial::start() {
  if (link_ || countdown_ != 0 || !full_ || (control_ & 1) == 0) {
    return;
  }
  full_ = false;
  shifting_ = holding_;
  const unsigned bits = 5 + ((mode_ >> 2) & 3) + ((mode_ >> 4) & 1);
  countdown_ = bits * period();
}

void Serial::update(Interrupts& interrupts) {
  interrupts.line(link_ ? Interrupts::kSerial : Interrupts::kPad, irq_);
}

unsigned Serial::read(unsigned port, unsigned width) {
  switch (port) {
  case kData: {
    unsigned result = 0;
    for (unsigned i = 0; i < 4; ++i) {
      const unsigned byte = i < count_ ? fifo_[(head_ + i) & 7] : 255;
      result |= byte << (8 * i);
    }
    // Halfword reads preview the next byte but consume only one.
    const auto consumed = std::min(count_, width == 4 ? 4u : 1u);
    head_ = (head_ + consumed) & 7;
    count_ -= consumed;
    return result;
  }
  case kStatus: {
    const unsigned ready = full_ || link_ ? 0 : countdown_ == 0 ? 5 : 1;
    const unsigned timer = countdown_ == 0 ? 0 : (countdown_ - 1) % period();
    return ready | (count_ == 0 ? 0u : 2u) | (irq_ ? 0x200u : 0u) |
           (ack_ && ack_ <= 100 ? 0x80u : 0u) | (timer << 11);
  }
  case kMode:
    return mode_ | (control_ << 16);
  case kBaud:
    return baud_ << 16;
  default:
    return 0;
  }
}

void Serial::write(unsigned port, unsigned value, unsigned mask, Interrupts& interrupts) {
  switch (port) {
  case kData:
    if ((mask & 255) != 0) {
      holding_ = static_cast<std::uint8_t>(value);
      full_ = true;
    }
    break;
  case kMode:
    if ((mask & 0xffff) != 0) {
      mode_ = value & (link_ ? 0xffu : 0x13fu);
    }
    if ((mask >> 16) != 0) {
      const unsigned command = value >> 16;
      if (ports_ && ((command & 0x42) != 2 || ((command ^ control_) & 0x2000) != 0)) {
        ports_->deselect();
        ack_ = 0;
      }
      control_ = command & (link_ ? 0x1fafu : 0x3f07u);
      if ((command & 0x10) != 0) {
        irq_ = ack_ != 0 && ack_ <= 100 && (control_ & 0x1000) != 0;
      }
      if ((command & 0x40) != 0) {
        control_ = 0;
        mode_ = 0;
        countdown_ = 0;
        full_ = false;
        head_ = 0;
        count_ = 0;
        irq_ = false;
      }
    }
    break;
  case kBaud:
    if ((mask >> 16) != 0) {
      baud_ = value >> 16;
    }
    break;
  }
  start();
  update(interrupts);
}

unsigned Serial::quiet() const {
  const unsigned byte = countdown_ == 0 ? ~0u : countdown_;
  return ack_ > 100 ? std::min(byte, ack_ - 100) : byte;
}

void Serial::advance(unsigned clocks, Interrupts& interrupts) {
  while (clocks && (countdown_ || ack_)) {
    const auto span = countdown_ ? std::min(countdown_, clocks) : clocks;
    clocks -= span;
    if (ack_ > 100 && span >= ack_ - 100 && (control_ & 0x1000) != 0) {
      irq_ = true;
      update(interrupts);
    }
    ack_ -= std::min(ack_, span);
    if (!countdown_ || countdown_ > span) {
      countdown_ -= std::min(countdown_, span);
      continue;
    }
    countdown_ = 0;
    if ((control_ & 6) != 0) { // Selected pad or receiver enabled.
      count_ = std::min(8u, count_ + 1);
      const auto reply = ports_ && (control_ & 2) != 0
                             ? ports_->transfer((control_ >> 13) & 1, shifting_)
                             : Ports::Reply{};
      fifo_[(head_ + count_ - 1) & 7] = static_cast<std::uint8_t>(reply.value);
      if (reply.ack) {
        ack_ = 338 + 100; // Approximate device response delay and DSR pulse.
      }
      const unsigned threshold = 1u << ((control_ >> 8) & 3);
      if ((control_ & 0x800) != 0 && count_ == threshold) {
        irq_ = true;
      }
    }
    if ((control_ & 0x400) != 0) {
      irq_ = true;
    }
    update(interrupts);
    start();
  }
}

void Serial::sync_state(emu::StateArchive& archive) {
  archive.section(link_ ? "sio1" : "sio0", 2, [&] {
    archive.sync("ack", ack_);
    archive.sync("mode", mode_);
    archive.sync("control", control_);
    archive.sync("baud", baud_);
    archive.sync("countdown", countdown_);
    archive.sync_array("fifo", std::span(fifo_));
    archive.sync("head", head_);
    archive.sync("count", count_);
    archive.sync("holding", holding_);
    archive.sync("shifting", shifting_);
    archive.sync("full", full_);
    archive.sync("irq", irq_);
  });
}

} // namespace vitrine::cores::psx
