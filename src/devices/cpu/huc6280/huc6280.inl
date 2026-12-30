// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: ares @ 620acad1fa ares/component/processor/huc6280 (the interrupt sample and bus timing), Copyright
// (c) 2004-2025 ares team, Near et al (ISC, licenses/ares-ISC.txt)
#pragma once

#include <utility>

namespace vitrine::devices {

template <class Bus>
void HuC6280::cycle(Bus& bus) {
  // Keep the sample at the start of the last cycle (ares, PCE CPU lastCycle).
  // In particular CLI and SEI change I after this sample.
  sampled_ = (status_ & Interrupt) != 0 ? 0 : static_cast<std::uint8_t>(requests_ & ~disabled_);
  advance_timer(divider_);
  bus.advance(divider_);
}

template <class Bus>
std::uint8_t HuC6280::read(Bus& bus, std::uint16_t address, bool stream) {
  auto mapped = physical(address);
  if ((mapped & 0x1ff800) == 0x1fe000) {
    cycle(bus);
  } // VDC or VCE
  cycle(bus);
  return bus.read(mapped, stream);
}

template <class Bus>
void HuC6280::write(Bus& bus, std::uint16_t address, std::uint8_t data) {
  auto mapped = physical(address);
  if ((mapped & 0x1ff800) == 0x1fe000) {
    cycle(bus);
  }
  cycle(bus);
  bus.write(mapped, data);
}

template <class Bus>
void HuC6280::reset(Bus& bus) {
  *this = {};
  pc_ = read(bus, 0xfffe);
  pc_ |= static_cast<std::uint16_t>(read(bus, 0xffff) << 8);
}

template <class Bus>
void HuC6280::step(Bus& bus) {
  using enum Operation;
  using enum Mode;
  auto idle = [&](int count) {
    for (int i = 0; i < count; ++i) {
      cycle(bus);
    }
  };
  auto fetch = [&]() { return read(bus, pc_++, true); };
  auto word = [&]() {
    int low = fetch();
    return static_cast<std::uint16_t>(low | (fetch() << 8));
  };
  // Direct page and stack both use MPR1, independently of the current code bank.
  auto direct = [](int offset) { return static_cast<std::uint16_t>(0x2000 | (offset & 255)); };
  auto push = [&](std::uint8_t data) { write(bus, 0x2100 | sp_--, data); };
  auto pull = [&]() { return read(bus, 0x2100 | ++sp_); };
  auto save_pc = [&](std::uint16_t address) {
    push(static_cast<std::uint8_t>(address >> 8));
    push(static_cast<std::uint8_t>(address));
  };
  auto vector = [&](std::uint16_t address) {
    int low = read(bus, address);
    return static_cast<std::uint16_t>(low | (read(bus, static_cast<std::uint16_t>(address + 1)) << 8));
  };
  auto interrupt = [&](std::uint16_t address, bool software) {
    save_pc(pc_);
    push(static_cast<std::uint8_t>(software ? status_ | Break : status_ & ~Break));
    flag(Interrupt, true);
    flag(Decimal, false);
    flag(Transfer, false);
    pc_ = vector(address);
  };
  if (sampled_ != 0 && block_ == 0) {
    // HB fig. 2-4-1. Latch the winning vector before the entry sequence.
    int pending = sampled_;
    idle(3);
    interrupt((pending & Timer) != 0 ? 0xfffa : (pending & Irq1) != 0 ? 0xfff8 : 0xfff6, false);
    return;
  }
  auto opcode = block_ != 0 ? block_ : fetch();
  auto [operation, mode] = kDecode[opcode];
  bool transfer =
      (status_ & Transfer) != 0 && (operation == ADC || operation == AND || operation == EOR || operation == ORA);
  flag(Transfer, false);
  auto bit = static_cast<std::uint8_t>(1 << ((opcode >> 4) & 7));
  if (mode == Block) {
    auto& source = source_;
    auto& destination = destination_;
    auto& alternating = alternating_;
    if (block_ == 0) {
      block_ = opcode;
      source = word();
      destination = word();
      length_ = word();
      // The temporary registers really occupy stack memory. A destination on the
      // stack can change the values restored at the end of the transfer.
      push(y_);
      push(a_);
      push(x_);
      idle(4);
      alternating = 1;
    }
    do {
      auto data = read(bus, source);
      write(bus, destination, data);
      source = static_cast<std::uint16_t>(source + (operation == TDD ? -1 : operation == TAI ? alternating : 1));
      if (operation != TIN) {
        destination = static_cast<std::uint16_t>(destination + (operation == TDD   ? -1
                                                                : operation == TIA ? alternating
                                                                                   : 1));
      }
      alternating = -alternating;
      idle(4);
      --length_; // zero at entry denotes 65536 bytes
      if constexpr (requires { bus.frame_complete(); }) {
        if (length_ != 0 && bus.frame_complete()) {
          return;
        }
      }
    } while (length_ != 0);
    block_ = 0;
    x_ = pull();
    a_ = pull();
    y_ = pull();
    return;
  }
  if (mode == Relative || mode == BitBranch) {
    bool take = true;
    std::uint16_t location = 0;
    if (mode == BitBranch) {
      location = direct(fetch());
    }
    auto displacement = static_cast<std::int8_t>(fetch());
    if (mode == BitBranch) {
      idle(2);
      take = ((read(bus, location) & bit) != 0) == (operation == BBS);
    } else if (operation == BSR) {
      idle(4);
      save_pc(static_cast<std::uint16_t>(pc_ - 1));
    } else if (operation != BRA) {
      constexpr Flag kConditions[] = {Negative, Overflow, Carry, Zero};
      take = ((status_ & kConditions[opcode >> 6]) != 0) == ((opcode & 0x20) != 0);
    }
    if (take) {
      auto sample = sampled_;
      if (operation != BSR) {
        idle(2);
      }
      if (mode == BitBranch) {
        sampled_ = sample;
      } // ares polls before the direct read
      pc_ = static_cast<std::uint16_t>(pc_ + displacement);
    }
    return;
  }
  switch (operation) {
  case BRK:
    fetch();
    idle(1);
    interrupt(0xfff6, true);
    return;
  case JSR: {
    auto target = word();
    idle(2);
    save_pc(static_cast<std::uint16_t>(pc_ - 1));
    pc_ = target;
    return;
  }
  case JMP: {
    auto target = word();
    idle(1);
    if (mode != Absolute) {
      idle(1);
      target = vector(static_cast<std::uint16_t>(target + (mode == JumpIndexed ? x_ : 0)));
    }
    pc_ = target;
    return;
  }
  case RTS:
  case RTI: {
    idle(3);
    if (operation == RTI) {
      status_ = pull();
    }
    pc_ = pull();
    pc_ |= static_cast<std::uint16_t>(pull() << 8);
    if (operation == RTS) {
      idle(1);
      ++pc_;
    }
    return;
  }
  case CSL:
  case CSH:
    idle(1);
    divider_ = operation == CSL ? kSlow : kFast;
    idle(1);
    return;
  case ST0:
  case ST1:
  case ST2: {
    // The five cycles include the VDC wait. These pins bypass the MPRs.
    auto data = fetch();
    idle(3);
    bus.store(operation == ST0 ? 0 : operation == ST1 ? 2 : 3, data);
    return;
  }
  case TAM:
  case TMA: {
    int mask = fetch();
    idle(operation == TAM ? 3 : 2);
    if (mask != 0) {
      latch_ = operation == TAM ? a_ : 0xff;
      for (int i = 0; i < 8; ++i) {
        if ((mask & (1 << i)) != 0) {
          if (operation == TAM) {
            mpr_[i] = a_;
          } else {
            latch_ &= mpr_[i];
          }
        }
      }
    }
    if (operation == TMA) {
      a_ = latch_;
    }
    return;
  }
  default:
    break;
  }
  if (mode == Implied) {
    idle(1);
    switch (operation) {
    case CLC:
    case SEC:
      flag(Carry, operation == SEC);
      break;
    case CLI:
    case SEI:
      flag(Interrupt, operation == SEI);
      break;
    case CLD:
    case SED:
      flag(Decimal, operation == SED);
      break;
    case CLV:
      flag(Overflow, false);
      break;
    case SET:
      flag(Transfer, true);
      break;
    case PHA:
      push(a_);
      break;
    case PHX:
      push(x_);
      break;
    case PHY:
      push(y_);
      break;
    case PHP:
      push(status_ | Break);
      break;
    case PLP:
      idle(1);
      status_ = pull() | Break;
      break;
    case PLA:
      idle(1);
      a_ = result(pull());
      break;
    case PLX:
      idle(1);
      x_ = result(pull());
      break;
    case PLY:
      idle(1);
      y_ = result(pull());
      break;
    case TAX:
      x_ = result(a_);
      break;
    case TAY:
      y_ = result(a_);
      break;
    case TSX:
      x_ = result(sp_);
      break;
    case TXS:
      sp_ = x_;
      break;
    case TXA:
      a_ = result(x_);
      break;
    case TYA:
      a_ = result(y_);
      break;
    case INX:
      x_ = result(x_ + 1);
      break;
    case INY:
      y_ = result(y_ + 1);
      break;
    case DEX:
      x_ = result(x_ - 1);
      break;
    case DEY:
      y_ = result(y_ - 1);
      break;
    // Unlike a load, the Hudson clear and exchange instructions preserve N and Z.
    case CLA:
      a_ = 0;
      break;
    case CLX:
      x_ = 0;
      break;
    case CLY:
      y_ = 0;
      break;
    case SAX:
      idle(1);
      std::swap(a_, x_);
      break;
    case SAY:
      idle(1);
      std::swap(a_, y_);
      break;
    case SXY:
      idle(1);
      std::swap(x_, y_);
      break;
    default:
      break; // NOP and reserved opcodes
    }
    return;
  }

  // The indexed forms have a fixed cost, including across a page boundary.
  auto left = a_;
  if (transfer) {
    idle(1);
    left = read(bus, direct(x_));
  }
  auto mask = operation == TST ? fetch() : a_;
  std::uint16_t address = 0;
  switch (mode) {
  case Direct:
  case TestDirect:
    address = direct(fetch());
    break;
  case DirectX:
  case TestDirectX:
    address = direct(fetch() + x_);
    break;
  case DirectY:
    address = direct(fetch() + y_);
    break;
  case Absolute:
  case TestAbsolute:
    address = word();
    break;
  case AbsoluteX:
  case TestAbsoluteX:
    address = static_cast<std::uint16_t>(word() + x_);
    break;
  case AbsoluteY:
    address = static_cast<std::uint16_t>(word() + y_);
    break;
  case Indirect:
  case IndirectX:
  case IndirectY: {
    int pointer = fetch() + (mode == IndirectX ? x_ : 0);
    idle(1);
    int low = read(bus, direct(pointer));
    int high = read(bus, direct(pointer + 1));
    address = static_cast<std::uint16_t>(low + (high << 8) + (mode == IndirectY ? y_ : 0));
    break;
  }
  default:
    break;
  }
  if (mode != Immediate) {
    idle(1);
  }
  switch (operation) {
  case STA:
    write(bus, address, a_);
    return;
  case STX:
    write(bus, address, x_);
    return;
  case STY:
    write(bus, address, y_);
    return;
  case STZ:
    write(bus, address, 0);
    return;
  case RMB:
  case SMB:
  case TST:
    idle(2);
    break;
  case ASL:
  case LSR:
  case ROL:
  case ROR:
  case INC:
  case DEC:
  case TSB:
  case TRB:
    if (mode != Accumulator) {
      idle(1);
    }
    break;
  default:
    break;
  }
  auto value = mode == Immediate ? fetch() : mode == Accumulator ? a_ : read(bus, address);
  int carry = status_ & Carry;
  switch (operation) {
  case LDA:
    a_ = result(value);
    return;
  case LDX:
    x_ = result(value);
    return;
  case LDY:
    y_ = result(value);
    return;
  case CPX:
  case CPY:
  case CMP: {
    auto compared = operation == CPX ? x_ : operation == CPY ? y_ : a_;
    flag(Carry, compared >= value);
    result(compared - value);
    return;
  }
  case BIT:
  case TST:
  case TRB:
  case TSB:
    flag(Zero, (mask & value) == 0);
    flag(Negative, (value & 0x80) != 0);
    flag(Overflow, (value & 0x40) != 0);
    if (operation == BIT || operation == TST) {
      return;
    }
    value = static_cast<std::uint8_t>(operation == TRB ? value & ~a_ : value | a_);
    break;
  case SMB:
    value |= bit;
    break;
  case RMB:
    value &= static_cast<std::uint8_t>(~bit);
    break;
  case INC:
    value = result(value + 1);
    break;
  case DEC:
    value = result(value - 1);
    break;
  case ASL:
  case ROL:
    flag(Carry, (value & 0x80) != 0);
    value = result(2 * value + (operation == ROL ? carry : 0));
    break;
  case LSR:
  case ROR:
    flag(Carry, (value & 1) != 0);
    value = result((value >> 1) + (operation == ROR ? carry << 7 : 0));
    break;
  case AND:
  case ORA:
  case EOR:
  case ADC:
  case SBC:
    if (operation == ADC || operation == SBC) {
      if ((status_ & Decimal) != 0) {
        idle(1);
      }
      value = arithmetic(left, value, operation == SBC);
    } else {
      value = result(operation == AND ? left & value : operation == ORA ? left | value : left ^ value);
    }
    if (transfer) {
      write(bus, direct(x_), value);
    } else {
      a_ = value;
    }
    return;
  default:
    return;
  }
  if (mode == Accumulator) {
    a_ = value;
  } else {
    write(bus, address, value);
  }
}
} // namespace vitrine::devices
