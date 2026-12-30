// SPDX-License-Identifier: GPL-3.0-or-later AND BSD-3-Clause
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0 src/devices/cpu/dspp/dspp.{h,cpp} (the instructions, the registers' places, the
// queues), copyright-holders Philip Bennett

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <utility>

namespace vitrine::devices {

// The 3DO's sound processor, part of the Clio chip: 16 bits with a 20-bit accumulator, a program of 1024 words that
// runs once for each sample, 13 queues that are filled from memory and 4 that empty into it. See README.md.
class Dspp {
public:
  static constexpr int kChannels = 20;
  static constexpr int kFirstOutput = 16; // channels 16 to 19 write to memory
  static constexpr int kInputs = 13;
  static constexpr int kDefaultFrame = 568; // ticks of 25 MHz: about 44.0 kHz, for a program that runs on its own clock

  Dspp() { reset(); }
  void reset();

  // Runs for `ticks` of its 25 MHz clock. `link` has dma_read(address), which gives a 16-bit word, and
  // dma_write(address, value).
  template <class Link>
  void run(int ticks, Link& link) {
    while (ticks > 0) {
      if (sync_)
        new_frame();
      int spent = 1;
      if (!queues_idle_)
        service_queue(link);
      if (running_ && !asleep_) {
        spent += step();
      } else if (queues_idle_) {
        spent = ticks; // nothing happens before the next frame
        if (!audio_locked_ && frame_counter_ > 0 && frame_counter_ < spent)
          spent = frame_counter_;
      }
      clock_ = static_cast<std::uint16_t>(clock_ - spent);
      frame_counter_ -= spent;
      ticks -= spent;
      if (!audio_locked_ && frame_counter_ <= 0)
        new_frame();
    }
  }

  // The converter took a sample: a program that is locked to it starts again.
  void dac_tick() { sync_ = sync_ || audio_locked_; }
  // The next pair of samples for the converter, left and right. The last one again when none has been made.
  std::pair<std::int16_t, std::int16_t> take_output();

  // The processor's side.
  void write_program(unsigned index, std::uint16_t value) { program_[index & 0x3FF] = value; }
  [[nodiscard]] std::uint16_t read_program(unsigned index) const { return program_[index & 0x3FF]; }
  void write_input(unsigned index, std::uint16_t value) { write(index & 0xFF, value); }
  [[nodiscard]] std::uint16_t read_output(unsigned index) { return read(0x300 + (index & 0xFF)); }
  // Bit 0 lets it run, bit 2 resets it.
  void write_control(std::uint32_t value);
  // Starts a frame at once, with the length that it has after a reset if `default_length`.
  void restart_frame(bool default_length);

  // Status bits: 0 the program has taken the word, 1 the processor has, 2 the word is the program's, 3 it is the
  // processor's.
  [[nodiscard]] std::uint32_t semaphore() const {
    return static_cast<std::uint32_t>(semaphore_status_) << 16 | semaphore_data_;
  }
  void write_semaphore(std::uint16_t value) {
    semaphore_status_ = 8;
    semaphore_data_ = value;
  }
  void acknowledge_semaphore() { semaphore_status_ |= 2; }
  [[nodiscard]] std::uint16_t noise();

  // The queues. Registers are address, length, next address, next length; lengths are in bytes, less 4.
  void write_dma(int channel, int which, std::uint32_t value);
  [[nodiscard]] std::uint32_t read_dma(int channel, int which) const;
  void enable(std::uint32_t mask) {
    enabled_ |= mask & kAllChannels;
    queues_idle_ = false;
  }
  void disable(std::uint32_t mask) { enabled_ &= ~mask; }
  [[nodiscard]] std::uint32_t enabled() const { return enabled_; }
  void clear_queues(std::uint32_t mask);
  [[nodiscard]] int queued(int channel) const { return channel < kChannels ? queue(channel).depth : 0; }

  // The program wrote its tick counter, which interrupts the processor.
  [[nodiscard]] bool take_interrupt() { return std::exchange(interrupt_, false); }
  // Channels that went over to their next block, a bit each.
  [[nodiscard]] std::uint32_t take_rollovers() { return std::exchange(rollovers_, 0); }

  [[nodiscard]] std::uint16_t pc() const { return pc_; }
  [[nodiscard]] bool asleep() const { return asleep_; }
  [[nodiscard]] std::uint32_t accumulator() const { return static_cast<std::uint32_t>(accumulator_) & 0xFFFFF; }

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr std::uint32_t kAllChannels = 0x000F1FFF;
  static constexpr int kDepth = 8;
  static constexpr int kBurst = 4; // samples that one transfer moves

  struct Queue {
    std::uint32_t address = 0;
    std::uint32_t count = 0; // samples
    std::uint32_t next_address = 0;
    std::uint32_t next_count = 0;
    bool next_valid = false;
    std::array<std::uint16_t, kDepth> samples{};
    std::uint8_t first = 0;
    std::uint8_t depth = 0;
    std::uint16_t last = 0; // given again when the queue is empty

    void push(std::uint16_t value) {
      if (depth < kDepth)
        samples[(first + depth++) & (kDepth - 1)] = value;
    }
    std::uint16_t pop() {
      if (depth == 0)
        return last;
      last = samples[first];
      first = (first + 1) & (kDepth - 1);
      --depth;
      return last;
    }
  };

  struct Operand {
    std::int32_t value = -1; // an immediate one's
    std::int32_t address = -1;
  };

  [[nodiscard]] Queue& queue(int channel) { return queues_[static_cast<std::size_t>(channel)]; }
  [[nodiscard]] const Queue& queue(int channel) const { return queues_[static_cast<std::size_t>(channel)]; }

  // Moves one burst for the highest channel that wants it.
  template <class Link>
  void service_queue(Link& link) {
    for (int channel = kChannels - 1; channel >= 0; --channel) {
      if ((enabled_ >> channel & 1U) == 0)
        continue;
      Queue& q = queue(channel);
      const bool out = channel >= kFirstOutput;
      if (q.count == 0 || (out ? q.depth < kBurst : q.depth > kDepth - kBurst))
        continue;
      for (int i = 0; i < kBurst && q.count > 0; ++i, --q.count, q.address += 2) {
        if (out) {
          link.dma_write(q.address, q.pop());
        } else {
          q.push(link.dma_read(q.address));
        }
      }
      if (q.count == 0)
        next_block(channel);
      return;
    }
    queues_idle_ = true;
  }
  void next_block(int channel);

  int step(); // gives the ticks that its operands took
  void new_frame();
  [[nodiscard]] std::uint16_t read(unsigned address);
  void write(unsigned address, std::uint16_t value);
  void map_registers();
  [[nodiscard]] unsigned register_address(unsigned number) const { return bases_[number >> 2 & 3] + (number & 3); }
  int fetch_operands(int count);
  std::uint16_t next_operand();
  int control(std::uint16_t op);
  int arithmetic(std::uint16_t op);

  std::array<std::uint16_t, 0x400> program_{};
  std::array<std::uint16_t, 0x100> input_{};  // 000 to 0FF: the processor's words for the program
  std::array<std::uint16_t, 0x100> memory_{}; // 100 to 1FF, and again at 200
  std::array<std::uint16_t, 0x100> output_{}; // 300 to 3FF
  std::array<Queue, kChannels> queues_{};

  std::uint16_t pc_ = 0;
  std::array<std::uint16_t, 4> stack_{};
  std::uint8_t stack_depth_ = 0;
  std::int32_t accumulator_ = 0;
  bool carry_ = false, zero_ = false, negative_ = false, overflow_ = false, exact_ = false;
  std::uint8_t register_map_ = 0;
  std::uint8_t register_base_ = 0;
  std::array<std::uint16_t, 4> bases_{}; // made from the two above
  std::int32_t write_back_ = -1;
  std::array<Operand, 8> operands_{};
  int operand_ = 0;

  bool running_ = false;
  bool asleep_ = false;
  bool audio_locked_ = false;
  bool sync_ = false;
  std::int32_t frame_counter_ = kDefaultFrame;
  std::uint16_t clock_ = 0;
  std::uint32_t noise_ = 1;

  std::uint8_t semaphore_status_ = 0;
  std::uint16_t semaphore_data_ = 0;
  std::uint32_t enabled_ = 0;
  std::uint32_t rollovers_ = 0;
  bool interrupt_ = false;
  bool queues_idle_ = false;

  std::array<std::pair<std::int16_t, std::int16_t>, 4> made_{};
  std::uint8_t made_first_ = 0;
  std::uint8_t made_count_ = 0;
  std::pair<std::int16_t, std::int16_t> last_{};
};

} // namespace vitrine::devices
