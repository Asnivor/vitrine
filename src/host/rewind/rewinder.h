// SPDX-License-Identifier: MIT AND GPL-3.0-or-later
// Copyright (c) BizHawk team
// Derived from: BizHawk @ b30494f03b src/BizHawk.Client.Common/rewind/ZwinderBuffer.cs, Zwinder.cs (design)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#pragma once

#include "common/ordered_worker.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <memory>
#include <span>
#include <vector>

namespace vitrine::host {

struct RewindConfig {
  std::size_t buffer_bytes = 256u * 1024 * 1024;
  // Aim to cover this many frames, whatever the state size: the capture interval adapts to it.
  std::uint32_t target_frames = 600;
  // If set, capture exactly every N frames instead.
  std::uint32_t fixed_interval = 0;
  bool compress = true;  // zstd level 1 per state
  // Captures may take at most this share of the machine's frame time (0: no limit). A machine with megabytes of
  // state (an Amiga's 11 MB) captured every frame would otherwise run slower than real time.
  double max_capture_share = 0.1;
  // States of this size and more are compressed by another thread, if the computer has processors to spare, while the
  // machine runs on: for a PlayStation's 4 MB that takes most of a frame.
  std::size_t aside_bytes = 256u * 1024;
  // At most this share of that thread's time.
  double max_aside_share = 0.3;
};

// BizHawk's rewind buffer (plan §8.2): states in one byte ring, oldest evicted first. The capture
// interval adapts so the ring covers about `target_frames` of play:
//   interval = ceil(target_frames / (buffer_bytes / last_state_size))
// so small states are captured every frame and huge ones less often. It is also kept long enough that capturing
// costs at most `max_capture_share` of the frame time (note_capture_cost: how long the last one took).
//
// A large state is packed by a thread of its own. It has the ring and the list of states until it is done, for which
// all functions here wait, but for should_capture: that says no while it works, so that the machine is never held up.
//
// Frames are the core's frame counter *before* the frame ran (Session captures before running).
class Rewinder {
public:
  explicit Rewinder(RewindConfig config = {});
  Rewinder(const Rewinder&) = delete; // its thread knows where it is
  Rewinder& operator=(const Rewinder&) = delete;

  [[nodiscard]] bool should_capture(std::uint64_t frame) const;
  // Stores a state taken at `frame`. A frame at or before the newest stored one means the timeline
  // changed (a load, a rewind): newer states are dropped first.
  void capture(std::uint64_t frame, std::span<const std::byte> state);
  // The same, and takes the buffer for another one, which saves a copy.
  void capture(std::uint64_t frame, std::vector<std::byte>& state);

  // The newest state whose frame is below `before`, dropping everything newer. The span is valid
  // until the next call. Empty if nothing qualifies.
  [[nodiscard]] std::span<const std::byte> newest_before(std::uint64_t before, std::uint64_t* frame = nullptr);

  void clear();

  // How long the last capture took (saving and storing the state), against the machine's frame time, both in seconds.
  // Host timing: it only decides how often states are kept, never what the machine does.
  void note_capture_cost(double seconds, double frame_seconds);

  [[nodiscard]] std::size_t count() const {
    settle();
    return entries_.size();
  }
  [[nodiscard]] std::size_t used_bytes() const {
    settle();
    return used_;
  }
  [[nodiscard]] std::uint32_t interval() const;
  // Captures are this many times further apart than interval() (1: as configured). A frontend
  // running faster than real time sets its speed here, so the buffer keeps covering the same span of
  // wall-clock time and capturing costs no more per second than at normal speed.
  void set_interval_scale(std::uint32_t scale) { interval_scale_ = std::max<std::uint32_t>(scale, 1); }
  [[nodiscard]] std::uint32_t interval_scale() const { return interval_scale_; }
  [[nodiscard]] std::uint64_t oldest_frame() const {
    settle();
    return entries_.empty() ? 0 : entries_.front().frame;
  }
  [[nodiscard]] std::uint64_t newest_frame() const {
    settle();
    return entries_.empty() ? 0 : entries_.back().frame;
  }

private:
  struct Job {
    std::uint64_t frame;
  };
  struct Pack {
    Rewinder* rewinder;
    void operator()(const Job& job) const { rewinder->store_aside(job.frame); }
  };
  struct Entry {
    std::size_t start;
    std::size_t size;
    std::uint64_t frame;
  };

  void settle() const {
    if (aside_ != nullptr) {
      aside_->settle();
    }
  }
  void store(std::uint64_t frame, std::span<const std::byte> state);
  void store_aside(std::uint64_t frame);
  void drop_from(std::uint64_t frame);  // removes entries with frame >= `frame`
  void write_ring(std::size_t at, std::span<const std::byte> data);
  void read_ring(const Entry& e, std::vector<std::byte>& out) const;

  RewindConfig config_;
  std::vector<std::byte> ring_;
  std::deque<Entry> entries_;
  std::size_t used_ = 0;
  std::size_t last_state_size_ = 0;
  double capture_seconds_ = 0;      // smoothed cost of one capture
  std::uint32_t cost_interval_ = 1; // the interval that keeps capturing within max_capture_share
  std::uint32_t interval_scale_ = 1;
  std::vector<std::byte> scratch_;
  std::vector<std::byte> out_;
  std::vector<std::byte> given_;                    // the state that the thread packs
  double aside_seconds_ = 0;                        // smoothed: how long it takes for one
  double aside_frames_ = 0;                         // the interval in frames that keeps it within its share
  std::unique_ptr<OrderedWorker<Job, Pack>> aside_; // last, so that it ends before what it uses
};

} // namespace vitrine::host
