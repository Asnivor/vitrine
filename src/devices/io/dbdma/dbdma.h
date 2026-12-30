// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright (c) R. Belmont
// Derived from: MAME @ 0e74339f6b src/mame/apple/dbdma.cpp (what each command does and when it is over, and what a
//               program can do to a channel that runs)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#pragma once

#include "emu/state_archive.h"

#include <cstdint>

namespace vitrine::devices {

// A channel of Apple's "Descriptor-Based DMA", as the Power Macintoshes' input and output chips have a dozen of: it
// runs a program of 16-byte commands in memory, which move a device's data, load and store, branch, wait and
// interrupt (README.md).
//
// The machine is a `Link`, and all its words are little-endian ones:
//   std::uint32_t dma_load(std::uint32_t address, int bytes);
//   void dma_store(std::uint32_t address, int bytes, std::uint32_t value);
//   bool dma_request(int channel, bool input);          // the device has a byte, or takes one
//   std::uint8_t dma_from_device(int channel);
//   void dma_to_device(int channel, std::uint8_t value);
//   void dma_interrupt(int channel);                    // a command has asked for one
template <class Link>
class DbdmaChannel {
public:
  // `channel` is only what the machine is told.
  DbdmaChannel(Link& link, int channel) : link_(link), channel_(channel) {}

  void reset() {
    status_ = device_bits_;
    pointer_ = interrupt_select_ = branch_select_ = wait_select_ = 0;
    waiting_ = stopped_ = false;
    command_ = address_ = argument_ = left_ = 0;
  }

  // The registers, by their offset.
  [[nodiscard]] std::uint32_t read(std::uint32_t offset) const {
    switch (offset) {
    case kStatus:
      return status_;
    case kPointer:
      return pointer_;
    case kInterruptSelect:
      return interrupt_select_;
    case kBranchSelect:
      return branch_select_;
    case kWaitSelect:
      return wait_select_;
    default:
      return 0;
    }
  }
  void write(std::uint32_t offset, std::uint32_t value) {
    switch (offset) {
    case kControl:
      control(value);
      break;
    case kPointer:
      if (!active()) {
        pointer_ = value;
        fetch();
      }
      break;
    case kInterruptSelect:
      interrupt_select_ = value;
      break;
    case kBranchSelect:
      branch_select_ = value;
      break;
    case kWaitSelect:
      wait_select_ = value;
      break;
    default:
      break;
    }
  }

  // The status bits (0-7) that the device drives itself.
  void set_device_bits(std::uint8_t mask, std::uint8_t value) {
    device_mask_ = mask;
    device_bits_ = value;
    status_ = static_cast<std::uint16_t>((status_ & ~mask) | value);
  }

  // Goes on for as long as the device and the commands let it.
  void run() {
    if (running_) {
      return;
    }
    running_ = true;
    // A program that only branches round to itself would never end.
    constexpr int kMostCommands = 0x10000;
    int commands = 0;
    while (active()) {
      if (waiting_) {
        if (wait_condition()) {
          break;
        }
        waiting_ = false;
        complete();
        continue;
      }
      if (moves_data() && left_ != 0) {
        if (!move_byte()) {
          break;
        }
        continue;
      }
      if (++commands == kMostCommands) {
        die();
        break;
      }
      execute();
    }
    running_ = false;
  }

  // For a device with a rate of its own: the next `bytes` in memory, or false where the channel has none to give.
  bool pull(int bytes, std::uint32_t& value) {
    value = 0;
    bool any = false;
    for (int i = 0; i < bytes; ++i) {
      run();
      if (!active() || waiting_ || !moves_data() || input()) {
        break;
      }
      value |= link_.dma_load(address_, 1) << (8 * i);
      ++address_;
      --left_;
      any = true;
    }
    run();
    return any;
  }

  [[nodiscard]] bool active() const { return (status_ & (kActive | kPause)) == kActive; }

