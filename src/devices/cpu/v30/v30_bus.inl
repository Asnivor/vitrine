// SPDX-License-Identifier: MIT AND GPL-3.0-or-later
// Copyright (C) 2026 Daniel Balsom
// Derived from: XTCE-Blue src/core/generated_VX0/GeneratedCpu.h @ 8b6cb28 (see v30.h)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

// The V30's clock, its bus interface unit, and what happens between instructions. Included by v30.h.

#pragma once

#include <algorithm>

#include "common/least.h"

namespace vitrine::devices {

template <class Link, bool kWordBus>
void NecV30<Link, kWordBus>::power_on() {
  regs = {};
  tmpa_ = tmpb_ = tmpc_ = 0;
  index_ = operand_ = count_ = 0;
  cycles_ = 0;
  intr_pin_ = nmi_pin_ = busy_pin_ = hold_pin_ = false;
  reset();
}

template <class Link, bool kWordBus>
void NecV30<Link, kWordBus>::reset() {
  segments = {0, 0xFFFF, 0, 0};
  flags_ = kFixedFlags | kModeFlag;
  mode_writable_ = false;
  start_at(0xFFFF, 0);
  segments[kEs] = segments[kSs] = segments[kDs] = 0;
  started_ = true;
  entry_ = Entry::kReset;
  instruction_ip_ = 0;
  prefetch_suspended_ = true;
}

template <class Link, bool kWordBus>
void NecV30<Link, kWordBus>::start_at(std::uint16_t cs, std::uint16_t ip, std::span<const std::uint8_t> queue) {
  segments[kCs] = cs;
  pc_ = ip;
  fetch_pc_ = ip;
  clear_instruction_state();
  flags_pending_ = false;
  decode_flags_ = flags_;
  segment_shadow_ = false;
  word_ready_ = branch_delay_ = repeat_delay_ = false;
  sequential_ = true;
  write_waited_ = write_lookahead_ = false;
  resume_ = false;
  adjust_ = Alu::kPass;
  entry_ = Entry::kNone;
  interrupt_taken_ = false;
  boundary_ = Entry::kUndecided;
  boundary_trap_ = false;
  boundary_interrupts_ = true;
  instruction_trap_ = trap_pending_ = false;
  halted_ = halt_bus_waiting_ = halt_waking_ = false;
  halt_state_ = TState::kIdle;
  halt_fetch_clocks_ = halt_refill_delay_ = 0;

  t_state_ = TState::kIdle;
  bus_fetch_ = bus_write_ = bus_port_ = bus_acknowledge_ = false;
  bus_bytes_ = bus_segment_ = 0;
  idle_clocks_ = 0;
  request_pending_ = request_queued_ = write_accepted_ = false;
  request_delay_ = reserve_delay_ = queued_delay_ = 0;
  supplying_data_ = false;
  cs_from_operand_ = false;
  pc_read_clock_ = cycles_ - 3;

  queue_ = {};
  queue_head_ = queue_bytes_ = 0;
  pending_fetch_bytes_ = publish_delay_ = 0;
  fetch_delay_ = 0;
  fetch_current_ = false;
  prefetch_suspended_ = false;
  suspend_delay_ = 0;
  flush_wait_ = FlushWait::kNone;
  flush_overlaps_interrupt_ = suspend_after_flush_ = false;
  queue_status_ = queue_status_byte_ = 0;
  next_queue_status_ = next_queue_status_byte_ = 0;

  intr_ = intr_sampled_ = false;
  nmi_pending_ = nmi_sampled_ = nmi_at_retirement_ = false;
  prefix_lock_ = interrupt_lock_ = lock_ = false;
  hold_acknowledged_ = false;
  clock_open_ = false;

  for (const std::uint8_t value : queue.first(std::min<std::size_t>(queue.size(), kQueueSize))) {
    push_queue(value);
    ++fetch_pc_;
  }
  if (queue_bytes_ > 0) {
    fetch_delay_ = 2;
  }
}

// ---- one clock ----

// Everything in a clock that comes before the execution unit's step.
template <class Link, bool kWordBus>
void NecV30<Link, kWordBus>::begin_clock() {
  clock_open_ = true;
  // The decoder samples IF and TF on the edge that writes PSW.
  decode_flags_ = flags_;
  if (flags_pending_) {
    flags_ = next_flags_;
    flags_pending_ = false;
  }
  // LOCK# holds from the clock after its prefix to the next instruction's first byte.
  prefix_lock_ = (prefix_lock_ || (locked_ && prefix_clock_)) && !boundary_has_interrupt();
  intr_ = intr_pin_;

  if (halt_fetch_clocks_ > 0) {
    --halt_fetch_clocks_;
    if (halt_fetch_clocks_ == 0) {
      prefetch_suspended_ = true;
    }
  }
  if (!started_ && (!halted_ || halt_wake_ready())) {
    if (!segment_shadow_) {
      const Entry entry = boundary_interrupt(trap_pending_);
      if (entry != Entry::kNone) {
        // An interrupt chosen in the clock that ended the instruction needs one more to be decoded.
        word_ready_ = boundary_ != Entry::kUndecided && cycles_ - boundary_clock_ != 1;
        begin_interrupt(entry);
      }
    }
    if (halted_ && halt_refill_delay_ > 0) {
      // INT ends a HALT even with IF clear: the program goes on after it.
      halted_ = false;
      prefetch_suspended_ = false;
    }
  }

  queue_status_ = next_queue_status_;
  queue_status_byte_ = next_queue_status_byte_;
  next_queue_status_ = next_queue_status_byte_ = 0;

  // A fetched byte reaches the queue two clocks after its T4.
  if (publish_delay_ > 0) {
    --publish_delay_;
    if (publish_delay_ == 0) {
      publish_prefetch();
    }
  }

  if constexpr (traced()) {
    const bool word = clock_.word;
    clock_ = {};
    clock_.word = word;
  }
  run_bus();

  if (operand_latch_pending_ && read_count_ > 0) {
    latch_operand();
  }

  const bool acknowledging = request_pending_ && active_.acknowledge;
  if (flush_wait_ != FlushWait::kNone) {
    sample_flush_interrupt(end_requested_);
    if (flush_delay_ > 0) {
      --flush_delay_;
    }
    // An interrupt acknowledge that overlaps the old fetch holds the flush for the two idle clocks after its T4. Another
    // transfer only does if it missed following straight on.
    const bool arbitrates = flush_wait_ != FlushWait::kSuspend;
    const bool idle_reset = flush_wait_ == FlushWait::kPostedIdle && idle_clocks_ > 0;
    const bool wait_for_bus =
        acknowledging ? idle_clocks_ < 2 : arbitrates && request_pending_ && idle_clocks_ == 1;
    const bool fetching = t_state_ != TState::kIdle && bus_fetch_;
    if ((flush_delay_ == 0 || idle_reset) && !fetching && !wait_for_bus) {
      flush_wait_ = FlushWait::kNone;
      complete_flush(flush_target_, flush_from_operand_, flush_from_alu_);
      if (arbitrates) {
        fetch_delay_ = greatest(fetch_delay_, static_cast<int>(flush_delay_), flush_from_alu_ ? 1 : 0);
      }
    }
  }
  if (suspend_after_flush_ && flush_wait_ == FlushWait::kNone && !acknowledging) {
    suspend();
    suspend_after_flush_ = false;
  }
}

template <class Link, bool kWordBus>
void NecV30<Link, kWordBus>::end_clock() {
  const bool lock = prefix_lock_ || interrupt_lock_;
  if (lock != lock_) {
    lock_ = lock;
    if constexpr (requires { link_.lock(lock); }) {
      link_.lock(lock);
    }
  }
  if constexpr (traced()) {
    clock_.lock = lock;
    clock_.queue_status = queue_status_;
    clock_.queue_byte = queue_status_byte_;
    link_.trace_clock(clock_);
  }
  if (!request_pending_) {
    write_accepted_ = false;
  }
  nmi_at_retirement_ = nmi_sampled_;
  nmi_sampled_ = nmi_pending_;
  intr_sampled_ = intr_;
  ++cycles_;
  link_.tick();
}

// ---- the bus ----

template <class Link, bool kWordBus>
void NecV30<Link, kWordBus>::run_bus() {
  if (suspend_delay_ > 0) {
    --suspend_delay_;
    if (suspend_delay_ <= 1) {
      prefetch_suspended_ = true;
    }
  }
  // The bus is given out on the delays as they were before this clock.
  const bool fetch_ready = fetch_delay_ == 0;
  if (fetch_delay_ > 0) {
    --fetch_delay_;
  }
  if (request_queued_ && queued_delay_ > 0) {
    --queued_delay_;
  }
  const int request_delay = request_delay_;
  if (request_delay_ > 0) {
    --request_delay_;
  }

  if (t_state_ == TState::kIdle) {
    start_bus_cycle(fetch_ready, request_delay);
    if (t_state_ == TState::kIdle) {
      run_halt_bus();
      // A transfer that couldn't follow straight on waits for two idle clocks.
      if (idle_clocks_ < 2) {
        ++idle_clocks_;
      }
      return;
    }
    halt_state_ = TState::kIdle;
  }
  idle_clocks_ = 0;

  switch (t_state_) {
  case TState::kT1: {
    show_bus();
    const BusCycle kind = bus_acknowledge_ ? BusCycle::kInterruptAcknowledge
                          : bus_fetch_     ? BusCycle::kFetch
                          : bus_port_      ? (bus_write_ ? BusCycle::kIoWrite : BusCycle::kIoRead)
                          : bus_write_     ? BusCycle::kMemoryWrite
                                           : BusCycle::kMemoryRead;
    clock_.status = kind;
    link_.bus_start(kind, bus_address_, bus_bytes_ == 2);
    t_state_ = TState::kT2;
    break;
  }
  case TState::kT2:
    show_bus();
    if (bus_acknowledge_) {
      // BUSLOCK# spans the two acknowledge cycles, T2 to T2.
      interrupt_lock_ = !interrupt_lock_;
    }
    t_state_ = TState::kT3;
    break;
  case TState::kT3:
  case TState::kWait: {
    show_bus();
    if (bus_write_) {
      if (!write_data_ready_) {
        supply_write_data();
      }
      bus_value_ = static_cast<std::uint16_t>(write_data_ >> (bytes_done_ * 8));
      if (bus_bytes_ == 1) {
        bus_value_ &= 0xFF;
      }
    }
    const bool ready = link_.ready();
    clock_.ready = ready;
    if (!ready) {
      t_state_ = TState::kWait;
      return;
    }
    const bool word = bus_bytes_ == 2;
    if (bus_write_) {
      link_.bus_write(bus_port_ ? BusCycle::kIoWrite : BusCycle::kMemoryWrite, bus_address_, bus_value_, word);
      // The microcode can go on from here; the bus unit finishes the cycle alone.
      write_accepted_ = bytes_done_ + bus_bytes_ == active_.bytes;
    } else {
      const BusCycle kind = bus_acknowledge_ ? BusCycle::kInterruptAcknowledge
                            : bus_fetch_     ? BusCycle::kFetch
                            : bus_port_      ? BusCycle::kIoRead
                                             : BusCycle::kMemoryRead;
      bus_value_ = link_.bus_read(kind, bus_address_, word);
      if (!word) {
        bus_value_ &= 0xFF;
      }
    }
    clock_.data = bus_value_;
    clock_.data_valid = true;
    t_state_ = TState::kT4;
    break;
  }
  case TState::kT4:
    show_bus();
    complete_bus_cycle();
    break;
  case TState::kIdle: break;
  }
}

// The pins, for trace_clock().
template <class Link, bool kWordBus>
void NecV30<Link, kWordBus>::show_bus() {
  if constexpr (traced()) {
    constexpr std::array<std::uint8_t, 4> kSegmentStatus = {0, 2, 1, 3};
    clock_.t_state = t_state_;
    clock_.ale = t_state_ == TState::kT1;
    clock_.address = bus_address_;
    clock_.word = bus_bytes_ == 2;
    clock_.segment = kSegmentStatus[bus_segment_];
    if (t_state_ == TState::kT2) {
      clock_.status = bus_acknowledge_ ? BusCycle::kInterruptAcknowledge
                      : bus_fetch_     ? BusCycle::kFetch
                      : bus_port_      ? (bus_write_ ? BusCycle::kIoWrite : BusCycle::kIoRead)
                      : bus_write_     ? BusCycle::kMemoryWrite
                                       : BusCycle::kMemoryRead;
    }
  }
}

// A HALT is announced by one T1 with its own status, and takes no T-states from anything else.
template <class Link, bool kWordBus>
void NecV30<Link, kWordBus>::run_halt_bus() {
  if (halt_bus_waiting_ && cycles_ >= halt_bus_clock_ && idle_clocks_ > 0) {
    halt_bus_waiting_ = false;
    halt_state_ = TState::kT1;
    link_.bus_start(BusCycle::kHalt, bus_address_, false);
  }
  if (halt_state_ == TState::kIdle) {
    return;
  }
  clock_.t_state = halt_state_;
  clock_.ale = halt_state_ == TState::kT1;
  clock_.status = clock_.ale ? BusCycle::kHalt : BusCycle::kPassive;
  halt_state_ =
      halt_state_ == TState::kT4 ? TState::kIdle : static_cast<TState>(static_cast<std::uint8_t>(halt_state_) + 1);
}

template <class Link, bool kWordBus>
void NecV30<Link, kWordBus>::start_bus_cycle(bool fetch_ready, int request_delay) {
  hold_acknowledged_ = hold_pin_ && !prefix_lock_ && !interrupt_lock_;
  if (hold_acknowledged_) {
    return;
  }
  const bool reserved = request_pending_ && request_delay <= reserve_delay_;
  if (request_pending_ && request_delay == 0 && idle_clocks_ != 1) {
    bus_fetch_ = false;
    bus_write_ = active_.write;
    bus_port_ = active_.port;
    bus_acknowledge_ = active_.acknowledge;
    bus_address_ = (active_.base + static_cast<std::uint16_t>(active_.offset + bytes_done_)) &
                   (bus_port_ ? 0xFFFFU : 0xFFFFFU);
    bus_bytes_ = static_cast<std::uint8_t>(transfer_width(bus_address_, active_.bytes - bytes_done_));
    bus_segment_ = active_.segment;
    t_state_ = TState::kT1;
  } else if (fetch_ready && !prefetch_suspended_ && !reserved &&
             queue_bytes_ + pending_fetch_bytes_ <= prefetch_limit(fetch_pc_) && !operand_reserves_bus()) {
    bus_fetch_ = true;
    bus_write_ = bus_port_ = bus_acknowledge_ = false;
    bus_address_ = ((static_cast<std::uint32_t>(segments[kCs]) << 4) + fetch_pc_) & 0xFFFFF;
    bus_bytes_ = static_cast<std::uint8_t>(transfer_width(fetch_pc_));
    bus_segment_ = kCs;
    fetch_current_ = true;
    t_state_ = TState::kT1;
  }
}

template <class Link, bool kWordBus>
void NecV30<Link, kWordBus>::complete_bus_cycle() {
  t_state_ = TState::kIdle;
  if (bus_fetch_) {
    if (fetch_current_) {
      pending_fetch_ = bus_value_;
      pending_fetch_bytes_ = bus_bytes_;
      publish_delay_ = 2;
      fetch_pc_ = static_cast<std::uint16_t>(fetch_pc_ + bus_bytes_);
    }
    return;
  }
  if (!bus_write_) {
    read_data_ = static_cast<std::uint16_t>(read_data_ | (bus_value_ << (bytes_done_ * 8)));
  }
  bytes_done_ = static_cast<std::uint8_t>(bytes_done_ + bus_bytes_);
  if (bytes_done_ != active_.bytes) {
    return;
  }
  if (!bus_write_) {
    reads_[static_cast<std::size_t>((read_head_ + read_count_) & 3)] = read_data_;
    ++read_count_;
  }
  request_pending_ = false;
  if (!request_queued_) {
    return;
  }
  request_queued_ = false;
  if (queued_forward_) {
    // A write queued before the read that gives its data was done (MOVS, INS and OUTS).
    latch_operand();
    queued_data_ = operand_;
    queued_data_ready_ = true;
  }
  begin_request(queued_, queued_delay_);
  reserve_delay_ = 1;
  if (active_.write && queued_data_ready_) {
    write_data_ = queued_data_;
    write_data_ready_ = true;
    operand_valid_ = false;
    supplying_data_ = false;
  }
}

// ---- transfers for the execution unit ----

template <class Link, bool kWordBus>
void NecV30<Link, kWordBus>::request(Space space, bool write, int delay) {
  // An address and data that have both been ready for two clocks have crossed to the bus unit already.
  if (delay == 2 && write && index_pending_ && cycles_ - index_clock_ >= 2 && operand_valid_ &&
      cycles_ - operand_clock_ >= 2) {
    --delay;
  }
  index_pending_ = false;
  const std::uint8_t segment = space == Space::kExtra          ? std::uint8_t{kEs}
                               : space == Space::kStack        ? std::uint8_t{kSs}
                               : segment_override_ != 0xFF     ? segment_override_
                                                               : default_segment_;
  Transfer transfer;
  if (space == Space::kPort) {
    transfer.segment = kCs; // S4:S3 show "code or none"
    transfer.port = !vector_access_;
  } else {
    transfer.base = static_cast<std::uint32_t>(segments[segment]) << 4;
    transfer.segment = segment;
  }
  transfer.offset = index_;
  transfer.bytes = word_ ? 2 : 1;
  transfer.write = write;

  if (request_pending_) {
    queued_ = transfer;
    queued_delay_ = delay;
    queued_data_ = operand_;
    queued_data_ready_ = write && operand_valid_;
    queued_forward_ = write && !active_.write && !operand_valid_;
    if (write) {
      operand_valid_ = false;
    }
    request_queued_ = true;
    supplying_data_ = false;
    return;
  }
  begin_request(transfer, delay);
}

template <class Link, bool kWordBus>
void NecV30<Link, kWordBus>::begin_request(const Transfer& transfer, int delay) {
  active_ = transfer;
  // A fetch can still start while the request crosses, unless a write comes in the step after another's wait.
  const bool reserve_early = transfer.write && write_accepted_ && write_lookahead_;
  request_delay_ = delay;
  reserve_delay_ = delay > 0 && !reserve_early ? delay - 1 : delay;
  write_accepted_ = false;
  bytes_done_ = 0;
  read_data_ = 0;
  write_data_ready_ = false;
  request_pending_ = true;
  if (!transfer.write) {
    supplying_data_ = false;
  } else if (operand_valid_) {
    supply_write_data();
  } else {
    supplying_data_ = true;
  }
}

template <class Link, bool kWordBus>
void NecV30<Link, kWordBus>::supply_write_data() {
  write_data_ = operand_;
  write_data_ready_ = true;
  operand_valid_ = false;
  supplying_data_ = false;
}

template <class Link, bool kWordBus>
void NecV30<Link, kWordBus>::latch_operand() {
  if (read_count_ > 0) {
    operand_latch_pending_ = false;
    operand_ = reads_[static_cast<std::size_t>(read_head_)];
    operand_valid_ = true;
    operand_clock_ = cycles_;
    read_head_ = (read_head_ + 1) & 3;
    --read_count_;
  }
}

// ---- the queue ----

template <class Link, bool kWordBus>
void NecV30<Link, kWordBus>::push_queue(std::uint8_t value) {
  queue_[static_cast<std::size_t>((queue_head_ + queue_bytes_) % kQueueSize)] = value;
  ++queue_bytes_;
}

template <class Link, bool kWordBus>
void NecV30<Link, kWordBus>::publish_prefetch() {
  for (int i = 0; i < pending_fetch_bytes_; ++i) {
    push_queue(static_cast<std::uint8_t>(pending_fetch_ >> (i * 8)));
  }
  pending_fetch_bytes_ = publish_delay_ = 0;
}

template <class Link, bool kWordBus>
std::uint8_t NecV30<Link, kWordBus>::take_queue_byte(bool first, bool delayed_status) {
  const std::uint8_t value = queue_[static_cast<std::size_t>(queue_head_)];
  queue_head_ = (queue_head_ + 1) % kQueueSize;
  --queue_bytes_;
  // Fetching starts again on the read that makes room, counting the bytes on their way.
  const int coming = t_state_ != TState::kIdle && bus_fetch_ && fetch_current_ ? bus_bytes_ : 0;
  if (queue_bytes_ + pending_fetch_bytes_ + coming ==
      prefetch_limit(static_cast<std::uint32_t>(fetch_pc_ + coming))) {
    const bool shown_in_t4 = delayed_status && coming > 0 && t_state_ == TState::kT4;
    const int publish = shown_in_t4 ? 3 : publish_delay_;
    fetch_delay_ = std::max(fetch_delay_, std::max(delayed_status ? 1 : 0, publish) + 1);
  }
  ++pc_;
  queue_status_ = first ? 1 : 3;
  queue_status_byte_ = value;
  return value;
}

template <class Link, bool kWordBus>
std::uint8_t NecV30<Link, kWordBus>::microcode_queue_byte() {
  if (queue_bytes_ == 0 && publish_delay_ == 1) {
    publish_prefetch();
  }
  // The pins show this read a clock later.
  const std::uint8_t status = queue_status_;
  const std::uint8_t byte = queue_status_byte_;
  const std::uint8_t value = take_queue_byte(false, true);
  next_queue_status_ = queue_status_;
  next_queue_status_byte_ = queue_status_byte_;
  queue_status_ = status;
  queue_status_byte_ = byte;
  return value;
}

// SUSP: the bus unit stops fetching two clocks later, and says so a clock after that.
template <class Link, bool kWordBus>
void NecV30<Link, kWordBus>::suspend() {
  halt_bus_waiting_ = false;
  if (flush_wait_ != FlushWait::kNone && flush_overlaps_interrupt_) {
    suspend_after_flush_ = true;
  } else {
    suspend_delay_ = 3;
  }
}

// The last step of a jump can choose an interrupt while the flush waits for the old fetch.
template <class Link, bool kWordBus>
void NecV30<Link, kWordBus>::sample_flush_interrupt(bool end) {
  if (end && !request_pending_ && !vector_access_) {
    sample_boundary(false);
  }
}

template <class Link, bool kWordBus>
bool NecV30<Link, kWordBus>::flush_ready(bool end, bool needs_operand) {
  sample_flush_interrupt(end);
  if (flush_wait_ != FlushWait::kNone) {
    return false;
  }
  if (!needs_operand && (!end || boundary_has_interrupt())) {
    return true;
  }
  return suspend_delay_ == 0 && (!prefetch_suspended_ || t_state_ == TState::kIdle || !bus_fetch_);
}

template <class Link, bool kWordBus>
void NecV30<Link, kWordBus>::flush(std::uint16_t target, bool from_operand, bool from_alu, bool end) {
  pc_ = target;
  const bool needs_suspend = suspend_delay_ == 0 && !prefetch_suspended_;
  const bool posted = !end && !from_operand;
  const bool fetching = t_state_ != TState::kIdle && bus_fetch_;
  const bool overlap_interrupt = end && !from_operand && boundary_has_interrupt() &&
                                 (!needs_suspend || fetching || boundary_ != Entry::kInterrupt);
  const bool wait_for_suspend = !needs_suspend && overlap_interrupt && (suspend_delay_ > 0 || fetching);
  if (!needs_suspend && !posted && !wait_for_suspend) {
    complete_flush(target, from_operand, from_alu);
    return;
  }
  if (needs_suspend) {
    suspend();
  }
  flush_overlaps_interrupt_ = overlap_interrupt;
  if (wait_for_suspend) {
    flush_wait_ = FlushWait::kSuspend;
    flush_delay_ = suspend_delay_;
  } else {
    flush_wait_ = posted && idle_clocks_ > 0 ? FlushWait::kPostedIdle : FlushWait::kArbitration;
    flush_delay_ = end ? 2 : 3;
    if (end && from_alu) {
      --flush_delay_;
    }
  }
  flush_target_ = target;
  flush_from_operand_ = from_operand;
  flush_from_alu_ = from_alu;
}

template <class Link, bool kWordBus>
void NecV30<Link, kWordBus>::complete_flush(std::uint16_t target, bool from_operand, bool from_alu) {
  from_operand = from_operand || (cs_from_operand_ && cycles_ - cs_clock_ < 3);
  cs_from_operand_ = false;
  queue_head_ = queue_bytes_ = 0;
  pending_fetch_bytes_ = publish_delay_ = 0;
  fetch_pc_ = target;
  fetch_current_ = false;
  prefetch_suspended_ = false;
  suspend_delay_ = 0;
  // A target that comes from memory, or from an addition to a PC that was only just read, arrives later.
  const bool late_pc = from_alu && cycles_ - pc_read_clock_ < 3;
  fetch_delay_ = from_operand ? 2 : late_pc ? 1 : 0;
  if (from_operand || (late_pc && idle_clocks_ <= 1)) {
    next_queue_status_ = 2;
  } else {
    queue_status_ = 2;
  }
}

// ---- interrupts, HALT and the end of an instruction ----

template <class Link, bool kWordBus>
typename NecV30<Link, kWordBus>::Entry NecV30<Link, kWordBus>::select_interrupt(bool nmi, bool intr,
                                                                                bool trap) const {
  if (nmi) {
    return Entry::kNmi;
  }
  if (intr && boundary_interrupts_ && (decode_flags_ & x86::kInterrupt) != 0) {
    return Entry::kInterrupt;
  }
  return trap ? Entry::kTrap : Entry::kNone;
}

template <class Link, bool kWordBus>
typename NecV30<Link, kWordBus>::Entry NecV30<Link, kWordBus>::boundary_interrupt(bool trap) const {
  if (halted_ && !trap) {
    return select_interrupt(nmi_pending_, intr_, false);
  }
  return boundary_ != Entry::kUndecided ? boundary_ : select_interrupt(nmi_at_retirement_, intr_sampled_, trap);
}

template <class Link, bool kWordBus>
void NecV30<Link, kWordBus>::latch_boundary(Entry entry) {
  boundary_ = entry;
  boundary_trap_ = (decode_flags_ & x86::kTrap) != 0;
  boundary_clock_ = cycles_;
}

// The decoder settles on an interrupt as soon as there is one, but on an ordinary instruction only once it has a byte.
template <class Link, bool kWordBus>
void NecV30<Link, kWordBus>::sample_boundary(bool opcode_ready) {
  if (boundary_ != Entry::kUndecided || segment_shadow_) {
    return;
  }
  const Entry entry = select_interrupt(nmi_sampled_, intr_, instruction_trap_);
  if (entry != Entry::kNone || opcode_ready) {
    latch_boundary(entry);
  }
}

template <class Link, bool kWordBus>
bool NecV30<Link, kWordBus>::decode_trap() const {
  return native_mode() && (boundary_ != Entry::kUndecided ? boundary_trap_ : (decode_flags_ & x86::kTrap) != 0);
}

template <class Link, bool kWordBus>
void NecV30<Link, kWordBus>::begin_interrupt(Entry entry) {
  prefix_lock_ = false;
  clear_instruction_state();
  instruction_ip_ = pc_;
  started_ = true;
  entry_ = entry;
  boundary_interrupts_ = true;
  native_ = true;
  // With TF set, INT 1 comes after this interrupt's entry and before its handler's first instruction.
  instruction_trap_ = entry != Entry::kTrap && decode_trap();
  trap_pending_ = false;
  boundary_ = Entry::kUndecided;
  if (entry == Entry::kNmi) {
    nmi_pending_ = nmi_sampled_ = nmi_at_retirement_ = false;
  }
  halted_ = false;
  word_ = true;
}

template <class Link, bool kWordBus>
void NecV30<Link, kWordBus>::enter_halt() {
  halted_ = true;
  if (!instruction_trap_) {
    halt_bus_waiting_ = true;
    halt_bus_clock_ = cycles_ + 2;
  }
  // A fetch already chosen can still start.
  const bool publishing = pending_fetch_bytes_ > 0 && t_state_ == TState::kIdle;
  const bool back_to_back = idle_clocks_ == 0 && fetch_delay_ == 0;
  halt_fetch_clocks_ = publishing && !back_to_back ? 1 : 3;
  halt_refill_delay_ = 0;
  halt_waking_ = false;
  retire();
  sample_halt_wake(nmi_sampled_);
}

template <class Link, bool kWordBus>
void NecV30<Link, kWordBus>::sample_halt_wake(bool nmi_at_decode) {
  if (intr_ && halt_refill_delay_ == 0) {
    if (t_state_ == TState::kT3 || t_state_ == TState::kWait) {
      halt_refill_delay_ = 3;
    } else if (t_state_ == TState::kT4 || (t_state_ == TState::kIdle && idle_clocks_ == 0)) {
      halt_refill_delay_ = 2;
    } else {
      halt_refill_delay_ = 1;
    }
  }
  if (halt_refill_delay_ > 0 || trap_pending_ || nmi_pending_) {
    // NMI alone takes a clock longer.
    const std::uint64_t wake = cycles_ + (halt_refill_delay_ > 0 || trap_pending_ || nmi_at_decode ? 2 : 3);
    if (!halt_waking_ || wake < halt_wake_clock_) {
      halt_waking_ = true;
      halt_wake_clock_ = wake;
    }
  }
}

template <class Link, bool kWordBus>
bool NecV30<Link, kWordBus>::halt_wake_ready() {
  if (!trap_pending_) {
    sample_halt_wake(false);
  }
  if (!halt_waking_ || cycles_ < halt_wake_clock_) {
    return false;
  }
  if (halt_refill_delay_ > 0) {
    halt_bus_waiting_ = false;
    halt_fetch_clocks_ = 0;
    if (prefetch_suspended_) {
      prefetch_suspended_ = false;
      fetch_delay_ = std::max(fetch_delay_, static_cast<int>(halt_refill_delay_));
    }
  }
  return true;
}

template <class Link, bool kWordBus>
void NecV30<Link, kWordBus>::clear_instruction_state() {
  extended_ = locked_ = vector_access_ = false;
  repeat_prefix_ = prefix_count_ = 0;
  segment_override_ = 0xFF;
  default_segment_ = kDs;
  end_requested_ = started_ = busy_at_end_ = false;
  operand_write_prepared_ = false;
  operand_valid_ = write_data_ready_ = false;
  operand_latch_pending_ = false;
  index_pending_ = false;
  read_count_ = read_head_ = 0;
  decoded_alu_ = Alu::kPass;
  // XLAT uses the addition of A and B that every instruction starts with.
  set_alu(Alu::kAdd, Temp::kA);
}

template <class Link, bool kWordBus>
void NecV30<Link, kWordBus>::retire() {
  trap_pending_ = instruction_trap_;
  if (segment_shadow_) {
    boundary_ = Entry::kUndecided;
  }
  clear_instruction_state();
}

// Called in the clock of an instruction's last step, which the next one's decoding overlaps if nothing is in the way.
template <class Link, bool kWordBus>
void NecV30<Link, kWordBus>::finish() {
  const bool overlaps = !busy_at_end_ && !request_pending_ && !write_accepted_ && queue_status_ == 0 &&
                        next_queue_status_ == 0;
  if (overlaps && queue_bytes_ > 0 && flush_wait_ == FlushWait::kNone && boundary_ == Entry::kUndecided &&
      !segment_shadow_) {
    latch_boundary(boundary_interrupt(instruction_trap_));
  }
  const auto blocked = [this] {
    return request_pending_ || (flush_wait_ != FlushWait::kNone && !flush_overlaps_interrupt_);
  };
  if (write_accepted_ || blocked()) {
    do {
      execution_clock();
    } while (blocked());
    retire();
    return;
  }
  retire();
  if (overlaps && (segment_shadow_ || boundary_interrupt(trap_pending_) == Entry::kNone)) {
    (void)load_opcode();
  }
}

// Takes the next instruction's first byte, if it is there.
template <class Link, bool kWordBus>
bool NecV30<Link, kWordBus>::load_opcode() {
  if (queue_bytes_ == 0 || queue_status_ != 0) {
    return false;
  }
  prefix_lock_ = false;
  instruction_ip_ = pc_;
  started_ = true;
  entry_ = Entry::kNone;
  segment_shadow_ = false;
  boundary_interrupts_ = true;
  native_ = native_mode();
  instruction_trap_ = decode_trap();
  boundary_ = Entry::kUndecided;
  opcode_ = take_queue_byte(true, false);
  return true;
}

template <class Link, bool kWordBus>
void NecV30<Link, kWordBus>::load_next() {
  while (!started_) {
    execution_clock();
    if (started_ || halted_) {
      return; // an interrupt's entry, or another clock of a HALT
    }
    (void)load_opcode();
  }
}

// ---- savestates ----

template <class Link, bool kWordBus>
void NecV30<Link, kWordBus>::sync_state(emu::StateArchive& archive) {
  const auto sync_transfer = [&archive](const char* name, Transfer& transfer) {
    archive.section(name, 1, [&] {
      archive.sync("base", transfer.base);
      archive.sync("offset", transfer.offset);
      archive.sync("bytes", transfer.bytes);
      archive.sync("segment", transfer.segment);
      archive.sync("write", transfer.write);
      archive.sync("port", transfer.port);
      archive.sync("acknowledge", transfer.acknowledge);
    });
  };
  const auto sync_operand = [&archive](const char* name, Operand& operand) {
    archive.section(name, 1, [&] {
      archive.sync("kind", operand.kind);
      archive.sync("index", operand.index);
    });
  };
  archive.section("NecV30", 1, [&] {
    archive.sync_array("regs", std::span(regs));
    archive.sync_array("segments", std::span(segments));
    archive.sync("pc", pc_);
    archive.sync("flags", flags_);
    archive.sync("next_flags", next_flags_);
    archive.sync("flags_pending", flags_pending_);
    archive.sync("decode_flags", decode_flags_);
    archive.sync("mode_writable", mode_writable_);
    archive.sync("tmpa", tmpa_);
    archive.sync("tmpb", tmpb_);
    archive.sync("tmpc", tmpc_);
    archive.sync("index", index_);
    archive.sync("operand", operand_);
    archive.sync("count", count_);
    archive.sync("operand_valid", operand_valid_);
    archive.sync("index_pending", index_pending_);
    archive.sync("operand_latch_pending", operand_latch_pending_);
    archive.sync("index_clock", index_clock_);
    archive.sync("operand_clock", operand_clock_);
    archive.sync("cs_clock", cs_clock_);
    archive.sync("pc_read_clock", pc_read_clock_);
    archive.sync("cs_from_operand", cs_from_operand_);
    archive.sync("opcode", opcode_);
    archive.sync("modrm", modrm_);
    archive.sync("extended", extended_);
    archive.sync("native", native_);
    archive.sync("word", word_);
    archive.sync("to_register", to_register_);
    sync_operand("first", first_);
    sync_operand("second", second_);
    archive.sync("decoded_alu", decoded_alu_);
    archive.sync("repeat_prefix", repeat_prefix_);
    archive.sync("segment_override", segment_override_);
    archive.sync("default_segment", default_segment_);
    archive.sync("prefix_count", prefix_count_);
    archive.sync("locked", locked_);
    archive.sync("address", address_);
    archive.sync("displacement_bytes", displacement_bytes_);
    archive.sync("displacement", displacement_);
    archive.sync("displacement_stalled", displacement_stalled_);
    archive.sync("address_delay", address_delay_);
    archive.sync("operand_write_prepared", operand_write_prepared_);
    archive.sync("vector_access", vector_access_);
    archive.sync("segment_shadow", segment_shadow_);
    archive.sync("word_ready", word_ready_);
    archive.sync("branch_delay", branch_delay_);
    archive.sync("repeat_delay", repeat_delay_);
    archive.sync("sequential", sequential_);
    archive.sync("write_waited", write_waited_);
    archive.sync("write_lookahead", write_lookahead_);
    archive.sync("end_requested", end_requested_);
    archive.sync("busy_at_end", busy_at_end_);
    archive.sync("resume", resume_);
    archive.sync("alu", alu_);
    archive.sync("alu_source", alu_source_);
    archive.sync("alu_writes_flags", alu_writes_flags_);
    archive.sync("alu_zero", alu_zero_);
    archive.sync("alu_flags", alu_flags_);
    archive.sync("alu_flag_mask", alu_flag_mask_);
    archive.sync("previous_b", previous_b_);
    archive.sync("adjust", adjust_);
    archive.sync("adjust_carry", adjust_carry_);
    archive.sync("adjust_auxiliary", adjust_auxiliary_);
    archive.sync("divide_negative", divide_negative_);
    archive.sync("divide_high", divide_high_);
    archive.sync("absolute_negative", absolute_negative_);
    archive.sync("result_negative", result_negative_);
    archive.sync("started", started_);
    archive.sync("entry", entry_);
    archive.sync("interrupt_taken", interrupt_taken_);
    archive.sync("instruction_ip", instruction_ip_);
    archive.sync("boundary", boundary_);
    archive.sync("boundary_trap", boundary_trap_);
    archive.sync("boundary_interrupts", boundary_interrupts_);
    archive.sync("boundary_clock", boundary_clock_);
    archive.sync("instruction_trap", instruction_trap_);
    archive.sync("trap_pending", trap_pending_);
    archive.sync("prefix_clock", prefix_clock_);
    archive.sync("halted", halted_);
    archive.sync("halt_bus_waiting", halt_bus_waiting_);
    archive.sync("halt_bus_clock", halt_bus_clock_);
    archive.sync("halt_waking", halt_waking_);
    archive.sync("halt_wake_clock", halt_wake_clock_);
    archive.sync("halt_state", halt_state_);
    archive.sync("halt_fetch_clocks", halt_fetch_clocks_);
    archive.sync("halt_refill_delay", halt_refill_delay_);
    archive.sync("t_state", t_state_);
    archive.sync("bus_fetch", bus_fetch_);
    archive.sync("bus_write", bus_write_);
    archive.sync("bus_port", bus_port_);
    archive.sync("bus_acknowledge", bus_acknowledge_);
    archive.sync("bus_bytes", bus_bytes_);
    archive.sync("bus_segment", bus_segment_);
    archive.sync("bus_address", bus_address_);
    archive.sync("bus_value", bus_value_);
    archive.sync("idle_clocks", idle_clocks_);
    sync_transfer("active", active_);
    sync_transfer("queued", queued_);
    archive.sync("request_pending", request_pending_);
    archive.sync("request_queued", request_queued_);
    archive.sync("write_accepted", write_accepted_);
    archive.sync("request_delay", request_delay_);
    archive.sync("reserve_delay", reserve_delay_);
    archive.sync("queued_delay", queued_delay_);
    archive.sync("bytes_done", bytes_done_);
    archive.sync("read_data", read_data_);
    archive.sync("write_data", write_data_);
    archive.sync("queued_data", queued_data_);
    archive.sync("write_data_ready", write_data_ready_);
    archive.sync("queued_data_ready", queued_data_ready_);
    archive.sync("queued_forward", queued_forward_);
    archive.sync("supplying_data", supplying_data_);
    archive.sync_array("reads", std::span(reads_));
    archive.sync("read_head", read_head_);
    archive.sync("read_count", read_count_);
    archive.sync_array("queue", std::span(queue_));
    archive.sync("queue_head", queue_head_);
    archive.sync("queue_bytes", queue_bytes_);
    archive.sync("fetch_pc", fetch_pc_);
    archive.sync("pending_fetch", pending_fetch_);
    archive.sync("pending_fetch_bytes", pending_fetch_bytes_);
    archive.sync("publish_delay", publish_delay_);
    archive.sync("fetch_delay", fetch_delay_);
    archive.sync("fetch_current", fetch_current_);
    archive.sync("prefetch_suspended", prefetch_suspended_);
    archive.sync("suspend_delay", suspend_delay_);
    archive.sync("flush_wait", flush_wait_);
    archive.sync("flush_overlaps_interrupt", flush_overlaps_interrupt_);
    archive.sync("suspend_after_flush", suspend_after_flush_);
    archive.sync("flush_from_operand", flush_from_operand_);
    archive.sync("flush_from_alu", flush_from_alu_);
    archive.sync("flush_delay", flush_delay_);
    archive.sync("flush_target", flush_target_);
    archive.sync("queue_status", queue_status_);
    archive.sync("queue_status_byte", queue_status_byte_);
    archive.sync("next_queue_status", next_queue_status_);
    archive.sync("next_queue_status_byte", next_queue_status_byte_);
    archive.sync("intr_pin", intr_pin_);
    archive.sync("nmi_pin", nmi_pin_);
    archive.sync("busy_pin", busy_pin_);
    archive.sync("hold_pin", hold_pin_);
    archive.sync("intr", intr_);
    archive.sync("intr_sampled", intr_sampled_);
    archive.sync("nmi_pending", nmi_pending_);
    archive.sync("nmi_sampled", nmi_sampled_);
    archive.sync("nmi_at_retirement", nmi_at_retirement_);
    archive.sync("prefix_lock", prefix_lock_);
    archive.sync("interrupt_lock", interrupt_lock_);
    archive.sync("lock", lock_);
    archive.sync("hold_acknowledged", hold_acknowledged_);
    archive.sync("clock_open", clock_open_);
    archive.sync("cycles", cycles_);
  });
}

} // namespace vitrine::devices
