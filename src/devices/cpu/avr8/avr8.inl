// SPDX-License-Identifier: MIT
// Copyright (c) 2008-2016 David Etherton, Eric Anderton, Alec Bourque (Uze), Filipe Rinaldi,
// Sandor Zsuga (Jubatian), Matt Pandina (Artcfox)
// Derived from: uzem tools/uzem/avr8.cpp
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

namespace vitrine::devices {
template <class Link>
void Avr8<Link>::advance(int clocks) {
  time_ += clocks;
  if (time_ >= timer_event_) {
    timers();
  }
  if (time_ >= spi_event_) {
    data_[kSpdr] = link_.spi(transmit_);
    data_[kSpsr] |= 128;
    spi_event_ = kNever;
    pending();
  }
  if (time_ >= watchdog_) {
    if ((data_[kWdtcsr] & 64) != 0) {
      data_[kWdtcsr] |= 128;
      watchdog_reset();
      pending();
    } else {
      auto now = time_;
      reset();
      last_timer_ = time_ = now;
      data_[0x54] = 8; // MCUSR: watchdog reset
    }
  }
}
template <class Link>
std::uint8_t Avr8<Link>::read(int address) {
  address &= 65535;
  if (address >= 256) {
    if (address >= 0x1100) {
      return 255;
    }
    link_.ram(address, false);
    return data_[address];
  }
  if (address >= kPinA && address <= kPortD && (address - kPinA) % 3 == 0) {
    const int direction = data_[address + 1];
    return static_cast<std::uint8_t>((data_[address + 2] & direction) | (link_.pins(address) & ~direction));
  }
  return io_read(address);
}
template <class Link>
void Avr8<Link>::write(int address, std::uint8_t value) {
  address &= 65535;
  if (address >= 256) {
    if (address < 0x1100) {
      link_.ram(address, true);
      data_[address] = value;
    }
    return;
  }
  if (address >= kPinA && address <= kPortD && (address - kPinA) % 3 == 0) {
    address += 2;
    value ^= data_[address]; // PINx toggles the output latch
  }
  if (address >= 32) {
    link_.output(address, data_[address], value, time_);
  }
  io_write(address, value);
  advance(0);
}
template <class Link>
void Avr8<Link>::push(int value) {
  int stack = pair(kSp);
  write(stack, static_cast<std::uint8_t>(value));
  set_pair(kSp, stack - 1);
}
template <class Link>
int Avr8<Link>::pop() {
  set_pair(kSp, pair(kSp) + 1);
  return read(pair(kSp));
}
template <class Link>
int Avr8<Link>::step() {
  const auto start = time_;
  if (vector_ != 0 && !defer_) {
    const bool wake = sleeping_;
    sleeping_ = false;
    if ((data_[kSreg] & kInterrupt) != 0) {
      const int vector = vector_;
      if (vector == 16) {
        data_[kWdtcsr] &= 127;
      } else if (vector == 38) {
        data_[kSpsr] &= 127;
      } else if (vector < 38) {
        int index = vector >= 32 ? 0 : vector >= 26 ? 1 : 2;
        int offset = vector - (index == 0 ? 32 : index == 1 ? 26 : 18);
        data_[kTifr0 + index] &= static_cast<std::uint8_t>(~(offset == 0 ? 2 : offset == 2 ? 4 : 1));
        timers();
      }
      pending();
      data_[kSreg] &= 127;
      push(pc_);
      push(pc_ >> 8);
      pc_ = static_cast<std::uint16_t>(vector);
      entered_ = true;
      advance(wake ? 8 : 4);
      return static_cast<int>(time_ - start);
    }
    if (wake) {
      advance(4);
      return 4;
    }
  }
  if (sleeping_) {
    advance(1);
    return 1;
  }
  defer_ = entered_ = false;
  const auto& instruction = table_[word(pc_++)];
  advance(instruction.cycles);
  execute(instruction);
  pc_ &= 0x7fff;
  return static_cast<int>(time_ - start);
}
template <class Link>
void Avr8<Link>::execute(const AvrInstruction& instruction) {
  using enum AvrOp;
  const auto [op, dest, source, value, cycles] = instruction;
  auto& reg = data_[dest];
  auto& status = data_[kSreg];
  const int left = reg, right = data_[source], carry = status & 1;
  const int mask = 1 << (source & 7);
  auto replace = [&](int bits, int flags) { status = static_cast<std::uint8_t>((status & ~bits) | (flags & bits)); };
  auto nzvs = [&](int result, bool overflow, bool cumulative = false) {
    const bool negative = (result & 128) != 0;
    const bool zero = (result & 255) == 0 && (!cumulative || (status & kZero) != 0);
    replace(30, (negative ? kNegative : 0) | (zero ? kZero : 0) | (overflow ? kOverflow : 0) |
                    (negative != overflow ? kSign : 0));
  };
  auto skip = [&] {
    const int words = table_[word(pc_)].wide() ? 2 : 1;
    pc_ = static_cast<std::uint16_t>(pc_ + words);
    advance(words);
  };
  switch (op) {
  case Invalid:
  case Break:
  case Nop:
    break;
  case Wdr:
    watchdog_reset();
    break;
  case Sleep:
    sleeping_ = (data_[kSmcr] & 1) != 0;
    break;
  case Spm:
    program();
    break;
  case Mov:
    reg = data_[source];
    break;
  case Movw:
    set_pair(dest, pair(source));
    break;
  case Ldi:
    reg = static_cast<std::uint8_t>(value);
    break;
  case Add:
  case Adc:
  case Sub:
  case Subi:
  case Cp:
  case Cpi:
  case Cpc:
  case Sbc:
  case Sbci: {
    const bool add = op == Add || op == Adc;
    const bool borrow = op == Sbc || op == Sbci || op == Cpc;
    int operand = op == Subi || op == Cpi || op == Sbci ? value : right;
    int extra = borrow || op == Adc ? carry : 0;
    int result = add ? left + operand + extra : left - operand - extra;
    // XOR gives the carry into bit 4, including any incoming carry. Only subtract
    // chains preserve a cleared Z across bytes (ADC sets Z afresh).
    replace(kHalf | kCarry, (((left ^ operand ^ result) & 16) << 1) | ((result >> 8) & 1));
    nzvs(result, ((left ^ result) & (add ? ~(left ^ operand) : (left ^ operand)) & 128) != 0, borrow);
    if (op != Cp && op != Cpc && op != Cpi) {
      reg = static_cast<std::uint8_t>(result);
    }
    break;
  }
  case Adiw:
  case Sbiw: {
    int before = pair(dest);
    int result = op == Adiw ? before + value : before - value;
    bool overflow = ((before ^ result) & (op == Adiw ? result : before) & 32768) != 0;
    bool negative = (result & 32768) != 0;
    set_pair(dest, result);
    replace(31, ((result >> 16) & 1) | ((result & 65535) == 0 ? kZero : 0) | (negative ? kNegative : 0) |
                    (overflow ? kOverflow : 0) | (negative != overflow ? kSign : 0));
    break;
  }
  case And:
  case Andi:
  case Or:
  case Ori:
  case Eor:
    reg = static_cast<std::uint8_t>(op == And    ? left & right
                                    : op == Andi ? left & value
                                    : op == Or   ? left | right
                                    : op == Ori  ? left | value
                                                 : left ^ right);
    nzvs(reg, false);
    break;
  case Com:
    reg = static_cast<std::uint8_t>(~left);
    nzvs(reg, false);
    status |= 1;
    break;
  case Neg:
    reg = static_cast<std::uint8_t>(-left);
    nzvs(reg, reg == 128);
    replace(kHalf | 1, ((reg | left) & 8) * 4 + (reg != 0 ? 1 : 0));
    break;
  case Inc:
  case Dec:
    reg = static_cast<std::uint8_t>(left + (op == Inc ? 1 : -1));
    nzvs(reg, reg == (op == Inc ? 128 : 127));
    break;
  case Swap:
    reg = static_cast<std::uint8_t>((left >> 4) | (left << 4));
    break;
  case Asr:
  case Lsr:
  case Ror:
    reg = static_cast<std::uint8_t>((left >> 1) | (op == Asr ? left & 128 : op == Ror ? carry << 7 : 0));
    replace(1, left);
    nzvs(reg, ((reg >> 7) ^ (left & 1)) != 0);
    break;
  case Mul:
  case Muls:
  case Mulsu:
  case Fmul:
  case Fmuls:
  case Fmulsu: {
    int product = (op == Mul || op == Fmul ? left : static_cast<std::int8_t>(left)) *
                  (op == Muls || op == Fmuls ? static_cast<std::int8_t>(right) : right);
    int result = product * (op == Fmul || op == Fmuls || op == Fmulsu ? 2 : 1);
    set_pair(0, result);
    replace(3, ((product >> 15) & 1) | ((result & 65535) == 0 ? 2 : 0));
    break;
  }
  case Bld:
    reg = static_cast<std::uint8_t>((left & ~mask) | ((status & kTransfer) != 0 ? mask : 0));
    break;
  case Bst:
    replace(kTransfer, (left & mask) != 0 ? kTransfer : 0);
    break;
  case Bset:
  case Bclr:
    if (op == Bset && mask == 128) {
      defer_ = true;
    }
    replace(mask, op == Bset ? mask : 0);
    break;
  case Sbi:
  case Cbi: {
    int port = dest + 32;
    int previous = (port >= kPinA && port <= kPortD && (port - kPinA) % 3 == 0) ? 0 : read(port);
    write(port, static_cast<std::uint8_t>(op == Sbi ? previous | mask : previous & ~mask));
    break;
  }
  case Sbic:
  case Sbis:
    if (((read(dest + 32) & mask) != 0) == (op == Sbis)) {
      skip();
    }
    break;
  case Sbrc:
  case Sbrs:
    if (((left & mask) != 0) == (op == Sbrs)) {
      skip();
    }
    break;
  case Cpse:
    if (left == right) {
      skip();
    }
    break;
  case Brbs:
  case Brbc:
    if (((status & mask) != 0) == (op == Brbs)) {
      advance(1);
      pc_ = static_cast<std::uint16_t>(pc_ + value);
    }
    break;
  case Push:
    push(left);
    break;
  case Pop:
    reg = static_cast<std::uint8_t>(pop());
    break;
  case Rjmp:
  case Rcall:
  case Ijmp:
  case Icall:
  case Call:
  case Jmp: {
    int target = op == Rjmp || op == Rcall ? pc_ + value : op == Ijmp || op == Icall ? pair(30) : word(pc_++);
    if (op == Rcall || op == Icall || op == Call) {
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
    if (op == Reti) {
      status |= 128;
      defer_ = true;
    }
    break;
  }
  case In:
    reg = read(value + 32);
    break;
  case Out:
    write(value + 32, reg);
    break;
  case Lds:
    reg = read(word(pc_++));
    break;
  case Sts:
    write(word(pc_++), reg);
    break;
  case Ld:
  case St:
  case Lpm: {
    int pointer = pair(source);
    if (value == -2) {
      pointer = (pointer - 1) & 65535;
      set_pair(source, pointer);
    }
    int address = pointer + std::max(0, value);
    if (op == St) {
      write(address, reg);
    } else {
      reg = op == Lpm ? flash_[address] : read(address);
    }
    if (value == -1) {
      set_pair(source, pointer + 1);
    }
    break;
  }
  }
}
} // namespace vitrine::devices
