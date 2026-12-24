// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "host/media/desk/open_medium.h"
#include "media/look/byte_search.h"

#include <array>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace vitrine::host {

// The bytes of a disk, of a file on it or of a tape's block, looked at and changed. What is typed is kept here until
// apply() makes it a change of the image, which undo takes back and Save writes.
class BytePage {
public:
  static constexpr std::uint64_t kWide = 16; // bytes a row

  enum class What : std::uint8_t { Disk, File, Block, Image };
  enum class Mark : std::uint8_t { None, Picked, Cursor, Changed, ChangedCursor };
  struct Row {
    std::uint64_t at = 0;
    int count = 0;
    std::array<std::uint8_t, kWide> bytes{};
    std::array<Mark, kWide> marks{};
  };

  // Each throws std::runtime_error if there is nothing to show. The disk: its sectors in their order. The image: the
  // file as it is, for what has no sectors.
  static BytePage of_disk(std::shared_ptr<OpenMedium> open);
  static BytePage of_file(std::shared_ptr<OpenMedium> open, std::size_t volume, std::string path);
  static BytePage of_block(std::shared_ptr<OpenMedium> open, std::size_t block);

  [[nodiscard]] What what() const { return what_; }
  [[nodiscard]] const std::string& title() const { return title_; }
  [[nodiscard]] std::uint64_t size() const { return source_->size(); }
  [[nodiscard]] std::uint64_t cursor() const { return cursor_; }
  [[nodiscard]] std::pair<std::uint64_t, std::uint64_t> picked() const; // the first, and how many
  [[nodiscard]] bool can_change() const { return why_not_.empty(); }
  [[nodiscard]] const std::string& why_not() const { return why_not_; }

  void set_rows(int rows);                // how many are shown at once
  void go(std::uint64_t at, bool extend); // the cursor there, in sight
  void pick(std::uint64_t at, std::uint64_t count);
  void scroll(std::int64_t rows);                  // the sight only
  void scroll_to(double part);                     // 0 is the start, 1 the end
  bool key(std::string_view name);                 // moves and hex digits; false: it does nothing here
  void write(std::span<const std::uint8_t> bytes); // from the cursor, which goes past them. Throws past the end
  void fill(std::uint8_t value);                   // what is picked

  [[nodiscard]] std::size_t waiting() const { return typed_.size(); } // bytes typed and not applied
  void apply();                                                       // throws std::runtime_error, and keeps them
  void forget() { typed_.clear(); }
  void read_again(); // after the image changed: an undo, a save. Throws if what it showed is gone

  [[nodiscard]] std::uint8_t at(std::uint64_t place) const; // with what was typed
  [[nodiscard]] std::vector<Row> rows() const;
  [[nodiscard]] double top_part() const; // how far down the sight is, from 0 to 1
  // The next place of `pattern` after the cursor, or before it, round the end; it is picked. False: there is none.
  bool find(const media::SearchPattern& pattern, bool backwards);
  [[nodiscard]] std::vector<std::string> about_cursor() const; // the numbers and characters there

private:
  BytePage() = default;
  void show_cursor();
  void type(int digit);

  What what_ = What::Disk;
  std::shared_ptr<OpenMedium> open_;
  std::size_t volume_ = 0, block_ = 0;
  std::string path_, title_, why_not_;
  std::shared_ptr<const media::Source> source_;
  std::map<std::uint64_t, std::uint8_t> typed_;
  std::uint64_t cursor_ = 0, anchor_ = 0, top_ = 0; // `top_`: the first row in sight
  std::uint64_t shown_ = 24;                        // rows
  bool low_ = false;                                // the next digit is the byte's second
};

} // namespace vitrine::host
