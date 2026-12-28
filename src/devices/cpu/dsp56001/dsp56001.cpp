// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
//
// Derived from: Hatari @ 7deb4ff4c4 src/falcon/dsp_cpu.c, src/falcon/dsp_core.c, src/falcon/dsp_core.h
//   DSP M56001 emulation, (C) 2003-2008 ARAnyM developer team, (C) Hatari developers
//   (GPL-2.0-or-later; see licenses/Hatari-GPL-2.0-or-later.txt)

#include "devices/cpu/dsp56001/dsp56001.h"

#include <bit>
#include <span>
#include <string>
#include <utility>

namespace vitrine::devices {

namespace {

constexpr std::uint32_t kWord = 0xffffff;
constexpr std::uint32_t kWordSign = 0x800000;

// Bits of SR. The low byte is the condition codes, the high byte the mode.
constexpr std::uint16_t kCarry = 0x0001;
constexpr std::uint16_t kOverflow = 0x0002;
constexpr std::uint16_t kZero = 0x0004;
constexpr std::uint16_t kNegative = 0x0008;
constexpr std::uint16_t kUnnormalized = 0x0010;
constexpr std::uint16_t kExtension = 0x0020;
constexpr std::uint16_t kLimit = 0x0040;
constexpr std::uint16_t kInterruptMaskShift = 8;
constexpr std::uint16_t kInterruptMaskBits = 0x0300;
constexpr std::uint16_t kScaleDown = 0x0400;
constexpr std::uint16_t kScaleUp = 0x0800;
constexpr std::uint16_t kTrace = 0x2000;
constexpr std::uint16_t kLoopFlag = 0x8000;
constexpr std::uint16_t kStatusWritable = 0xaf7f;

constexpr std::uint8_t kModeDataRom = 0x04; // OMR's DE
constexpr std::uint8_t kModeWritable = 0xc7;

constexpr std::uint8_t kStackError = 0x10;
constexpr std::uint8_t kStackUnderflow = 0x20;

// The peripheral registers, from X:$FFC0.
constexpr std::uint16_t kPeripherals = 0xffc0;
constexpr int kPortCDirection = 0x23;
constexpr int kPortCData = 0x25;
constexpr int kHostControl = 0x28;
constexpr int kHostStatus = 0x29;
constexpr int kHostData = 0x2b;
constexpr int kSsiControlA = 0x2c;
constexpr int kSsiControlB = 0x2d;
constexpr int kSsiStatus = 0x2e;
constexpr int kSsiData = 0x2f;
constexpr int kSciControl = 0x30;
constexpr int kSciStatus = 0x31;
constexpr int kSciClock = 0x32;
constexpr int kBusControl = 0x3e;
constexpr int kInterruptPriority = 0x3f;

constexpr std::uint32_t kHostReceiveFull = 0x01;   // HSR's HRDF
constexpr std::uint32_t kHostTransmitEmpty = 0x02; // HTDE
constexpr std::uint32_t kHostCommandPending = 0x04;
constexpr std::uint32_t kHostFlags = 0x18; // HF0 and HF1; HF2 and HF3 the other way

constexpr std::uint8_t kIcrReceiveRequest = 0x01;
constexpr std::uint8_t kIcrTransmitRequest = 0x02;
constexpr std::uint8_t kIcrFlag0 = 0x08;
constexpr std::uint8_t kIcrInit = 0x80;

constexpr std::uint32_t kSsiTransmitSync = 0x04;
constexpr std::uint32_t kSsiReceiveSync = 0x08;
constexpr std::uint32_t kSsiTransmitEmpty = 0x40;
constexpr std::uint32_t kSsiReceiveFull = 0x80;
constexpr std::uint32_t kSsiShiftDirection = 0x0040;
constexpr std::uint32_t kSsiNetwork = 0x0800;
constexpr std::uint32_t kSsiTransmitEnable = 0x1000;
constexpr std::uint32_t kSsiReceiveEnable = 0x2000;
constexpr std::uint32_t kSsiTransmitInterrupt = 0x4000;
constexpr std::uint32_t kSsiReceiveInterrupt = 0x8000;

// The interrupts, by their vector.
constexpr int kInterruptStack = 1;
constexpr int kInterruptTrace = 2;
constexpr int kInterruptSwi = 3;
constexpr int kInterruptSsiReceive = 6;
constexpr int kInterruptSsiReceiveError = 7;
constexpr int kInterruptSsiTransmit = 8;
constexpr int kInterruptSsiTransmitError = 9;
constexpr int kInterruptHostReceive = 16;
constexpr int kInterruptHostTransmit = 17;
constexpr int kInterruptHostCommand = 18;
constexpr int kInterruptIllegal = 31;

constexpr std::uint32_t kUnmaskable = 0x8000800f;
constexpr std::uint32_t kGroupA = 0x00000010;
constexpr std::uint32_t kGroupB = 0x00000020;
constexpr std::uint32_t kGroupSsi = 0x000003c0;
constexpr std::uint32_t kGroupSci = 0x00007c00;
constexpr std::uint32_t kGroupHost = 0x00070000;
constexpr std::uint32_t kAlwaysEdges = 0x8004c00e;

// Within a level, the order the chip serves them in.
constexpr std::array<std::uint8_t, 20> kInterruptOrder = {0,  31, 15, 1, 2, 3,  4,  5,  18, 16,
                                                          17, 7,  6,  9, 8, 11, 10, 12, 13, 14};

constexpr std::int64_t sign_extend_56(std::uint64_t value) { return static_cast<std::int64_t>(value << 8) >> 8; }

constexpr std::int64_t sign_extend_24(std::uint32_t value) { return static_cast<std::int32_t>(value << 8) >> 8; }

constexpr std::uint64_t bits_56(std::int64_t value) {
  return static_cast<std::uint64_t>(value) & 0x00ffffffffffffffULL;
}

constexpr std::int64_t kMostNegative = -(std::int64_t{1} << 55);

// JSR or JMP, which make an interrupt a long one.
constexpr bool is_long_interrupt(std::uint32_t instruction) {
  return (instruction & 0xfff000) == 0x0d0000 || (instruction & 0xffc0ff) == 0x0bc080 ||
         (instruction & 0xfff000) == 0x0c0000 || (instruction & 0xffc0ff) == 0x0ac080;
}

} // namespace

Dsp56001::Dsp56001() { reset(); }

void Dsp56001::reset() {
  for (auto& bank : peripheral_) {
    bank.fill(0);
  }
  for (auto& half : stack_) {
    half.fill(0);
  }
  accumulator_.fill(0);
  input_.fill(0);
  address_.fill(0);
  for (int i = 0; i < 8; ++i) {
    address_[static_cast<std::size_t>(16 + i)] = 0xffff;
  }
  pc_ = 0;
  status_ = 0;
  mode_ = 0x02;
  stack_pointer_ = 0;
  loop_address_ = 0;
  loop_count_ = 0;
  saved_loop_count_ = 0;
  repeating_ = false;
  repeat_starts_ = false;
  running_ = false;
  waiting_ = false;
  stopped_ = false;
  delayed_ = {};
  clocks_ = 0;

  interrupt_state_ = InterruptState::kNone;
  interrupt_stage_ = 0;
  interrupt_level_ = 0;
  interrupt_vector_ = 0;
  interrupt_return_ = 0;
  interrupt_pending_ = 0;
  interrupt_mask_ = kGroupA | kGroupB;
  set_priorities(0);

  host_receive_ = 0;
  host_transmit_ = 0;
  bootstrap_ = 0;
  peripheral_[0][kHostStatus] = kHostTransmitEmpty;
  raise(kInterruptHostTransmit, true);
  host_ = {0x00, 0x12, kIsrTrdy | kIsrTxde, 0x0f, 0, 0, 0, 0};
  host_write_.fill(0);

  peripheral_[0][kSsiStatus] = kSsiTransmitEmpty;
  peripheral_[0][kBusControl] = 0xffff;
  ssi_transmit_ = 0;
  ssi_receive_ = 0;
  ssi_wait_transmit_ = true;
  ssi_wait_receive_ = true;
  ssi_paced_ = false;
  transmit_ready_ = false;
  receive_request_ = false;
  configure_ssi();
}

// --- Memory -------------------------------------------------------------------------------------------------------

std::uint32_t Dsp56001::read_program(std::uint16_t address) {
  if (address < kInternalProgramWords) {
    return program_[address];
  }
  external_spaces_ |= 4;
  return external_[address & (kExternalWords - 1)];
}

void Dsp56001::write_program(std::uint16_t address, std::uint32_t value) {
  if (address < kInternalProgramWords) {
    program_[address] = value & kWord;
    return;
  }
  external_spaces_ |= 4;
  external_[address & (kExternalWords - 1)] = value & kWord;
}

std::uint32_t Dsp56001::read_data(int space, std::uint16_t address) {
  if (address < kInternalDataWords) {
    return data_[static_cast<std::size_t>(space)][address];
  }
  if (address < 0x200 && (mode_ & kModeDataRom) != 0) {
    return space == 0 ? kDsp56001LogTable[address - 0x100U] : kDsp56001SineTable[address - 0x100U];
  }
  if (address >= kPeripherals) {
    return read_peripheral(space, address - kPeripherals);
  }
  external_spaces_ |= static_cast<std::uint8_t>(1 << space);
  return external_[(address & 0x3fffU) | (space == 0 ? 0x4000U : 0U)];
}

void Dsp56001::write_data(int space, std::uint16_t address, std::uint32_t value) {
  value &= kWord;
  if (address < kInternalDataWords) {
    data_[static_cast<std::size_t>(space)][address] = value;
    return;
  }
  if (address < 0x200 && (mode_ & kModeDataRom) != 0) {
    return;
  }
  if (address >= kPeripherals) {
    write_peripheral(space, address - kPeripherals, value);
    return;
  }
  external_spaces_ |= static_cast<std::uint8_t>(1 << space);
  external_[(address & 0x3fffU) | (space == 0 ? 0x4000U : 0U)] = value;
}

std::uint32_t Dsp56001::peek(Space space, std::uint16_t address) const {
  if (space == Space::kP) {
    return address < kInternalProgramWords ? program_[address] : external_[address & (kExternalWords - 1)];
  }
  const int index = space == Space::kX ? 0 : 1;
  if (address < kInternalDataWords) {
    return data_[static_cast<std::size_t>(index)][address];
  }
  if (address < 0x200 && (mode_ & kModeDataRom) != 0) {
    return index == 0 ? kDsp56001LogTable[address - 0x100U] : kDsp56001SineTable[address - 0x100U];
  }
  if (address >= kPeripherals) {
    const int reg = address - kPeripherals;
    if (index == 0 && reg == kHostData) {
      return host_receive_;
    }
    if (index == 0 && reg == kSsiData) {
      return ssi_receive_;
    }
    return peripheral_[static_cast<std::size_t>(index)][static_cast<std::size_t>(reg)];
  }
  return external_[(address & 0x3fffU) | (index == 0 ? 0x4000U : 0U)];
}

void Dsp56001::poke(Space space, std::uint16_t address, std::uint32_t value) {
  value &= kWord;
  if (space == Space::kP) {
    (address < kInternalProgramWords ? program_[address] : external_[address & (kExternalWords - 1)]) = value;
    return;
  }
  const int index = space == Space::kX ? 0 : 1;
  if (address < kInternalDataWords) {
    data_[static_cast<std::size_t>(index)][address] = value;
  } else if (address < kPeripherals) {
    external_[(address & 0x3fffU) | (index == 0 ? 0x4000U : 0U)] = value;
  }
}

std::uint32_t Dsp56001::read_peripheral(int space, int reg) {
  if (space == 0 && reg == kHostData) {
    const std::uint32_t value = host_receive_;
    peripheral_[0][kHostStatus] &= ~kHostReceiveFull;
    raise(kInterruptHostReceive, false);
    update_host_ready();
    move_from_host();
    return value;
  }
  if (space == 0 && reg == kSsiData) {
    peripheral_[0][kSsiStatus] &= ~kSsiReceiveFull;
    raise(kInterruptSsiReceive, false);
    raise(kInterruptSsiReceiveError, false);
    return ssi_receive_;
  }
  return peripheral_[static_cast<std::size_t>(space)][static_cast<std::size_t>(reg)];
}

void Dsp56001::write_peripheral(int space, int reg, std::uint32_t value) {
  std::uint32_t& stored = peripheral_[static_cast<std::size_t>(space)][static_cast<std::size_t>(reg)];
  if (space != 0) {
    stored = value;
    return;
  }
  switch (reg) {
  case kHostData:
    host_transmit_ = value;
    peripheral_[0][kHostStatus] &= ~kHostTransmitEmpty;
    raise(kInterruptHostTransmit, false);
    move_to_host();
    break;
  case kHostControl:
    stored = value & 0x1f;
    host_[kIsr] = static_cast<std::uint8_t>((host_[kIsr] & ~kHostFlags) | (stored & kHostFlags));
    enable(kInterruptHostReceive, (stored & 0x01) != 0);
    enable(kInterruptHostTransmit, (stored & 0x02) != 0);
    enable(kInterruptHostCommand, (stored & 0x04) != 0);
    break;
  case kHostStatus: // read only
    break;
  case kSsiControlA:
    stored = value;
    configure_ssi();
    break;
  case kSsiControlB: {
    const std::uint32_t started = value & ~stored;
    stored = value;
    if ((started & kSsiTransmitEnable) != 0) {
      ssi_wait_transmit_ = true;
    }
    if ((started & kSsiReceiveEnable) != 0) {
      ssi_wait_receive_ = true;
    }
    enable(kInterruptSsiReceive, (value & kSsiReceiveInterrupt) != 0);
    enable(kInterruptSsiReceiveError, (value & kSsiReceiveInterrupt) != 0);
    enable(kInterruptSsiTransmit, (value & kSsiTransmitInterrupt) != 0);
    enable(kInterruptSsiTransmitError, (value & kSsiTransmitInterrupt) != 0);
    break;
  }
  case kSsiStatus: // the time slot register: a word of silence
  case kSsiData:
    peripheral_[0][kSsiStatus] &= ~kSsiTransmitEmpty;
    raise(kInterruptSsiTransmit, false);
    raise(kInterruptSsiTransmitError, false);
    if (reg == kSsiData) {
      ssi_transmit_ = value;
      if (ssi_paced_) {
        transmit_ready_ = true;
      }
    }
    break;
  case kInterruptPriority:
    stored = value;
    set_priorities(value);
    break;
  case kPortCData:
    stored = value;
    write_port_c(value);
    break;
  default:
    stored = value;
    break;
  }
}

// --- Registers ----------------------------------------------------------------------------------------------------

// Part 0 is the low word, 1 the high word and 2 the eight extension bits.
std::uint32_t Dsp56001::accumulator_part(int which, int part) const {
  const std::int64_t value = accumulator_[static_cast<std::size_t>(which)];
  switch (part) {
  case 0:
    return static_cast<std::uint32_t>(value & kWord);
  case 1:
    return static_cast<std::uint32_t>((value >> 24) & kWord);
  default:
    return static_cast<std::uint32_t>((value >> 48) & 0xff);
  }
}

void Dsp56001::set_accumulator_part(int which, int part, std::uint32_t value) {
  const std::uint64_t old = bits_56(accumulator_[static_cast<std::size_t>(which)]);
  const int shift = part * 24;
  const std::uint64_t mask = (part == 2 ? 0xffULL : 0xffffffULL) << shift;
  const std::uint64_t merged = (old & ~mask) | ((static_cast<std::uint64_t>(value) << shift) & mask);
  accumulator_[static_cast<std::size_t>(which)] = sign_extend_56(merged);
}

void Dsp56001::load_accumulator(int which, std::uint32_t value) {
  accumulator_[static_cast<std::size_t>(which)] = sign_extend_24(value) * (std::int64_t{1} << 24);
}

// The high word of an accumulator as the data bus gets it: shifted by the scaling mode, and the nearest value that
// fits if it does not fit.
std::uint32_t Dsp56001::read_limited(int which, bool& limited) {
  const std::int64_t value = accumulator_[static_cast<std::size_t>(which)];
  std::uint32_t word = 0;
  switch (status_ & (kScaleDown | kScaleUp)) {
  case kScaleDown:
    word = static_cast<std::uint32_t>((value >> 25) & kWord);
    break;
  case kScaleUp:
    word = static_cast<std::uint32_t>((value >> 23) & kWord);
    break;
  default:
    word = static_cast<std::uint32_t>((value >> 24) & kWord);
    break;
  }
  const std::uint32_t extension = accumulator_part(which, 2);
  limited = !((extension == 0 && word < kWordSign) || (extension == 0xff && word >= kWordSign));
  if (limited) {
    status_ |= kLimit;
    return (extension & 0x80) != 0 ? kWordSign : kWordSign - 1;
  }
  return word;
}

std::uint32_t Dsp56001::register_value(int number) const {
  switch (number) {
  case kX0:
  case kX1:
  case kY0:
  case kY1:
    return input_[static_cast<std::size_t>(number - kX0)];
  case kA0:
    return accumulator_part(0, 0);
  case kB0:
    return accumulator_part(1, 0);
  case kA2:
    return accumulator_part(0, 2);
  case kB2:
    return accumulator_part(1, 2);
  case kA:
  case kA1:
    return accumulator_part(0, 1);
  case kB:
  case kB1:
    return accumulator_part(1, 1);
  case kSr:
    return status_;
  case kOmr:
    return mode_;
  case kSp:
    return stack_pointer_;
  case kSsh:
    return stack_[0][stack_pointer_ & 0x0fU];
  case kSsl:
    return stack_[1][stack_pointer_ & 0x0fU];
  case kLa:
    return loop_address_;
  case kLc:
    return loop_count_ & 0xffff;
  default:
    break;
  }
  if (number >= kR0 && number < kM0 + 8) {
    return address_[static_cast<std::size_t>(number - kR0)];
  }
  return 0;
}

void Dsp56001::set_register(int number, std::uint32_t value) { write_register(number, value, false); }

std::uint32_t Dsp56001::read_source(int number) {
  if (number == kA || number == kB) {
    bool limited = false;
    return read_limited(number - kA, limited);
  }
  return register_value(number);
}

std::uint32_t Dsp56001::read_control_popping(int number) {
  if (number == kSsh) {
    std::uint16_t high = 0;
    std::uint16_t low = 0;
    pop(high, low);
    return high;
  }
  return register_value(number);
}

std::uint32_t Dsp56001::read_source_popping(int number) {
  return number == kSsh ? read_control_popping(number) : read_source(number);
}

void Dsp56001::write_register(int number, std::uint32_t value, bool delayed) {
  switch (number) {
  case kX0:
  case kX1:
  case kY0:
  case kY1:
    input_[static_cast<std::size_t>(number - kX0)] = value & kWord;
    return;
  case kA0:
    set_accumulator_part(0, 0, value);
    return;
  case kB0:
    set_accumulator_part(1, 0, value);
    return;
  case kA2:
    set_accumulator_part(0, 2, value);
    return;
  case kB2:
    set_accumulator_part(1, 2, value);
    return;
  case kA1:
    set_accumulator_part(0, 1, value);
    return;
  case kB1:
    set_accumulator_part(1, 1, value);
    return;
  case kA:
    load_accumulator(0, value & kWord);
    return;
  case kB:
    load_accumulator(1, value & kWord);
    return;
  case kSr:
    status_ = static_cast<std::uint16_t>(value & kStatusWritable);
    return;
  case kOmr:
    mode_ = static_cast<std::uint8_t>(value & kModeWritable);
    return;
  case kSp:
    if ((stack_pointer_ & (kStackError | kStackUnderflow)) == 0 && (value & (kStackError | kStackUnderflow)) != 0) {
      raise(kInterruptStack, true);
      stack_pointer_ = static_cast<std::uint8_t>(value & (kStackError | kStackUnderflow));
    } else {
      stack_pointer_ = static_cast<std::uint8_t>(value & 0x3f);
    }
    return;
  case kSsh:
    push(static_cast<std::uint16_t>(value), 0, true);
    return;
  case kSsl: {
    const std::size_t top = stack_pointer_ & 0x0fU;
    stack_[1][top] = top == 0 ? std::uint16_t{0} : static_cast<std::uint16_t>(value);
    return;
  }
  case kLa:
    loop_address_ = static_cast<std::uint16_t>(value);
    return;
  case kLc:
    loop_count_ = value & 0xffff;
    return;
  default:
    break;
  }
  if (number >= kR0 && number < kM0 + 8) {
    std::uint16_t& stored = address_[static_cast<std::size_t>(number - kR0)];
    if (delayed) {
      delayed_[1] = {static_cast<std::uint8_t>(number), stored};
    }
    stored = static_cast<std::uint16_t>(value);
  }
}

void Dsp56001::push(std::uint16_t high, std::uint16_t low, bool high_only) {
  const int error = stack_pointer_ & kStackError;
  const int underflow = stack_pointer_ & kStackUnderflow;
  const int next = (stack_pointer_ & 0x0f) + 1;
  if (error == 0 && (next & kStackError) != 0) {
    raise(kInterruptStack, true);
  }
  stack_pointer_ = static_cast<std::uint8_t>((underflow | error | next) & 0x3f);
  const std::size_t top = static_cast<std::size_t>(next & 0x0f);
  if (top == 0) {
    stack_[0][0] = 0;
    stack_[1][0] = 0;
    return;
  }
  stack_[0][top] = high;
  if (!high_only) {
    stack_[1][top] = low;
  }
}

void Dsp56001::pop(std::uint16_t& high, std::uint16_t& low) {
  const int error = stack_pointer_ & kStackError;
  const int underflow = stack_pointer_ & kStackUnderflow;
  const std::size_t top = stack_pointer_ & 0x0fU;
  high = stack_[0][top];
  low = stack_[1][top];
  const int next = static_cast<int>(top) - 1;
  if (error == 0 && next < 0) {
    raise(kInterruptStack, true);
  }
  stack_pointer_ = static_cast<std::uint8_t>((underflow | error | next) & 0x3f);
}

// --- Addresses ----------------------------------------------------------------------------------------------------

std::uint16_t Dsp56001::address_register(int reg) const {
  return delayed_[0].reg == reg ? delayed_[0].value : address_[static_cast<std::size_t>(reg - kR0)];
}

void Dsp56001::update_address(int number, std::uint16_t value, int modifier, std::uint16_t modulo) {
  std::uint16_t& target = address_[static_cast<std::size_t>(number)];
  if (modulo == 0xffff) {
    target = static_cast<std::uint16_t>(value + modifier);
    return;
  }
  if (modulo == 0) {
    // Reverse carry, for the fast Fourier transform: the carry runs down from the modifier's lowest set bit.
    int width = 0;
    while (width < 16 && ((modifier >> width) & 1) == 0) {
      ++width;
    }
    width = width == 16 ? 16 : width + 1;
    unsigned bit = 1U << (width - 1);
    unsigned result = value;
    while (bit != 0 && (result & bit) != 0) {
      result &= ~bit;
      bit >>= 1;
    }
    target = static_cast<std::uint16_t>(result | bit);
    return;
  }
  if (modulo > 0x7fff) {
    return; // reserved
  }
  const int size = modulo + 1;
  const int block = static_cast<int>(std::bit_ceil(static_cast<unsigned>(size)));
  const int distance = modifier < 0 ? -modifier : modifier;
  int result = value;
  if ((distance & (block - 1)) == 0) {
    result += modifier; // whole blocks
  } else if (distance <= size) {
    const int low = value & ~(block - 1);
    result += modifier;
    if (result > low + size - 1) {
      result -= size;
    } else if (result < low) {
      result += size;
    }
  }
  target = static_cast<std::uint16_t>(result);
}

std::uint32_t Dsp56001::next_word() {
  const std::uint32_t value = read_program(static_cast<std::uint16_t>(pc_ + instruction_words_));
  ++instruction_words_;
  return value;
}

// The six bits MMMRRR. True if the "address" is the operand itself.
bool Dsp56001::effective_address(int mode, std::uint16_t& address) {
  const int number = mode & 7;
  const std::uint16_t base = address_register(kR0 + number);
  const int offset = static_cast<std::int16_t>(address_register(kN0 + number));
  const std::uint16_t modulo = address_register(kM0 + number);
  address = base;
  switch ((mode >> 3) & 7) {
  case 0:
    update_address(number, base, -offset, modulo);
    break;
  case 1:
    update_address(number, base, offset, modulo);
    break;
  case 2:
    update_address(number, base, -1, modulo);
    break;
  case 3:
    update_address(number, base, 1, modulo);
    break;
  case 4:
    break;
  case 5: {
    instruction_clocks_ += 2;
    const std::uint16_t kept = address_[static_cast<std::size_t>(number)];
    update_address(number, base, offset, modulo);
    address = std::exchange(address_[static_cast<std::size_t>(number)], kept);
    break;
  }
  case 6: {
    instruction_clocks_ += 2;
    const std::uint32_t word = next_word();
    address = static_cast<std::uint16_t>(word);
    if (number != 0) {
      immediate_ = word;
      return true;
    }
    break;
  }
  default:
    instruction_clocks_ += 2;
    update_address(number, base, -1, modulo);
    address = address_[static_cast<std::size_t>(number)];
    break;
  }
  return false;
}

bool Dsp56001::condition(int code) const {
  const bool negative = (status_ & kNegative) != 0;
  const bool overflow = (status_ & kOverflow) != 0;
  const bool zero = (status_ & kZero) != 0;
  const bool normalized = (status_ & (kUnnormalized | kExtension)) == 0;
  bool met = false;
  switch (code & 7) {
  case 0:
    met = (status_ & kCarry) == 0;
    break; // CC (HS)
  case 1:
    met = negative == overflow;
    break; // GE
  case 2:
    met = !zero;
    break; // NE
  case 3:
    met = !negative;
    break; // PL
  case 4:
    met = !(zero || normalized);
    break; // NN
  case 5:
    met = (status_ & kExtension) == 0;
    break; // EC
  case 6:
    met = (status_ & kLimit) == 0;
    break; // LC
  default:
    met = !(zero || negative != overflow);
    break; // GT
  }
  return (code & 8) != 0 ? !met : met;
}

// --- 56-bit arithmetic --------------------------------------------------------------------------------------------

void Dsp56001::set_flag(std::uint16_t flag, bool on) {
  status_ = static_cast<std::uint16_t>(on ? status_ | flag : status_ & ~flag);
}

// E, U, N and Z. E says the extension bits are in use and U that the top bits agree; which bits those are moves
// with the scaling mode.
void Dsp56001::set_flags(std::int64_t value) {
  unsigned flags = status_ & ~static_cast<unsigned>(kExtension | kUnnormalized | kNegative | kZero);
  int point = 47;
  switch (status_ & (kScaleDown | kScaleUp)) {
  case 0:
    break;
  case kScaleDown:
    point = 48;
    break;
  case kScaleUp:
    point = 46;
    break;
  default:
    status_ = static_cast<std::uint16_t>(flags);
    return;
  }
  const std::int64_t top = value >> point;
  if (top != 0 && top != -1) {
    flags |= kExtension;
  }
  if ((((value >> point) ^ (value >> (point - 1))) & 1) == 0) {
    flags |= kUnnormalized;
  }
  if (value == 0) {
    flags |= kZero;
  }
  if (value < 0) {
    flags |= kNegative;
  }
  status_ = static_cast<std::uint16_t>(flags);
}

void Dsp56001::set_logical_flags(int which) {
  const std::uint32_t word = accumulator_part(which, 1);
  set_flag(kNegative, (word & kWordSign) != 0);
  set_flag(kZero, word == 0);
  set_flag(kOverflow, false);
}

std::int64_t Dsp56001::add(std::int64_t left, std::int64_t right, std::uint16_t& flags) const {
  const std::int64_t sum = left + right;
  const std::int64_t result = sign_extend_56(static_cast<std::uint64_t>(sum));
  if (((bits_56(left) + bits_56(right)) >> 56) != 0) {
    flags |= kCarry;
  }
  if (result != sum) {
    flags |= kOverflow | kLimit;
  }
  return result;
}

std::int64_t Dsp56001::subtract(std::int64_t left, std::int64_t right, std::uint16_t& flags) const {
  const std::int64_t difference = left - right;
  const std::int64_t result = sign_extend_56(static_cast<std::uint64_t>(difference));
  if (bits_56(left) < bits_56(right)) {
    flags |= kCarry;
  }
  if (result != difference) {
    flags |= kOverflow | kLimit;
  }
  return result;
}

std::int64_t Dsp56001::shift_left(std::int64_t value, std::uint16_t& flags) const {
  const std::int64_t result = sign_extend_56(static_cast<std::uint64_t>(value) << 1);
  if (value < 0) {
    flags |= kCarry;
  }
  if ((value < 0) != (result < 0)) {
    flags |= kOverflow | kLimit;
  }
  return result;
}

std::int64_t Dsp56001::shift_right(std::int64_t value, std::uint16_t& flags) const {
  if ((value & 1) != 0) {
    flags |= kCarry;
  }
  return value >> 1;
}

// To the nearest, and exactly half way to the even one. Where the halves are depends on the scaling mode.
std::int64_t Dsp56001::round(std::int64_t value) const {
  int position = 24; // of the lowest bit kept
  if ((status_ & kScaleDown) != 0) {
    position = 25;
  } else if ((status_ & kScaleUp) != 0) {
    position = 23;
  }
  const std::int64_t half = std::int64_t{1} << (position - 1);
  const std::int64_t below = (std::int64_t{1} << position) - 1;
  std::int64_t result = value + half;
  if ((result & below) == 0) {
    result &= ~(std::int64_t{1} << position);
  }
  return sign_extend_56(static_cast<std::uint64_t>(result & ~below));
}

// The flags come by reference: callers work out the value and its flags in one call, and the order in which the
// arguments are evaluated is the compiler's choice.
void Dsp56001::finish_arithmetic(int which, std::int64_t value, const std::uint16_t& flags, bool store) {
  if (store) {
    accumulator_[static_cast<std::size_t>(which)] = value;
  }
  set_flags(value);
  status_ = static_cast<std::uint16_t>((status_ & ~(kOverflow | kCarry)) | flags);
}

// The low byte of every instruction with a parallel move.
void Dsp56001::alu() {
  const int operation = static_cast<int>(instruction_ & 0xff);
  if ((operation & 0x80) != 0) {
    alu_multiply();
    return;
  }
  const int which = (operation >> 3) & 1;
  if ((operation & 0x40) != 0) {
    alu_register_group(operation, which);
    return;
  }

  std::int64_t& target = accumulator_[static_cast<std::size_t>(which)];
  const std::int64_t other = accumulator_[static_cast<std::size_t>(which ^ 1)];
  std::uint16_t flags = 0;
  // X or Y as one 48-bit number.
  const auto pair = [&] {
    const std::size_t low = (operation & 0x10) != 0 ? 2 : 0;
    return sign_extend_24(input_[low + 1]) * (std::int64_t{1} << 24) + static_cast<std::int64_t>(input_[low]);
  };
  const std::int64_t carry = status_ & kCarry;
  switch (operation & 0x37) {
  case 0x00:
    break; // MOVE
  case 0x01:
    target = other;
    break;     // TFR
  case 0x02: { // ADDR
    const std::int64_t shifted = shift_right(target, flags);
    finish_arithmetic(which, add(shifted, other, flags), flags, true);
    break;
  }
  case 0x03: // TST
    set_flags(target);
    set_flag(kOverflow, false);
    break;
  case 0x05:
    finish_arithmetic(which, subtract(target, other, flags), flags, false);
    break;     // CMP
  case 0x06: { // SUBR
    const std::int64_t shifted = shift_right(target, flags);
    finish_arithmetic(which, subtract(shifted, other, flags), flags, true);
    break;
  }
  case 0x07: { // CMPM
    const std::int64_t left = sign_extend_56(static_cast<std::uint64_t>(target < 0 ? -target : target));
    const std::int64_t right = sign_extend_56(static_cast<std::uint64_t>(other < 0 ? -other : other));
    finish_arithmetic(which, subtract(left, right, flags), flags, false);
    break;
  }
  case 0x10:
    finish_arithmetic(which, add(target, other, flags), flags, true);
    break;   // ADD
  case 0x11: // RND
    target = round(target);
    set_flags(target);
    break;
  case 0x12: { // ADDL
    const std::int64_t shifted = shift_left(target, flags);
    finish_arithmetic(which, add(shifted, other, flags), flags, true);
    break;
  }
  case 0x13: // CLR
    target = 0;
    status_ = static_cast<std::uint16_t>((status_ & ~(kExtension | kNegative | kOverflow)) | kUnnormalized | kZero);
    break;
  case 0x14:
    finish_arithmetic(which, subtract(target, other, flags), flags, true);
    break;     // SUB
  case 0x16: { // SUBL
    const std::int64_t shifted = shift_left(target, flags);
    finish_arithmetic(which, subtract(shifted, other, flags), flags, true);
    break;
  }
  case 0x17: // NOT
    set_accumulator_part(which, 1, ~accumulator_part(which, 1) & kWord);
    set_logical_flags(which);
    break;
  case 0x20:
  case 0x30:
    finish_arithmetic(which, add(target, pair(), flags), flags, true);
    break; // ADD X or Y
  case 0x21:
  case 0x31: { // ADC
    std::int64_t sum = add(target, pair(), flags);
    if (carry != 0) {
      sum = add(sum, 1, flags);
    }
    finish_arithmetic(which, sum, flags, true);
    break;
  }
  case 0x22: { // ASR
    const std::int64_t shifted = shift_right(target, flags);
    finish_arithmetic(which, shifted, flags, true);
    break;
  }
  case 0x32: { // ASL
    const std::int64_t shifted = shift_left(target, flags);
    finish_arithmetic(which, shifted, flags, true);
    break;
  }
  case 0x24:
  case 0x34:
    finish_arithmetic(which, subtract(target, pair(), flags), flags, true);
    break; // SUB X or Y
  case 0x25:
  case 0x35: { // SBC
    std::int64_t difference = subtract(target, pair(), flags);
    if (carry != 0) {
      difference = subtract(difference, 1, flags);
    }
    finish_arithmetic(which, difference, flags, true);
    break;
  }
  case 0x26:   // ABS
  case 0x36: { // NEG
    const bool overflow = target == kMostNegative;
    if ((operation & 0x10) != 0 || target < 0) {
      target = sign_extend_56(static_cast<std::uint64_t>(-target));
    }
    set_flags(target);
    set_flag(kOverflow, overflow);
    if (overflow) {
      status_ |= kLimit;
    }
    break;
  }
  case 0x23:   // LSR
  case 0x27:   // ROR
  case 0x33:   // LSL
  case 0x37: { // ROL
    const std::uint32_t word = accumulator_part(which, 1);
    const std::uint32_t carry_in = (operation & 0x04) != 0 ? static_cast<std::uint32_t>(carry) : 0;
    if ((operation & 0x10) != 0) {
      set_accumulator_part(which, 1, ((word << 1) | carry_in) & kWord);
      set_flag(kCarry, (word & kWordSign) != 0);
    } else {
      set_accumulator_part(which, 1, (word >> 1) | (carry_in << 23));
      set_flag(kCarry, (word & 1) != 0);
    }
    set_logical_flags(which);
    break;
  }
  default:
    raise(kInterruptIllegal, true);
    break;
  }
}

// $40 to $7F: the operations with X0, Y0, X1 or Y1.
void Dsp56001::alu_register_group(int operation, int which) {
  static constexpr std::array<std::size_t, 4> kInputs = {0, 2, 1, 3};
  const std::uint32_t word = input_[kInputs[static_cast<std::size_t>((operation >> 4) & 3)]];
  const std::int64_t target = accumulator_[static_cast<std::size_t>(which)];
  const std::int64_t source = sign_extend_24(word) * (std::int64_t{1} << 24);
  std::uint16_t flags = 0;
  switch (operation & 7) {
  case 0:
    finish_arithmetic(which, add(target, source, flags), flags, true);
    break;
  case 1:
    load_accumulator(which, word);
    break;
  case 2:
    set_accumulator_part(which, 1, accumulator_part(which, 1) | word);
    set_logical_flags(which);
    break;
  case 3:
    set_accumulator_part(which, 1, accumulator_part(which, 1) ^ word);
    set_logical_flags(which);
    break;
  case 4:
    finish_arithmetic(which, subtract(target, source, flags), flags, true);
    break;
  case 5:
    finish_arithmetic(which, subtract(target, source, flags), flags, false);
    break;
  case 6:
    set_accumulator_part(which, 1, accumulator_part(which, 1) & word);
    set_logical_flags(which);
    break;
  default: {
    const std::int64_t left = sign_extend_56(static_cast<std::uint64_t>(target < 0 ? -target : target));
    finish_arithmetic(which, subtract(left, source < 0 ? -source : source, flags), flags, false);
    break;
  }
  }
}

// $80 to $FF: MPY, MPYR, MAC and MACR. The product of two fractions has one sign bit too many, so it is doubled.
void Dsp56001::alu_multiply() {
  struct Factors {
    std::uint8_t left;
    std::uint8_t right;
  };
  // Indexes of input_: X0, X1, Y0, Y1.
  static constexpr std::array<Factors, 8> kFactors = {Factors{0, 0}, Factors{2, 2}, Factors{1, 0}, Factors{3, 2},
                                                      Factors{0, 3}, Factors{2, 0}, Factors{1, 2}, Factors{3, 1}};
  const Factors factors = kFactors[(instruction_ >> 4) & 7];
  const std::size_t which = (instruction_ >> 3) & 1;
  std::int64_t value = sign_extend_24(input_[factors.left]) * sign_extend_24(input_[factors.right]) * 2;
  if ((instruction_ & 4) != 0) {
    value = -value;
  }
  std::uint16_t flags = 0;
  if ((instruction_ & 2) != 0) {
    value = add(accumulator_[which], value, flags);
  }
  if ((instruction_ & 1) != 0) {
    value = round(value);
  }
  accumulator_[which] = value;
  set_flags(value);
  status_ = static_cast<std::uint16_t>((status_ & ~kOverflow) | (flags & (kOverflow | kLimit)));
}

// --- Parallel moves -----------------------------------------------------------------------------------------------

void Dsp56001::execute_move_parallel() {
  const std::uint32_t instruction = instruction_;
  switch (instruction >> 20) {
  case 0x1:
    move_register_and_memory();
    return;
  case 0x2:
    if ((instruction & 0xffff00) == 0x200000) {
      alu();
      return;
    }
    if ((instruction & 0xffe000) == 0x204000) { // R update only
      std::uint16_t unused = 0;
      effective_address(static_cast<int>((instruction >> 8) & 0x1f), unused);
      alu();
      return;
    }
    if ((instruction & 0xfc0000) == 0x200000) { // register to register
      const std::uint32_t value = read_source(static_cast<int>((instruction >> 13) & 0x1f));
      alu();
      write_register(static_cast<int>((instruction >> 8) & 0x1f), value, true);
      return;
    }
    [[fallthrough]];
  case 0x3: { // an eight-bit constant: at the top of a data register, at the bottom of the others
    alu();
    const int reg = static_cast<int>((instruction >> 16) & 0x1f);
    std::uint32_t value = (instruction >> 8) & 0xff;
    if ((reg >= kX0 && reg <= kY1) || reg == kA || reg == kB) {
      value <<= 16;
    }
    write_register(reg, value, true);
    return;
  }
  case 0x4:
    if ((instruction & 0xf40000) == 0x400000) {
      move_long();
      return;
    }
    move_single();
    return;
  case 0x5:
  case 0x6:
  case 0x7:
    move_single();
    return;
  default:
    move_double();
    return;
  }
}

// X:ea,D1 S2,D2 and S1,D1 Y:ea,D2: one word of memory, and an accumulator into an input register.
void Dsp56001::move_register_and_memory() {
  const std::uint32_t instruction = instruction_;
  std::uint16_t address = 0;
  const bool immediate = effective_address(static_cast<int>((instruction >> 8) & 0x3f), address);
  const std::uint32_t constant = immediate_;
  const int space = static_cast<int>((instruction >> 14) & 1);
  const int pick = static_cast<int>((instruction >> (space != 0 ? 16 : 18)) & 3);
  const int reg = pick >= 2 ? kA + pick - 2 : (space != 0 ? kY0 : kX0) + pick;
  const bool load = (instruction & 0x8000) != 0;
  std::uint32_t moved = 0;
  if (load) {
    moved = immediate ? constant : read_data(space, address);
  } else {
    moved = read_source(reg);
  }
  const std::uint32_t copied = read_source(kA + static_cast<int>((instruction >> (space != 0 ? 19 : 17)) & 1));
  alu();
  if (load) {
    write_register(reg, moved, false);
  } else {
    write_data(space, address, moved);
  }
  if (space != 0) {
    input_[(instruction >> 18) & 1] = copied;
  } else {
    input_[2 + ((instruction >> 16) & 1)] = copied;
  }
}

// A,X:ea X0,A and its three relatives.
void Dsp56001::move_accumulator_and_memory() {
  const std::uint32_t instruction = instruction_;
  const int space = static_cast<int>((instruction >> 15) & 1);
  const int which = static_cast<int>((instruction >> 16) & 1);
  std::uint16_t address = 0;
  effective_address(static_cast<int>((instruction >> 8) & 0x3f), address);
  const std::uint32_t stored = read_source(kA + which);
  const std::uint32_t loaded = input_[space != 0 ? 2 : 0];
  alu();
  write_data(space, address, stored);
  load_accumulator(which, loaded);
}

// L: moves, 48 bits from both memories.
void Dsp56001::move_long() {
  const std::uint32_t instruction = instruction_;
  std::uint16_t address = static_cast<std::uint16_t>((instruction >> 8) & 0x3f);
  if ((instruction & 0x4000) != 0) {
    effective_address(address, address);
  }
  const int reg = static_cast<int>(((instruction >> 16) & 3) | ((instruction >> 17) & 4));
  const bool load = (instruction & 0x8000) != 0;
  std::uint32_t high = 0;
  std::uint32_t low = 0;
  if (load) {
    high = read_data(0, address);
    low = read_data(1, address);
  } else {
    switch (reg) {
    case 0:
    case 1:
      high = accumulator_part(reg, 1);
      low = accumulator_part(reg, 0);
      break;
    case 2:
      high = input_[1];
      low = input_[0];
      break;
    case 3:
      high = input_[3];
      low = input_[2];
      break;
    case 4:
    case 5: {
      bool limited = false;
      high = read_limited(reg - 4, limited);
      low = accumulator_part(reg - 4, 0);
      if (limited) {
        low = (high & kWordSign) != 0 ? 0 : kWord;
      }
      break;
    }
    case 6:
      high = read_source(kA);
      low = read_source(kB);
      break;
    default:
      high = read_source(kB);
      low = read_source(kA);
      break;
    }
  }
  alu();
  if (!load) {
    write_data(0, address, high);
    write_data(1, address, low);
    return;
  }
  switch (reg) {
  case 0:
  case 1:
    set_accumulator_part(reg, 1, high);
    set_accumulator_part(reg, 0, low);
    break;
  case 2:
    input_[1] = high;
    input_[0] = low;
    break;
  case 3:
    input_[3] = high;
    input_[2] = low;
    break;
  case 4:
  case 5:
    load_accumulator(reg - 4, high);
    set_accumulator_part(reg - 4, 0, low);
    break;
  case 6:
    load_accumulator(0, high);
    load_accumulator(1, low);
    break;
  default:
    load_accumulator(1, high);
    load_accumulator(0, low);
    break;
  }
}

void Dsp56001::move_single() {
  const std::uint32_t instruction = instruction_;
  std::uint16_t address = static_cast<std::uint16_t>((instruction >> 8) & 0x3f);
  bool immediate = false;
  if ((instruction & 0x4000) != 0) {
    immediate = effective_address(address, address);
  }
  const std::uint32_t constant = immediate_;
  const int space = static_cast<int>((instruction >> 19) & 1);
  const int reg = static_cast<int>(((instruction >> 16) & 7) | ((instruction >> 17) & 0x18));
  if ((instruction & 0x8000) != 0) {
    const std::uint32_t value = immediate ? constant : read_data(space, address);
    alu();
    write_register(reg, value, true);
  } else {
    const std::uint32_t value = read_source(reg);
    alu();
    write_data(space, address, value);
  }
}

// One word of X and one of Y memory at once.
void Dsp56001::move_double() {
  const std::uint32_t instruction = instruction_;
  int x_mode = static_cast<int>((instruction >> 8) & 0x1f);
  int y_mode = static_cast<int>(((instruction >> 13) & 3) | ((instruction >> 17) & 0x18));
  if ((x_mode & 4) == 0) {
    y_mode |= 4; // the other half of the address registers
  }
  if ((x_mode >> 3) == 0) {
    x_mode |= 0x20;
  }
  if ((y_mode >> 3) == 0) {
    y_mode |= 0x20;
  }
  std::uint16_t x_address = 0;
  std::uint16_t y_address = 0;
  effective_address(x_mode, x_address);
  effective_address(y_mode, y_address);
  const int x_pick = static_cast<int>((instruction >> 18) & 3);
  const int y_pick = static_cast<int>((instruction >> 16) & 3);
  const int x_reg = x_pick >= 2 ? kA + x_pick - 2 : kX0 + x_pick;
  const int y_reg = y_pick >= 2 ? kA + y_pick - 2 : kY0 + y_pick;
  const bool x_load = (instruction & 0x008000) != 0;
  const bool y_load = (instruction & 0x400000) != 0;
  const std::uint32_t x_value = x_load ? read_data(0, x_address) : read_source(x_reg);
  const std::uint32_t y_value = y_load ? read_data(1, y_address) : read_source(y_reg);
  alu();
  if (x_load) {
    write_register(x_reg, x_value, false);
  } else {
    write_data(0, x_address, x_value);
  }
  if (y_load) {
    write_register(y_reg, y_value, false);
  } else {
    write_data(1, y_address, y_value);
  }
}

// --- The other instructions ---------------------------------------------------------------------------------------

// Not an instruction: the chip takes the illegal instruction interrupt.
void Dsp56001::undefined() { raise(kInterruptIllegal, true); }

void Dsp56001::jump(std::uint16_t address) {
  pc_ = address;
  instruction_words_ = 0;
}

void Dsp56001::call(std::uint16_t address, std::uint16_t back) {
  if (interrupt_state_ == InterruptState::kLong) {
    interrupt_state_ = InterruptState::kFast; // the interrupt has pushed already
  } else {
    push(back, status_, false);
  }
  jump(address);
}

void Dsp56001::start_repeat(std::uint32_t count) {
  saved_loop_count_ = loop_count_;
  loop_count_ = count & 0xffff;
  repeating_ = true;
  repeat_starts_ = true;
  instruction_clocks_ += 2;
}

void Dsp56001::start_loop(std::uint32_t count, std::uint16_t last) {
  push(static_cast<std::uint16_t>(pc_ + instruction_words_), status_, false);
  status_ |= kLoopFlag;
  loop_address_ = last;
  loop_count_ = count & 0xffff;
  instruction_clocks_ += 4;
}

// Everything below $100000, where there is no parallel move.
void Dsp56001::execute_control() {
  const std::uint32_t instruction = instruction_;
  const int column = static_cast<int>((instruction >> 5) & 7);
  const int operand = static_cast<int>((instruction >> 8) & 0x3f);
  const int space = static_cast<int>((instruction >> 6) & 1);
  const int reg = static_cast<int>(instruction & 0x3f);
  const bool uses_address = (instruction & 0x4000) != 0;
  const bool load = (instruction & 0x8000) != 0;
  std::uint16_t address = static_cast<std::uint16_t>(operand);
  std::uint16_t high = 0;
  std::uint16_t low = 0;

  switch (instruction >> 16) {
  case 0x00:
    if (column == 5 || column == 7) { // ANDI and ORI with MR, CCR or OMR
      const unsigned value = (instruction >> 8) & 0xff;
      const bool is_or = column == 7;
      switch (instruction & 3) {
      case 0:
        status_ = static_cast<std::uint16_t>(is_or ? status_ | (value << 8) : status_ & ((value << 8) | 0xff));
        break;
      case 1:
        status_ = static_cast<std::uint16_t>(is_or ? status_ | value : status_ & (0xff00 | value));
        break;
      case 2:
        mode_ = static_cast<std::uint8_t>((is_or ? mode_ | value : mode_ & value) & kModeWritable);
        break;
      default:
        undefined();
        break;
      }
      return;
    }
    switch (instruction) {
    case 0x000000:
      return;      // NOP
    case 0x000004: // RTI
      pop(high, low);
      jump(high);
      status_ = low;
      instruction_clocks_ += 2;
      return;
    case 0x000006: // SWI
      raise(kInterruptSwi, true);
      instruction_clocks_ += 6;
      return;
    case 0x00000c: // RTS
      pop(high, low);
      jump(high);
      instruction_clocks_ += 2;
      return;
    case 0x000084: // RESET: the peripherals, not the processor
      write_peripheral(0, kInterruptPriority, 0);
      write_peripheral(0, kHostControl, 0);
      host_[kIcr] = 0;
      host_[kCvr] = 0x12;
      host_[kIsr] = kIsrTrdy | kIsrTxde;
      host_[kIvr] = 0x0f;
      peripheral_[0][kHostStatus] = kHostTransmitEmpty;
      raise(kInterruptHostTransmit, true);
      raise(kInterruptHostReceive, false);
      raise(kInterruptHostCommand, false);
      write_peripheral(0, kSsiControlA, 0);
      write_peripheral(0, kSsiControlB, 0);
      peripheral_[0][kSsiStatus] = kSsiTransmitEmpty;
      write_peripheral(0, kSciControl, 0);
      write_peripheral(0, kSciStatus, 3);
      write_peripheral(0, kSciClock, 0);
      instruction_clocks_ += 2;
      return;
    case 0x000086:
      waiting_ = true;
      return;      // WAIT, until an interrupt
    case 0x000087: // STOP, until a reset
      waiting_ = true;
      stopped_ = true;
      return;
    case 0x00008c: // ENDDO
      pop(high, low);
      status_ = static_cast<std::uint16_t>((status_ & ~kLoopFlag) | (low & kLoopFlag));
      pop(high, low);
      loop_address_ = high;
      loop_count_ = low;
      return;
    default:
      undefined();
      return;
    }

  case 0x01: {
    const int which = static_cast<int>((instruction >> 3) & 1);
    std::int64_t& target = accumulator_[static_cast<std::size_t>(which)];
    std::uint16_t flags = 0;
    if ((instruction & 0xffc0) == 0x8040) { // DIV: one bit of a quotient
      static constexpr std::array<std::size_t, 4> kInputs = {0, 2, 1, 3};
      const std::int64_t divisor = sign_extend_24(input_[kInputs[(instruction >> 4) & 3]]) * (std::int64_t{1} << 24);
      const bool differ = (target < 0) != (divisor < 0);
      std::int64_t value = shift_left(target, flags);
      std::uint16_t unused = 0;
      value = differ ? add(value, divisor, unused) : subtract(value, divisor, unused);
      value |= status_ & kCarry;
      target = value;
      set_flag(kCarry, value >= 0);
      set_flag(kOverflow, (flags & kOverflow) != 0);
      status_ |= static_cast<std::uint16_t>(flags & kLimit);
      return;
    }
    if ((instruction & 0xc0e0) == 0xc000) { // NORM
      std::uint16_t& pointer = address_[static_cast<std::size_t>(operand & 7)];
      std::int64_t value = target;
      if ((status_ & kExtension) != 0) {
        value = shift_right(value, flags);
        ++pointer;
      } else if ((status_ & kUnnormalized) != 0 && (status_ & kZero) == 0) {
        value = shift_left(value, flags);
        --pointer;
      }
      finish_arithmetic(which, value, flags, true);
      return;
    }
    undefined();
    return;
  }

  case 0x02:
  case 0x03: { // Tcc
    if (column >= 4) {
      undefined();
      return;
    }
    if (!condition(static_cast<int>((instruction >> 12) & 0x0f))) {
      return;
    }
    const std::size_t which = (instruction >> 3) & 1;
    const int source = static_cast<int>((instruction >> 4) & 7);
    if (source == 0) {
      accumulator_[which] = accumulator_[which ^ 1];
    } else if (source >= 4) {
      static constexpr std::array<std::size_t, 4> kInputs = {0, 2, 1, 3};
      load_accumulator(static_cast<int>(which), input_[kInputs[static_cast<std::size_t>(source - 4)]]);
    }
    if ((instruction & 0x010000) != 0) {
      write_register(kR0 + (reg & 7), address_[static_cast<std::size_t>(operand & 7)], true);
    }
    return;
  }

  case 0x04:
    if (column == 0 && (instruction & 0xc000) == 0x4000) { // LUA: the updated address, the register itself kept
      std::uint16_t& source = address_[static_cast<std::size_t>(operand & 7)];
      const std::uint16_t kept = source;
      effective_address(operand & 0x1f, address);
      const std::uint16_t updated = std::exchange(source, kept);
      write_register(((instruction & 8) != 0 ? kN0 : kR0) + (reg & 7), updated, true);
      instruction_clocks_ += 2;
      return;
    }
    if (column == 5 && uses_address) { // MOVEC between registers
      if (load) {
        write_register(reg, read_source(operand), true);
      } else {
        write_register(operand, read_control_popping(reg), true);
      }
      return;
    }
    undefined();
    return;

  case 0x05: // MOVEC
    if (column == 5) {
      write_register(reg, (instruction >> 8) & 0xff, true);
      return;
    }
    if (column == 1 || column == 3) {
      const bool immediate = uses_address && effective_address(operand, address);
      if (load) {
        write_register(reg, immediate ? immediate_ : read_data(space, address), true);
      } else {
        write_data(space, address, read_control_popping(reg));
      }
      return;
    }
    undefined();
    return;

  case 0x06: { // DO and REP
    const bool is_repeat = (column & 1) != 0;
    if (column > 5 || (column < 4 && load && !uses_address)) {
      undefined();
      return;
    }
    std::uint16_t last = 0;
    if (!is_repeat) {
      push(loop_address_, static_cast<std::uint16_t>(loop_count_), false);
      last = static_cast<std::uint16_t>(next_word());
    }
    std::uint32_t count = 0;
    if (column >= 4) {
      count = ((instruction >> 8) & 0xff) | ((instruction & 0x0f) << 8);
    } else if (load) {
      count = read_source(operand);
    } else {
      if (uses_address) {
        effective_address(operand, address);
      }
      count = read_data(space, address);
    }
    if (is_repeat) {
      start_repeat(count);
    } else {
      start_loop(count, last);
    }
    return;
  }

  case 0x07: // MOVEM
    if (uses_address ? (column != 4 && column != 5) : column > 1) {
      undefined();
      return;
    }
    if (uses_address) {
      effective_address(operand, address);
    }
    if (load) {
      write_register(reg, read_program(address), false);
    } else {
      write_program(address, read_source_popping(reg));
    }
    instruction_clocks_ += 4;
    return;

  case 0x08:
  case 0x09: { // MOVEP
    if (!uses_address) {
      move_accumulator_and_memory();
      return;
    }
    const int peripheral_space = static_cast<int>((instruction >> 16) & 1);
    const std::uint16_t peripheral = static_cast<std::uint16_t>(kPeripherals + reg);
    if (column <= 1) { // with a register
      if (load) {
        write_data(peripheral_space, peripheral, read_source_popping(operand));
      } else {
        write_register(operand, read_data(peripheral_space, peripheral), true);
      }
      instruction_clocks_ += 2;
    } else if (column <= 3) { // with program memory
      effective_address(operand, address);
      if (load) {
        write_data(peripheral_space, peripheral, read_program(address));
      } else {
        write_program(address, read_data(peripheral_space, peripheral));
      }
      instruction_clocks_ += 4;
    } else { // with data memory
      const bool immediate = effective_address(operand, address);
      if (load) {
        const std::uint32_t value = immediate ? immediate_ : read_data(space, address);
        write_data(peripheral_space, peripheral, value);
      } else {
        write_data(space, address, read_data(peripheral_space, peripheral));
      }
      instruction_clocks_ += 2;
    }
    return;
  }

  case 0x0a:
  case 0x0b:
    execute_bit_or_jump();
    return;

  case 0x0c:
  case 0x0d: // JMP and JSR to a twelve-bit address
    if ((instruction & 0xf000) != 0) {
      undefined();
      return;
    }
    address = static_cast<std::uint16_t>(instruction & 0x0fff);
    if ((instruction & 0x010000) != 0) {
      call(address, static_cast<std::uint16_t>(pc_ + 1));
    } else {
      if (interrupt_state_ == InterruptState::kLong) {
        interrupt_state_ = InterruptState::kFast;
      }
      jump(address);
    }
    instruction_clocks_ += 2;
    return;

  default: // Jcc and JScc to a twelve-bit address
    if (condition(static_cast<int>((instruction >> 12) & 0x0f))) {
      if ((instruction & 0x010000) != 0) {
        push(static_cast<std::uint16_t>(pc_ + 1), status_, false);
      }
      jump(static_cast<std::uint16_t>(instruction & 0x0fff));
    }
    instruction_clocks_ += 2;
    return;
  }
}

// $0Axxxx and $0Bxxxx: BCLR, BSET, BCHG and BTST, the jumps on one bit, and the jumps to an effective address.
void Dsp56001::execute_bit_or_jump() {
  const std::uint32_t instruction = instruction_;
  const bool second = (instruction & 0x010000) != 0; // BCHG, BTST and the calls
  const bool wants_set = (instruction & 0x20) != 0;
  const int operand = static_cast<int>((instruction >> 8) & 0x3f);
  const int space = static_cast<int>((instruction >> 6) & 1);
  const std::uint32_t bit = 1U << (instruction & 0x1f);
  const int place = static_cast<int>((instruction >> 14) & 3);
  std::uint16_t address = static_cast<std::uint16_t>(operand);

  if (place == 3 && (instruction & 0x80) != 0) {
    if ((instruction & 0x40) != 0) {
      undefined();
      return;
    }
    effective_address(operand, address);
    instruction_clocks_ += 2;
    const std::uint16_t back = static_cast<std::uint16_t>(pc_ + instruction_words_);
    if (!wants_set) {
      if (second) {
        call(address, back);
      } else {
        if (interrupt_state_ == InterruptState::kLong) {
          interrupt_state_ = InterruptState::kFast;
        }
        jump(address);
      }
    } else if (condition(static_cast<int>(instruction & 0x0f))) {
      if (second) {
        push(back, status_, false);
      }
      jump(address);
    }
    return;
  }

  // With a register, bit 6 tells the two groups apart; elsewhere bit 7 does.
  const bool is_jump = place == 3 ? (instruction & 0x40) == 0 : (instruction & 0x80) != 0;
  std::uint32_t value = 0;
  if (place == 3) {
    value = read_source(operand);
  } else {
    if (place == 1) {
      effective_address(operand, address);
    } else if (place == 2) {
      address = static_cast<std::uint16_t>(kPeripherals + operand);
    }
    value = read_data(space, address);
  }
  const bool is_set = (value & bit) != 0;

  if (is_jump) {
    const std::uint16_t target = static_cast<std::uint16_t>(next_word());
    instruction_clocks_ += 4;
    if (is_set != wants_set) {
      return;
    }
    if (second) {
      push(static_cast<std::uint16_t>(pc_ + 2), status_, false);
    } else if (place == 2 && space == 0 && target == pc_ && (operand == kHostStatus || operand == kSsiStatus)) {
      polling_ = true; // waiting on the spot for the host or the crossbar
    }
    jump(target);
    return;
  }

  if (!(second && wants_set)) { // all but BTST write back
    if (second) {
      value ^= bit;
    } else if (wants_set) {
      value |= bit;
    } else {
      value &= ~bit;
    }
    if (place == 3) {
      write_register(operand, value, false);
    } else {
      write_data(space, address, value);
    }
  }
  set_flag(kCarry, is_set);
  instruction_clocks_ += 2;
}

// --- Running ------------------------------------------------------------------------------------------------------

void Dsp56001::finish_instruction() {
  if (repeating_) {
    if (repeat_starts_) {
      repeat_starts_ = false;
      if (loop_count_ == 0) {
        loop_count_ = 0x10000;
      }
    } else {
      loop_count_ = (loop_count_ - 1) & 0xffff;
      if (loop_count_ != 0) {
        instruction_words_ = 0;
      } else {
        repeating_ = false;
        loop_count_ = saved_loop_count_;
      }
    }
  }
  pc_ = static_cast<std::uint16_t>(pc_ + instruction_words_);

  if ((status_ & kLoopFlag) != 0 && pc_ == loop_address_ + 1) {
    if (loop_count_ == 1) {
      std::uint16_t high = 0;
      std::uint16_t low = 0;
      pop(high, low);
      status_ = static_cast<std::uint16_t>((status_ & ~kLoopFlag) | (low & kLoopFlag));
      pop(high, low);
      loop_address_ = high;
      loop_count_ = low;
    } else {
      loop_count_ = (loop_count_ - 1) & 0xffff;
      pc_ = stack_[0][stack_pointer_ & 0x0fU];
    }
  }
}

void Dsp56001::raise(int interrupt, bool on) {
  const std::uint32_t bit = 1U << interrupt;
  interrupt_pending_ = on ? interrupt_pending_ | bit : interrupt_pending_ & ~bit;
}

void Dsp56001::enable(int interrupt, bool on) {
  const std::uint32_t bit = 1U << interrupt;
  interrupt_mask_ = on ? interrupt_mask_ | bit : interrupt_mask_ & ~bit;
}

void Dsp56001::set_priorities(std::uint32_t value) {
  interrupt_enabled_ = 0;
  interrupt_levels_.fill(0);
  interrupt_edges_ = kAlwaysEdges;
  const auto group = [&](int shift, std::uint32_t interrupts) {
    const std::uint32_t level = (value >> shift) & 3;
    if (level != 0) {
      interrupt_enabled_ |= interrupts;
      interrupt_levels_[level - 1] |= interrupts;
    }
  };
  group(0, kGroupA);
  group(3, kGroupB);
  group(10, kGroupHost);
  group(12, kGroupSsi);
  group(14, kGroupSci);
  if ((value & 0x04) != 0) {
    interrupt_edges_ |= kGroupA;
  }
  if ((value & 0x20) != 0) {
    interrupt_edges_ |= kGroupB;
  }
}

// A long interrupt saves the program's place like a subroutine.
void Dsp56001::begin_long_interrupt() {
  interrupt_state_ = InterruptState::kLong;
  push(interrupt_return_, status_, false);
  status_ &= static_cast<std::uint16_t>(~(kLoopFlag | kTrace | kScaleDown | kScaleUp | kInterruptMaskBits));
  status_ |= static_cast<std::uint16_t>(interrupt_level_ << kInterruptMaskShift);
}

// Picks the interrupt to serve, if one may be served now.
bool Dsp56001::begin_interrupt() {
  std::uint32_t candidates = interrupt_pending_ & kUnmaskable;
  if (candidates != 0) {
    interrupt_level_ = 3;
  } else {
    const std::uint32_t wanting = interrupt_pending_ & interrupt_enabled_ & interrupt_mask_;
    const int lowest = (status_ & kInterruptMaskBits) >> kInterruptMaskShift;
    for (int level = 2; level >= lowest; --level) {
      candidates = wanting & interrupt_levels_[static_cast<std::size_t>(level)];
      if (candidates != 0) {
        interrupt_level_ = static_cast<std::uint8_t>(level + 1);
        break;
      }
    }
    if (candidates == 0) {
      return false;
    }
  }
  int chosen = 0;
  for (const std::uint8_t interrupt : kInterruptOrder) {
    if ((candidates & (1U << interrupt)) != 0) {
      chosen = interrupt;
      break;
    }
  }
  if (((1U << chosen) & (interrupt_edges_ | kGroupB)) != 0) {
    raise(chosen, false);
  }
  if (chosen == kInterruptHostCommand) {
    chosen = host_[kCvr] & 0x1f; // the 68030 names the vector
    peripheral_[0][kHostStatus] &= ~kHostCommandPending;
    host_[kCvr] &= 0x7f;
  }
  interrupt_stage_ = 5;
  interrupt_state_ = InterruptState::kFast;
  interrupt_vector_ = static_cast<std::uint16_t>(chosen * 2);
  return true;
}

// The two words at the vector are run between the program's own instructions, two instructions after the interrupt
// is seen.
void Dsp56001::service_interrupts() {
  if (repeating_ || waiting_) {
    return;
  }
  if (interrupt_state_ == InterruptState::kFast) {
    switch (interrupt_stage_) {
    case 5:
      --interrupt_stage_;
      return;
    case 4:
      interrupt_return_ = pc_;
      pc_ = interrupt_vector_;
      if (is_long_interrupt(program_[interrupt_vector_ & 0x1ffU])) {
        begin_long_interrupt();
      }
      --interrupt_stage_;
      return;
    case 3:
      --interrupt_stage_;
      if (pc_ == interrupt_vector_ + 1) {
        if (is_long_interrupt(program_[pc_ & 0x1ffU])) {
          begin_long_interrupt();
        }
        return;
      }
      [[fallthrough]];
    case 2:
      if (pc_ == interrupt_vector_ + 2) {
        pc_ = interrupt_return_;
      }
      --interrupt_stage_;
      return;
    case 1:
      --interrupt_stage_;
      return;
    default:
      interrupt_state_ = InterruptState::kNone;
      break;
    }
  }
  if ((interrupt_pending_ & (kUnmaskable | (interrupt_enabled_ & interrupt_mask_))) != 0) {
    begin_interrupt();
  }
}

void Dsp56001::execute() {
  external_spaces_ = 0;
  delayed_[1].reg = 0;
  if ((status_ & kTrace) != 0) {
    raise(kInterruptTrace, true);
  }
  instruction_ = read_program(pc_);
  instruction_words_ = 1;
  instruction_clocks_ = 2;
  if (instruction_ < 0x100000) {
    execute_control();
  } else {
    execute_move_parallel();
  }
  if ((external_spaces_ & (external_spaces_ - 1)) != 0) {
    instruction_clocks_ += 2 * (std::popcount(external_spaces_) - 1);
  }
  delayed_[0] = delayed_[1];
  finish_instruction();
  service_interrupts();
}

int Dsp56001::step() {
  execute();
  polling_ = false;
  return instruction_clocks_;
}

void Dsp56001::run(int clocks) {
  if (!running_) {
    clocks_ = 0;
    return;
  }
  clocks_ += clocks;
  while (clocks_ > 0) {
    if (waiting_) {
      if (stopped_ || !begin_interrupt()) {
        clocks_ = 0;
        return;
      }
      waiting_ = false;
      interrupt_stage_ = 4;
      service_interrupts();
    }
    polling_ = false;
    execute();
    clocks_ -= instruction_clocks_;
    if (polling_ && clocks_ > 0 && interrupt_state_ != InterruptState::kFast &&
        (interrupt_pending_ & (kUnmaskable | (interrupt_enabled_ & interrupt_mask_))) == 0) {
      // Nothing outside can change before this slice ends, so the same instruction would only repeat.
      const int turns = (clocks_ + instruction_clocks_ - 1) / instruction_clocks_;
      clocks_ -= turns * instruction_clocks_;
    }
  }
}

// --- The host port ------------------------------------------------------------------------------------------------

void Dsp56001::update_host_ready() {
  const bool ready = (host_[kIsr] & kIsrTxde) != 0 && (peripheral_[0][kHostStatus] & kHostReceiveFull) == 0;
  host_[kIsr] = static_cast<std::uint8_t>(ready ? host_[kIsr] | kIsrTrdy : host_[kIsr] & ~kIsrTrdy);
}

void Dsp56001::update_host_request() {
  const bool wanted = (host_[kIcr] & host_[kIsr] & (kIcrReceiveRequest | kIcrTransmitRequest)) != 0;
  host_[kIsr] = static_cast<std::uint8_t>(wanted ? host_[kIsr] | kIsrHreq : host_[kIsr] & ~kIsrHreq);
}

// HTX to the 68030's registers, once it has read the last word.
void Dsp56001::move_to_host() {
  if ((host_[kIsr] & kIsrRxdf) != 0 || (peripheral_[0][kHostStatus] & kHostTransmitEmpty) != 0) {
    return;
  }
  host_[kLow] = static_cast<std::uint8_t>(host_transmit_);
  host_[kMiddle] = static_cast<std::uint8_t>(host_transmit_ >> 8);
  host_[kHigh] = static_cast<std::uint8_t>(host_transmit_ >> 16);
  peripheral_[0][kHostStatus] |= kHostTransmitEmpty;
  raise(kInterruptHostTransmit, true);
  host_[kIsr] |= kIsrRxdf;
  update_host_request();
}

// The 68030's word to HRX, once the program has read the last one.
void Dsp56001::move_from_host() {
  if ((host_[kIsr] & kIsrTxde) != 0 || (peripheral_[0][kHostStatus] & kHostReceiveFull) != 0) {
    return;
  }
  host_receive_ = static_cast<std::uint32_t>(host_write_[0] << 16 | host_write_[1] << 8 | host_write_[2]);
  peripheral_[0][kHostStatus] |= kHostReceiveFull;
  raise(kInterruptHostReceive, true);
  host_[kIsr] |= kIsrTxde;
  update_host_request();
  update_host_ready();
}

std::uint8_t Dsp56001::read_host(int reg) {
  const std::uint8_t value = peek_host(reg);
  if ((reg & 7) == kLow) {
    host_[kIsr] &= static_cast<std::uint8_t>(~kIsrRxdf);
    move_to_host();
    update_host_request();
  }
  return value;
}

void Dsp56001::start_program() {
  address_[0] = bootstrap_;
  mode_ = 0x02;
  running_ = true;
}

void Dsp56001::write_host(int reg, std::uint8_t value) {
  switch (reg & 7) {
  case kIcr:
    host_[kIcr] = value & 0xfb;
    peripheral_[0][kHostStatus] = (peripheral_[0][kHostStatus] & ~kHostFlags) | (value & kHostFlags);
    if ((value & kIcrInit) != 0) {
      if ((value & kIcrReceiveRequest) != 0) {
        host_[kIsr] &= static_cast<std::uint8_t>(~kIsrRxdf);
        peripheral_[0][kHostStatus] |= kHostTransmitEmpty;
        raise(kInterruptHostTransmit, true);
      }
      if ((value & kIcrTransmitRequest) != 0) {
        host_[kIsr] |= kIsrTxde;
        peripheral_[0][kHostStatus] &= ~kHostReceiveFull;
        raise(kInterruptHostReceive, false);
        update_host_ready();
      }
      host_[kIcr] &= static_cast<std::uint8_t>(~kIcrInit);
    }
    if (!running_ && (value & kIcrFlag0) != 0) { // the end of a program shorter than 512 words
      start_program();
    }
    update_host_request();
    break;
  case kCvr:
    host_[kCvr] = value & 0x9f;
    if ((value & 0x80) != 0) {
      peripheral_[0][kHostStatus] |= kHostCommandPending;
    } else {
      peripheral_[0][kHostStatus] &= ~kHostCommandPending;
    }
    raise(kInterruptHostCommand, (value & 0x80) != 0);
    break;
  case kIvr:
    host_[kIvr] = value;
    break;
  case kHigh:
  case kMiddle:
    host_write_[static_cast<std::size_t>((reg & 7) - kHigh)] = value;
    break;
  case kLow:
    host_write_[2] = value;
    if (!running_) {
      program_[bootstrap_ & 0x1ffU] =
          static_cast<std::uint32_t>(host_write_[0] << 16 | host_write_[1] << 8 | host_write_[2]);
      ++bootstrap_;
      if (bootstrap_ == kInternalProgramWords) {
        start_program();
      }
      break;
    }
    host_[kIsr] &= static_cast<std::uint8_t>(~kIsrTxde);
    move_from_host(); // straight through when the program is not behind
    update_host_request();
    update_host_ready();
    break;
  default:
    break; // the ISR and the unused register can only be read
  }
}

// --- The SSI ------------------------------------------------------------------------------------------------------

void Dsp56001::configure_ssi() {
  static constexpr std::array<std::uint8_t, 4> kLengths = {8, 12, 16, 24};
  ssi_word_length_ = kLengths[(peripheral_[0][kSsiControlA] >> 13) & 3];
}

// The word's bits in the other order, when CRB's SHFD sends the lowest first.
std::uint32_t Dsp56001::mirrored(std::uint32_t value) const {
  std::uint32_t result = 0;
  for (int i = 0; i < ssi_word_length_; ++i) {
    result = (result << 1) | ((value >> i) & 1);
  }
  return result;
}

void Dsp56001::write_port_c(std::uint32_t value) {
  const std::uint32_t outputs = peripheral_[0][kPortCDirection];
  if ((outputs & value & 0x10) != 0) {
    ssi_wait_receive_ = false;
    receive_request_ = true;
  }
  if ((outputs & 0x20) != 0) {
    ssi_paced_ = (value & 0x20) != 0;
    if (ssi_paced_) {
      ssi_wait_transmit_ = false;
    } else {
      transmit_ready_ = false;
    }
  }
}

bool Dsp56001::take_receive_request() { return std::exchange(receive_request_, false); }

void Dsp56001::transmit_frame_sync(bool first) {
  std::uint32_t& status = peripheral_[0][kSsiStatus];
  if (first || (peripheral_[0][kSsiControlB] & kSsiNetwork) == 0) {
    status |= kSsiTransmitSync;
    if (first) {
      ssi_wait_transmit_ = false;
    }
  } else {
    status &= ~kSsiTransmitSync;
  }
}

std::uint32_t Dsp56001::transmit() {
  std::uint32_t value = 0;
  const std::uint32_t control = peripheral_[0][kSsiControlB];
  if ((control & kSsiTransmitEnable) != 0 && !ssi_wait_transmit_) {
    value = ssi_transmit_ >> (24 - ssi_word_length_);
    if ((control & kSsiShiftDirection) != 0) {
      value = mirrored(value);
    }
    raise(kInterruptSsiTransmit, true);
  }
  peripheral_[0][kSsiStatus] |= kSsiTransmitEmpty;
  return value;
}

void Dsp56001::receive_frame_sync(bool first) {
  std::uint32_t& status = peripheral_[0][kSsiStatus];
  if (first || (peripheral_[0][kSsiControlB] & kSsiNetwork) == 0) {
    status |= kSsiReceiveSync;
    if (first) {
      ssi_wait_receive_ = false;
    }
  } else {
    status &= ~kSsiReceiveSync;
  }
}

void Dsp56001::receive(std::uint32_t value) {
  const std::uint32_t control = peripheral_[0][kSsiControlB];
  ssi_receive_ = 0;
  if ((control & kSsiReceiveEnable) != 0 && !ssi_wait_receive_) {
    if ((control & kSsiShiftDirection) != 0) {
      value = mirrored(value);
    }
    ssi_receive_ = (value << (24 - ssi_word_length_)) & kWord;
    raise(kInterruptSsiReceive, true);
  }
  peripheral_[0][kSsiStatus] |= kSsiReceiveFull;
}

// --- State --------------------------------------------------------------------------------------------------------

void Dsp56001::sync_state(emu::StateArchive& archive) {
  archive.section("dsp56001", 1, [&] {
    archive.sync_array("external", std::span(external_));
    archive.sync_array("p", std::span(program_));
    archive.sync_array("x", std::span(data_[0]));
    archive.sync_array("y", std::span(data_[1]));
    archive.sync_array("x_io", std::span(peripheral_[0]));
    archive.sync_array("y_io", std::span(peripheral_[1]));
    archive.sync_array("accumulators", std::span(accumulator_));
    archive.sync_array("inputs", std::span(input_));
    archive.sync_array("addresses", std::span(address_));
    archive.sync_array("ssh", std::span(stack_[0]));
    archive.sync_array("ssl", std::span(stack_[1]));
    archive.sync("pc", pc_);
    archive.sync("sr", status_);
    archive.sync("omr", mode_);
    archive.sync("sp", stack_pointer_);
    archive.sync("la", loop_address_);
    archive.sync("lc", loop_count_);
    archive.sync("saved_lc", saved_loop_count_);
    archive.sync("repeating", repeating_);
    archive.sync("repeat_starts", repeat_starts_);
    archive.sync("running", running_);
    archive.sync("waiting", waiting_);
    archive.sync("stopped", stopped_);
    for (Delayed& delayed : delayed_) {
      archive.sync("delayed_reg", delayed.reg);
      archive.sync("delayed_value", delayed.value);
    }
    archive.sync("clocks", clocks_);
    archive.sync("interrupt_state", interrupt_state_);
    archive.sync("interrupt_stage", interrupt_stage_);
    archive.sync("interrupt_level", interrupt_level_);
    archive.sync("interrupt_vector", interrupt_vector_);
    archive.sync("interrupt_return", interrupt_return_);
    archive.sync("interrupt_pending", interrupt_pending_);
    archive.sync("interrupt_enabled", interrupt_enabled_);
    archive.sync("interrupt_mask", interrupt_mask_);
    archive.sync_array("interrupt_levels", std::span(interrupt_levels_));
    archive.sync("interrupt_edges", interrupt_edges_);
    archive.sync_array("host", std::span(host_));
    archive.sync_array("host_write", std::span(host_write_));
    archive.sync("host_receive", host_receive_);
    archive.sync("host_transmit", host_transmit_);
    archive.sync("bootstrap", bootstrap_);
    archive.sync("ssi_transmit", ssi_transmit_);
    archive.sync("ssi_receive", ssi_receive_);
    archive.sync("ssi_wait_transmit", ssi_wait_transmit_);
    archive.sync("ssi_wait_receive", ssi_wait_receive_);
    archive.sync("ssi_paced", ssi_paced_);
    archive.sync("transmit_ready", transmit_ready_);
    archive.sync("receive_request", receive_request_);
  });
  if (archive.is_reading()) {
    configure_ssi();
  }
}

} // namespace vitrine::devices
