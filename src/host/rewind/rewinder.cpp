// SPDX-License-Identifier: MIT AND GPL-3.0-or-later
// Copyright (c) BizHawk team
// Derived from: BizHawk @ b30494f03b src/BizHawk.Client.Common/rewind/ZwinderBuffer.cs, Zwinder.cs (design)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#include "host/rewind/rewinder.h"

#include "host/state/codec.h"

#include <zstd.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>

namespace vitrine::host {

Rewinder::Rewinder(RewindConfig config) : config_(config), ring_(config.buffer_bytes) {}

std::uint32_t Rewinder::interval() const {
  settle();
  if (config_.fixed_interval != 0) {
    return config_.fixed_interval;
  }
  if (last_state_size_ == 0) {
    return cost_interval_;
  }
  const std::size_t states_that_fit = std::max<std::size_t>(ring_.size() / last_state_size_, 1);
  const auto by_size = static_cast<std::uint32_t>((config_.target_frames + states_that_fit - 1) / states_that_fit);
  return std::max(by_size, cost_interval_);
}

void Rewinder::note_capture_cost(double seconds, double frame_seconds) {
  if (config_.max_capture_share <= 0 || frame_seconds <= 0 || seconds < 0) {
    return;
  }
  // smoothed, so one slow capture (a page fault, the system busy) doesn't swing the interval
  capture_seconds_ = capture_seconds_ == 0 ? seconds : capture_seconds_ * 0.75 + seconds * 0.25;
  double frames = capture_seconds_ / (config_.max_capture_share * frame_seconds);
  if (aside_ != nullptr && aside_->idle() && config_.max_aside_share > 0) {
    aside_frames_ = aside_seconds_ / (config_.max_aside_share * frame_seconds);
  }
  frames = std::max(frames, aside_frames_);
  cost_interval_ = static_cast<std::uint32_t>(std::clamp(std::ceil(frames), 1.0, 600.0));
}

bool Rewinder::should_capture(std::uint64_t frame) const {
  if (aside_ != nullptr && config_.fixed_interval == 0 && !aside_->idle()) {
    return false;
  }
  settle();
  if (entries_.empty() || frame < entries_.back().frame) {
    return true;  // first state, or an earlier frame: a new timeline
  }
  if (frame == entries_.back().frame) {
    return false;  // already have it (e.g. just rewound to it)
  }
  return frame - entries_.back().frame >= std::uint64_t{std::max<std::uint32_t>(interval(), 1)} * interval_scale_;
}

void Rewinder::clear() {
  settle();
  entries_.clear();
  used_ = 0;
}

void Rewinder::drop_from(std::uint64_t frame) {
  while (!entries_.empty() && entries_.back().frame >= frame) {
    used_ -= entries_.back().size;
    entries_.pop_back();
  }
}

void Rewinder::write_ring(std::size_t at, std::span<const std::byte> data) {
  const std::size_t first = std::min(data.size(), ring_.size() - at);
  std::memcpy(ring_.data() + at, data.data(), first);
  if (first < data.size()) {
    std::memcpy(ring_.data(), data.data() + first, data.size() - first);
  }
}

void Rewinder::read_ring(const Entry& e, std::vector<std::byte>& out) const {
  out.resize(e.size);
  const std::size_t first = std::min(e.size, ring_.size() - e.start);
  std::memcpy(out.data(), ring_.data() + e.start, first);
  if (first < e.size) {
    std::memcpy(out.data() + first, ring_.data(), e.size - first);
  }
}

void Rewinder::capture(std::uint64_t frame, std::span<const std::byte> state) {
  settle();
  store(frame, state);
}

void Rewinder::capture(std::uint64_t frame, std::vector<std::byte>& state) {
  using Worker = OrderedWorker<Job, Pack>;
  settle();
  if (!config_.compress || state.size() < config_.aside_bytes || !Worker::worthwhile()) {
    store(frame, state);
    return;
  }
  if (aside_ == nullptr) {
    aside_ = std::make_unique<Worker>(Pack{this});
  }
  given_.swap(state);
  aside_->push({frame});
  aside_->publish();
}

void Rewinder::store_aside(std::uint64_t frame) {
  const auto started = std::chrono::steady_clock::now();
  store(frame, given_);
  const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();
  aside_seconds_ = aside_seconds_ == 0 ? seconds : aside_seconds_ * 0.75 + seconds * 0.25;
}

void Rewinder::store(std::uint64_t frame, std::span<const std::byte> state) {
  drop_from(frame);

  std::span<const std::byte> data = state;
  if (config_.compress) {
    scratch_.resize(ZSTD_compressBound(state.size()));
    const std::size_t n = ZSTD_compress(scratch_.data(), scratch_.size(), state.data(), state.size(), 1);
    if (ZSTD_isError(n) != 0) {
      return;  // keep running without this state rather than fail the frame
    }
    data = std::span<const std::byte>(scratch_.data(), n);
  }
  last_state_size_ = data.size();
  if (data.size() > ring_.size()) {
    return;  // a single state larger than the whole buffer: rewind is not possible
  }
  while (ring_.size() - used_ < data.size()) {  // evict the oldest until it fits
    used_ -= entries_.front().size;
    entries_.pop_front();
  }
  const std::size_t at = entries_.empty() ? 0 : (entries_.back().start + entries_.back().size) % ring_.size();
  write_ring(at, data);
  entries_.push_back({at, data.size(), frame});
  used_ += data.size();
}

std::span<const std::byte> Rewinder::newest_before(std::uint64_t before, std::uint64_t* frame) {
  settle();
  drop_from(before);
  if (entries_.empty()) {
    return {};
  }
  const Entry& e = entries_.back();
  if (frame != nullptr) {
    *frame = e.frame;
  }
  if (!config_.compress) {
    read_ring(e, out_);
    return out_;
  }
  read_ring(e, scratch_);
  zstd_decompress_into(scratch_, out_);
  return out_;
}

} // namespace vitrine::host
