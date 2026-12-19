// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/archimedes/memc.h"

namespace vitrine::cores::archimedes {

Memc::Memc(unsigned ram_bytes) : fitted_(static_cast<unsigned>(std::countr_zero(ram_bytes)) - 19) { reset(); }

void Memc::reset() {
  control_ = 0;
  overlay_ = true;
  low_seen_ = false;
  sound_irq_ = true;
  pending_ = 0;
  internal_ = false;
  rebuild(); // Reset preserves the CAM contents (VLSI p. 4-14).
}

void Memc::select(std::uint32_t address) {
  // Effect of Reset, p. 4-9. First A25:A24=00, then any access with A25 set.
  if (address < 0x01000000) {
    low_seen_ = true;
  } else if (low_seen_ && address >= kPhysical) {
    overlay_ = false;
  }
}

unsigned Memc::logical(std::uint32_t address) const {
  // Figure 7. A11:A10 supply the top two bits for every page size.
  return ((address & 0x007ff000) | ((address & 0xc00) << 13)) >> (12 + size_code());
}

unsigned Memc::physical(unsigned slot) const {
  // Figure 7. At 32 KiB A1 and A2 supply PPN6 and PPN5 respectively.
  switch (size_code()) {
  case 0:
    return slot;
  case 1:
    return (slot >> 1) | ((slot & 1) << 6);
  case 2:
    return (slot >> 2) | ((slot & 3) << 5);
  default:
    return (slot >> 3) | ((slot & 1) << 4) | ((slot & 4) << 3) | ((slot & 2) << 5);
  }
}

void Memc::rebuild() {
  lookup_.fill(kAbort);
  for (unsigned slot = 0; slot < cam_.size(); ++slot) {
    if (cam_[slot] != 0) {
      lookup_[logical(cam_[slot])] = slot;
    }
  }
}

void Memc::program(std::uint32_t address) {
  if (address >= kTranslator) {
    if ((address & 0x80) != 0) { // Slave MEMC select on dual-controller boards
      return;
    }
    const auto slot = address & 127;
    if (cam_[slot] != 0 && lookup_[logical(cam_[slot])] == slot) {
      lookup_[logical(cam_[slot])] = kAbort;
    }
    cam_[slot] = address;
    lookup_[logical(address)] = slot;
    return;
  }
  const auto index = (address >> 17) & 7;
  if (index == Control) {
    const auto previous = size_code();
    control_ = address & 0x1ffc; // Figure 6
    if (previous != size_code()) {
      rebuild();
    }
  } else if (index == SoundPointer) {
    swap_sound();
  } else {
    // Figure 8. A16:A2 are the 16-byte block number.
    buffers_[index] = (address << 2) & kDmaMask;
    if (index == SoundStart) {
      sound_irq_ = false;
    }
  }
}

std::uint32_t Memc::dram(std::uint32_t address) const {
  const auto code = size_code();
  if (code == fitted_) {
    return address & ((0x80000u << code) - 1);
  }
  // Appendix A, figure A-1. During RAM sizing the programmed geometry
  // differs from the wiring. Match row and column pins to the fitted DRAM.
  // Each row lists column RA8/9 followed by row RA2..9. Unconnected pins
  // contribute zero. The common A0..11 need no translation.
  static constexpr unsigned kPins[4][10] = {{0, 0, 12, 13, 14, 15, 16, 17, 18, 0},
                                            {12, 0, 19, 13, 14, 15, 16, 17, 18, 0},
                                            {12, 0, 19, 13, 14, 15, 16, 17, 18, 20},
                                            {12, 13, 19, 21, 14, 15, 16, 17, 18, 20}};
  auto result = address & 0xfff;
  for (unsigned pin = 0; pin < 10; ++pin) {
    const unsigned source = kPins[code][pin];
    const unsigned target = kPins[fitted_][pin];
    if (source != 0 && target != 0) {
      result |= ((address >> source) & 1) << target;
    }
  }
  return result;
}

std::uint32_t Memc::translate(std::uint32_t address, bool user, bool write) const {
  if (address >= kPhysical) {
    return user || address >= kIo ? kAbort : dram(address - kPhysical);
  }
  const unsigned shift = 12 + size_code();
  const auto slot = lookup_[address >> shift];
  if (slot == kAbort) {
    return kAbort;
  }
  // Table 3. OS mode grants one more level of access than user mode.
  const auto protection = (cam_[slot] >> 8) & 3;
  if (user && protection != 0) {
    const bool os = (control_ & kOsMode) != 0;
    if (protection == 1 ? write && !os : write || !os) {
      return kAbort;
    }
  }
  return dram((physical(slot) << shift) | (address & ((1u << shift) - 1)));
}

unsigned Memc::clocks(devices::ArmCycle cycle, std::uint32_t address, bool write) {
  using devices::ArmCycle;
  if (cycle == ArmCycle::I || cycle == ArmCycle::C) {
    internal_ = cycle == ArmCycle::I;
    if (pending_ != 0 && internal_) {
      --pending_; // Internal processor operations overlap DMA (p. 4-20).
    }
    return 1;
  }
  // VLSI p. 4-12. A3:A2=00 forces an N-cycle. An I-cycle can start
  // the next row access early except when A3:A2=11.
  const bool ram = !overlay_ && address < kIo;
  const bool sequential = ram && cycle == ArmCycle::S && (address & 12) != 0 && !internal_;
  const bool merged = ram && internal_ && cycle == ArmCycle::S && (address & 12) != 12 && pending_ == 0;
  internal_ = false;
  if (sequential) {
    return 1;
  }
  const auto wait = pending_;
  pending_ = 0;
  if (ram) {
    return wait + (merged ? 1 : 2);
  }
  if (!write && (overlay_ || address >= kVidc)) {
    // Figure 6, 450/325/200 ns at 8 MHz. The reserved setting falls back to slow ROM.
    constexpr unsigned kRomClocks[] = {4, 3, 2, 4};
    const unsigned shift = overlay_ || address >= kTranslator ? 6 : 4;
    return wait + kRomClocks[(control_ >> shift) & 3];
  }
  return wait + 2; // IOC supplies additional device waits.
}

void Memc::begin_display() {
  video_ = buffers_[VideoInit];
  cursor_ = buffers_[CursorInit];
}

std::uint32_t Memc::video_dma() {
  const auto address = video_;
  video_ = video_ == buffers_[VideoEnd] ? buffers_[VideoStart] : (video_ + 16) & kDmaMask;
  pending_ += kBurstClocks;
  return address;
}

std::uint32_t Memc::cursor_dma() {
  const auto address = cursor_;
  cursor_ = (cursor_ + 16) & kDmaMask;
  pending_ += kBurstClocks;
  return address;
}

void Memc::swap_sound() {
  // Figures 11-15. Without a queued buffer the current one repeats.
  sound_ = buffers_[SoundStart];
  if (!sound_irq_) {
    sound_end_ = buffers_[SoundEnd];
  }
  sound_irq_ = true;
}

std::uint32_t Memc::sound_dma() {
  const auto address = sound_;
  if (sound_ == sound_end_) {
    swap_sound();
  } else {
    sound_ = (sound_ + 16) & kDmaMask;
  }
  pending_ += kBurstClocks;
  return address;
}

void Memc::sync_state(emu::StateArchive& archive) {
  archive.sync("Control", control_);
  archive.sync("Overlay", overlay_);
  archive.sync("LowSeen", low_seen_);
  archive.sync_array("CAM", std::span(cam_));
  archive.sync_array("Buffers", std::span(buffers_));
  archive.sync("Video", video_);
  archive.sync("Cursor", cursor_);
  archive.sync("Sound", sound_);
  archive.sync("SoundEnd", sound_end_);
  archive.sync("SoundIRQ", sound_irq_);
  archive.sync("Pending", pending_);
  archive.sync("Internal", internal_);
  rebuild();
}

} // namespace vitrine::cores::archimedes
