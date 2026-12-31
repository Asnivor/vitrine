// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine::emu {

// A media slot's queue (docs/media-queue.md): every medium added, in order, and which one is in.
// The core keeps what it needs for each entry in `T` (parsed tape blocks, a disk with its writes);
// loading and unloading the machine's drive is the core's job.
template <class T>
class MediaQueue {
public:
  struct Entry {
    std::string name;
    std::uint64_t hash = 0;  // identifies the medium in savestates
    T value;
    std::uint64_t former = 0; // what identified it in the states of earlier versions, if that was another
  };

  [[nodiscard]] const std::vector<Entry>& entries() const { return entries_; }
  [[nodiscard]] std::vector<Entry>& entries() { return entries_; }
  [[nodiscard]] std::size_t size() const { return entries_.size(); }
  [[nodiscard]] std::optional<std::size_t> current() const { return current_; }
  [[nodiscard]] Entry* current_entry() { return current_ ? &entries_[*current_] : nullptr; }
  [[nodiscard]] const Entry* current_entry() const { return current_ ? &entries_[*current_] : nullptr; }
  [[nodiscard]] std::vector<std::string> names() const {
    std::vector<std::string> out;
    for (const auto& e : entries_) {
      out.push_back(e.name);
    }
    return out;
  }

  std::size_t add(std::string name, std::uint64_t hash, T value, std::uint64_t former = 0) {
    dropped_.clear();
    entries_.push_back({std::move(name), hash, std::move(value), former != 0 ? former : hash});
    return entries_.size() - 1;
  }
  // The caller has unloaded the entry if it was in.
  void remove(std::size_t index) {
    if (index >= entries_.size()) {
      return;
    }
    dropped_.clear();
    entries_.erase(entries_.begin() + static_cast<std::ptrdiff_t>(index));
    if (current_ && *current_ == index) {
      current_.reset();
    } else if (current_ && *current_ > index) {
      --*current_;
    }
  }
  void set_current(std::optional<std::size_t> index) {
    current_ = index && *index < entries_.size() ? index : std::nullopt;
  }
  // The neighbouring entry, wrapping round (the machine's Insert Next/Previous controls).
  [[nodiscard]] std::optional<std::size_t> neighbour(bool next) const {
    if (entries_.empty()) {
      return std::nullopt;
    }
    if (!current_) {
      return next ? 0 : entries_.size() - 1;
    }
    return next ? (*current_ + 1) % entries_.size() : (*current_ + entries_.size() - 1) % entries_.size();
  }

  // The queue's identity (each entry's hash) and which entry is in. A state saved with fewer entries
  // loads if they match the first of these (a state from before a medium was added: the later
  // entries go, as the timeline moves back); anything else is refused. The caller loads the drive
  // afterwards if `current` changed.
  void sync_state(StateArchive& ar, std::string_view what) {
    auto count = static_cast<std::uint32_t>(entries_.size());
    ar.sync("count", count);
    // entries an earlier load dropped come back if this state has them (restoring a backup)
    while (ar.is_reading() && count > entries_.size() && !dropped_.empty()) {
      entries_.push_back(std::move(dropped_.back()));
      dropped_.pop_back();
    }
    if (ar.is_reading() && count > entries_.size()) {
      throw StateError("state: " + std::string(what) + ": the state was saved with " + std::to_string(count) +
                       " media in the queue, and there are " + std::to_string(entries_.size()) + " now");
    }
    for (std::uint32_t i = 0; i < count; ++i) {
      auto hash = entries_[i].hash;
      ar.sync("hash", hash);
      if (ar.is_reading() && hash != entries_[i].hash && hash != entries_[i].former) {
        throw StateError("state: " + std::string(what) + ": the state was saved with different media (entry " +
                         std::to_string(i + 1) + ", " + entries_[i].name + ")");
      }
    }
    while (ar.is_reading() && count < entries_.size()) {
      dropped_.push_back(std::move(entries_.back()));
      entries_.pop_back();
    }
    std::int32_t in = current_ ? static_cast<std::int32_t>(*current_) : -1;
    ar.sync("current", in);
    if (ar.is_reading()) {
      set_current(in >= 0 ? std::optional<std::size_t>(static_cast<std::size_t>(in)) : std::nullopt);
    }
  }

private:
  std::vector<Entry> entries_;
  std::vector<Entry> dropped_;  // dropped by the last loads, newest first
  std::optional<std::size_t> current_;
};

} // namespace vitrine::emu
