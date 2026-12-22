// SPDX-License-Identifier: MIT AND GPL-3.0-or-later
// Copyright (C) 2025-2026 Andrew Jenner, Daniel Balsom
// Derived from: XTCE-Blue src/core/generated_808X/GeneratedCpu.h @ 8b6cb28 (github.com/dbalsom/XTCE-Blue)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors (see i8086.h).

// The 8086's bus interface unit: the T-states, the prefetch queue, and the EU's requests. Included by i8086.h.

#pragma once

namespace vitrine::devices {

template <class Link, bool kWordBus>
void I808x<Link, kWordBus>::power_on() {
  regs.fill(0);
  segments.fill(0);
  cycles_ = 0;
  intr_line_ = false;
  nmi_line_ = false;
  busy_line_ = false;
  hold_line_ = false;
  reset();
}

template <class Link, bool kWordBus>
void I808x<Link, kWordBus>::reset() {
  start_at(0xFFFF, 0, {});
  set_flags(0);
  nmi_latched_ = false;
  nmi_clocks_ = 0;
  prefetching_ = false; // the reset routine starts the first fetch
  entry_ = Entry::kReset;
}

template <class Link, bool kWordBus>
void I808x<Link, kWordBus>::start_at(std::uint16_t cs, std::uint16_t ip, std::span<const std::uint8_t> queue) {
  segments[kCs] = cs;
  fetch_segment_ = cs;
  next_ip_ = ip;
  fetch_ip_ = ip;
  queue_head_ = 0;
  queue_bytes_ = 0;
  for (const std::uint8_t value : queue) {
    push_queue(value);
  }
  queue_filled_ = queue_bytes_ >= (kWordBus ? 5 : 4);
  queue_status_ = 0;
  queue_status_byte_ = 0;

  t_state_ = TState::kIdle;
  next_t_state_ = TState::kIdle;
  status_ = BusCycle::kPassive;
  last_status_ = BusCycle::kPassive;
  wait_ = Wait::kNone;
  transfer_pending_ = false;
  prefetching_ = true;
  flushing_ = false;
  fetch_done_ = false;
  after_t4_.fill(false);
  halt_cycle_ = false;
  halt_blocks_prefetch_ = false;
  lock_starting_ = false;
  lock_ = false;
  acknowledge_lock_ = false;
  hold_acknowledged_ = false;

  eu_flags_pending_ = false;
  flag_opcode_ = 0;
  opcode_ = 0;
  overlapped_ = false;
  after_prefix_ = false;
  interrupt_taken_ = false;
  entry_ = Entry::kNone;
  boundary_checked_ = false;
  inhibit_next_ = false;
  trap_pending_ = false;
  halted_ = false;
  halt_starting_ = false;
  repeat_loop_ = Repeat::kNo;
  opcode_loaded_ = false;
  begin_clock();
}

// ---- One clock -----------------------------------------------------------------------------------------------------

// F takes what the EU sent it in the last clock, then the decoder's own flag instructions act.
template <class Link, bool kWordBus>
void I808x<Link, kWordBus>::settle_flags() {
  if (eu_flags_pending_) {
    flags_ = eu_flags_;
    eu_flags_pending_ = false;
  }
  // The loader still sees IF as it was before this STI or CLI, except that CLI holds INTR off as soon as it is decoded
  // (Ken Shirriff, "Reverse-engineering the interrupt circuitry in the Intel 8086 processor").
  interrupts_enabled_ = (flags_ & x86::kInterrupt) != 0 && opcode_ != 0xFA;
  switch (flag_opcode_) {
  case 0: return;
  case 0xF5: flags_ ^= x86::kCarry; break;                            // CMC
  case 0xF8: flags_ &= static_cast<std::uint16_t>(~x86::kCarry); break; // CLC
  case 0xF9: flags_ |= x86::kCarry; break;                            // STC
  case 0xFA: flags_ &= static_cast<std::uint16_t>(~x86::kInterrupt); break; // CLI
  case 0xFB: flags_ |= x86::kInterrupt; break;                        // STI
  case 0xFC: flags_ &= static_cast<std::uint16_t>(~x86::kDirection); break; // CLD
  default: flags_ |= x86::kDirection; break;                          // STD
  }
  flag_opcode_ = 0;
}

// The first half of a clock: the lines are sampled and the BIU does this T-state's work. The EU's step follows.
template <class Link, bool kWordBus>
void I808x<Link, kWordBus>::begin_clock() {
  const bool data_state = t_state_ == TState::kT3 || t_state_ == TState::kWait;
  ready_ = data_state ? link_.ready() : true;

  // NMI is latched once it has been high for two clocks.
  if (!nmi_line_) {
    nmi_clocks_ = 0;
  } else if (nmi_clocks_ < 2) {
    ++nmi_clocks_;
    if (nmi_clocks_ == 2) {
      nmi_latched_ = true;
    }
  }
  settle_flags();
  interrupt_waiting_ = nmi_latched_ || trap_pending_ ||
                       (intr_line_ && (flags_ & x86::kInterrupt) != 0 && !inhibit_next_);

  if constexpr (traced()) {
    clock_ = {};
    clock_.t_state = t_state_;
    clock_.ready = ready_;
    clock_.queue_status = queue_status_;
    clock_.queue_byte = queue_status_byte_;
    clock_.lock = lock_ || acknowledge_lock_;
  }
  queue_status_ = 0;
  queue_status_byte_ = 0;

  after_t4_[2] = after_t4_[1];
  after_t4_[1] = after_t4_[0];
  after_t4_[0] = false;
  // The BIU's adder takes CS before the EU's write of this clock.
  fetch_segment_ = segments[kCs];
  fetch_done_ = false;
  next_t_state_ = t_state_;
  run_bus_state();

  // The queue-full latch holds fetching off until there is room for the bus's width again; when the queue was nearly
  // full it is only looked at once the bus has been idle for a moment after a fetch.
  if (queue_filled_ && t_state_ == TState::kIdle && queue_bytes_ < (kWordBus ? 5 : 4)) {
    const bool after_fetch = last_status_ == BusCycle::kFetch;
    if (queue_bytes_ < 3 || !after_fetch || !after_t4_[1]) {
      queue_filled_ = false;
    }
  }

  const bool halt_decoded = opcode_ == 0xF4;
  halt_cycle_ = halt_decoded && halt_starting_ && t_state_ == TState::kIdle && status_ == BusCycle::kPassive;
  // A fetch that finishes as HLT is left can't be followed by another until two clocks after its T4.
  halt_blocks_prefetch_ =
      halt_decoded || (halt_blocks_prefetch_ && (after_t4_[0] || after_t4_[1] || after_t4_[2]));

  if (lock_starting_) {
    lock_starting_ = false;
    lock_ = true;
    if constexpr (requires { link_.lock(true); }) {
      link_.lock(true);
    }
  }
}

// The second half: a fetched byte or word goes into the queue, and the bus's next cycle is chosen.
template <class Link, bool kWordBus>
void I808x<Link, kWordBus>::end_clock() {
  if (fetch_done_) {
    push_queue(static_cast<std::uint8_t>(read_data_));
    if (fetched_word_) {
      push_queue(static_cast<std::uint8_t>(read_data_ >> 8));
    }
  }
  if (halt_cycle_) {
    status_ = BusCycle::kHalt;
  }

  hold_acknowledged_ = false;
  if (next_t_state_ == TState::kIdle) {
    if (hold_line_ && !lock_ && !acknowledge_lock_) {
      hold_acknowledged_ = true; // the bus is another master's until HOLD falls
    } else if (status_ != BusCycle::kPassive) {
      next_t_state_ = TState::kT1;
      if (status_ == BusCycle::kFetch) {
        address_ = ((static_cast<std::uint32_t>(fetch_segment_) << 4) + fetch_ip_) & 0xFFFFF;
        bus_word_ = kWordBus && (address_ & 1) == 0;
      }
    }
  }
  if (can_prefetch()) {
    status_ = BusCycle::kFetch;
    space_ = Space::kData;
    bus_segment_ = kCs;
  }
  if (flushing_) {
    flushing_ = false;
    prefetching_ = true;
  }

  t_state_ = next_t_state_;
  ++cycles_;
  if constexpr (traced()) {
    clock_.lock = lock_ || acknowledge_lock_;
    link_.trace_clock(clock_);
  }
  link_.tick();
}

template <class Link, bool kWordBus>
void I808x<Link, kWordBus>::run_bus_state() {
  const BusCycle status = status_;
  constexpr std::array<std::uint8_t, 4> kSegmentStatus = {0, 2, 1, 3}; // ES, CS, SS, DS as S4:S3 give them
  const bool writing = status == BusCycle::kMemoryWrite || status == BusCycle::kIoWrite;
  switch (t_state_) {
  case TState::kIdle: return;

  case TState::kT1:
    if (status == BusCycle::kHalt) {
      // HALT is announced in one T1, with no transfer after it.
      halt_starting_ = false;
      last_status_ = BusCycle::kHalt;
      status_ = BusCycle::kPassive;
      next_t_state_ = TState::kIdle;
    } else {
      latched_address_ = address_;
      latched_word_ = bus_word_;
      multiplexed_bus_ = static_cast<std::uint16_t>(address_);
      link_.bus_start(status, address_, bus_word_);
      next_t_state_ = TState::kT2;
    }
    if constexpr (traced()) {
      clock_.ale = true;
      clock_.address = address_;
      clock_.word = bus_word_;
      clock_.status = status;
    }
    return;

  case TState::kT2:
    segment_status_ = space_ == Space::kNone ? std::uint8_t{2} : kSegmentStatus[bus_segment_];
    if (writing) {
      multiplexed_bus_ = (latched_address_ & 1) != 0
                             ? static_cast<std::uint16_t>((write_data_ << 8) | (write_data_ >> 8))
                             : write_data_;
    }
    if (status == BusCycle::kInterruptAcknowledge) {
      acknowledge_lock_ = !acknowledge_lock_; // LOCK# is low from the first INTA cycle's T2 to the second's
      if constexpr (requires { link_.lock(true); }) {
        link_.lock(acknowledge_lock_);
      }
    }
    if constexpr (traced()) {
      clock_.status = status;
    }
    next_t_state_ = TState::kT3;
    break;

  case TState::kT3:
  case TState::kWait:
    if (status == BusCycle::kFetch && queue_bytes_ + (bus_word_ ? 2 : 1) >= (kWordBus ? 5 : 4)) {
      queue_filled_ = true;
    }
    if (!ready_) {
      if constexpr (traced()) {
        clock_.status = status;
      }
      next_t_state_ = TState::kWait;
      break;
    }
    fetched_word_ = bus_word_;
    if (writing) {
      read_data_ = kWordBus ? write_data_ : static_cast<std::uint16_t>(write_data_ & 0xFF);
      written_data_ = write_data_;
    } else {
      read_data_ = link_.bus_read(status, latched_address_, latched_word_);
    }
    if constexpr (traced()) {
      clock_.data = latched_word_ ? read_data_ : static_cast<std::uint16_t>(read_data_ & 0xFF);
      clock_.data_valid = true;
    }
    if constexpr (kWordBus) {
      if (bus_word_) {
        multiplexed_bus_ = read_data_;
      } else if ((latched_address_ & 1) != 0) {
        // An odd byte is on the upper lane, and the BIU exchanges the two.
        multiplexed_bus_ = static_cast<std::uint16_t>((multiplexed_bus_ & 0x00FF) | (read_data_ << 8));
        read_data_ = static_cast<std::uint16_t>((multiplexed_bus_ << 8) | (multiplexed_bus_ >> 8));
      } else {
        multiplexed_bus_ = static_cast<std::uint16_t>((multiplexed_bus_ & 0xFF00) | (read_data_ & 0x00FF));
        read_data_ = multiplexed_bus_;
      }
    }
    last_status_ = status;
    status_ = BusCycle::kPassive;
    next_t_state_ = TState::kT4;
    break;

  case TState::kT4:
    if (last_status_ == BusCycle::kMemoryWrite || last_status_ == BusCycle::kIoWrite) {
      link_.bus_write(last_status_, latched_address_,
                      latched_word_ ? written_data_ : static_cast<std::uint16_t>(written_data_ & 0xFF), latched_word_);
    }
    fetch_done_ = last_status_ == BusCycle::kFetch;
    after_t4_[0] = true;
    next_t_state_ = TState::kIdle;
    break;
  }
  if constexpr (traced()) {
    clock_.segment = segment_status_;
  }
}

// ---- The EU's requests ---------------------------------------------------------------------------------------------

template <class Link, bool kWordBus>
void I808x<Link, kWordBus>::start_transfer(BusCycle memory_kind, BusCycle port_kind, Space space, Adjust adjust) {
  transfer_kind_ = port_ ? port_kind : memory_kind;
  transfer_space_ = space;
  adjust_ = adjust;
  const bool data_state = t_state_ == TState::kT3 || t_state_ == TState::kWait;
  wait_ = data_state || can_prefetch() ? Wait::kDelayTwo : Wait::kDelayOne;
  if (t_state_ == TState::kT4 || t_state_ == TState::kIdle) {
    status_ = BusCycle::kPassive; // a fetch that had not reached T1 gives way
  }
  transfer_pending_ = true;
}

template <class Link, bool kWordBus>
void I808x<Link, kWordBus>::read(Space space, Adjust adjust) {
  start_transfer(BusCycle::kMemoryRead, BusCycle::kIoRead, space, adjust);
  wait();
}

template <class Link, bool kWordBus>
void I808x<Link, kWordBus>::write(Space space, Adjust adjust) {
  start_transfer(BusCycle::kMemoryWrite, BusCycle::kIoWrite, space, adjust);
  wait();
}

template <class Link, bool kWordBus>
void I808x<Link, kWordBus>::acknowledge_interrupt() {
  start_transfer(BusCycle::kInterruptAcknowledge, BusCycle::kInterruptAcknowledge, Space::kNone, Adjust::kKeep);
  wait();
}

// The EU's clock while it waits for the BIU.
template <class Link, bool kWordBus>
void I808x<Link, kWordBus>::wait_step() {
  switch (wait_) {
  case Wait::kNone: return;

  case Wait::kSuspend:
    if (t_state_ == TState::kT4) {
      wait_ = Wait::kNone;
    }
    return;

  case Wait::kCorrect:
    if (status_ == BusCycle::kPassive && t_state_ != TState::kT4 && !after_t4_[0]) {
      fetch_ip_ = static_cast<std::uint16_t>(fetch_ip_ - queue_bytes_);
      queue_bytes_ = 0;
      wait_ = Wait::kNone;
    }
    return;

  case Wait::kDelayTwo:
    if (ready_ || (t_state_ != TState::kT3 && t_state_ != TState::kWait)) {
      wait_ = Wait::kDelayOne;
    }
    return;

  case Wait::kDelayOne:
    if (t_state_ != TState::kT4) {
      wait_ = Wait::kFirstStart;
    }
    return;

  case Wait::kFirstStart:
    if (status_ != BusCycle::kPassive) {
      return;
    }
    write_data_ = operand_;
    space_ = transfer_space_;
    switch (transfer_space_) {
    case Space::kExtra: bus_segment_ = kEs; break;
    case Space::kStack: bus_segment_ = kSs; break;
    case Space::kData: bus_segment_ = overridden_ ? override_ : address_segment_; break;
    case Space::kNone: break;
    }
    address_ = bus_address(indirect_);
    bus_word_ = kWordBus && word_ && (address_ & 1) == 0;
    status_ = transfer_kind_;
    wait_ = Wait::kFirstDone;
    return;

  case Wait::kFirstDone:
    if (!word_ || bus_word_) {
      transfer_pending_ = false;
    }
    if (status_ != BusCycle::kPassive) {
      return;
    }
    write_data_ = static_cast<std::uint16_t>((operand_ >> 8) | (operand_ << 8));
    operand_ = read_data_;
    if (!word_ || bus_word_) {
      transfer_done(0);
      return;
    }
    operand_ &= 0x00FF;
    address_ = bus_address(static_cast<std::uint16_t>(indirect_ + 1)); // the offset wraps within the segment
    status_ = transfer_kind_;
    wait_ = Wait::kSecondDone;
    return;

  case Wait::kSecondDone:
    transfer_pending_ = false;
    if (status_ == BusCycle::kPassive) {
      transfer_done(read_data_);
    }
    return;
  }
}

template <class Link, bool kWordBus>
void I808x<Link, kWordBus>::transfer_done(std::uint16_t high_byte) {
  operand_ = static_cast<std::uint16_t>(operand_ | (high_byte << 8));
  switch (adjust_) {
  case Adjust::kPlusTwo: indirect_ = static_cast<std::uint16_t>(indirect_ + 2); break;
  case Adjust::kMinusTwo: indirect_ = static_cast<std::uint16_t>(indirect_ - 2); break;
  case Adjust::kStringStep: {
    const int size = word_ ? 2 : 1;
    indirect_ = static_cast<std::uint16_t>((flags_ & x86::kDirection) != 0 ? indirect_ - size : indirect_ + size);
    break;
  }
  case Adjust::kKeep: break;
  }
  wait_ = Wait::kNone;
}

// SUSP: no more fetches; the one under way finishes first.
template <class Link, bool kWordBus>
void I808x<Link, kWordBus>::suspend() {
  prefetching_ = false;
  if (t_state_ != TState::kT4 && t_state_ != TState::kIdle) {
    wait_ = Wait::kSuspend;
    wait();
  } else {
    status_ = BusCycle::kPassive;
  }
}

// CORR: the fetch pointer less the bytes in the queue, i.e. the program's own IP.
template <class Link, bool kWordBus>
void I808x<Link, kWordBus>::correct() {
  wait_ = Wait::kCorrect;
  wait();
}

// FLUSH: the queue is emptied and fetching starts again from IP.
template <class Link, bool kWordBus>
void I808x<Link, kWordBus>::flush() {
  queue_bytes_ = 0;
  queue_status_ = 2;
  flushing_ = true;
}

template <class Link, bool kWordBus>
std::uint8_t I808x<Link, kWordBus>::take_queue_byte(std::uint8_t queue_status) {
  const std::uint8_t value = queue_[static_cast<std::size_t>(queue_head_)];
  queue_head_ = queue_head_ + 1 == kQueueSize ? 0 : queue_head_ + 1;
  --queue_bytes_;
  queue_status_ = queue_status;
  queue_status_byte_ = value;
  return value;
}

// A byte of the instruction after its first; the EU waits here while the queue is empty.
template <class Link, bool kWordBus>
std::uint8_t I808x<Link, kWordBus>::queue_read() {
  while (queue_bytes_ == 0) {
    next_clock();
  }
  return take_queue_byte(3);
}

// ---- State ---------------------------------------------------------------------------------------------------------

template <class Link, bool kWordBus>
void I808x<Link, kWordBus>::sync_state(emu::StateArchive& archive) {
  archive.section("I808x", 1, [&] {
    archive.sync_array("regs", std::span(regs));
    archive.sync_array("segments", std::span(segments));
    archive.sync("flags", flags_);
    archive.sync("eu_flags", eu_flags_);
    archive.sync("eu_flags_pending", eu_flags_pending_);
    archive.sync("flag_opcode", flag_opcode_);
    archive.sync("tmpa", tmpa_);
    archive.sync("tmpb", tmpb_);
    archive.sync("tmpc", tmpc_);
    archive.sync("indirect", indirect_);
    archive.sync("operand", operand_);
    archive.sync("opcode", opcode_);
    archive.sync("modrm", modrm_);
    archive.sync("word", word_);
    archive.sync("memory", memory_);
    archive.sync("port", port_);
    archive.sync("rm_is_destination", rm_is_destination_);
    archive.sync("address_segment", address_segment_);
    archive.sync("overridden", overridden_);
    archive.sync("override", override_);
    archive.sync("repeat", repeat_);
    archive.sync("repeat_not_equal", repeat_not_equal_);
    archive.sync("repeat_loop", repeat_loop_);
    archive.sync("alu_carry", alu_carry_);
    archive.sync("alu_overflow", alu_overflow_);
    archive.sync("alu_sign", alu_sign_);
    archive.sync("alu_zero", alu_zero_);
    archive.sync("alu_auxiliary", alu_auxiliary_);
    archive.sync("alu_parity", alu_parity_);
    archive.sync("alu_nonzero", alu_nonzero_);
    archive.sync("next_opcode", next_opcode_);
    archive.sync("next_ip", next_ip_);
    archive.sync("opcode_loaded", opcode_loaded_);
    archive.sync("overlapped", overlapped_);
    archive.sync("after_prefix", after_prefix_);
    archive.sync("interrupt_taken", interrupt_taken_);
    archive.sync("entry", entry_);
    archive.sync("boundary_checked", boundary_checked_);
    archive.sync("boundary_enabled", boundary_enabled_);
    archive.sync("boundary_inhibited", boundary_inhibited_);
    archive.sync("inhibit_next", inhibit_next_);
    archive.sync("trap_pending", trap_pending_);
    archive.sync("interrupts_enabled", interrupts_enabled_);
    archive.sync("interrupt_waiting", interrupt_waiting_);
    archive.sync("halted", halted_);
    archive.sync("halt_starting", halt_starting_);
    archive.sync("t_state", t_state_);
    archive.sync("next_t_state", next_t_state_);
    archive.sync("status", status_);
    archive.sync("last_status", last_status_);
    archive.sync("wait", wait_);
    archive.sync("transfer_kind", transfer_kind_);
    archive.sync("adjust", adjust_);
    archive.sync("transfer_space", transfer_space_);
    archive.sync("space", space_);
    archive.sync("bus_segment", bus_segment_);
    archive.sync("segment_status", segment_status_);
    archive.sync("address", address_);
    archive.sync("bus_word", bus_word_);
    archive.sync("fetched_word", fetched_word_);
    archive.sync("read_data", read_data_);
    archive.sync("write_data", write_data_);
    archive.sync("written_data", written_data_);
    archive.sync("latched_address", latched_address_);
    archive.sync("latched_word", latched_word_);
    archive.sync("transfer_pending", transfer_pending_);
    archive.sync("prefetching", prefetching_);
    archive.sync("flushing", flushing_);
    archive.sync("fetch_done", fetch_done_);
    archive.sync_array("after_t4", std::span(after_t4_));
    archive.sync("ready", ready_);
    archive.sync("fetch_segment", fetch_segment_);
    archive.sync("multiplexed_bus", multiplexed_bus_);
    archive.sync("halt_cycle", halt_cycle_);
    archive.sync("halt_blocks_prefetch", halt_blocks_prefetch_);
    archive.sync("lock_starting", lock_starting_);
    archive.sync("lock", lock_);
    archive.sync("acknowledge_lock", acknowledge_lock_);
    archive.sync_array("queue", std::span(queue_));
    archive.sync("queue_head", queue_head_);
    archive.sync("queue_bytes", queue_bytes_);
    archive.sync("queue_filled", queue_filled_);
    archive.sync("fetch_ip", fetch_ip_);
    archive.sync("queue_status", queue_status_);
    archive.sync("queue_status_byte", queue_status_byte_);
    archive.sync("intr_line", intr_line_);
    archive.sync("nmi_line", nmi_line_);
    archive.sync("nmi_latched", nmi_latched_);
    archive.sync("nmi_clocks", nmi_clocks_);
    archive.sync("busy_line", busy_line_);
    archive.sync("hold_line", hold_line_);
    archive.sync("hold_acknowledged", hold_acknowledged_);
    archive.sync("cycles", cycles_);
  });
}

} // namespace vitrine::devices
