// SPDX-License-Identifier: GPL-3.0-or-later AND BSD-3-Clause
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0 src/devices/cpu/dspp/dspp.{h,cpp} (the instructions, the registers' places, the
// queues), copyright-holders Philip Bennett

#include "devices/sound/dspp/dspp.h"

namespace vitrine::devices {

namespace {

constexpr std::uint32_t kMask = 0xFFFFF; // the accumulator's 20 bits
constexpr std::uint32_t kSign = 0x80000;
constexpr std::array<int, 8> kShifts{0, 1, 2, 3, 4, 5, 8, 16};

constexpr std::int32_t extend(std::uint32_t value) {
  return static_cast<std::int32_t>((value & kMask) ^ kSign) - static_cast<std::int32_t>(kSign);
}

} // namespace

void Dspp::reset() {
  pc_ = 0;
  stack_depth_ = 0;
  register_map_ = 0;
  register_base_ = 0;
  map_registers();
  write_back_ = -1;
  asleep_ = false;
  audio_locked_ = false;
  sync_ = false;
  frame_counter_ = kDefaultFrame;
  semaphore_status_ = 0;
  semaphore_data_ = 0;
  interrupt_ = false;
  made_first_ = 0;
  made_count_ = 0;
}

void Dspp::write_control(std::uint32_t value) {
  if ((value & 4) != 0)
    reset();
  running_ = (value & 1) != 0;
}

void Dspp::restart_frame(bool default_length) {
  if (default_length)
    frame_counter_ = kDefaultFrame;
  new_frame();
}

void Dspp::new_frame() {
  // A frame that the converter or the processor began has its full length. One that ran out carries the rest over.
  frame_counter_ = sync_ || frame_counter_ > 0 ? kDefaultFrame : frame_counter_ + kDefaultFrame;
  sync_ = false;
  pc_ = 0;
  asleep_ = false;

  const std::pair pair{static_cast<std::int16_t>(output_[0xFE]), static_cast<std::int16_t>(output_[0xFF])};
  if (made_count_ == made_.size()) {
    made_first_ = (made_first_ + 1) & 3;
    --made_count_;
  }
  made_[(made_first_ + made_count_++) & 3U] = pair;
}

std::pair<std::int16_t, std::int16_t> Dspp::take_output() {
  if (made_count_ > 0) {
    last_ = made_[made_first_];
    made_first_ = (made_first_ + 1) & 3;
    --made_count_;
  }
  return last_;
}

std::uint16_t Dspp::noise() {
  // The chip's own generator isn't known: a 17-bit shift register, sixteen steps a word.
  for (int i = 0; i < 16; ++i)
    noise_ = noise_ >> 1 | ((noise_ ^ noise_ >> 3) & 1U) << 16;
  return static_cast<std::uint16_t>(noise_);
}

// --- The queues
// -------------------------------------------------------------------------------------------------------

void Dspp::write_dma(int channel, int which, std::uint32_t value) {
  if (channel >= kChannels)
    return;
  Queue& q = queue(channel);
  switch (which & 3) {
  case 0:
    q.address = value;
    break;
  case 1:
    q.count = (value + 4) >> 1;
    break;
  case 2:
    q.next_address = value;
    q.next_valid = true;
    break;
  default:
    q.next_count = (value + 4) >> 1;
    q.next_valid = true;
    break;
  }
  queues_idle_ = false;
}

std::uint32_t Dspp::read_dma(int channel, int which) const {
  if (channel >= kChannels)
    return 0;
  const Queue& q = queue(channel);
  switch (which & 3) {
  case 0:
    return q.address;
  case 1:
    return (q.count << 1) - 4;
  case 2:
    return q.next_address;
  default:
    return (q.next_count << 1) - 4;
  }
}

void Dspp::next_block(int channel) {
  Queue& q = queue(channel);
  if (!q.next_valid) {
    enabled_ &= ~(1U << channel);
    return;
  }
  // The next block stays: a loop goes on without the processor.
  q.address = q.next_address;
  q.count = q.next_count;
  rollovers_ |= 1U << channel;
}

void Dspp::clear_queues(std::uint32_t mask) {
  for (int channel = 0; channel < kChannels; ++channel) {
    if ((mask >> channel & 1U) == 0)
      continue;
    Queue& q = queue(channel);
    q.first = 0;
    q.depth = 0;
    q.last = 0;
  }
  queues_idle_ = false;
}

// --- Its memory
// -------------------------------------------------------------------------------------------------------

std::uint16_t Dspp::read(unsigned address) {
  address &= 0x3FF;
  if (address >= 0x300)
    return output_[address & 0xFF];
  if (address >= 0x100)
    return memory_[address & 0xFF];
  if (address >= 0x70 && address < 0x70 + kInputs) {
    const Queue& q = queue(static_cast<int>(address - 0x70));
    return q.depth > 0 ? q.samples[q.first] : q.last;
  }
  if (address >= 0xD0 && address < 0xD0 + kInputs)
    return queue(static_cast<int>(address - 0xD0)).depth;
  if (address >= 0xE0 && address < 0xE4)
    return queue(static_cast<int>(address - 0xE0) + kFirstOutput).depth;
  if (address >= 0xF0 && address < 0xF0 + kInputs) {
    queues_idle_ = false;
    return queue(static_cast<int>(address - 0xF0)).pop();
  }
  switch (address) {
  case 0xEA:
    return noise();
  case 0xEC:
    return semaphore_status_;
  case 0xED:
    return semaphore_data_;
  case 0xEE:
    return pc_;
  case 0xEF:
    return clock_;
  default:
    return input_[address];
  }
}

void Dspp::write(unsigned address, std::uint16_t value) {
  address &= 0x3FF;
  if (address < 0x100) {
    if (address >= 0x70 && address < 0x70 + kInputs)
      queue(static_cast<int>(address - 0x70)).last = value;
    input_[address] = value;
    return;
  }
  if (address < 0x300) {
    memory_[address & 0xFF] = value;
    return;
  }
  output_[address & 0xFF] = value;
  switch (address) {
  case 0x3EB:
    audio_locked_ = (value & 0x8000) != 0;
    break;
  case 0x3EC:
    semaphore_status_ |= 1;
    break;
  case 0x3ED:
    semaphore_status_ = 4;
    semaphore_data_ = value;
    break;
  case 0x3EE:
    interrupt_ = true;
    break;
  case 0x3EF:
    clock_ = value;
    break;
  case 0x3F0:
  case 0x3F1:
  case 0x3F2:
  case 0x3F3:
    queue(static_cast<int>(address - 0x3F0) + kFirstOutput).push(value);
    queues_idle_ = false;
    break;
  default:
    break;
  }
}

// A register's address: bit 9 is bit 3 of its number, bit 8 is made of bits 2 and 3 as the map says, bits 0 to 2 are
// the number's own, and the base is exclusive-ored over bits 2 to 7.
void Dspp::map_registers() {
  for (unsigned group = 0; group < 4; ++group) {
    const bool x = (group & 1) != 0;
    const bool y = (group & 2) != 0;
    bool high = x;
    switch (register_map_) {
    case 4:
      high = y;
      break;
    case 5:
      high = !y;
      break;
    case 6:
      high = x && y;
      break;
    case 7:
      high = x || y;
      break;
    default:
      break;
    }
    bases_[group] =
        static_cast<std::uint16_t>(((y ? 0x200U : 0U) | (high ? 0x100U : 0U) | (x ? 4U : 0U)) ^ register_base_);
  }
}

// --- Instructions
// -----------------------------------------------------------------------------------------------------

int Dspp::fetch_operands(int count) {
  operands_.fill({});
  operand_ = 0;
  int words = 0;
  std::size_t have = 0;
  while (have < static_cast<std::size_t>(count)) {
    const std::uint16_t word = program_[pc_];
    pc_ = (pc_ + 1) & 0x3FF;
    ++words;
    if ((word & 0xC000) == 0xC000) {
      // A number, at the top end of the word or with its sign.
      operands_[have++].value =
          (word & 0x2000) != 0 ? (word & 0x1FFF) << 3 : (((word & 0x1FFF) ^ 0x1000) - 0x1000) & 0xFFFF;
      continue;
    }
    if ((word & 0xE000) == 0x8000) {
      unsigned address = word & 0x3FFU;
      if ((word & 0x0400) != 0)
        address = read(address) & 0x3FFU;
      if ((word & 0x0800) != 0)
        write_back_ = static_cast<std::int32_t>(address);
      operands_[have++].address = static_cast<std::int32_t>(address);
      continue;
    }
    // One to three registers.
    const int registers = (word & 0x8000) == 0 ? 3 : (word & 0x0400) != 0 ? 2 : 1;
    for (int i = 0; i < registers; ++i) {
      const unsigned field = static_cast<unsigned>(word) >> ((registers - 1 - i) * 5) & 0x1F;
      unsigned address = register_address(field & 0xF);
      if ((field & 0x10) != 0)
        address = read(address) & 0x3FFU;
      const bool back = registers == 2   ? (word & (i == 0 ? 0x1000 : 0x0800)) != 0
                        : registers == 1 ? (word & 0x0800) != 0
                                         : false;
      if (back)
        write_back_ = static_cast<std::int32_t>(address);
      operands_[have++].address = static_cast<std::int32_t>(address);
    }
  }
  return words;
}

std::uint16_t Dspp::next_operand() {
  const Operand& operand = operands_[static_cast<std::size_t>(operand_++ & 7)];
  if (operand.value >= 0)
    return static_cast<std::uint16_t>(operand.value);
  return operand.address >= 0 ? read(static_cast<unsigned>(operand.address)) : 0;
}

int Dspp::step() {
  const std::uint16_t op = program_[pc_];
  pc_ = (pc_ + 1) & 0x3FF;
  return (op & 0x8000) != 0 ? control(op) : arithmetic(op);
}

int Dspp::control(std::uint16_t op) {
  const std::uint16_t target = op & 0x3FF;
  switch (op >> 13 & 3) {
  case 0:
    break;
  case 1:
  case 2: {
    // Two flags, each looked at if its bit is set.
    const bool first = (op & 0x1000) != 0 ? carry_ : negative_;
    const bool second = (op & 0x1000) != 0 ? zero_ : overflow_;
    const bool all = (first || (op & 0x0800) == 0) && (second || (op & 0x0400) == 0);
    if (all == ((op >> 13 & 3) == 1))
      pc_ = target;
    return 0;
  }
  default: {
    const bool less = negative_ != overflow_;
    bool taken = false;
    switch (op >> 10 & 7) {
    case 0:
      taken = less;
      break;
    case 1:
      taken = less || zero_;
      break;
    case 2:
      taken = !less;
      break;
    case 3:
      taken = !less && !zero_;
      break;
    case 4:
      taken = carry_ && !zero_;
      break;
    case 5:
      taken = !carry_ || zero_;
      break;
    case 6:
      taken = exact_;
      break;
    default:
      taken = !exact_;
      break;
    }
    if (taken)
      pc_ = target;
    return 0;
  }
  }

  switch (op >> 10 & 7) {
  case 0:
    switch (op >> 7 & 7) {
    case 1:
      pc_ = static_cast<std::uint32_t>(accumulator_) >> 4 & 0x3FF;
      break;
    case 2:
      register_base_ = static_cast<std::uint8_t>((op & 0x3F) << 2);
      map_registers();
      break;
    case 3:
      register_map_ = op & 7;
      map_registers();
      break;
    case 4:
      if (stack_depth_ > 0)
        pc_ = stack_[--stack_depth_];
      break;
    case 7:
      pc_ = (pc_ - 1) & 0x3FF;
      asleep_ = true;
      break;
    default:
      break;
    }
    return 0;
  case 1:
    pc_ = target;
    return 0;
  case 2:
    if (stack_depth_ < stack_.size())
      stack_[stack_depth_++] = pc_;
    pc_ = target;
    return 0;
  case 4: {
    unsigned address = register_address(op & 0xF);
    if ((op & 0x10) != 0)
      address = read(address);
    const int words = fetch_operands(1);
    write(address, next_operand());
    return words;
  }
  case 6: {
    const int words = fetch_operands(1);
    write(target, next_operand());
    return words;
  }
  case 7: {
    const int words = fetch_operands(1);
    const unsigned address = read(target);
    write(address, next_operand());
    return words;
  }
  default:
    return 0; // 3 and 5 do nothing here
  }
}

int Dspp::arithmetic(std::uint16_t op) {
  int count = op >> 13 & 3;
  const int mux_a = op >> 10 & 3;
  const int mux_b = op >> 8 & 3;
  const int alu = op >> 4 & 0xF;
  int shift_code = op & 0xF;

  const auto takes_operand = [](int mux) { return mux == 1 || mux == 2; };
  if (count == 0 && (takes_operand(mux_a) || takes_operand(mux_b)))
    count = 4;
  if (shift_code == 8)
    ++count;
  const int words = fetch_operands(count);

  std::int32_t product = 0;
  if (mux_a == 3 || mux_b == 3) {
    const std::int32_t left = static_cast<std::int16_t>(next_operand());
    const std::int32_t right =
        (op & 0x1000) != 0 ? static_cast<std::int16_t>(next_operand()) : static_cast<std::int16_t>(accumulator_ >> 4);
    product = (left * right) >> 11;
  }
  const auto select = [&](int mux) -> std::uint32_t {
    if (mux == 0)
      return static_cast<std::uint32_t>(accumulator_) & kMask;
    if (mux == 3)
      return static_cast<std::uint32_t>(product) & kMask;
    return static_cast<std::uint32_t>(next_operand()) << 4;
  };
  const std::uint32_t a = select(mux_a);
  const std::uint32_t b = select(mux_b);

  std::uint32_t result = 0;
  const std::uint32_t carry = carry_ ? 0x10 : 0;
  overflow_ = false;
  carry_ = false;
  switch (alu) {
  case 0:
  case 8:
    result = a;
    break;
  case 1:
    result = 0U - b;
    break;
  case 2:
    result = a + b;
    overflow_ = (~(a ^ b) & (a ^ result) & kSign) != 0;
    carry_ = (result & 0x100000) != 0;
    break;
  case 3:
    result = a + carry;
    carry_ = (result & 0x100000) != 0;
    break;
  case 4:
    result = a - b;
    overflow_ = ((a ^ b) & (a ^ result) & kSign) != 0;
    carry_ = (result & 0x100000) != 0;
    break;
  case 5:
    result = a - carry;
    carry_ = (result & 0x100000) != 0;
    break;
  case 6:
    result = a + 1;
    overflow_ = (~a & result & kSign) != 0;
    break;
  case 7:
    result = a - 1;
    overflow_ = (a & ~result & kSign) != 0;
    break;
  case 9:
    result = ~a;
    break;
  case 10:
    result = a & b;
    break;
  case 11:
    result = ~(a & b);
    break;
  case 12:
    result = a | b;
    break;
  case 13:
    result = ~(a | b);
    break;
  case 14:
    result = a ^ b;
    break;
  default:
    result = ~(a ^ b);
    break;
  }
  negative_ = (result & kSign) != 0;
  zero_ = (result & 0xFFFF0) == 0;
  exact_ = (result & 0xF) == 0;

  if (shift_code == 8)
    shift_code = next_operand() & 0xF;
  if ((shift_code & 8) != 0) {
    const int shift = kShifts[static_cast<std::size_t>(-shift_code & 7)];
    accumulator_ = alu < 8 ? extend(result) >> shift : static_cast<std::int32_t>((result & kMask) >> shift);
  } else if (shift_code == 7) {
    // Clips instead of shifting.
    accumulator_ = overflow_ ? (negative_ ? 0x7FFFF : -0x80000) : extend(result);
  } else {
    accumulator_ = extend(result << kShifts[static_cast<std::size_t>(shift_code)]);
  }

  // The result goes to the operand that is marked for it, or to one that is left over.
  const auto word = static_cast<std::uint16_t>(accumulator_ >> 4);
  if (write_back_ >= 0) {
    write(static_cast<unsigned>(write_back_), word);
    write_back_ = -1;
  } else if (operand_ < count) {
    const Operand& operand = operands_[static_cast<std::size_t>(operand_)];
    if (operand.address >= 0)
      write(static_cast<unsigned>(operand.address), word);
  }
  return words;
}

void Dspp::sync_state(emu::StateArchive& archive) {
  archive.section("dspp", 1, [&] {
    archive.sync_array("program", std::span(program_));
    archive.sync_array("input", std::span(input_));
    archive.sync_array("memory", std::span(memory_));
    archive.sync_array("output", std::span(output_));
    for (Queue& q : queues_) {
      archive.sync("address", q.address);
      archive.sync("count", q.count);
      archive.sync("next_address", q.next_address);
      archive.sync("next_count", q.next_count);
      archive.sync("next_valid", q.next_valid);
      archive.sync_array("samples", std::span(q.samples));
      archive.sync("first", q.first);
      archive.sync("depth", q.depth);
      archive.sync("last", q.last);
    }
    archive.sync("pc", pc_);
    archive.sync_array("stack", std::span(stack_));
    archive.sync("stack_depth", stack_depth_);
    archive.sync("accumulator", accumulator_);
    archive.sync("carry", carry_);
    archive.sync("zero", zero_);
    archive.sync("negative", negative_);
    archive.sync("overflow", overflow_);
    archive.sync("exact", exact_);
    archive.sync("register_map", register_map_);
    archive.sync("register_base", register_base_);
    archive.sync("write_back", write_back_);
    archive.sync("running", running_);
    archive.sync("asleep", asleep_);
    archive.sync("audio_locked", audio_locked_);
    archive.sync("sync", sync_);
    archive.sync("frame_counter", frame_counter_);
    archive.sync("clock", clock_);
    archive.sync("noise", noise_);
    archive.sync("semaphore_status", semaphore_status_);
    archive.sync("semaphore_data", semaphore_data_);
    archive.sync("enabled", enabled_);
    archive.sync("rollovers", rollovers_);
    archive.sync("interrupt", interrupt_);
    for (auto& [left, right] : made_) {
      archive.sync("left", left);
      archive.sync("right", right);
    }
    archive.sync("made_first", made_first_);
    archive.sync("made_count", made_count_);
    archive.sync("last_first", last_.first);
    archive.sync("last_second", last_.second);
    if (archive.is_reading()) {
      // Never outside of the arrays, whatever the file says.
      pc_ &= 0x3FF;
      stack_depth_ = stack_depth_ > stack_.size() ? 0 : stack_depth_;
      made_first_ &= 3;
      made_count_ = made_count_ > made_.size() ? 0 : made_count_;
      for (Queue& q : queues_) {
        q.first &= kDepth - 1;
        q.depth = q.depth > kDepth ? 0 : q.depth;
      }
      map_registers();
      queues_idle_ = false;
    }
  });
}

} // namespace vitrine::devices