  void sync_state(emu::StateArchive& archive) {
    archive.section("DBDMA", 1, [&] {
      archive.sync("Status", status_);
      archive.sync("DeviceMask", device_mask_);
      archive.sync("DeviceBits", device_bits_);
      archive.sync("Pointer", pointer_);
      archive.sync("InterruptSelect", interrupt_select_);
      archive.sync("BranchSelect", branch_select_);
      archive.sync("WaitSelect", wait_select_);
      archive.sync("Command", command_);
      archive.sync("Address", address_);
      archive.sync("Argument", argument_);
      archive.sync("Left", left_);
      archive.sync("Waiting", waiting_);
      archive.sync("Stopped", stopped_);
    });
  }

private:
  enum Register : std::uint32_t {
    kControl = 0x00,
    kStatus = 0x04,
    kPointer = 0x0c,
    kInterruptSelect = 0x10,
    kBranchSelect = 0x14,
    kWaitSelect = 0x18
  };
  enum StatusBit : std::uint16_t {
    kRun = 0x8000,
    kPause = 0x4000,
    kFlush = 0x2000,
    kWake = 0x1000,
    kDead = 0x0800,
    kActive = 0x0400,
    kBranched = 0x0100
  };
  static constexpr std::uint16_t kSoftwareBits = 0x00ff;
  enum Operation : std::uint8_t {
    kOutputMore,
    kOutputLast,
    kInputMore,
    kInputLast,
    kStoreQuad,
    kLoadQuad,
    kNop,
    kStop
  };
  // Where a command's fields begin.
  static constexpr int kWaitField = 16;
  static constexpr int kBranchField = 18;
  static constexpr int kInterruptField = 20;
  static constexpr std::uint32_t kCommandBytes = 16;
  static constexpr std::uint32_t kArgumentPlace = 8;
  static constexpr std::uint32_t kResultPlace = 12;

  [[nodiscard]] int operation() const { return static_cast<int>(command_ >> 28); }
  [[nodiscard]] bool moves_data() const { return operation() <= kInputLast; }
  [[nodiscard]] bool input() const { return operation() == kInputMore || operation() == kInputLast; }

  void control(std::uint32_t value) {
    const auto mask = static_cast<std::uint16_t>((value >> 16) & (kRun | kPause | kFlush | kWake | kSoftwareBits) &
                                                 ~static_cast<unsigned>(device_mask_));
    const std::uint16_t before = status_;
    status_ = static_cast<std::uint16_t>((status_ & ~mask) | (value & mask));
    const bool started = (status_ & kRun) != 0 && (before & kRun) == 0;
    if ((status_ & kRun) == 0 || (status_ & kPause) != 0) {
      status_ &= static_cast<std::uint16_t>(~kActive);
    } else if (started || ((before & kPause) != 0 && (status_ & kDead) == 0 && !stopped_)) {
      status_ |= kActive;
    }
    if ((status_ & kFlush) != 0) {
      // how far an input command has come
      if ((status_ & kActive) != 0 && input()) {
        store_result();
      }
      status_ &= static_cast<std::uint16_t>(~kFlush);
    }
    if ((before & kRun) != 0 && (status_ & kRun) == 0) {
      // A transfer that is cut off says how far it came.
      if ((before & kActive) != 0 && moves_data()) {
        store_result();
        if (condition(kInterruptField, interrupt_select_)) {
          link_.dma_interrupt(channel_);
        }
      }
      waiting_ = stopped_ = false;
      status_ &= static_cast<std::uint16_t>(~kDead);
    }
    if ((status_ & kWake) != 0) {
      status_ &= static_cast<std::uint16_t>(~kWake);
      if (waiting_) {
        waiting_ = false;
        complete();
      } else if (stopped_ && (before & kRun) != 0 && (status_ & (kPause | kDead)) == 0 && (status_ & kRun) != 0) {
        // The command that was a STOP is looked at again.
        stopped_ = false;
        status_ |= kActive;
        fetch();
      }
    }
    if (started) {
      stopped_ = false;
      fetch();
    }
    run();
  }

