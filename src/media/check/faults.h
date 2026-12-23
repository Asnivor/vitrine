// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace vitrine::media {

class EditSource;

// Something wrong with how a disk keeps its files, in words for the user.
struct Fault {
  std::string path;    // the file's or folder's; empty: the disk's own
  std::string what;    // "its chain of clusters loops"
  std::string repair;  // what a repair does about it; empty: nothing can be done
  bool shared = false; // two files have the same part of the disk: one of them has to move (check.cpp does that)
  bool minor = false;  // nothing is lost by it, and many a disk left its maker with it; without a repair it needs none
};

// What a filing system finds while it looks its disk over. With a disk to repair, it puts right what it can as it goes.
class Faults {
public:
  // `disk`: the disk the filing system reads, held in memory; null: it is only looked at.
  explicit Faults(EditSource* disk = nullptr) : disk_(disk) {}

  // Notes a fault. True if the caller is to put it right now, on disk().
  bool add(std::string path, std::string what, std::string repair = {});
  bool add_minor(std::string path, std::string what, std::string repair);
  // One for check.cpp to put right; `repair` empty: it can't be.
  void add_shared(std::string path, std::string what, std::string repair);

  [[nodiscard]] EditSource& disk() const { return *disk_; }
  // Whether anything was put right. What the filing system knows of the disk may then be out of date: the map of what
  // is free waits for the next look.
  [[nodiscard]] bool mended() const { return mended_; }
  [[nodiscard]] const std::vector<Fault>& found() const { return found_; }

private:
  bool note(Fault fault);

  EditSource* disk_;
  bool mended_ = false;
  std::vector<Fault> found_;
};

// Which file each piece of a disk belongs to: its clusters, blocks or sectors.
class BlockUse {
public:
  // `unit`: what the pieces are called, "sector".
  BlockUse(std::uint64_t blocks, std::string unit);

  // The disk's own, never a file's.
  void reserve(std::uint64_t block, std::uint64_t count = 1);
  // False if it is another's already, or not on the disk.
  bool claim(std::uint64_t block, const std::string& path);
  [[nodiscard]] bool is_own(std::uint64_t block) const { return block < owner_.size() && owner_[block] == kOwn; }
  [[nodiscard]] bool taken(std::uint64_t block) const { return block < owner_.size() && owner_[block] != 0; }

  // Notes the files that have the same pieces. `can_move`: whether one of them can be given pieces of its own.
  void note_shared(Faults& faults, bool can_move) const;
  // Compares the disk's own map of what is free with what the files use, from piece `from` up to `to`. True if the
  // caller is to write the map anew now.
  [[nodiscard]] bool compare_map(Faults& faults, std::uint64_t from, std::uint64_t to,
                                 const std::function<bool(std::uint64_t)>& is_free) const;
  // "1 sector", "12 sectors"
  [[nodiscard]] std::string count(std::uint64_t n) const;

private:
  static constexpr std::uint32_t kOwn = 1; // the disk's

  std::string unit_;
  std::vector<std::uint32_t> owner_;                                          // by piece: 0 nobody's, or in names_
  std::vector<std::string> names_;                                            // from kOwn + 1 on
  std::map<std::pair<std::uint32_t, std::uint32_t>, std::uint64_t> shared_{}; // the later and the earlier owner
};

} // namespace vitrine::media
