// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders:Juergen Buchmueller
// Derived from: MAME @ db241df3f0 src/devices/cpu/upd7810/upd7810.cpp, upd7810_opcodes.cpp, upd7810_table.cpp (the
// uPD78C11's part)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include <algorithm>
#include <span>
#include <utility>

namespace vitrine::devices {

namespace upd7810 {

constexpr Timing timing_of(int opcode) {
  if (opcode >= 0xC0) { // JR
    return {1, 10, 4};
  }
  if (opcode >= 0x80 && opcode < 0xA0) { // CALT
    return {1, 16, 4};
  }
  if (opcode >= 0xA0) {
    const bool store = (opcode & 0x10) != 0;
    const int column = opcode & 0x0F;
    if (column == 0x0B || column == 0x0F) { // LDAX and STAX with a byte
      return {2, 13, 7};
    }
    if (column >= 0x0C) { // by HL and a register
      return {1, 13, 7};
    }
    if (column < 5) { // POP, PUSH
      return {1, static_cast<std::uint8_t>(store ? 13 : 10), 4};
    }
    if (column == 8 || column == 9) { // INX EA, DCX EA; RET, RETS
      return {1, static_cast<std::uint8_t>(store ? 10 : 7), 4};
    }
    return {1, 4, 4};
  }
  if (opcode >= 0x78) { // CALF
    return {2, 13, 7};
  }
  const int row = opcode >> 4;
  const int column = opcode & 0x0F;
  if (column == 5) { // a working register with a byte
    return {3, static_cast<std::uint8_t>(row < 2 ? 19 : 13), 10};
  }
  if (column == 7 || (column == 6 && row > 0) || opcode >= 0x68) { // the accumulator with a byte; MVI
    if (opcode == 0x71) {
      return {3, 13, 10};
    }
    if (opcode == 0x72) {
      return {1, 16, 4};
    }
    return opcode >= 0x70 && column < 6 ? Timing{1, 4, 4} : Timing{2, 7, 7};
  }
  if (row < 4) {
    if (column == 2 || column == 3 || (row >= 2 && column >= 9)) { // INX, DCX; LDAX, STAX
      return {1, 7, 4};
    }
    if (column == 4) { // LXI
      return {3, 10, 10};
    }
  }
  if (opcode >= 0x58 && opcode < 0x60) { // BIT
    return {2, 10, 7};
  }
  switch (opcode) {
  case 0x01: // LDAW
  case 0x49: // MVIX
  case 0x4A:
  case 0x4B:
  case 0x4E: // JRE
  case 0x4F:
  case 0x63: // STAW
    return {2, 10, 7};
  case 0x20: // INRW, DCRW
  case 0x30:
    return {2, 16, 7};
  case 0x31: // BLOCK
  case 0x62: // RETI
    return {1, 13, 4};
  case 0x40: // CALL
    return {3, 16, 10};
  case 0x44: // LXI EA
  case 0x54: // JMP
    return {3, 10, 10};
  default:
    return {1, 4, 4};
  }
}

constexpr Timing long_timing(int prefix, int code) {
  constexpr Timing kShort{2, 8, 8};
  switch (prefix) {
  case 0x48:
    if (code >= 0x80 && code < 0xA0) { // LDEAX, STEAX
      const int column = code & 0x0F;
      return column < 8 ? Timing{2, 14, 8}
                        : Timing{static_cast<std::uint8_t>(column == 0x0B || column == 0x0F ? 3 : 2), 20, 11};
    }
    if (code >= 0xC0) { // DMOV with the event counter
      return {2, 14, 8};
    }
    switch (code) {
    case 0x29: // CALB
    case 0x38: // RLD, RRD
    case 0x39:
    case 0xA8: // TABLE
      return {2, 17, 8};
    case 0x2D: // MUL
    case 0x2E:
    case 0x2F:
      return {2, 32, 8};
    case 0x3B: // HLT, STOP
    case 0xBB:
      return {2, 12, 8};
    case 0x3D: // DIV
    case 0x3E:
    case 0x3F:
      return {2, 59, 8};
    default:
      return kShort;
    }
  case 0x4C:
  case 0x4D:
    return {2, 10, 8};
  case 0x64: {
    const upd7801::Operation operation = upd7801::operation_of(code);
    const bool short_one = operation == upd7801::Operation::kNone || upd7801::only_tests(operation);
    return {3, static_cast<std::uint8_t>(short_one ? 14 : 20), 11};
  }
  case 0x70:
    if (code < 0x40) {
      return {4, 20, 14};
    }
    return code >= 0x68 && code < 0x80 ? Timing{4, 17, 14} : Timing{2, 11, 8};
  case 0x74:
    if (code < 0x80) {
      return {3, 11, 11};
    }
    return (code & 7) == 0 ? Timing{3, 14, 11} : Timing{2, 11, 8};
  default: // 0x60
    return kShort;
  }
}

constexpr std::array<Timing, 256> make_timings() {
  std::array<Timing, 256> timings{};
  for (std::size_t opcode = 0; opcode < timings.size(); ++opcode) {
    timings[opcode] = timing_of(static_cast<int>(opcode));
  }
  return timings;
}
inline constexpr std::array<Timing, 256> kTimings = make_timings();

} // namespace upd7810

template <class Link>
void Upd7810<Link>::reset() {
  // The RAM's switch is as it was; what the registers hold isn't defined.
  pc = 0;
  psw = 0;
  events_ = 0;
  mask_ = 0xFFFF;
  latches_ = {};
  modes_.fill(0xFF);
  control_mode_ = 0;
  memory_mode_ = memory_mode_ & 0x08;
  converter_mode_ = 0;
  serial_mode_ = 0;
  interrupts_ = false;
  interrupts_to_be_ = false;
  halted_ = false;
  stopped_ = false;
  timer_mode_ = 0xFF;
  compare_ = {};
  count_ = {};
  prescale_ = {};
  output_ = false;
  event_mode_ = 0xFF;
  output_mode_ = 0;
  event_compare_ = {};
  event_count_ = 0;
  event_prescale_ = 0;
  next_level_ = {};
  counter_output_ = {};
  offset_ = 0;
  for (const Port port : {kPortA, kPortB, kPortC, kPortF}) {
    drive(port);
  }
}

// ---- pins ----

template <class Link>
void Upd7810<Link>::set_nmi(bool level) {
  if (nmi_ && !level) {
    events_ |= bit(kNmi);
  }
  nmi_ = level;
}

template <class Link>
void Upd7810<Link>::set_int1(bool level) {
  if (level && !int1_) {
    events_ |= bit(kInt1);
  }
  int1_ = level;
}

template <class Link>
void Upd7810<Link>::set_int2(bool level) {
  if (int2_ && !level) {
    events_ |= bit(kInt2);
  }
  int2_ = level;
}

// Port D has one direction, and it is the bus where the mode says so, with as much of port F as the addresses take.
template <class Link>
std::uint8_t Upd7810<Link>::read_pins(Port port) {
  constexpr std::uint8_t kBus = 0x06;
  if (port == kPortD) {
    if ((memory_mode_ & kBus) != 0) {
      return 0xFF;
    }
    return (memory_mode_ & 1) != 0 ? latches_[port] : link_.read_port(port);
  }
  const std::uint8_t inputs = mode(port);
  int value = latches_[port] & ~inputs;
  if (inputs != 0) {
    value |= link_.read_port(port) & inputs;
  }
  if (port == kPortC) {
    const std::array<bool, 8> functions = {
        false, false, false, int2_, output_, false, counter_output_[0], counter_output_[1]};
    for (std::size_t pin = 0; pin < functions.size(); ++pin) {
      if ((control_mode_ >> pin & 1) != 0) {
        value = (value & ~(1 << pin)) | (functions[pin] ? 1 << pin : 0);
      }
    }
  } else if (port == kPortF) {
    constexpr std::array<int, 4> kAddressLines = {0x00, 0x0F, 0x3F, 0xFF};
    value |= kAddressLines[static_cast<std::size_t>((memory_mode_ & kBus) >> 1)];
  }
  return static_cast<std::uint8_t>(value);
}

template <class Link>
void Upd7810<Link>::drive(Port port) {
  int value = latches_[port] | mode(port);
  if (port == kPortC) {
    constexpr int kOutput = 0x10;
    constexpr int kCounterOutput = 0x40;
    const auto put = [&](int pin, bool level) {
      if ((control_mode_ & pin) != 0) {
        value = level ? value | pin : value & ~pin;
      }
    };
    put(kOutput, output_);
    put(kCounterOutput, counter_output_[0]);
    put(kCounterOutput << 1, counter_output_[1]);
  }
  link_.write_port(port, static_cast<std::uint8_t>(value));
}

template <class Link>
void Upd7810<Link>::set_mode(Port port, std::uint8_t value) {
  if (modes_[port] != value) {
    modes_[port] = value;
    drive(port);
  }
}

// ---- the timers ----

template <class Link>
void Upd7810<Link>::turn_output() {
  output_ = !output_;
  if ((control_mode_ & 0x10) != 0) {
    drive(kPortC);
  }
}

template <class Link>
void Upd7810<Link>::count_timer(std::size_t timer) {
  constexpr std::uint8_t kSource = 0x03; // of what turns the output
  constexpr std::uint8_t kChained = 0x60;
  ++count_[timer];
  if (count_[timer] != compare_[timer]) {
    return;
  }
  count_[timer] = 0;
  events_ |= bit(timer == 0 ? kTimer0 : kTimer1);
  if ((timer_mode_ & kSource) == timer) {
    turn_output();
  }
  if (timer == 0 && (timer_mode_ & (kChained | 0x80)) == kChained) {
    count_timer(1);
  }
}

template <class Link>
void Upd7810<Link>::run_timer(std::size_t timer, int states, int divider) {
  int& prescale = prescale_[timer];
  prescale += states;
  while (prescale >= divider) {
    prescale -= divider;
    offset_ = states - prescale;
    count_timer(timer);
  }
}

template <class Link>
void Upd7810<Link>::run_timers(int states) {
  constexpr std::array<int, 2> kReset = {0x10, 0x80};
  constexpr std::array<int, 2> kClock = {2, 5}; // where the mode's bits for each begin
  for (const std::size_t timer : {std::size_t{0}, std::size_t{1}}) {
    if ((timer_mode_ & kReset[timer]) != 0) {
      count_[timer] = 0;
      continue;
    }
    const int clock = timer_mode_ >> kClock[timer] & 3; // 2 is the pin TI, and 3 nothing or the first timer
    if (clock < 2) {
      run_timer(timer, states, clock == 0 ? kCountStates : kSlowCountStates);
    }
  }
  constexpr int kByStates = 0x02;
  if ((timer_mode_ & 0x03) == kByStates) {
    for (offset_ = 1; offset_ <= states; ++offset_) {
      turn_output();
    }
  }
  constexpr int kClearing = 0x0C;
  constexpr int kInput = 0x03; // other than 0: by the pin CI, which nothing here has
  if ((event_mode_ & kClearing) == 0) {
    event_count_ = 0;
  } else if ((event_mode_ & kInput) == 0) {
    event_prescale_ += states;
    while (event_prescale_ >= kCountStates) {
      event_prescale_ -= kCountStates;
      offset_ = states - event_prescale_;
      count_event();
    }
  }
  offset_ = states;
}

template <class Link>
void Upd7810<Link>::count_event() {
  ++event_count_;
  const std::array<bool, 2> met = {event_count_ == event_compare_[0], event_count_ == event_compare_[1]};
  events_ |= (met[0] ? bit(kEvent0) : 0U) | (met[1] ? bit(kEvent1) : 0U);
  constexpr int kOwn = 0; // which match an output follows: its own, its own or the pin CI, or both
  constexpr int kOwnOrPin = 2;
  constexpr int kBoth = 3;
  for (const std::size_t output : {std::size_t{0}, std::size_t{1}}) {
    const int source = event_mode_ >> (output == 0 ? 4 : 6) & 3;
    if (((source == kOwn || source == kOwnOrPin) && met[output]) || (source == kBoth && (met[0] || met[1]))) {
      write_counter_output(output);
    }
  }
  constexpr int kFree = 0x04;
  constexpr int kToSecond = 0x0C;
  const int clearing = event_mode_ & 0x0C;
  if (clearing == kFree && event_count_ == 0) {
    events_ |= bit(kOverflow);
  } else if (clearing == kToSecond && met[1]) {
    event_count_ = 0;
  }
}

template <class Link>
void Upd7810<Link>::write_counter_output(std::size_t output) {
  constexpr std::array<int, 2> kTurns = {0x02, 0x20};
  counter_output_[output] = next_level_[output];
  if ((output_mode_ & kTurns[output]) != 0) {
    next_level_[output] = !next_level_[output];
  }
  if ((control_mode_ & 0x40 << output) != 0) {
    drive(kPortC);
  }
}

// EOM: for each output its lowest bit gives it the next level now, the third makes that low and the fourth high; those
// three go back to nought.
template <class Link>
void Upd7810<Link>::write_output_mode(std::uint8_t value) {
  output_mode_ = value;
  for (const std::size_t output : {std::size_t{0}, std::size_t{1}}) {
    const int bits = value >> (output * 4) & 0x0F;
    const int level = bits >> 2;
    if (level == 1 || level == 2) {
      next_level_[output] = level == 2;
    }
    if ((bits & 1) != 0) {
      write_counter_output(output);
    }
  }
  output_mode_ = value & 0x22;
}

// ---- running ----

template <class Link>
int Upd7810<Link>::execute() {
  int states = 1;
  if (stopped_) { // even the crystal stands still, until /NMI
    stopped_ = (events_ & bit(kNmi)) == 0;
    interrupted_ = false;
    if (!stopped_) {
      take_interrupt();
      interrupts_ = interrupts_to_be_;
    }
    return states;
  }
  if (halted_) {
    run_timers(states);
  } else {
    const std::uint8_t opcode = fetch();
    // Each forgets the others' loads but not its own.
    if (opcode == 0x69) {
      set_flag(kLoadedHl, false);
    } else if (opcode == 0x34 || opcode == 0x6F) {
      set_flag(kLoadedA, false);
    } else {
      set_flag(kLoadedHl | kLoadedA, false);
    }
    const bool prefix = upd7801::is_prefix(opcode);
    const int code = prefix ? fetch() : 0;
    const upd7810::Timing timing = prefix ? upd7810::long_timing(opcode, code) : upd7810::kTimings[opcode];
    constexpr std::uint8_t kSofti = 0x72;
    if ((psw & kSkip) != 0 && opcode != kSofti) {
      set_flag(kSkip, false);
      states = timing.skipped;
      pc = static_cast<std::uint16_t>(pc + timing.length - (prefix ? 2 : 1));
      run_timers(states);
    } else {
      states = timing.states;
      run_timers(states);
      switch (prefix ? opcode : 0) {
      case 0x48:
        instruction_48(code);
        break;
      case 0x4C:
        r[A] = read_special(code & 0x3F);
        break;
      case 0x4D:
        write_special(code & 0x3F, r[A]);
        break;
      case 0x60:
        instruction_60(code);
        break;
      case 0x64:
        instruction_64(code);
        break;
      case 0x70:
        instruction_70(code);
        break;
      case 0x74:
        instruction_74(code);
        break;
      default:
        instruction(opcode);
        break;
      }
    }
  }
  interrupted_ = false;
  take_interrupt();
  interrupts_ = interrupts_to_be_;
  offset_ = 0;
  return states;
}

// Two share each vector. The one that asked is only forgotten if the other is masked: else the routine has to look.
template <class Link>
void Upd7810<Link>::take_interrupt() {
  constexpr std::uint32_t kMaskable = 0x07FE;
  const std::uint32_t waiting = events_ & (bit(kNmi) | (kMaskable & ~std::uint32_t{mask_}));
  if (waiting == 0) {
    return;
  }
  halted_ = false;
  if (!interrupts_ && (waiting & bit(kNmi)) == 0) {
    return;
  }
  unsigned source = 0;
  while ((waiting >> source & 1) == 0) {
    ++source;
  }
  push(psw);
  push_pc();
  constexpr std::uint16_t kNmiVector = 0x0004;
  pc = source == kNmi ? kNmiVector : static_cast<std::uint16_t>((source + 1) / 2 * 8);
  const unsigned other = ((source - 1) ^ 1U) + 1;
  if (source == kNmi || (mask_ >> other & 1) != 0) {
    events_ &= ~(std::uint32_t{1} << source);
  }
  interrupted_ = true;
  interrupts_to_be_ = false;
  set_flag(kSkip | kLoadedHl | kLoadedA, false);
}

template <class Link>
std::uint16_t Upd7810<Link>::fetch16() {
  const int low = fetch();
  return static_cast<std::uint16_t>(low | fetch() << 8);
}

template <class Link>
std::uint16_t Upd7810<Link>::fetch_working() {
  return static_cast<std::uint16_t>(r[V] << 8 | fetch());
}

template <class Link>
void Upd7810<Link>::push_pc() {
  push(static_cast<std::uint8_t>(pc >> 8));
  push(static_cast<std::uint8_t>(pc & 0xFF));
}

template <class Link>
void Upd7810<Link>::pull_pc() {
  const int low = pull();
  pc = static_cast<std::uint16_t>(low | pull() << 8);
}

template <class Link>
void Upd7810<Link>::call(std::uint16_t address) {
  push_pc();
  pc = address;
}

template <class Link>
std::uint16_t Upd7810<Link>::read16(std::uint16_t address) {
  const int low = link_.read(address);
  return static_cast<std::uint16_t>(low | link_.read(static_cast<std::uint16_t>(address + 1)) << 8);
}

template <class Link>
void Upd7810<Link>::write16(std::uint16_t address, std::uint16_t value) {
  link_.write(address, static_cast<std::uint8_t>(value & 0xFF));
  link_.write(static_cast<std::uint16_t>(address + 1), static_cast<std::uint8_t>(value >> 8));
}

template <class Link>
void Upd7810<Link>::set_pair(int high, int value) {
  r[static_cast<std::size_t>(high)] = static_cast<std::uint8_t>(value >> 8 & 0xFF);
  r[static_cast<std::size_t>(high) + 1] = static_cast<std::uint8_t>(value & 0xFF);
}

template <class Link>
std::uint16_t Upd7810<Link>::pair_address(int mode, int size) {
  constexpr int kStepped = 4; // from this mode on
  const int high = mode < kStepped ? 2 * mode : (mode & 1) != 0 ? int{H} : int{D};
  const std::uint16_t address = pair(high);
  if (mode >= kStepped) {
    set_pair(high, address + (mode < kStepped + 2 ? size : -size));
  }
  return address;
}

template <class Link>
std::uint16_t Upd7810<Link>::indexed_address(int mode) {
  switch (mode) {
  case 3:
    return static_cast<std::uint16_t>(pair(D) + fetch());
  case 4:
    return static_cast<std::uint16_t>(pair(H) + r[A]);
  case 5:
    return static_cast<std::uint16_t>(pair(H) + r[B]);
  case 6:
    return static_cast<std::uint16_t>(pair(H) + ea);
  default:
    return static_cast<std::uint16_t>(pair(H) + fetch());
  }
}

// ---- arithmetic, on 8 bits or 16: `most` is the largest number ----

template <class Link>
int Upd7810<Link>::add(int left, int right, int carry, int most) {
  const int sum = left + right + carry;
  set_flag(kZero, (sum & most) == 0);
  set_flag(kCarry, sum > most);
  set_flag(kHalfCarry, (left & 0x0F) + (right & 0x0F) + carry > 0x0F);
  return sum & most;
}

template <class Link>
int Upd7810<Link>::subtract(int left, int right, int borrow, int most) {
  const int difference = left - right - borrow;
  set_flag(kZero, (difference & most) == 0);
  set_flag(kCarry, difference < 0);
  set_flag(kHalfCarry, (left & 0x0F) - (right & 0x0F) - borrow < 0);
  return difference & most;
}

template <class Link>
int Upd7810<Link>::operate(Operation operation, int left, int right, int most) {
  const int carry = (psw & kCarry) != 0 ? 1 : 0;
  const auto logic = [this](int value) {
    set_flag(kZero, value == 0);
    return value;
  };
  int result = left;
  switch (operation) {
  case Operation::kNone:
    break;
  case Operation::kAnd:
    result = logic(left & right);
    break;
  case Operation::kXor:
    result = logic(left ^ right);
    break;
  case Operation::kOr:
    result = logic(left | right);
    break;
  case Operation::kAddSkipNoCarry:
    result = add(left, right, 0, most);
    skip_if((psw & kCarry) == 0);
    break;
  case Operation::kSkipGreater:
    subtract(left, right, 1, most);
    skip_if((psw & kCarry) == 0);
    break;
  case Operation::kSubSkipNoBorrow:
    result = subtract(left, right, 0, most);
    skip_if((psw & kCarry) == 0);
    break;
  case Operation::kSkipLess:
    subtract(left, right, 0, most);
    skip_if((psw & kCarry) != 0);
    break;
  case Operation::kAdd:
    result = add(left, right, 0, most);
    break;
  case Operation::kSkipBitsOn:
    logic(left & right);
    skip_if((psw & kZero) == 0);
    break;
  case Operation::kAddCarry:
    result = add(left, right, carry, most);
    break;
  case Operation::kSkipBitsOff:
    logic(left & right);
    skip_if((psw & kZero) != 0);
    break;
  case Operation::kSub:
    result = subtract(left, right, 0, most);
    break;
  case Operation::kSkipNotEqual:
    subtract(left, right, 0, most);
    skip_if((psw & kZero) == 0);
    break;
  case Operation::kSubBorrow:
    result = subtract(left, right, carry, most);
    break;
  case Operation::kSkipEqual:
    subtract(left, right, 0, most);
    skip_if((psw & kZero) != 0);
    break;
  }
  return result;
}

template <class Link>
std::uint8_t Upd7810<Link>::step(std::uint8_t value, bool up) {
  const bool carry = (psw & kCarry) != 0;
  const int result = up ? add(value, 1, 0) : subtract(value, 1, 0);
  skip_if((psw & kCarry) != 0);
  set_flag(kCarry, carry);
  return static_cast<std::uint8_t>(result);
}

template <class Link>
void Upd7810<Link>::decimal_adjust() {
  const int low = r[A] & 0x0F;
  const int high = r[A] >> 4;
  const bool carry = (psw & kCarry) != 0;
  int correction = 0;
  if ((psw & kHalfCarry) == 0) {
    if (low < 10) {
      correction = high >= 10 || carry ? 0x60 : 0;
    } else {
      correction = high < 9 && !carry ? 0x06 : 0x66;
    }
  } else if (low < 4) {
    correction = high < 10 && !carry ? 0x06 : 0x66;
  }
  r[A] = static_cast<std::uint8_t>(add(r[A], correction, 0));
  if (carry) {
    set_flag(kCarry, true);
  }
}

// ---- the special registers ----

template <class Link>
std::uint8_t Upd7810<Link>::read_special(int index) {
  switch (index) {
  case kPa:
    return read_pins(kPortA);
  case kPb:
    return read_pins(kPortB);
  case kPc:
    return read_pins(kPortC);
  case kPd:
    return read_pins(kPortD);
  case kPf:
    return read_pins(kPortF);
  case kMkh:
    return static_cast<std::uint8_t>(mask_ >> 8);
  case kMkl:
    return static_cast<std::uint8_t>(mask_ & 0xFF);
  case kAnm:
    return converter_mode_;
  case kSmh:
    return serial_mode_;
  case kEom:
    return output_mode_;
  case kTmm:
    return timer_mode_;
  default: // the serial port's and the converter's
    return 0;
  }
}

template <class Link>
void Upd7810<Link>::write_special(int index, std::uint8_t value) {
  const auto latch = [&](Port port) {
    latches_[port] = value;
    drive(port);
  };
  constexpr std::uint8_t kSends = 0x04;
  switch (index) {
  case kPa:
    latch(kPortA);
    break;
  case kPb:
    latch(kPortB);
    break;
  case kPc:
    latch(kPortC);
    break;
  case kPd:
    latches_[kPortD] = value;
    if ((memory_mode_ & 0x07) == 1) {
      link_.write_port(kPortD, value);
    }
    break;
  case kPf:
    latch(kPortF);
    break;
  case kMkh:
    mask_ = static_cast<std::uint16_t>((mask_ & 0x00FF) | value << 8);
    break;
  case kMkl:
    mask_ = static_cast<std::uint16_t>((mask_ & 0xFF00) | value);
    break;
  case kAnm:
    converter_mode_ = value;
    break;
  case kSmh:
    if ((serial_mode_ & kSends) == 0 && (value & kSends) != 0) {
      events_ |= bit(kSent); // there is room for a byte
    }
    serial_mode_ = value;
    break;
  case kEom:
    write_output_mode(value);
    break;
  case kEtmm:
    event_mode_ = value;
    break;
  case kTmm:
    timer_mode_ = value;
    break;
  case kMm:
    memory_mode_ = value;
    break;
  case kMcc:
    if (control_mode_ != value) {
      control_mode_ = value;
      drive(kPortC);
    }
    break;
  case kMa:
    set_mode(kPortA, value);
    break;
  case kMb:
    set_mode(kPortB, value);
    break;
  case kMc:
    set_mode(kPortC, value);
    break;
  case kMf:
    set_mode(kPortF, value);
    break;
  case kTm0:
    compare_[0] = value;
    break;
  case kTm1:
    compare_[1] = value;
    break;
  default:
    break;
  }
}

// ---- instructions ----

template <class Link>
void Upd7810<Link>::instruction(std::uint8_t opcode) {
  if (opcode >= 0xC0) { // JR: six bits, signed
    const int offset = (opcode & 0x1F) - (opcode & 0x20);
    pc = static_cast<std::uint16_t>(pc + offset);
    return;
  }
  const int row = opcode >> 4;
  const int column = opcode & 0x0F;
  const std::size_t named = opcode & 7;
  if (opcode >= 0xA0) {
    constexpr int kAccumulator = 4; // among the pairs
    if (column >= 0x0B) {
      const std::uint16_t address = indexed_address(column & 7);
      if (row == 0x0A) {
        r[A] = link_.read(address);
      } else {
        link_.write(address, r[A]);
      }
    } else if (column <= kAccumulator) {
      const bool wide = column == kAccumulator;
      if (row == 0x0B) {
        const std::uint16_t value = wide ? ea : pair(2 * column);
        push(static_cast<std::uint8_t>(value >> 8));
        push(static_cast<std::uint8_t>(value & 0xFF));
      } else {
        const int low = pull();
        const int value = low | pull() << 8;
        if (wide) {
          ea = static_cast<std::uint16_t>(value);
        } else {
          set_pair(2 * column, value);
        }
      }
    } else if (column < 8) { // DMOV
      const int high = 2 * (column - kAccumulator);
      if (row == 0x0A) {
        ea = pair(high);
      } else {
        set_pair(high, ea);
      }
    } else {
      switch (opcode) {
      case 0xA8:
        ++ea;
        break;
      case 0xA9:
        --ea;
        break;
      case 0xAA: // EI
        interrupts_to_be_ = true;
        break;
      case 0xB8: // RET
        pull_pc();
        break;
      case 0xB9: // RETS
        pull_pc();
        set_flag(kSkip, true);
        break;
      default: // DI
        interrupts_ = false;
        interrupts_to_be_ = false;
        break;
      }
    }
    return;
  }
  if (opcode >= 0x80) { // CALT: through a table at &0080
    call(read16(static_cast<std::uint16_t>(0x80 + 2 * (opcode & 0x1F))));
    return;
  }
  if (opcode >= 0x78) { // CALF: into &0800-&0FFF
    const int low = fetch();
    call(static_cast<std::uint16_t>(0x800 | (opcode & 7) << 8 | low));
    return;
  }
  if (opcode >= 0x68 && opcode < 0x70) { // MVI
    const std::uint8_t value = fetch();
    const std::uint8_t loaded = named == A ? kLoadedA : named == L ? kLoadedHl : std::uint8_t{0};
    if ((psw & loaded) == 0) {
      r[named] = value;
    }
    set_flag(loaded, true);
    return;
  }
  if (opcode >= 0x58 && opcode < 0x60) { // BIT
    skip_if((link_.read(fetch_working()) >> named & 1) != 0);
    return;
  }
  if (column == 5) { // a working register with a byte
    const std::uint16_t address = fetch_working();
    const std::uint8_t value = fetch();
    const int result = operate(static_cast<Operation>(2 * row + 1), link_.read(address), value);
    if (row < 2) {
      link_.write(address, static_cast<std::uint8_t>(result));
    }
    return;
  }
  if ((column == 6 && row > 0) || column == 7) { // the accumulator with a byte
    r[A] = static_cast<std::uint8_t>(operate(static_cast<Operation>(2 * row + (column & 1)), r[A], fetch()));
    return;
  }
  if (row < 2 && column >= 0x0A) { // MOV
    if (row == 0) {
      r[A] = r[named];
    } else {
      r[named] = r[A];
    }
    return;
  }
  if (row == 2 && column >= 9) {
    r[A] = link_.read(pair_address(column - 8));
    return;
  }
  if (row == 3 && column >= 9) {
    link_.write(pair_address(column - 8), r[A]);
    return;
  }
  switch (opcode) {
  case 0x01:
    r[A] = link_.read(fetch_working());
    break;
  case 0x63:
    link_.write(fetch_working(), r[A]);
    break;
  case 0x02:
    ++sp;
    break;
  case 0x03:
    --sp;
    break;
  case 0x04:
    sp = fetch16();
    break;
  case 0x44:
    ea = fetch16();
    break;
  case 0x08:
    r[A] = static_cast<std::uint8_t>(ea >> 8);
    break;
  case 0x09:
    r[A] = static_cast<std::uint8_t>(ea & 0xFF);
    break;
  case 0x18:
    ea = static_cast<std::uint16_t>((ea & 0x00FF) | r[A] << 8);
    break;
  case 0x19:
    ea = static_cast<std::uint16_t>((ea & 0xFF00) | r[A]);
    break;
  case 0x12:
  case 0x22:
  case 0x32:
    set_pair(2 * row, pair(2 * row) + 1);
    break;
  case 0x13:
  case 0x23:
  case 0x33:
    set_pair(2 * row, pair(2 * row) - 1);
    break;
  case 0x14:
  case 0x24:
    set_pair(2 * row, fetch16());
    break;
  case 0x34: {
    const std::uint16_t value = fetch16();
    if ((psw & kLoadedHl) == 0) {
      set_pair(H, value);
    }
    set_flag(kLoadedHl, true);
    break;
  }
  case 0x62: // RETI
    pull_pc();
    psw = pull();
    break;
  case 0x10: // EXA
    std::swap(r[V], shadow[V]);
    std::swap(r[A], shadow[A]);
    std::swap(ea, shadow_ea);
    break;
  case 0x11: // EXX
    std::swap_ranges(r.begin() + B, r.end(), shadow.begin() + B);
    break;
  case 0x50: // EXH
    std::swap(r[H], shadow[H]);
    std::swap(r[L], shadow[L]);
    break;
  case 0x20:
  case 0x30: {
    const std::uint16_t address = fetch_working();
    link_.write(address, step(link_.read(address), opcode == 0x20));
    break;
  }
  case 0x21: // JB
    pc = pair(B);
    break;
  case 0x31: { // BLOCK: a byte a time, again until C has run out
    const std::uint8_t value = link_.read(pair_address(5));
    link_.write(pair_address(4), value);
    --r[C];
    const bool done = r[C] == 0xFF;
    set_flag(kCarry, done);
    if (!done) {
      --pc;
    }
    break;
  }
  case 0x41:
  case 0x42:
  case 0x43:
  case 0x51:
  case 0x52:
  case 0x53:
    r[named] = step(r[named], row == 4);
    break;
  case 0x40:
    call(fetch16());
    break;
  case 0x54:
    pc = fetch16();
    break;
  case 0x49:
  case 0x4A:
  case 0x4B: {
    const std::uint8_t value = fetch();
    link_.write(pair(2 * (opcode & 3)), value);
    break;
  }
  case 0x4E:
  case 0x4F: { // JRE
    const int offset = fetch() - ((opcode & 1) != 0 ? 0x100 : 0);
    pc = static_cast<std::uint16_t>(pc + offset);
    break;
  }
  case 0x61:
    decimal_adjust();
    break;
  case 0x71: {
    const std::uint16_t address = fetch_working();
    link_.write(address, fetch());
    break;
  }
  case 0x72: // SOFTI
    push(psw);
    call(0x0060);
    break;
  default: // NOP, and the codes that have no instruction
    break;
  }
}

// The code's rows 0 and 2 shift, the first of them skipping on a carry, and 3 rotates; columns 1 to 3 to the right and
// 5 to 7 to the left.
template <class Link>
void Upd7810<Link>::shift(int code) {
  auto& value = r[static_cast<std::size_t>(code & 3)];
  const int row = code >> 4;
  const int carry = row == 3 && (psw & kCarry) != 0 ? 1 : 0;
  if ((code & 4) != 0) {
    set_flag(kCarry, (value & 0x80) != 0);
    value = static_cast<std::uint8_t>(value << 1 | carry);
  } else {
    set_flag(kCarry, (value & 1) != 0);
    value = static_cast<std::uint8_t>(value >> 1 | carry << 7);
  }
  if (row == 0) {
    skip_if((psw & kCarry) != 0);
  }
}

template <class Link>
void Upd7810<Link>::multiply_or_divide(int code) {
  auto& value = r[static_cast<std::size_t>(code & 3)];
  if (code < 0x30) {
    ea = static_cast<std::uint16_t>(r[A] * value);
  } else if (value != 0) {
    const int left = ea % value;
    ea = static_cast<std::uint16_t>(ea / value);
    value = static_cast<std::uint8_t>(left);
  } else {
    value = static_cast<std::uint8_t>(ea & 0xFF);
    ea = 0xFFFF;
  }
}

// SKIT and SKNIT: they also forget the event.
template <class Link>
void Upd7810<Link>::skip_by_event(int code) {
  const int number = code & 0x1F;
  const bool wanted = code < 0x60;
  if (number == kNmi) { // the pin itself
    skip_if(nmi_ == wanted);
    return;
  }
  const std::uint32_t event = std::uint32_t{1} << number;
  skip_if(((events_ & event) != 0) == wanted);
  events_ &= ~event;
}

template <class Link>
void Upd7810<Link>::instruction_48(int code) {
  const int row = code >> 4;
  const int column = code & 0x0F;
  const int carry = (psw & kCarry) != 0 ? 1 : 0;
  if (row < 4 && row != 1 && column < 8 && (column & 3) != 0) {
    shift(code);
    return;
  }
  if ((row == 2 || row == 3) && column >= 0x0D) {
    multiply_or_divide(code);
    return;
  }
  if (row >= 4 && row < 8) {
    skip_by_event(code);
    return;
  }
  if (row == 8 || row == 9) {
    constexpr int kPlain = 2;
    constexpr int kIndexed = 0x0B;
    if (column < kPlain || (column > 5 && column < kIndexed)) {
      return;
    }
    const std::uint16_t address = column < kIndexed ? pair_address(column, 2) : indexed_address(column & 7);
    if (row == 8) {
      ea = read16(address);
    } else {
      write16(address, ea);
    }
    return;
  }
  switch (code) {
  case 0x0A:
    skip_if(carry != 0);
    break;
  case 0x0B:
    skip_if((psw & kHalfCarry) != 0);
    break;
  case 0x0C:
    skip_if((psw & kZero) != 0);
    break;
  case 0x18: // a flag that is always nought
    skip_if(true);
    break;
  case 0x1A:
    skip_if(carry == 0);
    break;
  case 0x1B:
    skip_if((psw & kHalfCarry) == 0);
    break;
  case 0x1C:
    skip_if((psw & kZero) == 0);
    break;
  case 0x28: // JEA
    pc = ea;
    break;
  case 0x29: // CALB
    call(pair(B));
    break;
  case 0x2A:
    set_flag(kCarry, false);
    break;
  case 0x2B:
    set_flag(kCarry, true);
    break;
  case 0x38: { // RLD
    const int value = link_.read(pair(H));
    link_.write(pair(H), static_cast<std::uint8_t>(value << 4 | (r[A] & 0x0F)));
    r[A] = static_cast<std::uint8_t>((r[A] & 0xF0) | value >> 4);
    break;
  }
  case 0x39: { // RRD
    const int value = link_.read(pair(H));
    link_.write(pair(H), static_cast<std::uint8_t>(r[A] << 4 | value >> 4));
    r[A] = static_cast<std::uint8_t>((r[A] & 0xF0) | (value & 0x0F));
    break;
  }
  case 0x3A: // NEGA
    r[A] = static_cast<std::uint8_t>(-r[A]);
    break;
  case 0x3B: // HLT
    halted_ = true;
    break;
  case 0xBB: // STOP
    stopped_ = true;
    break;
  case 0xA0: // DSLR
  case 0xB0: // DRLR
    set_flag(kCarry, (ea & 1) != 0);
    ea = static_cast<std::uint16_t>(ea >> 1 | (code == 0xB0 ? carry << 15 : 0));
    break;
  case 0xA4: // DSLL
  case 0xB4: // DRLL
    set_flag(kCarry, (ea & 0x8000) != 0);
    ea = static_cast<std::uint16_t>(ea << 1 | (code == 0xB4 ? carry : 0));
    break;
  case 0xA8: { // TABLE
    const auto address = static_cast<std::uint16_t>(pc + r[A] + 1);
    r[C] = link_.read(address);
    r[B] = link_.read(static_cast<std::uint16_t>(address + 1));
    break;
  }
  case 0xC0:
    ea = event_count_;
    break;
  case 0xC1: // what the count was as the pin CI fell
    ea = 0;
    break;
  case 0xD2:
    event_compare_[0] = ea;
    break;
  case 0xD3:
    event_compare_[1] = ea;
    break;
  default:
    break;
  }
}

template <class Link>
void Upd7810<Link>::instruction_60(int code) {
  const auto named = static_cast<std::size_t>(code & 7);
  const std::size_t target = (code & 0x80) != 0 ? std::size_t{A} : named;
  const std::size_t other = (code & 0x80) != 0 ? named : std::size_t{A};
  r[target] = static_cast<std::uint8_t>(operate(upd7801::operation_of(code), r[target], r[other]));
}

// The special registers with a byte.
template <class Link>
void Upd7810<Link>::instruction_64(int code) {
  const int index = (code & 7) | (code & 0x80) >> 4;
  const std::uint8_t value = fetch();
  const Operation operation = upd7801::operation_of(code);
  if (operation == Operation::kNone) {
    write_special(index, value);
    return;
  }
  const int result = operate(operation, read_special(index), value);
  if (!upd7801::only_tests(operation)) {
    write_special(index, static_cast<std::uint8_t>(result));
  }
}

template <class Link>
void Upd7810<Link>::instruction_70(int code) {
  const auto named = static_cast<std::size_t>(code & 7);
  if (code >= 0x80) {
    if (named > 0) {
      const int value = link_.read(pair_address(static_cast<int>(named)));
      r[A] = static_cast<std::uint8_t>(operate(upd7801::operation_of(code), r[A], value));
    }
    return;
  }
  constexpr int kMost = 0xFFFF;
  if ((code & 0xDC) == 0x40) { // EADD, ESUB
    const Operation operation = code < 0x60 ? Operation::kAdd : Operation::kSub;
    ea = static_cast<std::uint16_t>(operate(operation, ea, r[named], kMost));
    return;
  }
  if (code >= 0x40 && code < 0x68) {
    return;
  }
  const std::uint16_t address = fetch16();
  if (code >= 0x78) {
    link_.write(address, r[named]);
  } else if (code >= 0x68 && code < 0x70) {
    r[named] = link_.read(address);
  } else if (code < 0x40 && (code & 0x0F) >= 0x0E) {
    const int high = code >> 4 << 1; // SP in V's place
    if ((code & 1) == 0) {
      write16(address, high == 0 ? sp : pair(high));
    } else if (high == 0) {
      sp = read16(address);
    } else {
      set_pair(high, read16(address));
    }
  }
}

// A register with a byte, the accumulator with a working register, EA with a pair.
template <class Link>
void Upd7810<Link>::instruction_74(int code) {
  const int named = code & 7;
  const Operation operation = upd7801::operation_of(code);
  if (code < 0x80) {
    auto& target = r[static_cast<std::size_t>(named)];
    target = static_cast<std::uint8_t>(operate(operation, target, fetch()));
  } else if (named == 0) {
    r[A] = static_cast<std::uint8_t>(operate(operation, r[A], link_.read(fetch_working())));
  } else if (named > 4) {
    constexpr int kMost = 0xFFFF;
    ea = static_cast<std::uint16_t>(operate(operation, ea, pair(2 * (named - 4)), kMost));
  }
}

template <class Link>
void Upd7810<Link>::sync_state(emu::StateArchive& archive) {
  archive.section("upd7810", 1, [&] {
    archive.sync_array("registers", std::span(r));
    archive.sync_array("shadow", std::span(shadow));
    archive.sync("ea", ea);
    archive.sync("shadow_ea", shadow_ea);
    archive.sync("pc", pc);
    archive.sync("sp", sp);
    archive.sync("psw", psw);
    archive.sync("events", events_);
    archive.sync("mask", mask_);
    archive.sync_array("latches", std::span(latches_));
    archive.sync_array("modes", std::span(modes_));
    archive.sync("control_mode", control_mode_);
    archive.sync("memory_mode", memory_mode_);
    archive.sync("converter_mode", converter_mode_);
    archive.sync("serial_mode", serial_mode_);
    archive.sync("interrupts", interrupts_);
    archive.sync("interrupts_to_be", interrupts_to_be_);
    archive.sync("halted", halted_);
    archive.sync("stopped", stopped_);
    archive.sync("nmi", nmi_);
    archive.sync("int1", int1_);
    archive.sync("int2", int2_);
    archive.sync("timer_mode", timer_mode_);
    archive.sync_array("compare", std::span(compare_));
    archive.sync_array("count", std::span(count_));
    archive.sync_array("prescale", std::span(prescale_));
    archive.sync("output", output_);
    archive.sync("event_mode", event_mode_);
    archive.sync("output_mode", output_mode_);
    archive.sync_array("event_compare", std::span(event_compare_));
    archive.sync("event_count", event_count_);
    archive.sync("event_prescale", event_prescale_);
    for (const std::size_t output : {std::size_t{0}, std::size_t{1}}) {
      archive.sync(output == 0 ? "next_level_0" : "next_level_1", next_level_[output]);
      archive.sync(output == 0 ? "counter_output_0" : "counter_output_1", counter_output_[output]);
    }
  });
}

} // namespace vitrine::devices
