// SPDX-License-Identifier: GPL-2.0-or-later
// copyright-holders:Dirk Best, Carl
// Derived from: MAME @ db241df3f0 src/devices/cpu/i8089/i8089.cpp, i8089_channel.cpp and i8089_ops.cpp
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>

namespace vitrine::devices {

// The Intel 8089 I/O processor: two channels, each running its own small program (a "task block") that ends in a
// DMA transfer or a halt. The main processor writes a command into the channel's control block in memory and pulses
// channel attention. See the README for what is modelled and where the timings come from.
//
// `Bus` gives:
//   std::uint16_t iop_read(bool io, std::uint32_t address, bool word);
//   void iop_write(bool io, std::uint32_t address, std::uint16_t value, bool word);
//   void iop_interrupt(int channel, bool high);
// A word is only asked for at an even address.
//
// The machine calls step() while runnable() is true and the bus is the 8089's; the result is the clocks it took.
template <class Bus>
class I8089 {
public:
  explicit I8089(Bus& bus) : bus_(bus) {}

  void reset();

  // Channel attention, with SEL as the channel (0 or 1). The first after a reset reads the system configuration.
  void attention(int channel);
  void set_request(int channel, bool high) { channels_[index_of(channel)].request = high; }
  void set_terminate(int channel, bool high) { channels_[index_of(channel)].terminate = high; }

  // Whether either channel has something to do now: a transfer that waits for its request has not.
  [[nodiscard]] bool runnable() const { return priority_of(channels_[0]) < kIdle || priority_of(channels_[1]) < kIdle; }
  int step();

  // For tests and tools.
  [[nodiscard]] bool running(int channel) const { return (channels_[index_of(channel)].status & kTaskBlock) != 0; }
  [[nodiscard]] bool transferring(int channel) const { return (channels_[index_of(channel)].status & kTransfer) != 0; }
  [[nodiscard]] std::uint32_t task_pointer(int channel) const { return channels_[index_of(channel)].registers[kTP]; }
  [[nodiscard]] std::uint32_t byte_count(int channel) const { return channels_[index_of(channel)].registers[kBC]; }

  void sync_state(emu::StateArchive& archive);

private:
  // As the instructions number them, then the two that they don't name.
  enum Register : std::size_t { kGA, kGB, kGC, kBC, kTP, kIX, kCC, kMC, kCP, kPP, kRegisters };

  // The program status word.
  static constexpr std::uint8_t kDestinationWord = 0x01;
  static constexpr std::uint8_t kSourceWord = 0x02;
  static constexpr std::uint8_t kTaskBlock = 0x04;
  static constexpr std::uint8_t kInterruptEnable = 0x08;
  static constexpr std::uint8_t kInterruptService = 0x10;
  static constexpr std::uint8_t kBusLoadLimit = 0x20;
  static constexpr std::uint8_t kTransfer = 0x40;
  static constexpr std::uint8_t kPriority = 0x80;

  // Intel's order: a transfer and a chained program first, then an attention, then other programs.
  static constexpr int kFirst = 0;
  static constexpr int kAttention = 1;
  static constexpr int kProgram = 2;
  static constexpr int kIdle = 3;

  static constexpr std::uint32_t kAddressMask = 0xFFFFF;
  static constexpr int kBusCycle = 4;       // clocks
  static constexpr int kInternalClocks = 3; // the shortest instruction's own time, beyond its bus cycles

  struct Channel {
    std::array<std::uint32_t, kRegisters> registers{};
    std::array<bool, kRegisters> io{}; // the tag: the pointer is into the I/O space
    std::uint8_t status = 0;
    bool attention = false;
    bool transfer_next = false; // XFER: the transfer starts after the next instruction
    bool request = false;       // DRQ
    bool terminate = false;     // EXT
    std::uint16_t value = 0;    // the DMA's assembly register
    int held = 0;               // bytes in it from the source
    int store = 0;              // bytes in it still to be stored
    int stored = 0;
  };

