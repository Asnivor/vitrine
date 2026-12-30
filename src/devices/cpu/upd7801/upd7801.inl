// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders:Juergen Buchmueller
// Derived from: MAME @ db241df3f0
//               src/devices/cpu/upd7810/upd7810.cpp, upd7810_opcodes.cpp, upd7810_table.cpp (the uPD7801's part)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include <algorithm>
#include <cstddef>
#include <span>
#include <utility>

namespace vitrine::devices {

namespace upd7801 {

constexpr std::array<Timing, 256> make_timings() {
  std::array<Timing, 256> timings{};
  const auto set = [&timings](int first, int last, Timing timing) {
    for (int opcode = first; opcode <= last; ++opcode) {
      timings[static_cast<std::size_t>(opcode)] = timing;
    }
  };
  set(0x00, 0x7F, {1, 4});
  set(0x80, 0xBF, {1, 19}); // CALT
  set(0xC0, 0xFF, {1, 13}); // JR
  for (int row = 0; row < 8; ++row) {
    const int base = row << 4;
    set(base + 5, base + 5, row < 2 ? Timing{3, 16} : Timing{3, 13}); // a working register with a byte
    set(base + 6, base + 7, {2, 7});                                  // the accumulator with a byte
  }
  timings[0x06] = {1, 4};
  for (int row = 0; row < 4; ++row) {
    const int base = row << 4;
    set(base + 2, base + 3, {1, 7});  // INX, DCX
    set(base + 4, base + 4, {3, 10}); // LXI
  }
  set(0x29, 0x2F, {1, 7});  // LDAX
  set(0x39, 0x3F, {1, 7});  // STAX
  set(0x49, 0x4B, {2, 10}); // MVIX
  set(0x4E, 0x4F, {2, 17}); // JRE
  set(0x58, 0x5F, {2, 10}); // BIT
  set(0x68, 0x6F, {2, 7});  // MVI
  set(0x78, 0x7F, {2, 16}); // CALF
  constexpr std::pair<int, Timing> kSingles[] = {
      {0x01, {1, 6}},  {0x08, {1, 11}}, {0x18, {1, 11}}, {0x20, {2, 13}}, {0x21, {1, 19}},
      {0x28, {2, 10}}, {0x30, {2, 13}}, {0x31, {1, 13}}, {0x38, {2, 10}}, {0x44, {3, 16}},
      {0x54, {3, 10}}, {0x62, {1, 15}}, {0x63, {1, 13}}, {0x71, {3, 13}}, {0x72, {1, 19}},
  };
  for (const auto& [opcode, timing] : kSingles) {
    timings[static_cast<std::size_t>(opcode)] = timing;
  }
  return timings;
}

inline constexpr std::array<Timing, 256> kTimings = make_timings();

constexpr Timing long_timing(int prefix, int code) {
  switch (prefix) {
  case 0x48:
    if (code < 0x40 && (code & 0x0F) == 0x0E) {
      return {2, 17}; // PUSH
    }
    if (code < 0x40 && (code & 0x0F) == 0x0F) {
      return {2, 15}; // POP
    }
    if (code == 0x38 || code == 0x39) {
      return {2, 17}; // RLD, RRD
    }
    return {2, static_cast<std::uint8_t>(code == 0x2C || code == 0x2D || code == 0x3C ? 11 : 8)};
  case 0x4C:
  case 0x4D:
    return {2, 10};
  case 0x60:
    return {2, 8};
  case 0x64:
    if (code < 0x80) {
      return {3, 11};
    }
    return {3, static_cast<std::uint8_t>(only_tests(operation_of(code)) ? 14 : 17)};
  case 0x70:
    if (code >= 0x80) {
      return {2, 11};
    }
    return {4, static_cast<std::uint8_t>(code < 0x40 ? 20 : 17)};
  default: // 0x74
    return {3, 14};
  }
}

// The uPD78C06's states for an instruction that has these on the uPD7801.
constexpr std::uint8_t cmos_states(int prefix, int opcode, Timing timing) {
  const int states = timing.states;
  if (prefix == 0) {
    if (timing.length == 1) {
      return static_cast<std::uint8_t>(opcode == 0x63                 ? 13
                                       : states == 4                  ? 6
                                       : states == 7                  ? 9
                                       : states == 11 || states == 13 ? 12
                                                                      : states);
    }
    if (opcode == 0x71) {
      return 13;
    }
    return static_cast<std::uint8_t>(timing.length == 3 ? states + 6 : states >= 16 ? 17 : states + 4);
  }
  if (prefix == 0x74 || (prefix == 0x48 && opcode == 0x3C)) {
    return static_cast<std::uint8_t>(prefix == 0x74 ? 14 : 12);
  }
  if (timing.length > 2) {
    return static_cast<std::uint8_t>(states + (timing.length == 3 ? 6 : 8));
  }
  return static_cast<std::uint8_t>(states == 15 ? 18 : states + 4);
}

constexpr std::array<Timing, 256> make_cmos_timings() {
  std::array<Timing, 256> timings = make_timings();
  for (std::size_t opcode = 0; opcode < timings.size(); ++opcode) {
    timings[opcode].states = cmos_states(0, static_cast<int>(opcode), timings[opcode]);
  }
  return timings;
}

inline constexpr std::array<Timing, 256> kCmosTimings = make_cmos_timings();

} // namespace upd7801

template <class Link, bool Cmos>
void Upd7801<Link, Cmos>::reset() {
  pc = 0;
  sp = 0;
  psw = 0;
  r[V] = 0xFF;
  requests_ = 0;
  mask_ = 0x1F;
  mode_b_ = 0xFF;
  mode_c_ = 0xFF;
  port_a_ = 0;
  port_c_ = 0;
  interrupts_ = false;
  interrupts_to_be_ = false;
  halted_ = false;
  wait_ = false;
  timer_ = 0xFFF;
  timer_left_ = 0;
  if constexpr (Cmos) { // its timer runs at once
    timer_ = 0xFF;
    timer_mode_ = 0xFF;
    timer_out_ = false;
    timer_left_ = timer_period();
  }
  serial_ = 0xFF;
  serial_bits_ = 0;
  serial_left_ = 0;
}

// ---- pins ----

template <class Link, bool Cmos>
void Upd7801<Link, Cmos>::set_int0(bool level) {
  requests_ = static_cast<std::uint8_t>(level ? requests_ | kInt0 : requests_ & ~kInt0);
}

template <class Link, bool Cmos>
void Upd7801<Link, Cmos>::set_int1(bool level) {
  if (level && !int1_) {
    requests_ |= kInt1;
  }
  int1_ = level;
}

template <class Link, bool Cmos>
void Upd7801<Link, Cmos>::set_int2(bool level) {
  if (level != int2_ && level == ((mask_ & kInt2Rising) != 0)) {
    requests_ |= kInt2;
  }
  int2_ = level;
}

template <class Link, bool Cmos>
bool Upd7801<Link, Cmos>::serial_enabled() {
  constexpr std::uint8_t kSelect = 0x04; // the /SCS pin
  return (mode_c_ & kSerialEnabled) != 0 || (link_.read_port(kPortC) & kSelect) == 0;
}

template <class Link, bool Cmos>
void Upd7801<Link, Cmos>::shift_serial_in() {
  serial_ = static_cast<std::uint8_t>(serial_ << 1 | (serial_in_ ? 1 : 0));
  ++serial_bits_;
  if (serial_bits_ == 8) {
    serial_bits_ = 0;
    serial_left_ = 0;
    requests_ |= kIntS;
  }
}

template <class Link, bool Cmos>
void Upd7801<Link, Cmos>::set_serial_clock(bool level) {
  if (level == serial_clock_) {
    return;
  }
  serial_clock_ = level;
  if ((mode_c_ & kExternalClock) == 0 || !serial_enabled()) {
    return;
  }
  if (level) {
    shift_serial_in();
  } else {
    link_.serial_out((serial_ & 0x80) != 0);
  }
}

template <class Link, bool Cmos>
void Upd7801<Link, Cmos>::run_serial(int states) {
  serial_left_ -= states;
  while (serial_left_ <= 0) {
    if ((mode_c_ & kExternalClock) == 0 && serial_enabled()) {
      link_.serial_out((serial_ & 0x80) != 0);
      shift_serial_in();
      if (serial_bits_ == 0) {
        return;
      }
    }
    serial_left_ += kSerialStates;
  }
}

// ---- running ----

template <class Link, bool Cmos>
int Upd7801<Link, Cmos>::execute() {
  int states = 1;
  if (!wait_ && !halted_) {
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
    const upd7801::Timing timing = prefix ? upd7801::long_timing(opcode, code) : upd7801::kTimings[opcode];
    states = timing.states;
    if constexpr (Cmos) {
      states = prefix ? upd7801::cmos_states(opcode, code, timing) : upd7801::kCmosTimings[opcode].states;
    }
    constexpr std::uint8_t kSofti = 0x72;
    if ((psw & kSkip) != 0 && opcode != kSofti) {
      set_flag(kSkip, false);
      pc = static_cast<std::uint16_t>(pc + timing.length - (prefix ? 2 : 1));
    } else if (!prefix) {
      instruction(opcode);
    } else {
      switch (opcode) {
      case 0x48:
        instruction_48(code);
        break;
      case 0x4C:
        r[A] = code < 0xC0 ? link_.read(static_cast<std::uint16_t>(r[B] << 8 | code)) : read_special(code & 0x0F);
        break;
      case 0x4D:
        instruction_4d(code);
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
      default:
        instruction_74(code);
        break;
      }
    }
  }
  if (serial_left_ > 0) {
    run_serial(states);
  }
  if (timer_left_ > 0) {
    timer_left_ -= states;
    if (timer_left_ <= 0) {
      timer_left_ += timer_period();
      requests_ |= kIntT;
      if constexpr (Cmos) {
        constexpr std::uint8_t kOutput = 0x03; // 0: the pin turns at each
        if ((timer_mode_ & kOutput) == 0) {
          timer_out_ = !timer_out_;
          link_.timer_out(timer_out_);
        }
      }
    }
  }
  interrupted_ = false;
  take_interrupt();
  return states;
}

template <class Link, bool Cmos>
void Upd7801<Link, Cmos>::take_interrupt() {
  if (interrupts_to_be_) {
    interrupts_to_be_ = false;
    interrupts_ = true;
    return;
  }
  const int waiting = requests_ & ~mask_ & 0x1F;
  if (waiting == 0) {
    return;
  }
  halted_ = false;
  if (!interrupts_) {
    return;
  }
  constexpr std::array<std::uint16_t, 5> kVectors = {0x0004, 0x0008, 0x0010, 0x0020, 0x0040};
  std::size_t source = 0;
  while ((waiting >> source & 1) == 0) {
    ++source;
  }
  push(psw);
  push_pc();
  pc = kVectors[source];
  interrupted_ = true;
  set_flag(kSkip | kLoadedHl | kLoadedA, false);
  interrupts_ = false;
  if (source > 0) {
    requests_ = static_cast<std::uint8_t>(requests_ & ~(1u << source));
  }
}

template <class Link, bool Cmos>
std::uint16_t Upd7801<Link, Cmos>::fetch16() {
  const int low = fetch();
  return static_cast<std::uint16_t>(low | fetch() << 8);
}

template <class Link, bool Cmos>
std::uint16_t Upd7801<Link, Cmos>::fetch_working() {
  return static_cast<std::uint16_t>(r[V] << 8 | fetch());
}

template <class Link, bool Cmos>
void Upd7801<Link, Cmos>::push_pc() {
  push(static_cast<std::uint8_t>(pc >> 8));
  push(static_cast<std::uint8_t>(pc & 0xFF));
}

template <class Link, bool Cmos>
void Upd7801<Link, Cmos>::pull_pc() {
  const int low = pull();
  pc = static_cast<std::uint16_t>(low | pull() << 8);
}

template <class Link, bool Cmos>
void Upd7801<Link, Cmos>::call(std::uint16_t address) {
  push_pc();
  pc = address;
}

template <class Link, bool Cmos>
void Upd7801<Link, Cmos>::set_pair(int high, int value) {
  r[static_cast<std::size_t>(high)] = static_cast<std::uint8_t>(value >> 8 & 0xFF);
  r[static_cast<std::size_t>(high) + 1] = static_cast<std::uint8_t>(value & 0xFF);
}

template <class Link, bool Cmos>
std::uint16_t Upd7801<Link, Cmos>::pair_address(int mode) {
  constexpr int kStepped = 4; // from this mode on
  const int high = mode < kStepped ? 2 * mode : (mode & 1) != 0 ? int{H} : int{D};
  const std::uint16_t address = pair(high);
  if (mode >= kStepped) {
    set_pair(high, address + (mode < kStepped + 2 ? 1 : -1));
  }
  return address;
}

// ---- arithmetic ----

template <class Link, bool Cmos>
std::uint8_t Upd7801<Link, Cmos>::add(int left, int right, int carry) {
  const int sum = left + right + carry;
  set_flag(kZero, (sum & 0xFF) == 0);
  set_flag(kCarry, sum > 0xFF);
  set_flag(kHalfCarry, (left & 0x0F) + (right & 0x0F) + carry > 0x0F);
  return static_cast<std::uint8_t>(sum & 0xFF);
}

template <class Link, bool Cmos>
std::uint8_t Upd7801<Link, Cmos>::subtract(int left, int right, int borrow) {
  const int difference = left - right - borrow;
  set_flag(kZero, (difference & 0xFF) == 0);
  set_flag(kCarry, difference < 0);
  set_flag(kHalfCarry, (left & 0x0F) - (right & 0x0F) - borrow < 0);
  return static_cast<std::uint8_t>(difference & 0xFF);
}

template <class Link, bool Cmos>
std::uint8_t Upd7801<Link, Cmos>::operate(Operation operation, std::uint8_t left, std::uint8_t right) {
  const int carry = (psw & kCarry) != 0 ? 1 : 0;
  const auto logic = [this](int value) {
    set_flag(kZero, value == 0);
    return static_cast<std::uint8_t>(value);
  };
  std::uint8_t result = left;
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
    result = add(left, right, 0);
    skip_if((psw & kCarry) == 0);
    break;
  case Operation::kSkipGreater:
    subtract(left, right, 1);
    skip_if((psw & kCarry) == 0);
    break;
  case Operation::kSubSkipNoBorrow:
    result = subtract(left, right, 0);
    skip_if((psw & kCarry) == 0);
    break;
  case Operation::kSkipLess:
    subtract(left, right, 0);
    skip_if((psw & kCarry) != 0);
    break;
  case Operation::kAdd:
    result = add(left, right, 0);
    break;
  case Operation::kSkipBitsOn:
    logic(left & right);
    skip_if((psw & kZero) == 0);
    break;
  case Operation::kAddCarry:
    result = add(left, right, carry);
    break;
  case Operation::kSkipBitsOff:
    logic(left & right);
    skip_if((psw & kZero) != 0);
    break;
  case Operation::kSub:
    result = subtract(left, right, 0);
    break;
  case Operation::kSkipNotEqual:
    subtract(left, right, 0);
    skip_if((psw & kZero) == 0);
    break;
  case Operation::kSubBorrow:
    result = subtract(left, right, carry);
    break;
  case Operation::kSkipEqual:
    subtract(left, right, 0);
    skip_if((psw & kZero) != 0);
    break;
  }
  return result;
}

