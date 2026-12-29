// SPDX-License-Identifier: MIT
// Copyright (c) 2008-2016 David Etherton, Eric Anderton, Alec Bourque (Uze), Filipe Rinaldi,
// Sandor Zsuga (Jubatian), Matt Pandina (Artcfox)
// Derived from: uzem @ ec485800f8 tools/uzem/avr8.cpp
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

// The AVR instruction engine calls the board at the clock of each I/O write.
// The cycle count returned to the board includes skips and interrupt entry.

namespace vitrine::devices {

template <class Link>
void Avr8<Link>::advance(int clocks) {
  using namespace avr8;

  // Settle peripheral deadlines at the instruction boundary. EEPROM
  // accesses can already have added clocks in io_write().
  time_ += clocks;
  if (time_ >= next_timer_event_) {
    update_timers();
  }

  if (time_ >= spi_complete_at_) {
    data_[kSpdr] = bus_.spi(spi_transmit_);
    data_[kSpsr] |= kSpif;
    spi_complete_at_ = kNever;
    update_interrupts();
  }

  // WDTCSR selects an interrupt or a reset. Reset preserves board time.
  if (time_ >= watchdog_deadline_) {
    if ((data_[kWdtcsr] & kWdie) != 0) {
      data_[kWdtcsr] |= kWdif;
      restart_watchdog();
      update_interrupts();
    } else {
      auto now = time_;
      reset();
      timers_at_ = now;
      time_ = now;
      data_[kMcusr] = kWdrf; // MCUSR: watchdog reset
    }
  }
}

template <class Link>
std::uint8_t Avr8<Link>::read(int address) {
  using namespace avr8;

  address &= kWordMask;
  if (address >= kSramBase) {
    if (address > kRamEnd) {
      return kByteMask;
    }
    bus_.ram(address, false);
    return data_[address];
  }

  // I/O Ports: PINx reflects the latch on outputs and the external level on inputs.
  if (address >= kPinA && address <= kPortD && (address - kPinA) % kPortStride == 0) {
    const int direction = data_[address + kDirectionOffset];
    return static_cast<std::uint8_t>((data_[address + kOutputOffset] & direction) | (bus_.pins(address) & ~direction));
  }
  return io_read(address);
}

template <class Link>
void Avr8<Link>::write(int address, std::uint8_t value) {
  using namespace avr8;

  address &= kWordMask;
  if (address >= kSramBase) {
    if (address <= kRamEnd) {
      bus_.ram(address, true);
      data_[address] = value;
    }
    return;
  }
  if (address >= kPinA && address <= kPortD && (address - kPinA) % kPortStride == 0) {
    address += kOutputOffset;
    value ^= data_[address]; // PINx toggles the output latch
  }
  if (address >= kIoBase) {
    bus_.output(address, data_[address], value, time_);
  }
  io_write(address, value);
  advance(0);
}

template <class Link>
void Avr8<Link>::push(int value) {
  using namespace avr8;

  // AVR CPU Core: PUSH post-decrements SP and POP pre-increments it.
  const int stack = word_register(kSp);
  write(stack, static_cast<std::uint8_t>(value));
  set_word_register(kSp, stack - 1);
}

template <class Link>
int Avr8<Link>::pop() {
  using namespace avr8;

  set_word_register(kSp, word_register(kSp) + 1);
  return read(word_register(kSp));
}

template <class Link>
int Avr8<Link>::step() {
  using namespace avr8;

  const auto start_clock = time_;
  // Check requests between instructions. SEI, RETI and enabling I via SREG
  // leave one instruction free before the next interrupt can be taken.
  if (pending_vector_ != kNoInterrupt && !interrupt_deferred_) {
    const bool wake = sleeping_;
    sleeping_ = false;
    if ((data_[kSreg] & kInterrupt) != 0) {
      const int vector = pending_vector_;
      acknowledge_interrupt(vector);
      data_[kSreg] &= static_cast<std::uint8_t>(~kInterrupt);

      // The return address is a word index. This part stacks two bytes,
      // low first. There is no third PC byte as on the large AVRs.
      push(pc_);
      push(pc_ >> 8);
      pc_ = static_cast<std::uint16_t>(vector);
      entered_interrupt_ = true;
      advance(kInterruptClocks + (wake ? kWakeClocks : 0));
      return static_cast<int>(time_ - start_clock);
    }
    if (wake) {
      advance(kWakeClocks);
      return kWakeClocks;
    }
  }

  if (sleeping_) {
    constexpr int kIdleClocks = 1; // poll for wake-up on the next CPU clock
    advance(kIdleClocks);
    return kIdleClocks;
  }

  interrupt_deferred_ = false;
  entered_interrupt_ = false;
  const auto& instruction = instructions_[flash_word(pc_++)];
  advance(instruction.cycles_);
  execute(instruction);
  pc_ &= kPcMask;
  return static_cast<int>(time_ - start_clock);
}

template <class Link>
void Avr8<Link>::replace_flags(int affected, int flags) {
  auto& status = data_[avr8::kSreg];
  status = static_cast<std::uint8_t>((status & ~affected) | (flags & affected));
}

// AVR Instruction Set Manual, Status Register. Multi-byte subtract and
// compare preserve a cleared Z from a less significant byte.
template <class Link>
void Avr8<Link>::set_result_flags(int result, bool overflow, bool cumulative) {
  using namespace avr8;
  const bool negative = (result & kByteSign) != 0;
  const bool zero = (result & kByteMask) == 0 && (!cumulative || (data_[kSreg] & kZero) != 0);
  replace_flags(kResultFlags, (negative ? kNegative : 0) | (zero ? kZero : 0) | (overflow ? kOverflow : 0) |
                                  (negative != overflow ? kSign : 0));
}

// CPSE, SBIC/SBIS and SBRC/SBRS discard one or two fetched words.
// Each discarded word costs one additional clock.
template <class Link>
void Avr8<Link>::skip_instruction() {
  const int words = instructions_[flash_word(pc_)].wide() ? 2 : 1;
  pc_ = static_cast<std::uint16_t>(pc_ + words);
  advance(words);
}

template <class Link>
void Avr8<Link>::execute(const AvrInstruction& instruction) {
  using namespace avr8;
  using enum AvrOp;

  // Direct field loads through friendship avoid per-operand calls even
  // when the compiler has inlining disabled.
  const AvrOp operation = instruction.operation_;
  const int destination = instruction.destination_;
  const int source = instruction.source_;
  const int value = instruction.operand_;

  // The decoder bounds both register indices. Take the register file once
  // to avoid a separate accessor call per operand with inlining disabled.
  auto* registers = data_.data();
  auto& destination_register = registers[destination];
  auto& status = registers[kSreg];
  const int left = destination_register;
  const int right = registers[source];
  const int carry = status & kCarry;
  const int selected_bit = 1 << (source & kBitIndex);

  switch (operation) {
  case Invalid:
  case Break:
  case Nop:
    break;
  case Wdr:
    restart_watchdog();
    break;
  case Sleep:
    sleeping_ = (data_[kSmcr] & kSe) != 0;
    break;
  case Spm:
    program_flash();
    break;

  case Mov:
    destination_register = registers[source];
    break;
  case Movw:
    set_word_register(destination, word_register(source));
    break;
  case Ldi:
    destination_register = static_cast<std::uint8_t>(value);
    break;

  // CP and CPC perform the subtraction without writing the result.
  case Add:
  case Adc:
  case Sub:
  case Subi:
  case Cp:
  case Cpi:
  case Cpc:
  case Sbc:
  case Sbci: {
    const bool add = operation == Add || operation == Adc;
    const bool borrow = operation == Sbc || operation == Sbci || operation == Cpc;
    int operand = operation == Subi || operation == Cpi || operation == Sbci ? value : right;
    int extra = borrow || operation == Adc ? carry : 0;
    int result = add ? left + operand + extra : left - operand - extra;
    // XOR gives the carry into bit 4, including any incoming carry. Only subtract
    // chains preserve a cleared Z across bytes (ADC sets Z afresh).
    constexpr int kHalfCarryIn = 0x10;
    replace_flags(kHalf | kCarry, (((left ^ operand ^ result) & kHalfCarryIn) << 1) | ((result >> 8) & kCarry));
    set_result_flags(result, ((left ^ result) & (add ? ~(left ^ operand) : (left ^ operand)) & kByteSign) != 0, borrow);
    if (operation != Cp && operation != Cpc && operation != Cpi) {
      destination_register = static_cast<std::uint8_t>(result);
    }
    break;
  }

  // ADIW and SBIW take N and V from bit 15 and leave H alone.
  case Adiw:
  case Sbiw: {
    int before = word_register(destination);
    int result = operation == Adiw ? before + value : before - value;
    bool overflow = ((before ^ result) & (operation == Adiw ? result : before) & kWordSign) != 0;
    bool negative = (result & kWordSign) != 0;
    set_word_register(destination, result);
    replace_flags(kResultFlags | kCarry, ((result >> 16) & kCarry) | ((result & kWordMask) == 0 ? kZero : 0) |
                                             (negative ? kNegative : 0) | (overflow ? kOverflow : 0) |
                                             (negative != overflow ? kSign : 0));
    break;
  }

  // Boolean instructions clear V and keep the old carry.
  case And:
  case Andi:
    destination_register = static_cast<std::uint8_t>(left & (operation == And ? right : value));
    set_result_flags(destination_register, false);
    break;
  case Or:
  case Ori:
    destination_register = static_cast<std::uint8_t>(left | (operation == Or ? right : value));
    set_result_flags(destination_register, false);
    break;
  case Eor:
    destination_register = static_cast<std::uint8_t>(left ^ right);
    set_result_flags(destination_register, false);
    break;

  case Com:
    destination_register = static_cast<std::uint8_t>(~left);
    set_result_flags(destination_register, false);
    status |= kCarry;
    break;
  case Neg:
    destination_register = static_cast<std::uint8_t>(-left);
    set_result_flags(destination_register, destination_register == kByteSign);
    // NEG sets H if bit 3 is set in either operand or result.
    replace_flags(kHalf | kCarry, (((destination_register | left) & kNibbleSign) != 0 ? kHalf : 0) |
                                      (destination_register != 0 ? kCarry : 0));
    break;
  case Inc:
  case Dec:
    destination_register = static_cast<std::uint8_t>(left + (operation == Inc ? 1 : -1));
    set_result_flags(destination_register, destination_register == (operation == Inc ? kByteSign : kByteSign - 1));
    break;
  case Swap:
    destination_register = static_cast<std::uint8_t>((left >> 4) | (left << 4));
    break;

  // ASR copies the sign, ROR shifts in C and LSR shifts in zero.
  // The outgoing low bit sets C and the new V is N xor C.
  case Asr:
  case Lsr:
  case Ror: {
    int incoming = 0;
    if (operation == Asr) {
      incoming = left & kByteSign;
    } else if (operation == Ror) {
      incoming = carry << 7;
    }
    destination_register = static_cast<std::uint8_t>((left >> 1) | incoming);
    replace_flags(kCarry, left);
    set_result_flags(destination_register, ((destination_register >> 7) ^ (left & kCarry)) != 0);
    break;
  }

  // Fractional multiplication shifts the product after sampling bit 15 for C.
  case Mul:
  case Muls:
  case Mulsu:
  case Fmul:
  case Fmuls:
  case Fmulsu: {
    int product = (operation == Mul || operation == Fmul ? left : static_cast<std::int8_t>(left)) *
                  (operation == Muls || operation == Fmuls ? static_cast<std::int8_t>(right) : right);
    int result = product * (operation == Fmul || operation == Fmuls || operation == Fmulsu ? 2 : 1);
    set_word_register(0, result);
    replace_flags(kCarry | kZero, ((product >> 15) & kCarry) | ((result & kWordMask) == 0 ? kZero : 0));
    break;
  }

  // T transfers one bit between registers without touching the arithmetic flags.
  case Bld:
    destination_register =
        static_cast<std::uint8_t>((left & ~selected_bit) | ((status & kTransfer) != 0 ? selected_bit : 0));
    break;
  case Bst:
    replace_flags(kTransfer, (left & selected_bit) != 0 ? kTransfer : 0);
    break;
  case Bset:
  case Bclr:
    if (operation == Bset && selected_bit == kInterrupt) {
      interrupt_deferred_ = true;
    }
    replace_flags(selected_bit, operation == Bset ? selected_bit : 0);
    break;

  // Writing a one to PINx toggles just that PORTx bit. Do not feed
  // the other sampled input levels back into the output latch.
  case Sbi:
  case Cbi: {
    int port = destination + kIoBase;

    const int previous = (port >= kPinA && port <= kPortD && (port - kPinA) % kPortStride == 0) ? 0 : read(port);
    write(port, static_cast<std::uint8_t>(operation == Sbi ? previous | selected_bit : previous & ~selected_bit));
    break;
  }

  case Sbic:
  case Sbis:
    if (((read(destination + kIoBase) & selected_bit) != 0) == (operation == Sbis)) {
      skip_instruction();
    }
    break;
  case Sbrc:
  case Sbrs:
    if (((left & selected_bit) != 0) == (operation == Sbrs)) {
      skip_instruction();
    }
    break;
  case Cpse:
    if (left == right) {
      skip_instruction();
    }
    break;
  case Brbs:
  case Brbc:
    if (((status & selected_bit) != 0) == (operation == Brbs)) {
      constexpr int kTakenBranchPenalty = 1; // refill the instruction pipeline
      advance(kTakenBranchPenalty);
      pc_ = static_cast<std::uint16_t>(pc_ + value);
    }
    break;

  case Push:
    push(left);
    break;
  case Pop:
    destination_register = static_cast<std::uint8_t>(pop());
    break;
  case Rjmp:
  case Rcall:
  case Ijmp:
  case Icall:
  case Call:
  case Jmp: {
    // An absolute jump consumes a second word before CALL saves its PC.
    int target = 0;
    if (operation == Rjmp || operation == Rcall) {
      target = pc_ + value;
    } else if (operation == Ijmp || operation == Icall) {
      target = word_register(kZ);
    } else {
      target = flash_word(pc_++);
    }
    if (operation == Rcall || operation == Icall || operation == Call) {
      push(pc_);
      push(pc_ >> 8);
    }
    pc_ = static_cast<std::uint16_t>(target);
    break;
  }
  case Ret:
  case Reti: {
    int high = pop();
    pc_ = static_cast<std::uint16_t>(high << 8 | pop());
    if (operation == Reti) {
      status |= kInterrupt;
      interrupt_deferred_ = true;
    }
    break;
  }

  case In:
    destination_register = read(value + kIoBase);
    break;
  case Out:
    write(value + kIoBase, destination_register);
    break;
  case Lds:
    destination_register = read(flash_word(pc_++));
    break;
  case Sts:
    write(flash_word(pc_++), destination_register);
    break;

  // X, Y and Z hold byte addresses. LPM reads flash on the other bus.
  case Ld:
  case St:
  case Lpm: {
    int pointer = word_register(source);
    if (value == kPreDecrement) {
      pointer = (pointer - 1) & kWordMask;
      set_word_register(source, pointer);
    }
    int address = pointer + std::max(0, value);
    if (operation == St) {
      write(address, destination_register);
    } else {
      destination_register = operation == Lpm ? flash_[address] : read(address);
    }
    if (value == kPostIncrement) {
      set_word_register(source, pointer + 1);
    }
    break;
  }
  }
}

} // namespace vitrine::devices
