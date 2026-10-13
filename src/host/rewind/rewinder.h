// SPDX-License-Identifier: MIT AND GPL-3.0-or-later
// Copyright (c) BizHawk team
// Derived from: BizHawk src/BizHawk.Client.Common/rewind/ZwinderBuffer.cs, Zwinder.cs (design)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <deque>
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
};

// BizHawk's rewind buffer (plan §8.2): states in one byte ring, oldest evicted first. The capture
// interval adapts so the ring covers about `target_frames` of play:
//   interval = ceil(target_frames / (buffer_bytes / last_state_size))
// so small states are captured every frame and huge ones less often.
//
// Frames are the core's frame counter *before* the frame ran (Session captures before running).
class Rewinder {
public:
  explicit Rewinder(RewindConfig config = {});

  [[nodiscard]] bool should_capture(std::uint64_t frame) const;
  // Stores a state taken at `frame`. A frame at or before the newest stored one means the timeline
  // changed (a load, a rewind): newer states are dropped first.
  void capture(std::uint64_t frame, std::span<const std::byte> state);

  // The newest state whose frame is below `before`, dropping everything newer. The span is valid
  // until the next call. Empty if nothing qualifies.
  [[nodiscard]] std::span<const std::byte> newest_before(std::uint64_t before, std::uint64_t* frame = nullptr);

  void clear();

  [[nodiscard]] std::size_t count() const { return entries_.size(); }
  [[nodiscard]] std::size_t used_bytes() const { return used_; }
  [[nodiscard]] std::uint32_t interval() const;
  // Captures are this many times further apart than interval() (1: as configured). A frontend
  // running faster than real time sets its speed here, so the buffer keeps covering the same span of
  // wall-clock time and capturing costs no more per second than at normal speed.
  void set_interval_scale(std::uint32_t scale) { interval_scale_ = std::max<std::uint32_t>(scale, 1); }
  [[nodiscard]] std::uint32_t interval_scale() const { return interval_scale_; }
  [[nodiscard]] std::uint64_t oldest_frame() const { return entries_.empty() ? 0 : entries_.front().frame; }
  [[nodiscard]] std::uint64_t newest_frame() const { return entries_.empty() ? 0 : entries_.back().frame; }

private:
  struct Entry {
    std::size_t start;
    std::size_t size;
    std::uint64_t frame;
  };

  void drop_from(std::uint64_t frame);  // removes entries with frame >= `frame`
  void write_ring(std::size_t at, std::span<const std::byte> data);
  void read_ring(const Entry& e, std::vector<std::byte>& out) const;

  RewindConfig config_;
  std::vector<std::byte> ring_;
  std::deque<Entry> entries_;
  std::size_t used_ = 0;
  std::size_t last_state_size_ = 0;
  std::uint32_t interval_scale_ = 1;
  std::vector<std::byte> scratch_;
  std::vector<std::byte> out_;
};

} // namespace vitrine::host
