// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
#include "devices/sound/psx_spu/psx_spu.h"

#include <algorithm>

namespace vitrine::devices {
namespace {

// 24 halfword transfer slots per 768-clock sample. Their exact placement
// among voice fetches is still an approximation.
constexpr unsigned kSlot = 32;
constexpr unsigned kInterrupt = 0x40;

} // namespace

bool PsxSpu::busy() const {
  return mode() == kRead ? count_ < fifo_.size() : mode() != kStop && count_ != 0;
}

bool PsxSpu::request(bool write) const {
  return write ? mode() == kWrite && count_ == 0 : mode() == kRead && count_ == fifo_.size();
}

unsigned PsxSpu::read(unsigned offset) const {
  if (offset == kStatus) {
    return ((capture_ & 256) << 3) | (applied_ & 63) | (irq_ ? kInterrupt : 0) | (request(true) ? 0x180u : 0u) |
           (request(false) ? 0x280u : 0u) | (busy() ? 0x400u : 0u);
  }
  return registers_[(offset & 1023) >> 1];
}

void PsxSpu::write(unsigned offset, unsigned value) {
  registers_[(offset & 1023) >> 1] = static_cast<std::uint16_t>(value);
  switch (offset) {
  case 0x1a2:
    reverb_address_ = 0;
    break;
  case 0x188:
  case 0x18a:
    key_on_ |= value << ((offset & 2) * 8);
    break;
  case 0x18c:
  case 0x18e:
    key_off_ |= value << ((offset & 2) * 8);
    break;
  case kAddress:
    cursor_ = (value & 0xffff) << 2;
    break;
  case kData:
    push(value);
    break;
  case kControl:
    control_delay_ = kSlot;
    if ((value & kInterrupt) == 0) {
      irq_ = false;
    }
    break;
  }
}

void PsxSpu::apply() {
  const unsigned next = registers_[kControl / 2];
  if (((next ^ applied_) & 0x30) != 0) {
    if (mode() == kRead) {
      count_ = 0; // Discard prefetched words on leaving read mode.
    } else if (mode() != kStop && count_ != 0) {
      // Finish the pending write before acknowledging the mode change.
      control_delay_ = kSlot;
      return;
    }
    phase_ = 0;
  }
  applied_ = next;
}

void PsxSpu::push(unsigned half) {
  if (count_ < fifo_.size()) {
    fifo_[(head_ + count_) & 31] = static_cast<std::uint16_t>(half);
    ++count_;
  }
}

unsigned PsxSpu::pop() {
  if (count_ == 0) {
    return 0xffff;
  }
  const unsigned half = fifo_[head_];
  head_ = (head_ + 1) & 31;
  --count_;
  return half;
}

void PsxSpu::dma_write(unsigned word) {
  push(word);
  push(word >> 16);
}

unsigned PsxSpu::dma_read() {
  const unsigned low = pop();
  return low | (pop() << 16);
}

bool PsxSpu::watches() const { return (registers_[kControl / 2] & 0x8040) == 0x8040; }

void PsxSpu::check_irq(unsigned address) {
  if (watches() && (address >> 2) == registers_[kIrqAddress / 2]) {
    irq_ = true;
  }
}

void PsxSpu::transfer() {
  check_irq(cursor_);
  if (mode() == kRead) {
    push(ram_[cursor_]);
  } else {
    ram_[cursor_] = static_cast<std::uint16_t>(pop());
  }
  cursor_ = (cursor_ + 1) & 0x3ffff;
}

unsigned PsxSpu::quiet() const {
  const unsigned control = control_delay_ == 0 ? ~0u : control_delay_;
  // A transfer interrupts only as it passes the address asked for.
  return busy() && watches() ? std::min(control, kSlot - phase_) : control;
}

unsigned PsxSpu::until_request() const {
  if (request(true) || request(false)) {
    return 0;
  }
  const unsigned control = control_delay_ == 0 ? ~0u : control_delay_;
  const auto left = static_cast<unsigned>(mode() == kRead ? fifo_.size() - count_ : count_);
  return busy() ? std::min(control, left * kSlot - phase_) : control;
}

void PsxSpu::advance(unsigned clocks) {
  while (clocks != 0) {
    unsigned span = control_delay_ == 0 ? clocks : std::min(clocks, control_delay_);
    if (busy()) {
      span = std::min(span, kSlot - phase_);
      phase_ += span;
      if (phase_ == kSlot) {
        phase_ = 0;
        transfer();
      }
    }
    if (control_delay_ != 0) {
      control_delay_ -= span;
      if (control_delay_ == 0) {
        apply();
      }
    }
    clocks -= span;
  }
}

void PsxSpu::sync_state(emu::StateArchive& archive) {
  archive.section("SPU", 2, [&] {
    archive.sync("noise", noise_);
    archive.sync("noise_timer", noise_timer_);
    archive.sync("capture", capture_);
    archive.sync_array("send", std::span(send_));
    archive.sync_array("wet", std::span(wet_));
    archive.sync("tap", tap_);
    archive.sync("reverb_address", reverb_address_);
    archive.sync("key_on", key_on_);
    archive.sync("key_off", key_off_);
    archive.sync_array("sweep", std::span(sweep_));
    for (auto& voice : voices_) {
      archive.sync_array("samples", std::span(voice.samples));
      archive.sync("address", voice.address);
      archive.sync("pitch", voice.pitch);
      archive.sync("flags", voice.flags);
      archive.sync("counter", voice.counter);
      archive.sync("stage", voice.stage);
      archive.sync("decoded", voice.decoded);
    }
    archive.sync_array("ram", std::span(ram_));
    archive.sync_array("registers", std::span(registers_));
    archive.sync_array("fifo", std::span(fifo_));
    archive.sync("head", head_);
    archive.sync("count", count_);
    archive.sync("cursor", cursor_);
    archive.sync("applied", applied_);
    archive.sync("control_delay", control_delay_);
    archive.sync("phase", phase_);
    archive.sync("irq", irq_);
  });
}

} // namespace vitrine::devices