  bool move_byte() {
    if (!link_.dma_request(channel_, input())) {
      return false;
    }
    const std::uint32_t at = address_++;
    --left_;
    if (input()) {
      link_.dma_store(at, 1, link_.dma_from_device(channel_));
    } else {
      link_.dma_to_device(channel_, static_cast<std::uint8_t>(link_.dma_load(at, 1)));
    }
    return true;
  }

  void execute() {
    switch (operation()) {
    case kOutputMore:
    case kOutputLast:
    case kInputMore:
    case kInputLast:
    case kNop:
      finish();
      break;
    case kStoreQuad:
      link_.dma_store(address_ & ~static_cast<std::uint32_t>(quad() - 1), quad(), argument_);
      finish();
      break;
    case kLoadQuad:
      link_.dma_store(pointer_ + kArgumentPlace, quad(),
                      link_.dma_load(address_ & ~static_cast<std::uint32_t>(quad() - 1), quad()));
      finish();
      break;
    case kStop:
      status_ &= static_cast<std::uint16_t>(~kActive);
      stopped_ = true;
      break;
    default:
      die();
      break;
    }
  }
  // How many bytes a load or a store moves.
  [[nodiscard]] int quad() const { return (command_ & 4) != 0 ? 4 : (command_ & 2) != 0 ? 2 : 1; }

  void die() { status_ = static_cast<std::uint16_t>((status_ | kDead) & ~kActive); }

  void finish() {
    if (wait_condition()) {
      waiting_ = true;
    } else {
      complete();
    }
  }
  void complete() {
    const bool branches = condition(kBranchField, branch_select_);
    if (branches) {
      status_ |= kBranched;
    }
    store_result();
    status_ &= static_cast<std::uint16_t>(~kBranched);
    const bool interrupts = condition(kInterruptField, interrupt_select_);
    pointer_ = branches ? argument_ : pointer_ + kCommandBytes;
    if (interrupts) {
      link_.dma_interrupt(channel_);
    }
    fetch();
  }
  // The status, and how much was left. A NOP has no count.
  void store_result() {
    const std::uint32_t status = status_ | static_cast<std::uint32_t>(kActive);
    if (operation() < kNop) {
      link_.dma_store(pointer_ + kResultPlace, 4, (status << 16) | left_);
    } else {
      link_.dma_store(pointer_ + kResultPlace + 2, 2, status);
    }
  }
  void fetch() {
    command_ = link_.dma_load(pointer_, 4);
    address_ = link_.dma_load(pointer_ + 4, 4);
    argument_ = link_.dma_load(pointer_ + kArgumentPlace, 4);
    left_ = command_ & 0xffff;
  }

  // A command's two bits say: never, if the bits chosen are as chosen, if they aren't, always.
  [[nodiscard]] bool condition(int field, std::uint32_t select) const {
    const std::uint32_t mask = (select >> 16) & kSoftwareBits;
    const bool met = (status_ & mask) == (select & mask);
    switch ((command_ >> field) & 3) {
    case 1:
      return met;
    case 2:
      return !met;
    case 3:
      return true;
    default:
      return false;
    }
  }
  [[nodiscard]] bool wait_condition() const { return condition(kWaitField, wait_select_); }

  Link& link_;
  int channel_;
  std::uint16_t status_ = 0;
  std::uint8_t device_mask_ = 0;
  std::uint8_t device_bits_ = 0;
  std::uint32_t pointer_ = 0;
  std::uint32_t interrupt_select_ = 0;
  std::uint32_t branch_select_ = 0;
  std::uint32_t wait_select_ = 0;
  // the command under way
  std::uint32_t command_ = 0;
  std::uint32_t address_ = 0;
  std::uint32_t argument_ = 0;
  std::uint32_t left_ = 0;
  bool waiting_ = false;
  bool stopped_ = false;
  bool running_ = false; // in run() already: a device that is given a byte may move its bits
};

} // namespace vitrine::devices
