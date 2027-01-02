// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "common/ordered_worker.h"
#include "devices/video/n64_rdp/software.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <memory>
#include <span>
#include <thread>

namespace vitrine::devices::n64_rdp {

// The software renderer, on threads of its own if wished. Each has a renderer with its own registers and texture
// memory, gets every command in its order, and draws the lines that are its share. They work on the console's own
// memory. Two things keep what comes out the same as when every command is carried out on the spot:
//  - This knows for every page of the memory which command was the last to read and to write it. Whoever else wants the
//    page waits for that command first: call before_read() and before_write() ahead of every access.
//  - Where a command takes what an earlier one may have put there from another thread's lines, all threads meet first.
class Drawing {
public:
  static constexpr unsigned kMostThreads = 4;

  Drawing() = default;
  Drawing(const Drawing&) = delete;
  Drawing& operator=(const Drawing&) = delete;
  ~Drawing() { end_threads(); }

  void bind(std::span<std::uint8_t> ram, std::span<std::uint8_t> hidden) {
    settle();
    for (auto& software : software_) {
      software.bind(ram, hidden);
    }
  }
  void power() {
    settle();
    for (auto& software : software_) {
      software = {};
    }
    share_lines();
    state_ = {};
  }
  // `threads`: so many on any computer. Otherwise as many as it has processors for, or none.
  void draw_aside(bool aside, unsigned threads = 0) {
    if (threads == 0) {
      threads = std::min(std::thread::hardware_concurrency() / 4, kMostThreads);
    }
    threads = aside ? std::min(threads, kMostThreads) : 0;
    if (threads == threads_) {
      return;
    }
    end_threads();
    take_over();
    threads_ = threads;
    share_lines();
    for (unsigned index = 0; index < threads; ++index) {
      workers_[index] = std::make_unique<Worker>(Draw{&software_[index], &met_, index, threads});
    }
    if (threads != 0) {
      looks_ = std::make_unique<Looks>(LookAt{&workers_, threads});
    }
  }

  void submit(const Command& command) {
    if (threads_ == 0) {
      software_[0].submit(command);
      return;
    }
    const auto opcode = command.opcode();
    if (opcode == 0x36 || opcode == 0x24 || opcode == 0x25 || (opcode >= 8 && opcode < 16)) {
      draw(command, opcode);
    } else if (opcode == 0x30 || opcode == 0x33 || opcode == 0x34) {
      load(command, opcode);
    } else {
      if (opcode >= 0x2a && opcode != 0x32 && opcode != 0x35) {
        state_[opcode] = command.words[0];
      }
      push({command, Order::kCommand});
    }
  }
  void finish() { publish(); }
  // Until the threads touch nothing any more.
  void settle() const {
    publish(); // to all, before waiting for one: they wait for each other
    for (unsigned index = 0; index < threads_; ++index) {
      workers_[index]->settle();
    }
    if (looks_ != nullptr) {
      looks_->settle();
    }
  }

  // Something else that looks at the memory as it is now, `size` bytes from `from` on. It has a thread of its own,
  // which waits only for the commands that drew there. It gets `context` and `data`, and may touch nothing that others
  // do before they settled it, by the number that this returns.
  using Look = void (*)(void* context, const Command& data);
  std::uint64_t look(std::uint32_t from, std::uint32_t size, Look look, void* context, const Command& data) {
    if (threads_ == 0) {
      look(context, data);
      return 0;
    }
    ++looks_given_;
    std::uint64_t after = 0;
    each_page({from, std::uint64_t{from} + size}, [&](Page& page) {
      after = std::max(after, page.written);
      page.looked_at = looks_given_;
    });
    publish();
    looks_->push({data, after, look, context});
    looks_->publish();
    return looks_given_;
  }
  void settle_look(std::uint64_t number) const {
    if (looks_ != nullptr) {
      looks_->settle(std::min(number, looks_given_));
    }
  }

  // `address` counts from the memory's beginning. For as many bytes as lie within its page.
  void before_read(std::uint32_t address) const {
    if (threads_ != 0) {
      wait_for(pages_[address >> kPageShift & kPageMask].written);
    }
  }
  void before_write(std::uint32_t address) const {
    if (threads_ != 0) {
      const auto& page = pages_[address >> kPageShift & kPageMask];
      wait_for(std::max(page.written, page.read));
      wait_for_look(page);
    }
  }

  // Settle before looking into it, and take_over() after changing it.
  std::span<std::uint8_t> tmem() { return software_[0].tmem(); }
  void take_over() {
    settle();
    for (unsigned index = 1; index < kMostThreads; ++index) {
      software_[index] = software_[0];
    }
    share_lines();
  }

