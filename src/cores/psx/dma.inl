// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
#pragma once

namespace vitrine::cores::psx {

template <class Bus> unsigned Dma::step(Bus& bus, std::uint64_t now, Interrupts& interrupts) {
  unsigned best = 8;
  unsigned index = 0;
  for (unsigned left = on_; left != 0; left &= left - 1) {
    const auto i = static_cast<unsigned>(std::countr_zero(left));
    const auto setting = (priority_ >> (4 * i)) & 15;
    const auto& candidate = channels_[i];
    if ((setting & 8) == 0 || (setting & 7) > best || now < candidate.resume) {
      continue;
    }
    if (candidate.mode() == kReserved || (candidate.mode() == kSlice && (candidate.control & kChop) != 0)) {
      continue;
    }
    // DREQ is sampled at the beginning of each block, including each list node.
    if (candidate.words == 0 && (candidate.control & kTrigger) == 0 &&
        (i == kOtc || !bus.dma_request(i, candidate.output()))) {
      continue;
    }
    if (candidate.mode() == kBurst && (candidate.control & (kTrigger | kPause)) == (kTrigger | kPause)) {
      continue;
    }
    best = setting & 7; // Equal priority favours the higher channel number.
    index = i;
  }
  if (best == 8) {
    return 0;
  }

  auto& transfer = channels_[index];
  const bool first = transfer.words == 0;
  if (index == kGpu && transfer.output() && !bus.gpu_fifo_space()) {
    return 0;
  }
  if (transfer.words == 0) {
    transfer.cursor = transfer.address & ~3u;
    if ((transfer.control & kPause) == 0) {
      transfer.control &= ~kTrigger;
    }
  }
  if (transfer.cursor >= bus.dma_limit()) {
    interrupt_ |= 0x8000; // Bus error, including malformed list pointers.
    complete(index, true, interrupts);
    update_irq(interrupts);
    return 1;
  }
  if (transfer.words == 0) {
    if (transfer.mode() == kList) {
      // Each node opens a new DRAM burst. Only the payload benefits
      // from sequential one-clock reads.
      constexpr unsigned kHeaderCycles = 5;
      const auto header = bus.dma_load(transfer.cursor);
      transfer.words = header >> 24;
      transfer.next = header & kEnd;
      transfer.cursor = (transfer.cursor + 4) & kEnd;
      if (transfer.words == 0) {
        transfer.address = transfer.next;
        // Arbitrate between list nodes, even if an empty node points to
        // itself. The CPU can still stop such chains (dma/chain-looping).
        transfer.resume = now + kHeaderCycles + 1;
        complete(index, transfer.next == kEnd, interrupts);
      }
      return kHeaderCycles;
    }
    transfer.words = transfer.block & 0xffff;
    if (transfer.words == 0) {
      transfer.words = 65536;
    }
  }

  if (index == kOtc) {
    const auto link = transfer.words == 1 ? kEnd : (transfer.cursor - 4) & kEnd;
    bus.dma_store(transfer.cursor, link);
  } else if (transfer.output()) {
    bus.dma_send(index, bus.dma_load(transfer.cursor));
  } else {
    const unsigned dest = index == kMdecOut ? bus.mdec_destination(transfer.cursor) : transfer.cursor;
    bus.dma_store(dest, bus.dma_receive(index));
  }
  const auto cycles = bus.dma_cycles(index, first && transfer.mode() == kSlice);
  advance(index, now + cycles, interrupts);
  if (transfer.mode() == kList && transfer.words == 0) {
    transfer.resume = now + cycles + 1;
  }
  return cycles;
}

} // namespace vitrine::cores::psx
