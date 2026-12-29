// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025 StrikerX3 and Ymir contributors
// Derived from: Ymir @ d82da4045e libs/ymir-core/src/ymir/hw/scu/scu_dsp.cpp, include/ymir/hw/scu/scu_dsp.hpp
// Modifications: Copyright (C) 2026 Vitrine contributors

#pragma once

namespace vitrine::devices {

template <class Memory>
bool ScuDsp::run(int clocks, Memory& memory) {
  bool interrupt = false;
  for (; clocks > 0 && running(); --clocks) {
    const std::uint32_t op = fetched_;
    fetched_ = program_[pc_];
    if (moving_) {
      program_at_ = pc_;
      transfer(memory);
    }
    switch (op >> 30) {
    case 0:
      operate(op, memory);
      break;
    case 2:
      load(op, memory);
      break;
    case 3:
      switch (op >> 28 & 3) {
      case 0:
        start_transfer(op, memory);
        break;
      case 1:
        jump(op);
        break;
      case 2:
        loop(op);
        break;
      default: // the end
        next();
        executing_ = false;
        if ((op & 1U << 27) != 0 && !ended_) {
          ended_ = true;
          interrupt = true;
        }
        break;
      }
      break;
    default:
      break;
    }
    stepping_ = false;
  }
  if (moving_ && !running()) {
    transfer(memory);
  }
  return interrupt;
}

template <class Memory>
std::uint32_t ScuDsp::source(int index, Used& used, Memory& memory) {
  if (index < 8) {
    const int bank = index & 3;
    settle(bank, memory);
    used.read |= static_cast<std::uint8_t>(1 << bank);
    if ((index & 4) != 0) {
      used.counted |= static_cast<std::uint8_t>(1 << bank);
    }
    return word(bank);
  }
  if (index == 9) {
    return static_cast<std::uint32_t>(alu_);
  }
  return index == 10 ? static_cast<std::uint32_t>(alu_ >> 16) : 0xFFFFFFFF;
}

template <class Memory>
void ScuDsp::store(int index, std::uint32_t value, Used& used, Memory& memory) {
  const int bank = index & 3;
  switch (index) {
  case 0:
  case 1:
  case 2:
  case 3:
    settle(bank, memory);
    word(bank) = value;
    used.counted |= static_cast<std::uint8_t>(1 << bank);
    break;
  case 4:
    x_ = static_cast<std::int32_t>(value);
    break;
  case 5:
    product_ = static_cast<std::uint64_t>(std::int64_t{static_cast<std::int32_t>(value)}) & k48;
    break;
  case 6:
    read_from_ = value << 2 & kReach;
    break;
  case 7:
    write_to_ = value << 2 & kReach;
    break;
  case 10:
    loops_ = value & 0xFFF;
    break;
  case 11:
    top_ = static_cast<std::uint8_t>(value);
    break;
  case 12:
  case 13:
  case 14:
  case 15:
    settle(bank, memory);
    at_[static_cast<std::size_t>(bank)] = value & 63;
    used.counted &= static_cast<std::uint8_t>(~(1 << bank));
    break;
  default:
    break;
  }
}

// An instruction with six parts: a calculation, a load of the product or X, one of the accumulator or Y, a move.
template <class Memory>
void ScuDsp::operate(std::uint32_t op, Memory& memory) {
  next();
  Used used;
  alu_ = accumulator_;
  calculate(static_cast<int>(op >> 26 & 15));

  const std::uint32_t x_part = op >> 23 & 7;
  if ((x_part & 3) == 2) {
    product_ = static_cast<std::uint64_t>(std::int64_t{x_} * y_) & k48;
  }
  if (x_part >= 3) {
    const auto value = static_cast<std::int32_t>(source(static_cast<int>(op >> 20 & 7), used, memory));
    if ((x_part & 3) == 3) {
      product_ = static_cast<std::uint64_t>(std::int64_t{value}) & k48;
    }
    if ((x_part & 4) != 0) {
      x_ = value;
    }
  }

  const std::uint32_t y_part = op >> 17 & 7;
  if ((y_part & 3) == 1) {
    accumulator_ = 0;
  } else if ((y_part & 3) == 2) {
    accumulator_ = alu_;
  }
  if (y_part >= 3) {
    const auto value = static_cast<std::int32_t>(source(static_cast<int>(op >> 14 & 7), used, memory));
    if ((y_part & 3) == 3) {
      accumulator_ = static_cast<std::uint64_t>(std::int64_t{value}) & k48;
    }
    if ((y_part & 4) != 0) {
      y_ = value;
    }
  }

  // The move. X and the product keep what the first bus gave them, and a bank that has been read isn't written.
  const int target = static_cast<int>(op >> 8 & 15);
  const bool x_taken = target == 4 && (x_part & 4) != 0;
  const bool product_taken = target == 5 && (x_part & 2) != 0;
  const auto is_read = [&used](int bank) { return (used.read >> bank & 1) != 0; };
  switch (op >> 12 & 3) {
  case 1: {
    const auto value = static_cast<std::uint32_t>(std::int32_t{static_cast<std::int8_t>(op & 0xFF)});
    if ((target >= 4 || !is_read(target)) && !x_taken && !product_taken) {
      store(target, value, used, memory);
    }
    break;
  }
  case 3: {
    const int from = static_cast<int>(op & 15);
    if (from < 8) {
      used.read |= static_cast<std::uint8_t>(1 << (from & 3));
    }
    if (target >= 4 || !is_read(target)) {
      if (!x_taken) {
        const std::uint32_t value = source(from, used, memory);
        if (!product_taken) {
          store(target, value, used, memory);
        }
      }
    } else if (from >= 4 && from < 8 && target != (from & 3)) {
      used.counted |= static_cast<std::uint8_t>(1 << (from & 3));
    }
    break;
  }
  default:
    break;
  }
  for (int bank = 0; bank < 4; ++bank) {
    if ((used.counted >> bank & 1) != 0) {
      count(bank);
    }
  }
}

template <class Memory>
void ScuDsp::load(std::uint32_t op, Memory& memory) {
  const int target = static_cast<int>(op >> 26 & 15);
  const bool to_program = target == 12;
  if (repeating_) {
    if (loops_ == 0) {
      repeating_ = false;
      pc_ = static_cast<std::uint8_t>(pc_ + (to_program ? 0 : 1));
    }
    loops_ = (loops_ - 1) & 0xFFF;
  } else if (!to_program) {
    ++pc_;
  }
  std::int32_t value = static_cast<std::int32_t>(op << 7) >> 7;
  if ((op & 1U << 25) != 0) {
    if (!holds(static_cast<int>(op >> 19 & 63))) {
      return;
    }
    value = static_cast<std::int32_t>(op << 13) >> 13;
  }
  if (to_program) {
    top_ = pc_;
    pc_ = static_cast<std::uint8_t>(value);
    program_at_ = pc_;
  } else if (target < 8 || target == 10) {
    Used used;
    store(target, static_cast<std::uint32_t>(value), used, memory);
    if (used.counted != 0) {
      count(target);
    }
  }
}

template <class Memory>
void ScuDsp::start_transfer(std::uint32_t op, Memory& memory) {
  next();
  if (moving_) {
    transfer(memory);
  }
  moving_ = true;
  outward_ = (op & 1U << 12) != 0;
  hold_ = (op & 1U << 14) != 0;
  length_ = static_cast<std::uint8_t>(op);
  if ((op & 1U << 13) != 0) {
    const int bank = static_cast<int>(op & 3);
    length_ = static_cast<std::uint8_t>(word(bank));
    if ((op & 4) != 0) {
      count(bank);
    }
  }
  bank_ = op >> 8 & 7;
  const std::uint32_t stride = op >> 15 & 7;
  step_ = (outward_ ? 1U << stride : 1U << (stride & 2)) & ~1U;
  outside_ = outward_ ? write_to_ : read_from_;
}

// All of it at once.
template <class Memory>
void ScuDsp::transfer(Memory& memory) {
  const ScuBus bus = scu_bus(outside_);
  moving_ = false;
  if (bus == ScuBus::None) {
    return;
  }
  const bool to_program = !outward_ && bank_ == kToProgram;
  do {
    if (outward_) {
      const std::uint32_t value = bank_ < 4 ? word(bank_) : 0xFFFFFFFF;
      if (bus == ScuBus::B) {
        memory.scu_write(outside_, value >> 16, 2);
        outside_ += step_;
        memory.scu_write(outside_ & kReach, value & 0xFFFF, 2);
      } else {
        memory.scu_write(outside_ & ~3U, value, 4);
      }
      outside_ += step_;
    } else {
      std::uint32_t value = 0;
      if (bus == ScuBus::B) {
        value = memory.scu_read(outside_ & ~1U, 2) << 16;
        value |= memory.scu_read((outside_ | 2) & ~1U, 2);
        outside_ += 4;
      } else {
        value = memory.scu_read(outside_ & ~3U, 4);
        outside_ += step_;
      }
      if (bank_ < 4) {
        word(bank_) = value;
      } else if (to_program) {
        program_[program_at_++] = value;
      }
    }
    outside_ &= kReach;
    if (bank_ < 4) {
      count(bank_);
    }
  } while (--length_ != 0);

  if (!hold_) {
    if (step_ == 0) {
      (outward_ ? write_to_ : read_from_) += 4;
    } else if (outward_) {
      outside_ -= bus == ScuBus::B ? step_ * 2 : step_;
      write_to_ = (outside_ + 4) & ~3U & kReach;
    } else {
      read_from_ = outside_;
    }
  }
  if (to_program) {
    fetched_ = 0;
    pc_ = top_;
  }
}

} // namespace vitrine::devices