  template <class Archive>
  void sync_state(Archive& archive) {
    settle();
    software_[0].sync_state(archive);
    if (archive.is_reading()) {
      take_over();
      for (unsigned index = 0; index < state_.size(); ++index) {
        state_[index] = software_[0].state(index);
      }
    }
  }

private:
  struct Order {
    enum Kind : std::uint8_t {
      kCommand,
      kAlone, // the first thread draws all lines
      kMeet,  // wait for the others
    };
    Command command;
    Kind kind = kCommand;
  };
  struct LookOrder {
    Command data;
    std::uint64_t after = 0; // so many of the other orders
    Look look = nullptr;
    void* context = nullptr;
  };
  struct Draw {
    Software* software;
    std::atomic<std::uint64_t>* met;
    unsigned index, threads;
    std::uint64_t meetings = 0;

    void operator()(const Order& order) {
      if (order.kind == Order::kMeet) {
        meetings += threads;
        met->fetch_add(1);
        for (int turns = 0; met->load() < meetings;) {
          Worker::breathe(turns);
        }
      } else if (order.kind == Order::kAlone) {
        software->share_lines(0, index == 0 ? 1 : 0);
        software->submit(order.command);
        software->share_lines(index, threads);
      } else {
        software->submit(order.command);
      }
    }
  };
  using Worker = OrderedWorker<Order, Draw, 1>;
  using Workers = std::array<std::unique_ptr<Worker>, kMostThreads>;
  struct LookAt {
    const Workers* workers;
    unsigned threads;
    void operator()(const LookOrder& order) const {
      for (unsigned index = 0; index < threads; ++index) {
        for (int turns = 0; (*workers)[index]->reached() < order.after;) {
          Worker::breathe(turns);
        }
      }
      order.look(order.context, order.data);
    }
  };
  using Looks = OrderedWorker<LookOrder, LookAt, 1>;

  static constexpr unsigned kPageShift = 12, kPages = 1U << (24 - kPageShift), kPageMask = kPages - 1;

  struct Page {
    std::uint64_t written = 0, read = 0; // the number of the last order that did, from 1
    std::uint64_t loaded = 0;            // the same for what went to the texture memory
    std::uint64_t looked_at = 0;         // the number of the last look
  };
  static constexpr std::uint64_t kEnd = std::uint64_t{1} << 24;
  struct Range {
    std::uint64_t from = 0, to = 0; // may go past the end of the addresses, where they begin again
    bool wraps() const { return to > kEnd; }
    bool meets(const Range& other) const { return from < other.to && other.from < to; }
  };
  // Colours or depths that were drawn on since the threads last met. With the same beginning and the same length of its
  // lines, a line is always the same thread's.
  struct Picture {
    std::uint64_t which = 0;
    Range range;
  };

  void wait_for(std::uint64_t order) const {
    for (unsigned index = 0; index < threads_; ++index) {
      if (order > workers_[index]->done()) {
        publish();
        workers_[index]->settle(order);
      }
    }
  }
  void wait_for_look(const Page& page) const {
    if (page.looked_at > looks_->done()) {
      looks_->settle(page.looked_at);
    }
  }
  void publish() const {
    for (unsigned index = 0; index < threads_; ++index) {
      workers_[index]->publish();
    }
  }
  // A full queue waits until half of it is done, which never takes a meeting that the others don't know of yet.
  void push(const Order& order) {
    ++given_;
    for (unsigned index = 0; index < threads_; ++index) {
      workers_[index]->push(order);
    }
  }
  void meet() {
    if (threads_ > 1 && met_at_ != given_) {
      push({{}, Order::kMeet});
      met_at_ = given_;
    }
    pictures_count_ = 0;
  }
  void end_threads() {
    settle(); // none may wait for one that has ended
    looks_ = nullptr;
    for (auto& worker : workers_) {
      worker = nullptr;
    }
    threads_ = 0;
    met_ = 0;
    given_ = met_at_ = looks_given_ = 0;
    pictures_count_ = 0;
    pages_.fill({});
  }
  void share_lines() {
    for (unsigned index = 0; index < kMostThreads; ++index) {
      software_[index].share_lines(threads_ == 0 ? 0 : index, std::max(threads_, 1U));
    }
  }

  template <class See>
  void each_page(Range range, See see) {
    if (range.to <= range.from) {
      return;
    }
    const auto last = std::min((range.to - 1) >> kPageShift, (range.from >> kPageShift) + kPageMask);
    for (auto page = range.from >> kPageShift; page <= last; ++page) {
      see(pages_[page & kPageMask]);
    }
  }

  void load(const Command& command, unsigned opcode) {
    const auto word = command.words[0];
    const auto field = [&](unsigned at) { return word >> at & 4095; };
    const auto image = state_[0x3d];
    const auto size = image >> 51 & 3;
    const unsigned quarter = opcode == 0x33 ? 0 : 2; // a block counts whole texels and has one line
    const auto left = field(44) >> quarter, right = field(12) >> quarter;
    const auto top = field(32) >> quarter, bottom = opcode == 0x33 ? top : field(0) >> quarter;
    Range range;
    if (size != 0 && right >= left && bottom >= top) {
      const auto width = (image >> 32 & 1023) + 1;
      const auto at = [&](std::uint64_t row, std::uint64_t texel) {
        return (image & 0xffffff) + ((row * width + texel) << (size - 1));
      };
      // Whole doublewords, and a palette's entries may begin at an odd address.
      range = {at(top, left), at(bottom, right + 1) + 16};
    }
    if (range.wraps() || std::any_of(pictures_.begin(), pictures_.begin() + pictures_count_,
                                     [&](const Picture& picture) { return picture.range.meets(range); })) {
      meet();
    }
    push({command, Order::kCommand});
    each_page(range, [&](Page& page) { page.read = page.loaded = given_; });
    if (range.wraps()) {
      meet();
    }
    publish();
  }

