// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
#include "cores/psx/dma.h"

namespace vitrine::cores::psx {
namespace {

constexpr unsigned kMaster = 0x800000, kBusError = 0x8000, kFlags = 0x7f000000;

} // namespace

Dma::Dma() {
  channels_[kOtc].control = 2; // The ordering table always runs backwards.
}

bool Dma::draws_or_decodes() const {
  for (unsigned i = 0; i < channels_.size(); ++i) {
    if ((channels_[i].control & kBusy) != 0 && i != kGpu && i != kOtc && i != kMdecIn && i != kMdecOut) {
      return false;
    }
  }
  return true;
}

std::uint64_t Dma::next(std::uint64_t now) const {
  auto first = ~std::uint64_t{0};
  for (const auto& channel : channels_) {
    if ((channel.control & kBusy) != 0 && channel.resume > now) {
      first = std::min(first, channel.resume);
    }
  }
  return first;
}

bool Dma::active() const {
  for (const auto& channel : channels_) {
    if ((channel.control & kBusy) != 0) {
      return true;
    }
  }
  return false;
}

std::uint32_t Dma::read(unsigned offset) const {
  switch (offset) {
  case kPriority:
    return priority_;
  case kInterrupt:
    return interrupt_;
  case 0x78:
    return 0x7ffac68b; // Unidentified reset values in psx-spx DMA Channels.
  case 0x7c:
    return 0x00fffff7;
  }
  if (offset >= kPriority) {
    return 0;
  }
  const auto& transfer = channels_[offset >> 4];
  switch (offset & 15) {
  case kAddress:
    return transfer.address;
  case kBlock:
    return transfer.block;
  case kControl:
    return transfer.control;
  default:
    return 0;
  }
}

void Dma::write(unsigned offset, std::uint32_t value, std::uint32_t mask, Interrupts& interrupts) {
  const auto merged = (read(offset) & ~mask) | (value & mask);
  if (offset == kPriority) {
    priority_ = merged;
  } else if (offset == kInterrupt) {
    // The high byte acknowledges individual flags by writing ones.
    interrupt_ = (merged & 0x00ff807f) | (interrupt_ & kFlags & ~(value & mask));
    update_irq(interrupts);
  } else if (offset < kPriority) {
    const auto index = offset >> 4;
    auto& transfer = channels_[index];
    switch (offset & 15) {
    case kAddress:
      transfer.address = merged & kEnd;
      break;
    case kBlock:
      transfer.block = merged;
      break;
    case kControl:
      if ((transfer.control & kBusy) == 0 || (merged & kBusy) == 0) {
        transfer.words = 0;
        transfer.resume = 0;
        transfer.window = 0;
      }
      transfer.control = index == kOtc ? (merged & 0x51000000) | 2 : merged & 0x71770703;
      break;
    }
  }
}

void Dma::update_irq(Interrupts& interrupts) {
  // DICR channel enables affect creation of flags. Once latched, only the
  // master enable gates their contribution to IRQ3.
  const bool pending = (interrupt_ & kBusError) != 0 || ((interrupt_ & kMaster) != 0 && (interrupt_ & kFlags) != 0);
  interrupt_ = (interrupt_ & 0x7fffffff) | (pending ? 0x80000000u : 0u);
  interrupts.line(Interrupts::kDma, pending);
}

void Dma::complete(unsigned index, bool done, Interrupts& interrupts) {
  if (done) {
    channels_[index].control &= ~(kBusy | kTrigger);
  }
  const unsigned enables = kMaster | (1u << (16 + index));
  if ((done || (interrupt_ & (1u << index)) != 0) && (interrupt_ & enables) == enables) {
    interrupt_ |= 1u << (24 + index);
    update_irq(interrupts);
  }
}

void Dma::advance(unsigned index, std::uint64_t end, Interrupts& interrupts) {
  auto& transfer = channels_[index];
  const auto mode = transfer.mode();
  transfer.cursor = ((transfer.control & 2) != 0 ? transfer.cursor - 4 : transfer.cursor + 4) & kEnd;
  --transfer.words;
  if (mode == kBurst && (transfer.control & kChop) != 0) {
    transfer.address = transfer.cursor;
    transfer.block = (transfer.block & 0xffff0000) | transfer.words;
    ++transfer.window;
    if (transfer.window == (1u << ((transfer.control >> 16) & 7))) {
      transfer.window = 0;
      transfer.resume = end + (1ull << ((transfer.control >> 20) & 7));
    }
  }
  if (transfer.words != 0) {
    return;
  }
  if (mode == kSlice) {
    transfer.address = transfer.cursor;
    transfer.block -= 0x10000;
    complete(index, (transfer.block >> 16) == 0, interrupts);
  } else if (mode == kList) {
    transfer.address = transfer.next;
    complete(index, transfer.next == kEnd, interrupts);
  } else {
    complete(index, true, interrupts);
  }
}

void Dma::sync_state(emu::StateArchive& archive) {
  archive.section("Dma", 1, [&] {
    archive.sync("priority", priority_);
    archive.sync("interrupt", interrupt_);
    for (auto& channel : channels_) {
      archive.sync("address", channel.address);
      archive.sync("block", channel.block);
      archive.sync("control", channel.control);
      archive.sync("cursor", channel.cursor);
      archive.sync("next", channel.next);
      archive.sync("words", channel.words);
      archive.sync("window", channel.window);
      archive.sync("resume", channel.resume);
    }
  });
}

} // namespace vitrine::cores::psx
