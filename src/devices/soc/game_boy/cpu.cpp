// SPDX-License-Identifier: GPL-3.0-or-later AND MIT
// Copyright (c) 2015-2026 Lior Halphon
// Derived from: SameBoy @ ea667ad79a Core/sm83_cpu.c
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

// The SM83: something between an 8080 and a Z80, with four periods of the clock to each access. An access takes its
// time before the next one starts, not after, so that what is written at its end can be placed to the period.

#include "devices/soc/game_boy/game_boy_chip.h"
#include "devices/soc/game_boy/mega_duck.h"
#include "devices/soc/game_boy/registers.h"

#include <bit>

namespace vitrine::devices {

using namespace gb;

namespace {

constexpr unsigned kZero = 0x80;
constexpr unsigned kSubtract = 0x40;
constexpr unsigned kHalf = 0x20;
constexpr unsigned kCarry = 0x10;
constexpr unsigned kInMemory = 6; // the operand at HL

// When a write to a register meets what the rest of the chip does with it.
enum class Meeting : std::uint8_t {
  Late,    // the chip still sees the old value
  Early,   // it sees the new one a period before
  Earlier, // two before
  After,   // the processor's value comes a period after, and wins
  Stat,
  Palette,
  Lcdc,
  WindowX
};

constexpr Meeting meeting_of(std::uint8_t index, bool color, bool fast, bool super) {
  switch (index) {
  case kRequests:
    return Meeting::After;
  case kStat:
    return Meeting::Stat;
  case kLcdc:
    return Meeting::Lcdc;
  case kBgp:
  case kObp0:
  case kObp1:
    return fast ? Meeting::Late : super ? Meeting::Early : Meeting::Palette;
  case kScx:
    return color && !fast ? Meeting::Late : Meeting::Earlier;
  case kScy:
    return color ? Meeting::Late : Meeting::Early;
  case kLyc:
    return color && !fast ? Meeting::After : Meeting::Late;
  case kWx:
    return !color ? Meeting::WindowX : fast ? Meeting::Late : Meeting::After;
  default:
    return Meeting::Late;
  }
}

} // namespace

// ---- the bus's cycles ----
std::uint16_t GameBoyChip::register_address(std::uint16_t address) const {
  if (registers_ == Registers::MegaDuck && (address & 0xFF80) == 0xFF00) {
    return low16(0xFF00U | nintendo_index(low8(address)));
  }
  return address;
}

std::uint8_t GameBoyChip::cycle_read(std::uint16_t address) {
  if (pending_ != 0) {
    advance(pending_);
  }
  const std::uint16_t there = register_address(address);
  address_bus_ = there;
  std::uint8_t value = read(there);
  if (there != address) {
    value = from_nintendo(low8(there), value);
  }
  note_access(address, value, false);
  pending_ = 4;
  return value;
}

void GameBoyChip::cycle_on_bus(std::uint16_t address) {
  if (pending_ != 0) {
    advance(pending_);
  }
  address_bus_ = address;
  spoil_oam(address);
  pending_ = 4;
}

void GameBoyChip::flush_cycles() {
  if (pending_ != 0) {
    advance(pending_);
  }
  pending_ = 0;
}

void GameBoyChip::cycle_write(std::uint16_t address, std::uint8_t value) {
  note_access(address, value, true);
  if (const std::uint16_t there = register_address(address); there != address) {
    address = there;
    value = to_nintendo(low8(there), value);
  }
  const std::uint8_t index = low8(address);
  const Meeting meeting =
      (address & 0xFF80) == 0xFF00 ? meeting_of(index, is_color(), double_speed_, is_super()) : Meeting::Late;
  // Writes `first`, lets periods pass and writes the value itself.
  const auto in_two = [&](unsigned before, std::uint8_t first, unsigned between, unsigned left) {
    advance(before);
    write(address, first);
    advance(between);
    write(address, value);
    pending_ = left;
  };
  switch (meeting) {
  case Meeting::Late:
    advance(pending_);
    write(address, value);
    pending_ = 4;
    break;
  case Meeting::Early:
    advance(pending_ - 1);
    write(address, value);
    pending_ = 5;
    break;
  case Meeting::Earlier:
    advance(pending_ - 2);
    write(address, value);
    pending_ = 6;
    break;
  case Meeting::After:
    advance(pending_ + 1);
    write(address, value);
    pending_ = 3;
    break;
  case Meeting::Stat: {
    const std::uint8_t old = io_[kStat];
    if (!is_color()) { // for a period every interrupt is enabled
      advance(pending_);
      write(address, video_state_ == 7 && (old & 0x28) == 0x08 ? 0xDF : 0xFF);
      advance(1);
      write(address, value);
      pending_ = 3;
    } else {
      const unsigned kept = double_speed_ ? 0x08 : 0x40;
      in_two(pending_, low8((old & kept) | (value & ~kept)), 1, 3);
    }
    break;
  }
  case Meeting::Palette:
    if (is_color()) {
      advance(pending_ - 2);
      write(address, value);
      pending_ = 6;
    } else {
      advance(pending_ - 2);
      write(address, low8(io_[index] | value));
      advance(1);
      write(address, value);
      pending_ = 5;
    }
    break;
  case Meeting::Lcdc: {
    std::uint8_t old = io_[kLcdc];
    if (is_super()) {
      advance(pending_ - 2);
      write(address, value); // gives up an object's fetch
      write(address, old);
      advance(1);
      write(address, value);
      pending_ = 5;
    } else if (!is_color()) {
      advance(pending_ - 2);
      if ((value & kObjOn) == 0 && ((model_ != Model::Pocket && x_ == 0) || object_fetching_)) {
        old = low8(old & ~kObjOn);
      }
      write(address, low8(old | (value & kBgOn)));
      advance(1);
      write(address, value);
      if ((old & kWindowOn) != 0 && (value & kWindowOn) == 0 && window_starts_) {
        no_window_pixel_ = true;
      }
      pending_ = 5;
    } else if (!double_speed_) {
      advance(pending_);
      write(address, value);
      pending_ = 4;
      if ((~value & old & kTileSelect) != 0) {
        select_fault_ = true;
        advance(1);
        select_fault_ = false;
        pending_ = 3;
      }
    } else {
      constexpr unsigned kKept = kBgOn | kPanelOn;
      advance(pending_ - 2);
      write(address, low8((value & ~kKept) | (old & kKept)));
      select_fault_ = ((value ^ old) & kTileSelect) != 0;
      advance(2);
      select_fault_ = false;
      write(address, value);
      pending_ = 4;
    }
    break;
  }
  case Meeting::WindowX:
    advance(pending_);
    write(address, value);
    wx_just_changed_ = true;
    advance(1);
    wx_just_changed_ = false;
    pending_ = 3;
    break;
  }
  address_bus_ = address;
}

// The stack in the request register, while an interrupt is called: what was requested before the write counts.
std::uint8_t GameBoyChip::cycle_write_requests(std::uint8_t value) {
  advance(pending_);
  address_bus_ = 0xFF00 | kRequests;
  const std::uint8_t old = low8(io_[kRequests] & 0x1F);
  write(address_bus_, value);
  pending_ = 4;
  return old;
}

// ---- steps ----
unsigned GameBoyChip::requests() const { return interrupt_enable_ & io_[kRequests] & 0x1FU; }

int GameBoyChip::step() {
  elapsed_ = 0;
  access_count_ = 0;
  interrupted_ = false;
  if (stopped_) {
    advance(4);
    if ((io_[kButtons] & 0x30) != 0x30) {
      polled_ = true;
    }
    if ((io_[kButtons] & 0x0F) != 0x0F) {
      leave_stop();
      advance(8);
    }
    return elapsed_;
  }

  if (halted_ && !is_color() && !just_halted_) {
    advance(2);
  }
  const unsigned requested = requests();
  if (halted_) {
    advance(is_color() || just_halted_ ? 4 : 2);
  }
  just_halted_ = false;
  const bool enabled = interrupts_;
  if (toggle_interrupts_) {
    interrupts_ = !interrupts_;
    toggle_interrupts_ = false;
  }

  if (halted_ && !enabled && requested != 0) {
    wake();
  } else if (enabled && requested != 0) {
    wake();
    call_interrupt();
  } else if (!halted_) {
    const std::uint8_t opcode = fetch();
    if (video_dma_on_) {
      run_video_dma();
    }
    if (halt_fault_) {
      --r_[kPC];
      halt_fault_ = false;
    }
    execute(opcode);
  }
  flush_cycles();
  return elapsed_;
}

void GameBoyChip::wake() {
  halted_ = false;
  if (video_dma_by_line_ && (io_[kStat] & 3) == 0 && video_dma_on_wake_) {
    video_dma_on_ = true;
  }
  dma_cycles_ = 4;
  run_dma();
  speed_halt_ = 0;
}

void GameBoyChip::call_interrupt() {
  interrupted_ = true;
  cycle_read(r_[kPC]);
  cycle_on_bus(low16(r_[kPC] + 1U));
  spoil_oam(r_[kSP]);
  cycle_idle();
  cycle_write(--r_[kSP], low8(r_[kPC] >> 8U));
  unsigned queue = interrupt_enable_; // which the write may just have changed
  if (r_[kSP] == 0xFF00 + kRequests + 1) {
    --r_[kSP];
    queue &= cycle_write_requests(low8(r_[kPC]));
  } else {
    cycle_write(--r_[kSP], low8(r_[kPC]));
    queue &= io_[kRequests] & 0x1FU;
  }
  if (queue != 0) {
    const int which = std::countr_zero(queue);
    pending_ -= 2;
    flush_cycles();
    pending_ = 2;
    io_[kRequests] = low8(io_[kRequests] & ~(1U << which));
    r_[kPC] = static_cast<std::uint16_t>(0x40 + which * 8);
  } else {
    r_[kPC] = 0;
  }
  interrupts_ = false;
}

// ---- halted and stopped ----
void GameBoyChip::halt() {
  cycle_read(r_[kPC]);
  pending_ = 0;
  if (requests() != 0) {
    halted_ = false;
    if (interrupts_) {
      --r_[kPC];
    } else {
      halt_fault_ = true; // the next byte is read twice
    }
  } else {
    halted_ = true;
    video_dma_on_wake_ = (io_[kStat] & 3) != 0;
  }
  just_halted_ = true;
}

void GameBoyChip::enter_stop() {
  write(0xFF00 | kDivider, 0);
  if (!interrupts_) {
    divider_cycles_ = -4; // the divider is held a while
  }
  stopped_ = true;
  video_dma_on_wake_ = (io_[kStat] & 3) != 0;
  video_oam_blocked_ = !oam_read_blocked_;
  video_vram_blocked_ = !vram_read_blocked_;
  video_palettes_blocked_ = !palettes_blocked_;
}

void GameBoyChip::leave_stop() {
  stopped_ = false;
  if (video_dma_by_line_ && (io_[kStat] & 3) == 0 && video_dma_on_wake_) {
    video_dma_on_ = true;
  }
  dma_cycles_ = 4;
  run_dma();
  video_oam_blocked_ = video_vram_blocked_ = video_palettes_blocked_ = false;
}

// It stops everything, or changes the Color's speed, for which everything stops a while.
void GameBoyChip::stop() {
  constexpr std::int32_t kSwitchTime = 0x20008;
  flush_cycles();
  read(r_[kPC]);
  if ((io_[kButtons] & 0x30) != 0x30) {
    polled_ = true;
  }
  const bool button = (io_[kButtons] & 0x0F) != 0x0F;
  const bool change_speed = (io_[kSpeed] & 1) != 0 && !button;
  const bool leaves = change_speed || button;
  const bool requested = requests() != 0;
  if (!button) {
    if (!leaves) {
      run_dma();
    }
    enter_stop();
  }
  if (!requested) {
    cycle_read(r_[kPC]++);
  }
  if (change_speed) {
    flush_cycles();
    if (double_speed_) {
      if (lcdc(kPanelOn) && (speed_alignment_ & 7) != 0) {
        speed_freeze_ = 2; // half a period between the picture and the processor isn't kept
      }
      double_speed_ = false;
    } else {
      speed_countdown_ = 6;
      speed_freeze_ = 1;
    }
    if (!requested) {
      speed_halt_ = kSwitchTime;
      speed_freeze_ = 5;
    }
    io_[kSpeed] = 0;
  }
  if (leaves) {
    leave_stop();
    if (!requested) {
      run_dma();
      halted_ = just_halted_ = true;
      video_dma_on_wake_ = (io_[kStat] & 3) != 0;
    } else {
      speed_halt_ = 0;
    }
  }
}

// ---- operands ----
std::uint16_t GameBoyChip::fetch_word() {
  const std::uint8_t low = fetch();
  return static_cast<std::uint16_t>(low | fetch() << 8);
}
void GameBoyChip::push(std::uint16_t value) {
  cycle_write(--r_[kSP], low8(value >> 8U));
  cycle_write(--r_[kSP], low8(value));
}
std::uint16_t GameBoyChip::pop() {
  const std::uint8_t low = cycle_read(r_[kSP]++);
  return static_cast<std::uint16_t>(low | cycle_read(r_[kSP]++) << 8);
}

// B, C, D, E, H, L, the byte at HL and A.
std::uint8_t GameBoyChip::read_operand(unsigned index) {
  if (index == kInMemory) {
    return cycle_read(r_[kHL]);
  }
  if (index == 7) {
    return accumulator();
  }
  const std::uint16_t pair = r_[index / 2 + kBC];
  return low8((index & 1) != 0 ? pair : pair >> 8U);
}
void GameBoyChip::write_operand(unsigned index, std::uint8_t value) {
  if (index == kInMemory) {
    cycle_write(r_[kHL], value);
  } else if (index == 7) {
    set_accumulator(value);
  } else {
    std::uint16_t& pair = r_[index / 2 + kBC];
    pair = low16((index & 1) != 0 ? (pair & 0xFF00U) | value : (pair & 0xFFU) | static_cast<unsigned>(value) << 8);
  }
}

bool GameBoyChip::condition(std::uint8_t opcode) const {
  const unsigned flag = (opcode & 0x10) != 0 ? kCarry : kZero;
  return ((r_[kAF] & flag) != 0) == ((opcode & 0x08) != 0);
}

void GameBoyChip::set_flags(bool zero, bool subtract, bool half, bool carry) {
  r_[kAF] = low16((r_[kAF] & 0xFF00U) | (zero ? kZero : 0) | (subtract ? kSubtract : 0) | (half ? kHalf : 0) |
                  (carry ? kCarry : 0));
}

// ---- arithmetic ----
void GameBoyChip::operate(unsigned operation, std::uint8_t value) {
  const unsigned a = accumulator();
  const unsigned carry = (operation == 1 || operation == 3) && (r_[kAF] & kCarry) != 0 ? 1 : 0;
  switch (operation) {
  case 0: // ADD, ADC
  case 1: {
    const unsigned sum = a + value + carry;
    set_accumulator(low8(sum));
    set_flags(low8(sum) == 0, false, (a & 0xF) + (value & 0xF) + carry > 0xF, sum > 0xFF);
    break;
  }
  case 2: // SUB, SBC, CP
  case 3:
  case 7: {
    const unsigned rest = a - value - carry;
    if (operation != 7) {
      set_accumulator(low8(rest));
    }
    set_flags(low8(rest) == 0, true, (a & 0xF) < (value & 0xF) + carry, a < value + carry);
    break;
  }
  default: {
    const std::uint8_t result = low8(operation == 4 ? a & value : operation == 5 ? a ^ value : a | value);
    set_accumulator(result);
    set_flags(result == 0, false, operation == 4, false);
    break;
  }
  }
}

std::uint8_t GameBoyChip::rotate(unsigned operation, std::uint8_t value) {
  const unsigned carry = (r_[kAF] & kCarry) != 0 ? 1 : 0;
  const bool left = (operation & 1) == 0 && operation < 6;
  const bool out = operation != 6 && (value & (left ? 0x80 : 0x01)) != 0;
  unsigned result = 0;
  switch (operation) {
  case 0:
    result = value << 1U | value >> 7U;
    break; // RLC
  case 1:
    result = value >> 1U | value << 7U;
    break; // RRC
  case 2:
    result = value << 1U | carry;
    break; // RL
  case 3:
    result = value >> 1U | carry << 7U;
    break; // RR
  case 4:
    result = static_cast<unsigned>(value) << 1;
    break; // SLA
  case 5:
    result = value >> 1U | (value & 0x80U);
    break; // SRA
  case 6:
    result = value >> 4U | value << 4U;
    break; // SWAP
  default:
    result = value >> 1U;
    break; // SRL
  }
  set_flags(low8(result) == 0, false, false, out);
  return low8(result);
}

void GameBoyChip::decimal_adjust() {
  const unsigned flags = r_[kAF];
  unsigned value = accumulator();
  bool carry = (flags & kCarry) != 0;
  if ((flags & kSubtract) != 0) {
    value -= ((flags & kHalf) != 0 ? 0x06U : 0U) + (carry ? 0x60U : 0U);
  } else {
    const bool over = value > 0x99;
    if ((flags & kHalf) != 0 || (value & 0x0F) > 9) {
      value += 0x06;
    }
    if (carry || over) {
      value += 0x60;
      carry = true;
    }
  }
  set_accumulator(low8(value));
  set_flags(low8(value) == 0, (flags & kSubtract) != 0, false, carry);
}

// SP and a signed byte.
std::uint16_t GameBoyChip::stack_offset() {
  const std::uint8_t offset = fetch();
  cycle_idle();
  const unsigned sp = r_[kSP];
  set_flags(false, false, (sp & 0xF) + (offset & 0xF) > 0xF, (sp & 0xFF) + offset > 0xFF);
  return static_cast<std::uint16_t>(static_cast<int>(sp) + static_cast<std::int8_t>(offset));
}

// ---- instructions ----
void GameBoyChip::execute(std::uint8_t opcode) {
  if (opcode < 0x40) {
    execute_low(opcode);
  } else if (opcode == 0x76) {
    halt();
  } else if (opcode < 0x80) {
    write_operand((opcode >> 3) & 7U, read_operand(opcode & 7U));
  } else if (opcode < 0xC0) {
    operate((opcode >> 3) & 7U, read_operand(opcode & 7U));
  } else {
    execute_high(opcode);
  }
}

void GameBoyChip::execute_low(std::uint8_t opcode) {
  const unsigned pair = (opcode >> 4U) + kBC;
  const unsigned operand = (opcode >> 3) & 7U;
  switch (opcode & 0x0F) {
  case 0x00:
  case 0x08:
    if (opcode == 0x00) {
      break;
    }
    if (opcode == 0x08) {
      const std::uint16_t address = fetch_word();
      cycle_write(address, low8(r_[kSP]));
      cycle_write(low16(address + 1U), low8(r_[kSP] >> 8U));
    } else if (opcode == 0x10) {
      stop();
    } else {
      const auto offset = static_cast<std::int8_t>(fetch());
      if (opcode == 0x18) {
        cycle_on_bus(r_[kPC]);
        r_[kPC] = static_cast<std::uint16_t>(r_[kPC] + offset);
      } else if (condition(opcode)) {
        r_[kPC] = static_cast<std::uint16_t>(r_[kPC] + offset);
        cycle_on_bus(r_[kPC]);
      }
    }
    break;
  case 0x01:
    r_[pair] = fetch_word();
    break;
  case 0x02:
  case 0x0A: {
    const std::uint16_t address = opcode < 0x20 ? r_[pair] : r_[kHL];
    if (opcode >= 0x20) {
      r_[kHL] = low16(opcode < 0x30 ? address + 1U : address - 1U);
    }
    if ((opcode & 0x08) == 0) {
      cycle_write(address, accumulator());
    } else {
      set_accumulator(cycle_read(address));
    }
    break;
  }
  case 0x03:
    cycle_on_bus(r_[pair]);
    ++r_[pair];
    break;
  case 0x0B:
    cycle_on_bus(r_[pair]);
    --r_[pair];
    break;
  case 0x09: {
    cycle_idle();
    const unsigned sum = static_cast<unsigned>(r_[kHL]) + r_[pair];
    const bool half = (r_[kHL] & 0xFFFU) + (r_[pair] & 0xFFFU) > 0xFFF;
    r_[kHL] = low16(sum);
    set_flags((r_[kAF] & kZero) != 0, false, half, sum > 0xFFFF);
    break;
  }
  case 0x04:
  case 0x0C: {
    const std::uint8_t value = low8(read_operand(operand) + 1U);
    write_operand(operand, value);
    set_flags(value == 0, false, (value & 0xF) == 0, (r_[kAF] & kCarry) != 0);
    break;
  }
  case 0x05:
  case 0x0D: {
    const std::uint8_t value = low8(read_operand(operand) - 1U);
    write_operand(operand, value);
    set_flags(value == 0, true, (value & 0xF) == 0xF, (r_[kAF] & kCarry) != 0);
    break;
  }
  case 0x06:
  case 0x0E:
    write_operand(operand, fetch());
    break;
  default: // 7 and F
    if (opcode < 0x20) {
      set_accumulator(rotate(operand, accumulator()));
      r_[kAF] = low16(r_[kAF] & ~kZero);
    } else if (opcode == 0x27) {
      decimal_adjust();
    } else if (opcode == 0x2F) {
      r_[kAF] = low16((r_[kAF] ^ 0xFF00U) | kHalf | kSubtract);
    } else { // SCF, CCF
      set_flags((r_[kAF] & kZero) != 0, false, false, opcode == 0x37 || (r_[kAF] & kCarry) == 0);
    }
    break;
  }
}

void GameBoyChip::execute_high(std::uint8_t opcode) {
  const unsigned pair = opcode == 0xF1 || opcode == 0xF5 ? unsigned{kAF} : ((opcode >> 4U) & 3) + kBC;
  switch (opcode) {
  case 0xC0:
  case 0xC8:
  case 0xD0:
  case 0xD8:
    cycle_idle();
    if (condition(opcode)) {
      r_[kPC] = pop();
      cycle_idle();
    }
    break;
  case 0xC9:
  case 0xD9:
    r_[kPC] = pop();
    cycle_idle();
    if (opcode == 0xD9) {
      interrupts_ = true;
    }
    break;
  case 0xC1:
  case 0xD1:
  case 0xE1:
  case 0xF1:
    r_[pair] = pop();
    r_[kAF] &= 0xFFF0;
    break;
  case 0xC5:
  case 0xD5:
  case 0xE5:
  case 0xF5:
    cycle_on_bus(r_[kSP]);
    push(r_[pair]);
    break;
  case 0xC2:
  case 0xCA:
  case 0xD2:
  case 0xDA:
  case 0xC3: {
    const std::uint16_t address = fetch_word();
    if (opcode == 0xC3 || condition(opcode)) {
      cycle_idle();
      r_[kPC] = address;
    }
    break;
  }
  case 0xC4:
  case 0xCC:
  case 0xD4:
  case 0xDC:
  case 0xCD: {
    const std::uint16_t address = fetch_word();
    if (opcode == 0xCD || condition(opcode)) {
      cycle_on_bus(r_[kSP]);
      push(r_[kPC]);
      r_[kPC] = address;
    }
    break;
  }
  case 0xCB:
    execute_prefixed();
    break;
  case 0xE0:
    cycle_write(static_cast<std::uint16_t>(0xFF00 | fetch()), accumulator());
    break;
  case 0xF0:
    set_accumulator(cycle_read(static_cast<std::uint16_t>(0xFF00 | fetch())));
    break;
  case 0xE2:
    cycle_write(low16(0xFF00U | low8(r_[kBC])), accumulator());
    break;
  case 0xF2:
    set_accumulator(cycle_read(low16(0xFF00U | low8(r_[kBC]))));
    break;
  case 0xEA:
    cycle_write(fetch_word(), accumulator());
    break;
  case 0xFA:
    set_accumulator(cycle_read(fetch_word()));
    break;
  case 0xE8:
    r_[kSP] = stack_offset();
    cycle_idle();
    break;
  case 0xF8:
    r_[kHL] = stack_offset();
    break;
  case 0xE9:
    r_[kPC] = r_[kHL];
    break;
  case 0xF9:
    r_[kSP] = r_[kHL];
    cycle_on_bus(r_[kHL]);
    break;
  case 0xF3:
    interrupts_ = false;
    break;
  case 0xFB:
    if (!interrupts_) {
      toggle_interrupts_ = true;
    }
    break;
  case 0xD3:
  case 0xDB:
  case 0xDD:
  case 0xE3:
  case 0xE4:
  case 0xEB:
  case 0xEC:
  case 0xED:
  case 0xF4:
  case 0xFC:
  case 0xFD: // it hangs until the power goes off
    interrupt_enable_ = 0;
    halted_ = true;
    break;
  default:
    if ((opcode & 7) == 7) { // RST
      cycle_on_bus(r_[kSP]);
      push(r_[kPC]);
      r_[kPC] = opcode & 0x38;
    } else {
      operate((opcode >> 3) & 7U, fetch());
    }
    break;
  }
}

void GameBoyChip::execute_prefixed() {
  const std::uint8_t opcode = fetch();
  const unsigned operand = opcode & 7U;
  const unsigned bit = 1U << ((opcode >> 3) & 7U);
  const std::uint8_t value = read_operand(operand);
  switch (opcode >> 6U) {
  case 0:
    write_operand(operand, rotate((opcode >> 3) & 7U, value));
    break;
  case 1:
    set_flags((value & bit) == 0, false, true, (r_[kAF] & kCarry) != 0);
    break;
  case 2:
    write_operand(operand, low8(value & ~bit));
    break;
  default:
    write_operand(operand, low8(value | bit));
    break;
  }
}

} // namespace vitrine::devices