  void draw(const Command& command, unsigned opcode) {
    const auto word = command.words[0];
    const auto image = state_[0x3f], scissor = state_[0x2d], modes = state_[0x2f];
    const bool triangle = opcode < 16;
    const int first_line = triangle ? signed_field(word, 14) : static_cast<int>(word & 4095);
    const int last_line = triangle ? signed_field(word >> 32, 14) : static_cast<int>(word >> 32 & 4095) | 3;
    const int top = std::max({0, first_line >> 2, static_cast<int>(scissor >> 34 & 1023)});
    const int bottom = std::min((last_line + 3) >> 2, (static_cast<int>(scissor & 4095) + 3) >> 2);
    const auto size = image >> 51 & 3;
    if (size == 0 || top >= bottom) {
      push({command, Order::kCommand}); // it still changes the noise
      return;
    }
    const auto width = (image >> 32 & 1023) + 1;
    const auto right = ((scissor >> 12 & 4095) + 3) >> 2;
    const auto first = static_cast<std::uint64_t>(top) * width;
    const auto last = static_cast<std::uint64_t>(bottom - 1) * width + right + 1;
    const auto colour = image & 0xffffff, depth = state_[0x3e] & 0xffffff;
    const bool tests = (modes & 48) != 0, deepens = (modes & 32) != 0;
    const Range colours{colour + (first << (size - 1)), colour + (last << (size - 1))};
    const Range depths = tests ? Range{depth + first * 2, depth + last * 2} : Range{};
    const Picture colour_picture{colour << 16 | width << 4 | size, colours};
    const Picture depth_picture{depth << 16 | width << 4 | 2, depths};

    // Lines that run into the next, or share a byte of the hidden bits with it, can't be shared out.
    const auto apart = [&](std::uint64_t begin, std::uint64_t bytes) { return (begin & 7) == 0 && (bytes & 7) == 0; };
    const bool alone = right > width || !apart(colour, width << (size - 1)) || (tests && !apart(depth, width * 2)) ||
                       colours.wraps() || depths.wraps() ||
                       (colour_picture.which != depth_picture.which && colours.meets(depths));
    if (alone || !fits(colour_picture) || (tests && !fits(depth_picture))) {
      meet();
    }
    const auto claim = [&](bool writes) {
      return [this, writes](Page& page) {
        if (writes) {
          wait_for_look(page);
          page.written = given_ + 1;
        } else {
          page.read = given_ + 1;
        }
      };
    };
    each_page(colours, claim(true));
    each_page(depths, claim(deepens));
    push({command, alone ? Order::kAlone : Order::kCommand});
    if (alone) {
      meet();
    } else {
      drawn_on(colour_picture);
      if (tests) {
        drawn_on(depth_picture);
      }
    }
    publish();
  }

  // Whether the threads can draw on it without meeting first.
  bool fits(const Picture& picture) {
    bool fits = pictures_count_ + 2 <= pictures_.size();
    for (unsigned index = 0; index < pictures_count_; ++index) {
      fits = fits && (pictures_[index].which == picture.which || !pictures_[index].range.meets(picture.range));
    }
    each_page(picture.range, [&](const Page& page) { fits = fits && page.loaded <= met_at_; });
    return fits;
  }
  void drawn_on(const Picture& picture) {
    for (unsigned index = 0; index < pictures_count_; ++index) {
      auto& known = pictures_[index];
      if (known.which == picture.which) {
        known.range = {std::min(known.range.from, picture.range.from), std::max(known.range.to, picture.range.to)};
        return;
      }
    }
    pictures_[pictures_count_++] = picture;
  }

  std::array<Software, kMostThreads> software_; // the first does everything where there are no threads
  // The registers that say where a command draws, as the renderers will have them.
  std::array<std::uint64_t, 64> state_{};
  std::uint64_t given_ = 0; // orders
  std::uint64_t looks_given_ = 0;
  std::uint64_t met_at_ = 0; // the last order after which the threads had met
  std::array<Page, kPages> pages_{};
  std::array<Picture, 8> pictures_{};
  unsigned pictures_count_ = 0;
  std::atomic<std::uint64_t> met_{0}; // threads at all meetings so far
  unsigned threads_ = 0;
  Workers workers_;
  std::unique_ptr<Looks> looks_;
};

} // namespace vitrine::devices::n64_rdp