template <class Link, bool Cmos>
std::uint8_t Upd7801<Link, Cmos>::step(std::uint8_t value, bool up) {
  const bool carry = (psw & kCarry) != 0;
  const std::uint8_t result = up ? add(value, 1, 0) : subtract(value, 1, 0);
  skip_if((psw & kCarry) != 0);
  set_flag(kCarry, carry);
  return result;
}

template <class Link, bool Cmos>
void Upd7801<Link, Cmos>::decimal_adjust() {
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
  r[A] = add(r[A], correction, 0);
  if (carry) {
    set_flag(kCarry, true);
  }
}

// ---- instructions ----

template <class Link, bool Cmos>
void Upd7801<Link, Cmos>::instruction(std::uint8_t opcode) {
  if (opcode >= 0xC0) { // JR: six bits, signed
    const int offset = (opcode & 0x1F) - (opcode & 0x20);
    pc = static_cast<std::uint16_t>(pc + offset);
    return;
  }
  if (opcode >= 0x80) { // CALT: through a table at &0080
    const auto entry = static_cast<std::uint16_t>(0x80 + 2 * (opcode & 0x3F));
    const int low = link_.read(entry);
    call(static_cast<std::uint16_t>(low | link_.read(static_cast<std::uint16_t>(entry + 1)) << 8));
    return;
  }
  if (opcode >= 0x78) { // CALF: into &0800-&0FFF
    const int low = fetch();
    call(static_cast<std::uint16_t>(0x800 | (opcode & 7) << 8 | low));
    return;
  }
  const int row = opcode >> 4;
  const int column = opcode & 0x0F;
  const std::size_t named = opcode & 7;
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
    const std::uint8_t result = operate(static_cast<Operation>(2 * row + 1), link_.read(address), value);
    if (row < 2) {
      link_.write(address, result);
    }
    return;
  }
  if ((column == 6 && row > 0) || column == 7) { // the accumulator with a byte
    r[A] = operate(static_cast<Operation>(2 * row + (column & 1)), r[A], fetch());
    return;
  }
  if (row == 0 && column >= 0x0A) {
    r[A] = r[named]; // B is 2 here too
    return;
  }
  if (row == 1 && column >= 0x0A) {
    r[named] = r[A];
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
  case 0x01: // HLT
    halted_ = true;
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
  case 0x08: // RET
    pull_pc();
    break;
  case 0x18: // RETS
    pull_pc();
    set_flag(kSkip, true);
    break;
  case 0x62: // RETI
    pull_pc();
    psw = pull();
    break;
  case 0x09: // SIO
    serial_left_ = kSerialStates;
    serial_bits_ = 0;
    break;
  case 0x19: // STM
    timer_left_ = timer_period();
    break;
  case 0x10: // EX
    std::swap(r[V], shadow[V]);
    std::swap(r[A], shadow[A]);
    break;
  case 0x11: // EXX
    std::swap_ranges(r.begin() + B, r.end(), shadow.begin() + B);
    break;
  case 0x20:
  case 0x30: {
    const std::uint16_t address = fetch_working();
    link_.write(address, step(link_.read(address), opcode == 0x20));
    break;
  }
  case 0x21: { // TABLE
    const auto address = static_cast<std::uint16_t>(pc + r[A] + 1);
    r[C] = link_.read(address);
    r[B] = link_.read(static_cast<std::uint16_t>(address + 1));
    break;
  }
  case 0x28:
    r[A] = link_.read(fetch_working());
    break;
  case 0x38:
    link_.write(fetch_working(), r[A]);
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
  case 0x44:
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
  case 0x4F: {
    const int offset = fetch() - ((opcode & 1) != 0 ? 0x100 : 0);
    pc = static_cast<std::uint16_t>(pc + offset);
    break;
  }
  case 0x61:
    decimal_adjust();
    break;
  case 0x63:
    call(pair(B));
    break;
  case 0x73:
    pc = pair(B);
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

template <class Link, bool Cmos>
void Upd7801<Link, Cmos>::instruction_48(int code) {
  const int row = code >> 4;
  const int column = code & 0x0F;
  const int carry = (psw & kCarry) != 0 ? 1 : 0;
  const auto shifted = static_cast<std::size_t>((code & 2) != 0 ? C : A);
  if (row < 4 && column >= 0x0E) {
    const auto high = static_cast<std::size_t>(2 * row);
    if (column == 0x0E) {
      push(r[high]);
      push(r[high + 1]);
    } else {
      r[high + 1] = pull();
      r[high] = pull();
    }
    return;
  }
  if (row < 2 && column < 5) { // SKIT, SKNIT
    const auto request = static_cast<std::uint8_t>(1u << column);
    skip_if(((requests_ & request) != 0) == (row == 0));
    if (request != kInt0) {
      requests_ = static_cast<std::uint8_t>(requests_ & ~request);
    }
    return;
  }
  switch (code) {
  case 0x0A:
    skip_if(carry != 0);
    break;
  case 0x0C:
    skip_if((psw & kZero) != 0);
    break;
  case 0x1A:
    skip_if(carry == 0);
    break;
  case 0x1C:
    skip_if((psw & kZero) == 0);
    break;
  case 0x20: // EI
    interrupts_to_be_ = true;
    break;
  case 0x24: // DI
    interrupts_ = false;
    interrupts_to_be_ = false;
    break;
  case 0x2A:
    set_flag(kCarry, false);
    break;
  case 0x2B:
    set_flag(kCarry, true);
    break;
  case 0x30:
  case 0x32: { // RLL
    const int value = r[shifted];
    set_flag(kCarry, (value & 0x80) != 0);
    r[shifted] = static_cast<std::uint8_t>(value << 1 | carry);
    break;
  }
  case 0x31:
  case 0x33: { // RLR
    const int value = r[shifted];
    set_flag(kCarry, (value & 1) != 0);
    r[shifted] = static_cast<std::uint8_t>(value >> 1 | carry << 7);
    break;
  }
  case 0x34:
  case 0x36: { // SLL
    const int value = r[shifted];
    set_flag(kCarry, (value & 0x80) != 0);
    r[shifted] = static_cast<std::uint8_t>(value << 1);
    break;
  }
  case 0x35:
  case 0x37: { // SLR
    const int value = r[shifted];
    set_flag(kCarry, (value & 1) != 0);
    r[shifted] = static_cast<std::uint8_t>(value >> 1);
    break;
  }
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
  default: // PEN, PEX and PER, for port E as an address bus, which no machine here has
    break;
  }
}

// The registers of the instructions 4C, 4D and 64: the ports and the masks.
template <class Link, bool Cmos>
std::uint8_t Upd7801<Link, Cmos>::read_special(int index) {
  constexpr std::uint8_t kPinsOfC = Cmos ? 0xFF : 0x87;
  switch (index) {
  case 0:
    return port_a_;
  case 1:
    return link_.read_port(kPortB);
  case 2:
    return static_cast<std::uint8_t>((link_.read_port(kPortC) & kPinsOfC) | (port_c_ & ~kPinsOfC));
  case 3:
    return mask_;
  case 8:
    return serial_;
  default:
    return 0xFF;
  }
}

template <class Link, bool Cmos>
void Upd7801<Link, Cmos>::write_special(int index, std::uint8_t value) {
  switch (index) {
  case 0:
    port_a_ = value;
    link_.write_port(kPortA, value);
    break;
  case 1:
    link_.write_port(kPortB, value);
    break;
  case 2:
    port_c_ = value;
    link_.write_port(kPortC, value);
    break;
  case 3:
    // The choice of the edge comes before what detects it: choosing the level that the pin has is an edge too. The
    // FP-1000's second processor lives by that, whose self-test lasts longer than the Z80 takes to call it.
    if (((mask_ ^ value) & kInt2Rising) != 0 && int2_ == ((value & kInt2Rising) != 0)) {
      requests_ |= kInt2;
    }
    mask_ = value & 0x3F;
    break;
  case 4:
    mode_b_ = value;
    break;
  case 5:
    mode_c_ = value;
    break;
  case 6:
    timer_ = static_cast<std::uint16_t>((timer_ & 0xF00) | value);
    break;
  case 7:
    timer_ = static_cast<std::uint16_t>((timer_ & 0x0FF) | (value & 0x0F) << 8);
    break;
  case 8:
    serial_ = value;
    break;
  case 9: // TMM
    timer_mode_ = value;
    break;
  default:
    break;
  }
}

template <class Link, bool Cmos>
void Upd7801<Link, Cmos>::instruction_4d(int code) {
  if (code < 0xC0) {
    link_.write(static_cast<std::uint16_t>(r[B] << 8 | code), r[A]);
  } else {
    write_special(code & 0x0F, r[A]);
  }
}

template <class Link, bool Cmos>
void Upd7801<Link, Cmos>::instruction_60(int code) {
  const auto named = static_cast<std::size_t>(code & 7);
  const std::size_t target = (code & 0x80) != 0 ? std::size_t{A} : named;
  const std::size_t other = (code & 0x80) != 0 ? named : std::size_t{A};
  r[target] = operate(upd7801::operation_of(code), r[target], r[other]);
}

template <class Link, bool Cmos>
void Upd7801<Link, Cmos>::instruction_64(int code) {
  const int named = code & 7;
  const std::uint8_t value = fetch();
  const Operation operation = upd7801::operation_of(code);
  if ((code & 0x80) == 0) {
    auto& target = r[static_cast<std::size_t>(named)];
    target = operate(operation, target, value);
    return;
  }
  if (named > 3) {
    return;
  }
  const std::uint8_t result = operate(operation, read_special(named), value);
  if (!upd7801::only_tests(operation)) {
    write_special(named, result);
  }
}

template <class Link, bool Cmos>
void Upd7801<Link, Cmos>::instruction_70(int code) {
  const auto named = static_cast<std::size_t>(code & 7);
  if (code >= 0x80) {
    if (named > 0) {
      r[A] = operate(upd7801::operation_of(code), r[A], link_.read(pair_address(static_cast<int>(named))));
    }
    return;
  }
  const std::uint16_t address = fetch16();
  if (code >= 0x78) {
    link_.write(address, r[named]);
  } else if (code >= 0x68 && code < 0x70) {
    r[named] = link_.read(address);
  } else if (code < 0x40 && (code & 0x0F) >= 0x0E) {
    const int high = code >> 4 << 1; // SP in V's place
    const auto next = static_cast<std::uint16_t>(address + 1);
    if ((code & 1) != 0) {
      const int low = link_.read(address);
      const int value = low | link_.read(next) << 8;
      if (high == 0) {
        sp = static_cast<std::uint16_t>(value);
      } else {
        set_pair(high, value);
      }
    } else {
      const std::uint16_t value = high == 0 ? sp : pair(high);
      link_.write(address, static_cast<std::uint8_t>(value & 0xFF));
      link_.write(next, static_cast<std::uint8_t>(value >> 8));
    }
  }
}

template <class Link, bool Cmos>
void Upd7801<Link, Cmos>::instruction_74(int code) {
  const std::uint16_t address = fetch_working();
  if ((code & 0x87) == 0x80) {
    r[A] = operate(upd7801::operation_of(code), r[A], link_.read(address));
  }
}

template <class Link, bool Cmos>
void Upd7801<Link, Cmos>::sync_state(emu::StateArchive& archive) {
  archive.section("upd7801", 1, [&] {
    archive.sync_array("registers", std::span(r));
    archive.sync_array("shadow", std::span(shadow));
    archive.sync("pc", pc);
    archive.sync("sp", sp);
    archive.sync("psw", psw);
    archive.sync("requests", requests_);
    archive.sync("mask", mask_);
    archive.sync("mode_b", mode_b_);
    archive.sync("mode_c", mode_c_);
    archive.sync("port_a", port_a_);
    archive.sync("port_c", port_c_);
    archive.sync("interrupts", interrupts_);
    archive.sync("interrupts_to_be", interrupts_to_be_);
    archive.sync("halted", halted_);
    archive.sync("wait", wait_);
    archive.sync("int1", int1_);
    archive.sync("int2", int2_);
    archive.sync("timer", timer_);
    archive.sync("timer_left", timer_left_);
    archive.sync("serial", serial_);
    archive.sync("serial_bits", serial_bits_);
    archive.sync("serial_left", serial_left_);
    archive.sync("serial_in", serial_in_);
    archive.sync("serial_clock", serial_clock_);
    if constexpr (Cmos) {
      archive.sync("timer_mode", timer_mode_);
      archive.sync("timer_out", timer_out_);
    }
  });
}

} // namespace vitrine::devices