  [[nodiscard]] static std::size_t index_of(int channel) { return static_cast<std::size_t>(channel & 1); }
  [[nodiscard]] static bool chained(const Channel& channel) { return (channel.registers[kCC] & 0x0100U) != 0; }
  [[nodiscard]] static int sync_mode(const Channel& channel) {
    return static_cast<int>((channel.registers[kCC] >> 11) & 3U);
  }
  [[nodiscard]] static int priority_of(const Channel& channel);

  void initialise();
  void command(Channel& channel);
  void interrupt_control(Channel& channel, std::uint8_t command);
  void halt(Channel& channel);
  void execute(Channel& channel);
  void control(Channel& channel, int operation);
  void execute_register(Channel& channel, int operation, std::size_t reg, int displacement_bytes, bool word);
  void execute_memory(Channel& channel, int operation, std::size_t reg, int displacement_bytes, std::size_t base,
                      std::uint32_t address, bool word);
  void transfer(Channel& channel);
  void store_transfer(Channel& channel);
  void check_termination(Channel& channel);
  void end_transfer(Channel& channel, std::uint32_t offset);

  std::uint8_t read_byte(bool io, std::uint32_t address);
  std::uint16_t read_word(bool io, std::uint32_t address);
  void write_byte(bool io, std::uint32_t address, std::uint32_t value);
  void write_word(bool io, std::uint32_t address, std::uint32_t value);
  std::uint32_t read_operand(Channel& channel, std::size_t base, std::uint32_t address, bool word);
  void write_operand(Channel& channel, std::size_t base, std::uint32_t address, std::uint32_t value, bool word);

  std::uint8_t fetch_byte(Channel& channel);
  std::uint16_t fetch_word(Channel& channel);
  std::uint32_t fetch_immediate(Channel& channel, bool word);
  std::uint32_t fetch_displacement(Channel& channel, int bytes);
  std::uint32_t operand_address(Channel& channel, int mode, std::size_t base, bool word);

  static void set(Channel& channel, std::size_t reg, std::uint32_t value);
  static void set_tagged(Channel& channel, std::size_t reg, std::uint32_t value, bool io);
  static void jump(Channel& channel, std::uint32_t displacement) {
    set(channel, kTP, channel.registers[kTP] + displacement);
  }
  static void advance(Channel& channel, std::size_t reg, std::uint32_t bytes) {
    channel.registers[reg] = (channel.registers[reg] + bytes) & kAddressMask;
  }
  [[nodiscard]] static std::uint32_t sign_extend(std::uint32_t value, bool word) {
    return word ? static_cast<std::uint32_t>(static_cast<std::int32_t>(static_cast<std::int16_t>(value)))
                : static_cast<std::uint32_t>(static_cast<std::int32_t>(static_cast<std::int8_t>(value)));
  }
  void load_pointer(Channel& channel, std::size_t reg, bool io, std::uint32_t address);
  void restore_pointer(Channel& channel, std::size_t reg, bool io, std::uint32_t address);
  void save_pointer(Channel& channel, std::size_t reg, bool io, std::uint32_t address);

