// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/archimedes/ioc.h"

#include <span>

namespace vitrine::cores::archimedes {

void Ioc::advance(unsigned clocks) {
  phase_ += clocks;
  const unsigned ticks = phase_ / 4; // RCLK/4, 2 MHz on the A310
  phase_ %= 4;
  if (ticks == 0) {
    return;
  }
  for (unsigned i = 0; i < 4; ++i) {
    auto& remaining = counter_[i];
    if (remaining == 0) {
      continue;
    }
    if (remaining > ticks) {
      remaining -= ticks;
      continue;
    }
    // VLSI pp. 6-11 to 6-12. Interval timers interrupt at zero. The baud
    // generators include an extra reload tick in their output period.
    const auto period = reload_[i] + (i >= 2 ? 1u : 0u);
    remaining = period == 0 ? 0 : period - (ticks - remaining) % period;
    if (i < 2) {
      status_a_ |= static_cast<std::uint8_t>(Timeout0 << i);
    }
  }
  if (tx_ticks_ != 0) {
    if (ticks >= tx_ticks_) {
      tx_ticks_ = 0;
      sent_ = true;
      status_b_ |= TxEmpty;
    } else {
      tx_ticks_ -= ticks;
    }
  }
}

void Ioc::flyback(bool active) {
  if (active && !flyback_) {
    status_a_ |= Flyback; // IR is edge triggered, separate from the control register pin
  }
  flyback_ = active;
}

void Ioc::index(bool high) {
  if (if_line_ && !high) {
    status_a_ |= PrinterAck; // MAME acorn_ioc.cpp if_w: set on the falling edge
  }
  if_line_ = high;
}

void Ioc::sound(bool active) { status_b_ = static_cast<std::uint8_t>((status_b_ & ~Sound) | (active ? Sound : 0)); }

void Ioc::floppy(bool data, bool interrupt, bool super_io) {
  // A5000 routes FINTR to IL4 and FDRQ to FH0 (aa310.cpp, aa5000).
  if (super_io) {
    status_b_ = static_cast<std::uint8_t>((status_b_ & ~SuperIoFloppy) | (interrupt ? SuperIoFloppy : 0));
    interrupt = false;
  }
  status_f_ = static_cast<std::uint8_t>((status_f_ & ~3) | (data ? FloppyData : 0) | (interrupt ? FloppyInterrupt : 0));
}

void Ioc::hard_disk(bool interrupt) {
  status_b_ = static_cast<std::uint8_t>((status_b_ & ~HardDisk) | (interrupt ? HardDisk : 0));
}

void Ioc::pins(std::uint8_t value) {
  inputs_ = value;
  // Figure 9. C3..C5 double as active low fast interrupt inputs.
  status_f_ = static_cast<std::uint8_t>((status_f_ & ~0x38) | (~(inputs_ & outputs_) & 0x38));
}

void Ioc::receive(std::uint8_t value) {
  rx_ = value;
  status_b_ |= RxFull;
}

int Ioc::transmitted() {
  if (!sent_) {
    return -1;
  }
  sent_ = false;
  return tx_;
}

std::uint8_t Ioc::read(unsigned offset) {
  if (offset >= Timer0 && offset < Timer3 + 16) {
    const auto index = (offset - Timer0) / 16;
    return static_cast<std::uint8_t>(latched_[index] >> ((offset & 4) != 0 ? 8 : 0));
  }
  switch (offset) {
  case Control:
    return static_cast<std::uint8_t>((outputs_ & inputs_) | (if_line_ ? 0x40 : 0) | (flyback_ ? 0x80 : 0));
  case Serial:
    status_b_ &= static_cast<std::uint8_t>(~RxFull);
    return rx_;
  case StatusA:
    return status_a_;
  case StatusB:
    return status_b_;
  case StatusF:
    return status_f_;
  case MaskA:
    return mask_a_;
  case MaskB:
    return mask_b_;
  case MaskF:
    return mask_f_;
  case RequestA:
    return status_a_ & mask_a_;
  case RequestB:
    return status_b_ & mask_b_;
  case RequestF:
    return status_f_ & mask_f_;
  default:
    return 0xff;
  }
}

void Ioc::write(unsigned offset, std::uint8_t value) {
  if (offset >= Timer0 && offset < Timer3 + 16) {
    const auto index = (offset - Timer0) / 16;
    auto& reload = reload_[index];
    switch (offset & 12) {
    case Low:
      reload = (reload & 0xff00) | value;
      break;
    case High:
      reload = (reload & 255) | (static_cast<unsigned>(value) << 8);
      break;
    case Go:
      counter_[index] = reload + (index >= 2 ? 1u : 0u);
      break;
    case Latch:
      latched_[index] = counter_[index];
      break;
    }
    return;
  }
  switch (offset) {
  case Control:
    outputs_ = value & 0x3f; // Open drain. A one releases the corresponding pin.
    pins(inputs_);
    break;
  case Serial:
    tx_ = value;
    sent_ = false;
    status_b_ &= static_cast<std::uint8_t>(~TxEmpty);
    tx_ticks_ = 11 * 32 * (reload_[3] + 1); // 8N2, KART divider (p. 6-12)
    break;
  case RequestA:
    status_a_ &= static_cast<std::uint8_t>(~(value & 0x7c)); // Figure 10, edge sources only
    break;
  case MaskA:
    mask_a_ = value;
    break;
  case MaskB:
    mask_b_ = value;
    break;
  case MaskF:
    mask_f_ = value;
    break;
  }
}

void Ioc::sync_state(emu::StateArchive& archive) {
  archive.sync_array("Reload", std::span(reload_));
  archive.sync_array("Counter", std::span(counter_));
  archive.sync_array("Latched", std::span(latched_));
  archive.sync("Phase", phase_);
  archive.sync("StatusA", status_a_);
  archive.sync("StatusB", status_b_);
  archive.sync("StatusF", status_f_);
  archive.sync("MaskA", mask_a_);
  archive.sync("MaskB", mask_b_);
  archive.sync("MaskF", mask_f_);
  archive.sync("Outputs", outputs_);
  archive.sync("Inputs", inputs_);
  archive.sync("Flyback", flyback_);
  archive.sync("IndexLine", if_line_);
  archive.sync("Rx", rx_);
  archive.sync("Tx", tx_);
  archive.sync("TxTicks", tx_ticks_);
  archive.sync("Sent", sent_);
}

} // namespace vitrine::cores::archimedes
