// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "common/ordered_worker.h"
#include "cores/saturn/sound_board.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <utility>

namespace vitrine::cores::saturn {

// The sound board on a thread of its own, behind the console: what the console does to it is put down as orders. After
// `settle` the board is as far as if it had run here, and its samples since the last time can be taken.
class SoundAside {
public:
  using Levels = std::array<std::int32_t, 2>;

  explicit SoundAside(SoundBoard& board) : board_(board), worker_(Work{&board, samples_.get()}, kPatience) {}

  // Window, emulation and picture have threads already.
  [[nodiscard]] static bool worthwhile() { return Worker::worthwhile(6); }

  // One slot's work. True when it ends a sample, as SoundBoard::step().
  bool step() {
    go_ahead();
    ++slots_;
    const bool sample = devices::Scsp::ends_sample(slot_);
    slot_ = (slot_ + 1) % devices::Scsp::kSlots;
    return sample;
  }
  void set_music(std::int16_t left, std::int16_t right) {
    give(Kind::Music, 0, static_cast<std::uint16_t>(left), static_cast<std::uint16_t>(right));
    if (++untold_ == kSamplesTogether) {
      untold_ = 0;
      worker_.publish();
    }
  }
  void write_memory(std::uint32_t at, std::uint16_t value, std::uint16_t mask) { give(Kind::Memory, at, value, mask); }
  void write_chip(std::uint32_t at, std::uint16_t value, std::uint16_t mask) { give(Kind::Chip, at, value, mask); }

  // `take` gets each sample since the last time.
  template <class Take>
  void settle(Take take) {
    if (!ahead_) {
      return;
    }
    if (slots_ != 0) {
      give(Kind::Nothing, 0, 0, 0);
    }
    worker_.settle();
    ahead_ = false;
    untold_ = 0;
    for (std::uint32_t index = 0; index < samples_->count; ++index) {
      take(samples_->levels[index]);
    }
    samples_->count = 0;
  }

private:
  enum class Kind : std::uint8_t { Nothing, Music, Memory, Chip };
  struct Order {
    std::uint32_t slots; // first
    std::uint32_t at;
    std::uint16_t value, mask;
    Kind kind;
  };
  static constexpr std::size_t kMostSamples = 4096; // more than there are in the longest picture
  static constexpr int kSamplesTogether = 4;
  static constexpr int kPatience = 10'000; // turns until the thread sleeps: about the time between two orders
  struct Samples {
    std::array<Levels, kMostSamples> levels{};
    std::uint32_t count = 0;
  };
  struct Work {
    SoundBoard* board;
    Samples* samples;
    void operator()(const Order& order) const {
      for (std::uint32_t left = order.slots; left > 0; --left) {
        if (board->step() && samples->count < kMostSamples) {
          samples->levels[samples->count++] = {board->chip().left(), board->chip().right()};
        }
      }
      switch (order.kind) {
      case Kind::Nothing:
        break;
      case Kind::Music:
        board->chip().set_music(static_cast<std::int16_t>(order.value), static_cast<std::int16_t>(order.mask));
        break;
      case Kind::Memory:
        board->write_memory(order.at, order.value, order.mask);
        break;
      case Kind::Chip:
        board->chip().write(order.at, order.value, order.mask);
        break;
      }
    }
  };
  using Worker = OrderedWorker<Order, Work>;

  void give(Kind kind, std::uint32_t at, std::uint16_t value, std::uint16_t mask) {
    go_ahead();
    worker_.push({.slots = std::exchange(slots_, 0U), .at = at, .value = value, .mask = mask, .kind = kind});
  }
  void go_ahead() {
    if (!ahead_) { // the board stands still, so it can be asked where it is
      slot_ = board_.chip().slot();
      ahead_ = true;
    }
  }

  SoundBoard& board_;
  std::unique_ptr<Samples> samples_ = std::make_unique<Samples>();
  bool ahead_ = false; // whether the thread may have something to do
  unsigned slot_ = 0;
  std::uint32_t slots_ = 0;
  int untold_ = 0;
  Worker worker_; // last, so that it ends first
};

} // namespace vitrine::cores::saturn