  Bus& bus_;
  std::array<Channel, 2> channels_{};
  bool initialised_ = false;
  bool configure_ = false; // the first attention, not yet acted on
  bool system_word_ = true;
  bool remote_word_ = true;
  std::size_t last_ = 0;
  int clocks_ = 0;
};

template <class Bus>
void I8089<Bus>::reset() {
  for (std::size_t index = 0; index < channels_.size(); ++index) {
    const bool request = channels_[index].request;
    const bool terminate = channels_[index].terminate;
    channels_[index] = Channel{};
    channels_[index].request = request;
    channels_[index].terminate = terminate;
    bus_.iop_interrupt(static_cast<int>(index), false);
  }
  initialised_ = false;
  configure_ = false;
  last_ = 0;
}

template <class Bus>
void I8089<Bus>::attention(int channel) {
  if (!initialised_) {
    // It reads the configuration on its own; the attention of this pulse is spent on that.
    configure_ = true;
    initialised_ = true;
    channels_[0].attention = true;
    return;
  }
  channels_[index_of(channel)].attention = true;
}

template <class Bus>
int I8089<Bus>::priority_of(const Channel& channel) {
  if ((channel.status & kTransfer) != 0) {
    const bool ends = channel.terminate && ((channel.registers[kCC] >> 5) & 3U) != 0;
    const bool waits = channel.store > 0 ? sync_mode(channel) == 2 : sync_mode(channel) == 1;
    if (!waits || channel.request || ends) {
      return kFirst;
    }
    return channel.attention ? kAttention : kIdle;
  }
  if (channel.attention) {
    return kAttention;
  }
  if ((channel.status & kTaskBlock) != 0) {
    return chained(channel) ? kFirst : kProgram;
  }
  return kIdle;
}

template <class Bus>
int I8089<Bus>::step() {
  clocks_ = 0;
  if (configure_) {
    configure_ = false;
    channels_[0].attention = false;
    initialise();
    return clocks_;
  }
  const int first = priority_of(channels_[0]);
  const int second = priority_of(channels_[1]);
  if (first == kIdle && second == kIdle) {
    return 0;
  }
  std::size_t next = 0;
  if (first != second) {
    next = first < second ? 0 : 1;
  } else if (((channels_[0].status ^ channels_[1].status) & kPriority) != 0) {
    next = (channels_[0].status & kPriority) != 0 ? 0 : 1;
  } else {
    next = last_ ^ 1U;
  }
  last_ = next;

  Channel& channel = channels_[next];
  switch (next == 0 ? first : second) {
  case kAttention:
    channel.attention = false;
    command(channel);
    break;
  case kFirst:
    if ((channel.status & kTransfer) != 0) {
      transfer(channel);
    } else {
      execute(channel);
    }
    break;
  default: execute(channel); break;
  }
  return clocks_;
}

// What the chip's own ROM does on the first attention.
template <class Bus>
void I8089<Bus>::initialise() {
  system_word_ = (read_byte(false, 0xFFFF6) & 1U) != 0;
  const std::uint32_t offset = read_word(false, 0xFFFF8);
  const std::uint32_t segment = read_word(false, 0xFFFFA);
  const std::uint32_t configuration = ((segment << 4) + offset) & kAddressMask;
  remote_word_ = (read_byte(false, configuration) & 1U) != 0;
  const std::uint32_t control_offset = read_word(false, configuration + 2);
  const std::uint32_t control_segment = read_word(false, configuration + 4);
  const std::uint32_t control = ((control_segment << 4) + control_offset) & kAddressMask;
  set_tagged(channels_[0], kCP, control, false);
  set_tagged(channels_[1], kCP, control + 8, false);
  write_byte(false, control + 1, 0); // no longer busy
}

template <class Bus>
void I8089<Bus>::interrupt_control(Channel& channel, std::uint8_t command) {
  channel.status = static_cast<std::uint8_t>((channel.status & ~(kPriority | kBusLoadLimit)) |
                                             (command & (kPriority | kBusLoadLimit)));
  const int field = (command >> 3) & 3;
  if (field == 1 || field == 3) {
    channel.status = static_cast<std::uint8_t>(channel.status & ~kInterruptService);
    bus_.iop_interrupt(static_cast<int>(&channel - channels_.data()), false);
  }
  if (field == 2) {
    channel.status |= kInterruptEnable;
  } else if (field == 3) {
    channel.status = static_cast<std::uint8_t>(channel.status & ~kInterruptEnable);
  }
}

template <class Bus>
void I8089<Bus>::command(Channel& channel) {
  const std::uint32_t control = channel.registers[kCP];
  const std::uint8_t word = read_byte(false, control);
  switch (word & 7) {
  case 0: interrupt_control(channel, word); break;
  case 1: // start, the task block in the I/O space
    interrupt_control(channel, word);
    load_pointer(channel, kPP, false, control + 2);
    set_tagged(channel, kTP, read_word(false, channel.registers[kPP]), true);
    write_byte(false, control + 1, 0xFF);
    channel.status = static_cast<std::uint8_t>((channel.status | kTaskBlock) & ~kTransfer);
    channel.transfer_next = false;
    break;
  case 3: // start, the task block in memory
    interrupt_control(channel, word);
    load_pointer(channel, kPP, false, control + 2);
    load_pointer(channel, kTP, false, channel.registers[kPP]);
    write_byte(false, control + 1, 0xFF);
    channel.status = static_cast<std::uint8_t>((channel.status | kTaskBlock) & ~kTransfer);
    channel.transfer_next = false;
    break;
  case 5: // go on from where a halt with a save left it
    restore_pointer(channel, kTP, false, channel.registers[kPP]);
    channel.status = read_byte(false, channel.registers[kPP] + 3);
    interrupt_control(channel, word);
    write_byte(false, control + 1, 0xFF);
    if ((channel.status & kTransfer) == 0) {
      channel.status |= kTaskBlock;
    }
    break;
  case 6: // halt, saving the place
    save_pointer(channel, kTP, false, channel.registers[kPP]);
    write_byte(false, channel.registers[kPP] + 3, channel.status);
    halt(channel);
    break;
  case 7: halt(channel); break;
  default: break; // reserved
  }
  clocks_ += kInternalClocks;
}

template <class Bus>
void I8089<Bus>::halt(Channel& channel) {
  write_byte(false, channel.registers[kCP] + 1, 0);
  channel.status = static_cast<std::uint8_t>(channel.status & ~(kTaskBlock | kTransfer));
  channel.transfer_next = false;
  channel.held = 0;
  channel.store = 0;
  channel.stored = 0;
}

template <class Bus>
void I8089<Bus>::execute(Channel& channel) {
  const bool start_transfer = channel.transfer_next;
  const std::uint16_t instruction = fetch_word(channel);
  const auto parameters = static_cast<std::uint8_t>(instruction & 0xFFU);
  const auto reg = static_cast<std::size_t>(parameters >> 5);
  const int displacement_bytes = (parameters >> 3) & 3;
  const int mode = (parameters >> 1) & 3;
  const bool word = (parameters & 1) != 0;
  const int operation = (instruction >> 10) & 0x3F;
  auto base = static_cast<std::size_t>((instruction >> 8) & 3U);
  if (base == kBC) { // the fourth base is the parameter block
    base = kPP;
  }
  clocks_ += kInternalClocks;

  if (operation == 0) {
    control(channel, static_cast<int>(reg));
  } else if (operation < 0x13) {
    execute_register(channel, operation, reg, displacement_bytes, word);
  } else {
    const std::uint32_t address = operand_address(channel, mode, base, word);
    execute_memory(channel, operation, reg, displacement_bytes, base, address, word);
  }

  if (start_transfer && (channel.status & kTaskBlock) != 0) {
    channel.transfer_next = false;
    channel.status = static_cast<std::uint8_t>((channel.status | kTransfer) & ~kTaskBlock);
    channel.held = 0;
    channel.store = 0;
    channel.stored = 0;
  }
}

template <class Bus>
void I8089<Bus>::control(Channel& channel, int operation) {
  switch (operation) {
  case 0: break; // NOP
  case 1: break; // undefined
  case 2:        // SINTR
    if ((channel.status & kInterruptEnable) != 0) {
      channel.status |= kInterruptService;
      bus_.iop_interrupt(static_cast<int>(&channel - channels_.data()), true);
    }
    break;
  case 3: channel.transfer_next = true; break; // XFER
  default: // WID: bit 1 the source's width, bit 0 the destination's
    channel.status = static_cast<std::uint8_t>((channel.status & ~(kSourceWord | kDestinationWord)) |
                                               ((operation & 2) != 0 ? kSourceWord : 0) |
                                               ((operation & 1) != 0 ? kDestinationWord : 0));
    break;
  }
}

template <class Bus>
void I8089<Bus>::execute_register(Channel& channel, int operation, std::size_t reg, int displacement_bytes, bool word) {
  const std::uint32_t value = channel.registers[reg];
  switch (operation) {
  case 0x02: { // LPDI
    const std::uint32_t offset = fetch_word(channel);
    const std::uint32_t segment = fetch_word(channel);
    set_tagged(channel, reg, (segment << 4) + offset, false);
    break;
  }
  case 0x08: { // ADDI, and so JMP (added to the task pointer as it stands after the immediate)
    const std::uint32_t immediate = fetch_immediate(channel, word);
    set(channel, reg, channel.registers[reg] + immediate);
    break;
  }
  case 0x09: set(channel, reg, value | fetch_immediate(channel, word)); break;
  case 0x0A: set(channel, reg, value & fetch_immediate(channel, word)); break;
  case 0x0B: set(channel, reg, ~value); break;
  case 0x0C: set_tagged(channel, reg, fetch_immediate(channel, word), true); break;
  case 0x0E: set(channel, reg, value + 1); break;
  case 0x0F: set(channel, reg, value - 1); break;
  case 0x10:   // JNZ
  case 0x11: { // JZ
    const std::uint32_t displacement = fetch_displacement(channel, displacement_bytes);
    clocks_ += 2;
    if (((value & 0xFFFFU) != 0) == (operation == 0x10)) {
      jump(channel, displacement);
    }
    break;
  }
  case 0x12: // HLT
    if ((reg & 1U) != 0) {
      halt(channel);
    }
    break;
  default: break; // undefined
  }
}

template <class Bus>
void I8089<Bus>::execute_memory(Channel& channel, int operation, std::size_t reg, int displacement_bytes,
                                std::size_t base, std::uint32_t address, bool word) {
  const auto read = [&] { return sign_extend(read_operand(channel, base, address, word), word); };
  const auto write = [&](std::uint32_t value) { write_operand(channel, base, address, value, word); };
  const auto bit = static_cast<std::uint8_t>(1U << (reg & 7U));

  switch (operation) {
  case 0x13: write(fetch_immediate(channel, word)); break;                       // MOVI m,i
  case 0x20: set_tagged(channel, reg, read(), true); break;                      // MOV r,m
  case 0x21: write(channel.registers[reg]); break;                               // MOV m,r
  case 0x22: load_pointer(channel, reg, channel.io[base], address); break;       // LPD
  case 0x23: restore_pointer(channel, reg, channel.io[base], address); break;    // MOVP p,m
  case 0x24: {                                                                   // MOV m,m
    const std::uint32_t value = read();
    const std::uint16_t second = fetch_word(channel);
    auto target = static_cast<std::size_t>((second >> 8) & 3U);
    if (target == kBC) {
      target = kPP;
    }
    const std::uint32_t destination = operand_address(channel, (second >> 1) & 3, target, word);
    write_operand(channel, target, destination, value, word);
    break;
  }
  case 0x25: { // TSL
    const std::uint32_t value = fetch_byte(channel);
    const std::uint32_t displacement = fetch_displacement(channel, 1);
    if (read_byte(channel.io[base], address) != 0) {
      jump(channel, displacement);
    } else {
      write_byte(channel.io[base], address, value);
    }
    break;
  }
  case 0x26: save_pointer(channel, reg, channel.io[base], address); break; // MOVP m,p
  case 0x27: { // CALL
    const std::uint32_t displacement = fetch_displacement(channel, displacement_bytes);
    save_pointer(channel, kTP, channel.io[base], address);
    jump(channel, displacement);
    break;
  }
  case 0x28: set(channel, reg, channel.registers[reg] + read()); break;
  case 0x29: set(channel, reg, channel.registers[reg] | read()); break;
  case 0x2A: set(channel, reg, channel.registers[reg] & read()); break;
  case 0x2B: set(channel, reg, ~read()); break;
  case 0x2C:   // JMCE
  case 0x2D: { // JMCNE
    const std::uint32_t displacement = fetch_displacement(channel, displacement_bytes);
    const std::uint32_t compare = channel.registers[kMC];
    const bool equal = ((read_byte(channel.io[base], address) ^ compare) & (compare >> 8) & 0xFFU) == 0;
    if (equal == (operation == 0x2C)) {
      jump(channel, displacement);
    }
    break;
  }
  case 0x2E:   // JNBT
  case 0x2F: { // JBT
    const std::uint32_t displacement = fetch_displacement(channel, displacement_bytes);
    const bool set_bit = (read_byte(channel.io[base], address) & bit) != 0;
    if (set_bit == (operation == 0x2F)) {
      jump(channel, displacement);
    }
    break;
  }
  case 0x30: {
    const std::uint32_t immediate = fetch_immediate(channel, word);
    write(read() + immediate);
    break;
  }
  case 0x31: {
    const std::uint32_t immediate = fetch_immediate(channel, word);
    write(read() | immediate);
    break;
  }
  case 0x32: {
    const std::uint32_t immediate = fetch_immediate(channel, word);
    write(read() & immediate);
    break;
  }
  case 0x34: write(read() + channel.registers[reg]); break;
  case 0x35: write(read() | channel.registers[reg]); break;
  case 0x36: write(read() & channel.registers[reg]); break;
  case 0x37: write(~read()); break;
  case 0x38:   // JNZ m
  case 0x39: { // JZ m
    const std::uint32_t displacement = fetch_displacement(channel, displacement_bytes);
    if ((read() != 0) == (operation == 0x38)) {
      jump(channel, displacement);
    }
    break;
  }
  case 0x3A: write(read() + 1); break;
  case 0x3B: write(read() - 1); break;
  case 0x3D: write_byte(channel.io[base], address, read_byte(channel.io[base], address) | bit); break;
  case 0x3E:
    write_byte(channel.io[base], address, static_cast<std::uint32_t>(read_byte(channel.io[base], address) & ~bit));
    break;
  default: break; // undefined
  }
}

// One bus cycle of a transfer (or two, where the source or destination needs them together).
template <class Bus>
void I8089<Bus>::transfer(Channel& channel) {
  const std::uint32_t control = channel.registers[kCC];
  const std::uint32_t external = (control >> 5) & 3U;
  if (channel.store > 0) {
    if (channel.terminate && external != 0 && !channel.request && sync_mode(channel) == 2) {
      // The destination wants no more: what was read ahead for it is lost.
      end_transfer(channel, (external - 1) * 4);
      clocks_ += kInternalClocks;
    } else {
      store_transfer(channel);
    }
    return;
  }

  // The external signal is looked at between transfers, so what has been read is stored first.
  const bool waiting = sync_mode(channel) == 1 && !channel.request;
  if (channel.terminate && external != 0 && (channel.held == 0 || waiting)) {
    if (channel.held > 0) {
      const std::size_t destination = (control & 0x0400U) != 0 ? kGA : kGB;
      write_byte(channel.io[destination], channel.registers[destination], channel.value);
      if ((control & 0x8000U) != 0) {
        advance(channel, destination, 1);
      }
    }
    end_transfer(channel, (external - 1) * 4);
    clocks_ += kInternalClocks;
    return;
  }

  const std::size_t source = (control & 0x0400U) != 0 ? kGB : kGA;
  const bool source_moves = (control & 0x4000U) != 0;
  std::uint32_t count = 1;
  if ((channel.status & kSourceWord) != 0) {
    channel.value = read_word(channel.io[source], channel.registers[source]);
    channel.held = 2;
    count = 2;
  } else {
    const std::uint8_t byte = read_byte(channel.io[source], channel.registers[source]);
    channel.value = channel.held == 0 ? byte : static_cast<std::uint16_t>(channel.value | (byte << 8));
    ++channel.held;
  }
  if (source_moves) {
    advance(channel, source, count);
  }
  channel.registers[kBC] = (channel.registers[kBC] - count) & 0xFFFFU;

  if ((channel.status & kDestinationWord) != 0 && channel.held == 1 && channel.registers[kBC] != 0) {
    return; // the other half of the word comes first
  }
  if ((control & 0x2000U) != 0) { // translated through the table at GC, a byte at a time
    channel.value = read_byte(channel.io[kGC], channel.registers[kGC] + (channel.value & 0xFFU));
    channel.held = 1;
  }
  channel.store = channel.held;
  channel.stored = 0;
  if (sync_mode(channel) != 2) {
    // Without a request to wait for the store follows at once, and the two cycles are not parted.
    store_transfer(channel);
    if (channel.store > 0) {
      store_transfer(channel);
    }
  }
}

template <class Bus>
void I8089<Bus>::store_transfer(Channel& channel) {
  const std::uint32_t control = channel.registers[kCC];
  const std::size_t destination = (control & 0x0400U) != 0 ? kGA : kGB;
  std::uint32_t count = 1;
  if ((channel.status & kDestinationWord) != 0 && channel.store == 2) {
    write_word(channel.io[destination], channel.registers[destination], channel.value);
    count = 2;
  } else {
    write_byte(channel.io[destination], channel.registers[destination],
               static_cast<std::uint32_t>(channel.value) >> (8 * channel.stored));
  }
  if ((control & 0x8000U) != 0) {
    advance(channel, destination, count);
  }
  channel.store -= static_cast<int>(count);
  channel.stored += static_cast<int>(count);
  if (channel.store == 0) {
    channel.held = 0;
    check_termination(channel);
  }
}

template <class Bus>
void I8089<Bus>::check_termination(Channel& channel) {
  const std::uint32_t control = channel.registers[kCC];
  bool ends = false;
  std::uint32_t offset = 0; // the furthest, when several end it at once
  const auto end = [&](std::uint32_t code) {
    ends = true;
    const std::uint32_t distance = (code - 1) * 4;
    offset = distance > offset ? distance : offset;
  };

  const std::uint32_t compare_code = control & 3U;
  if (compare_code != 0) {
    const std::uint32_t compare = channel.registers[kMC];
    const bool equal = ((channel.value ^ compare) & (compare >> 8) & 0xFFU) == 0;
    if (equal == ((control & 4U) == 0)) {
      end(compare_code);
    }
  }
  const std::uint32_t count_code = (control >> 3) & 3U;
  if (count_code != 0 && channel.registers[kBC] == 0) {
    end(count_code);
  }
  if ((control & 0x80U) != 0) { // a single transfer
    end(1);
  }
  if (ends) {
    end_transfer(channel, offset);
  }
}

template <class Bus>
void I8089<Bus>::end_transfer(Channel& channel, std::uint32_t offset) {
  jump(channel, offset);
  channel.status = static_cast<std::uint8_t>((channel.status | kTaskBlock) & ~kTransfer);
  channel.held = 0;
  channel.store = 0;
  channel.stored = 0;
}

template <class Bus>
std::uint8_t I8089<Bus>::read_byte(bool io, std::uint32_t address) {
  clocks_ += kBusCycle;
  return static_cast<std::uint8_t>(bus_.iop_read(io, address & (io ? 0xFFFFU : kAddressMask), false));
}

template <class Bus>
std::uint16_t I8089<Bus>::read_word(bool io, std::uint32_t address) {
  if ((address & 1U) == 0 && (io ? remote_word_ : system_word_)) {
    clocks_ += kBusCycle;
    return bus_.iop_read(io, address & (io ? 0xFFFFU : kAddressMask), true);
  }
  const std::uint8_t low = read_byte(io, address);
  return static_cast<std::uint16_t>(low | (read_byte(io, address + 1) << 8));
}

template <class Bus>
void I8089<Bus>::write_byte(bool io, std::uint32_t address, std::uint32_t value) {
  clocks_ += kBusCycle;
  bus_.iop_write(io, address & (io ? 0xFFFFU : kAddressMask), static_cast<std::uint16_t>(value & 0xFFU), false);
}

template <class Bus>
void I8089<Bus>::write_word(bool io, std::uint32_t address, std::uint32_t value) {
  if ((address & 1U) == 0 && (io ? remote_word_ : system_word_)) {
    clocks_ += kBusCycle;
    bus_.iop_write(io, address & (io ? 0xFFFFU : kAddressMask), static_cast<std::uint16_t>(value & 0xFFFFU), true);
    return;
  }
  write_byte(io, address, value);
  write_byte(io, address + 1, value >> 8);
}

template <class Bus>
std::uint32_t I8089<Bus>::read_operand(Channel& channel, std::size_t base, std::uint32_t address, bool word) {
  return word ? read_word(channel.io[base], address) : read_byte(channel.io[base], address);
}

template <class Bus>
void I8089<Bus>::write_operand(Channel& channel, std::size_t base, std::uint32_t address, std::uint32_t value,
                               bool word) {
  if (word) {
    write_word(channel.io[base], address, value);
  } else {
    write_byte(channel.io[base], address, value);
  }
}

template <class Bus>
std::uint8_t I8089<Bus>::fetch_byte(Channel& channel) {
  const std::uint8_t value = read_byte(channel.io[kTP], channel.registers[kTP]);
  jump(channel, 1);
  return value;
}

template <class Bus>
std::uint16_t I8089<Bus>::fetch_word(Channel& channel) {
  const std::uint16_t value = read_word(channel.io[kTP], channel.registers[kTP]);
  jump(channel, 2);
  return value;
}

template <class Bus>
std::uint32_t I8089<Bus>::fetch_immediate(Channel& channel, bool word) {
  return sign_extend(word ? fetch_word(channel) : fetch_byte(channel), word);
}

template <class Bus>
std::uint32_t I8089<Bus>::fetch_displacement(Channel& channel, int bytes) {
  return bytes == 0 ? 0 : fetch_immediate(channel, bytes == 2);
}

template <class Bus>
std::uint32_t I8089<Bus>::operand_address(Channel& channel, int mode, std::size_t base, bool word) {
  const std::uint32_t start = channel.registers[base];
  switch (mode) {
  case 0: return start;
  case 1: return (start + fetch_byte(channel)) & kAddressMask;
  case 2: return (start + channel.registers[kIX]) & kAddressMask;
  default: {
    const std::uint32_t address = (start + channel.registers[kIX]) & kAddressMask;
    set(channel, kIX, channel.registers[kIX] + (word ? 2 : 1));
    return address;
  }
  }
}

template <class Bus>
void I8089<Bus>::set(Channel& channel, std::size_t reg, std::uint32_t value) {
  const bool short_register = reg == kBC || reg == kIX || reg == kCC || reg == kMC;
  channel.registers[reg] = value & (short_register ? 0xFFFFU : kAddressMask);
}

template <class Bus>
void I8089<Bus>::set_tagged(Channel& channel, std::size_t reg, std::uint32_t value, bool io) {
  set(channel, reg, value);
  channel.io[reg] = io;
}

// A segment and an offset, always into memory.
template <class Bus>
void I8089<Bus>::load_pointer(Channel& channel, std::size_t reg, bool io, std::uint32_t address) {
  const std::uint32_t offset = read_word(io, address);
  const std::uint32_t segment = read_word(io, address + 2);
  set_tagged(channel, reg, (segment << 4) + offset, false);
}

// The three bytes a pointer is saved in: 16 bits, then the top four with the tag in bit 3.
template <class Bus>
void I8089<Bus>::restore_pointer(Channel& channel, std::size_t reg, bool io, std::uint32_t address) {
  const std::uint32_t low = read_word(io, address);
  const std::uint32_t high = read_byte(io, address + 2);
  set_tagged(channel, reg, ((high & 0xF0U) << 12) | low, (high & 8U) != 0);
}

template <class Bus>
void I8089<Bus>::save_pointer(Channel& channel, std::size_t reg, bool io, std::uint32_t address) {
  write_word(io, address, channel.registers[reg]);
  write_byte(io, address + 2, ((channel.registers[reg] >> 12) & 0xF0U) | (channel.io[reg] ? 8U : 0U));
}

template <class Bus>
void I8089<Bus>::sync_state(emu::StateArchive& archive) {
  archive.section("I8089", 1, [&] {
    archive.sync("initialised", initialised_);
    archive.sync("configure", configure_);
    archive.sync("system_word", system_word_);
    archive.sync("remote_word", remote_word_);
    auto last = static_cast<std::uint8_t>(last_);
    archive.sync("last", last);
    last_ = last & 1U;
    for (std::size_t index = 0; index < channels_.size(); ++index) {
      Channel& channel = channels_[index];
      const std::string number = std::to_string(index);
      for (std::size_t reg = 0; reg < kRegisters; ++reg) {
        archive.sync("register" + number + "_" + std::to_string(reg), channel.registers[reg]);
        archive.sync("io" + number + "_" + std::to_string(reg), channel.io[reg]);
      }
      archive.sync("status" + number, channel.status);
      archive.sync("attention" + number, channel.attention);
      archive.sync("transfer_next" + number, channel.transfer_next);
      archive.sync("request" + number, channel.request);
      archive.sync("terminate" + number, channel.terminate);
      archive.sync("value" + number, channel.value);
      archive.sync("held" + number, channel.held);
      archive.sync("store" + number, channel.store);
      archive.sync("stored" + number, channel.stored);
    }
  });
}

} // namespace vitrine::devices
