// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "host/media/desk/byte_page.h"

#include <algorithm>
#include <format>
#include <stdexcept>

namespace vitrine::host {

BytePage BytePage::of_disk(std::shared_ptr<OpenMedium> open) {
  BytePage page;
  page.open_ = std::move(open);
  page.what_ = page.open_->medium().sectors != nullptr ? What::Disk : What::Image;
  page.read_again();
  return page;
}

BytePage BytePage::of_file(std::shared_ptr<OpenMedium> open, std::size_t volume, std::string path) {
  BytePage page;
  page.what_ = What::File;
  page.open_ = std::move(open);
  page.volume_ = volume;
  page.path_ = std::move(path);
  page.read_again();
  return page;
}

BytePage BytePage::of_block(std::shared_ptr<OpenMedium> open, std::size_t block) {
  BytePage page;
  page.what_ = What::Block;
  page.open_ = std::move(open);
  page.block_ = block;
  page.read_again();
  return page;
}

void BytePage::read_again() {
  const auto& m = open_->medium();
  std::shared_ptr<const media::Source> source;
  std::string title, why_not;
  if (what_ == What::Disk) {
    source = m.sectors;
    title = m.name;
    if (open_->disk() == nullptr) {
      why_not = open_->why_not();
    } else {
      source = open_->medium().sectors; // which is the one that is changed from now on
    }
  } else if (what_ == What::Image) {
    if (m.data == nullptr) {
      throw std::runtime_error("it is too large to be looked at like this");
    }
    source = std::make_shared<media::MemorySource>(*m.data);
    title = m.name;
    why_not = "this kind of file can't be changed here";
  } else if (what_ == What::File) {
    const auto* files = open_->files(volume_);
    const auto entry = files != nullptr ? media::find_file(*files, path_) : std::nullopt;
    if (!entry || entry->folder) {
      throw std::runtime_error("\"" + path_ + "\" isn't on it any more");
    }
    auto data = files->read(*entry);
    source = std::make_shared<media::MemorySource>(std::move(data.bytes), std::move(data.bad));
    title = path_;
    if (open_->disk() == nullptr) {
      why_not =
          open_->tape() != nullptr ? "a tape is changed by its blocks: look at the bytes of one" : open_->why_not();
    } else if (!open_->disk()->can_change(volume_)) {
      why_not = "files of this kind of disk can't be changed yet; its sectors can";
    }
  } else {
    auto* tape = open_->tape();
    if (tape == nullptr || block_ >= tape->size()) {
      throw std::runtime_error("the block isn't there any more");
    }
    const auto& piece = tape->piece(block_);
    const auto info = media::describe(piece);
    if (info.size == 0) {
      throw std::runtime_error("there are no bytes in this block");
    }
    const auto from = piece.raw.begin() + static_cast<std::ptrdiff_t>(info.at);
    source = std::make_shared<media::MemorySource>(
        std::vector<std::uint8_t>(from, from + static_cast<std::ptrdiff_t>(info.size)));
    title = std::format("Block {}: {}", block_ + 1, info.name);
  }
  if (source == nullptr || source->size() == 0) {
    throw std::runtime_error("there is nothing in it");
  }
  source_ = std::move(source);
  title_ = std::move(title);
  why_not_ = std::move(why_not);
  cursor_ = std::min(cursor_, size() - 1);
  anchor_ = std::min(anchor_, size() - 1);
  std::erase_if(typed_, [&](const auto& t) { return t.first >= size(); });
}

std::pair<std::uint64_t, std::uint64_t> BytePage::picked() const {
  const auto first = std::min(cursor_, anchor_);
  return {first, std::max(cursor_, anchor_) - first + 1};
}

void BytePage::set_rows(int rows) { shown_ = static_cast<std::uint64_t>(std::clamp(rows, 4, 200)); }

void BytePage::show_cursor() {
  const auto row = cursor_ / kWide;
  if (row < top_) {
    top_ = row;
  } else if (row >= top_ + shown_) {
    top_ = row - shown_ + 1;
  }
}

void BytePage::go(std::uint64_t at, bool extend) {
  cursor_ = std::min(at, size() - 1);
  if (!extend) {
    anchor_ = cursor_;
  }
  low_ = false;
  show_cursor();
}

void BytePage::pick(std::uint64_t at, std::uint64_t count) {
  go(at + (count > 0 ? count - 1 : 0), false); // the end of it in sight, then its start
  anchor_ = cursor_;
  go(at, true);
  if (const auto row = cursor_ / kWide; row == top_ && row > 2) {
    top_ -= 2; // with a little of what comes before
  }
}

void BytePage::scroll(std::int64_t rows) {
  const auto all = (size() + kWide - 1) / kWide;
  const auto most = static_cast<std::int64_t>(all > shown_ ? all - shown_ : 0);
  top_ = static_cast<std::uint64_t>(std::clamp<std::int64_t>(static_cast<std::int64_t>(top_) + rows, 0, most));
}

void BytePage::scroll_to(double part) {
  const auto all = static_cast<double>((size() + kWide - 1) / kWide);
  top_ = 0;
  scroll(static_cast<std::int64_t>(std::clamp(part, 0.0, 1.0) * all - static_cast<double>(shown_) / 2));
}

double BytePage::top_part() const {
  const auto all = (size() + kWide - 1) / kWide;
  return all <= shown_ ? 0.0 : static_cast<double>(top_) / static_cast<double>(all - shown_);
}

std::uint8_t BytePage::at(std::uint64_t place) const {
  if (const auto it = typed_.find(place); it != typed_.end()) {
    return it->second;
  }
  std::uint8_t b = 0;
  (void)source_->read(place, std::span(&b, 1));
  return b;
}

void BytePage::type(int digit) {
  const auto old = at(cursor_);
  typed_[cursor_] = static_cast<std::uint8_t>(low_ ? (old & 0xF0) | digit : digit << 4 | (old & 0x0F));
  anchor_ = cursor_;
  if (low_) {
    go(cursor_ + 1, false);
  } else {
    low_ = true;
    show_cursor();
  }
}

bool BytePage::key(std::string_view name) {
  const bool extend = name.starts_with("Shift+");
  const auto plain = extend ? name.substr(6) : name;
  const auto page = shown_ * kWide;
  const auto back = [&](std::uint64_t by) { go(cursor_ >= by ? cursor_ - by : cursor_ % kWide, extend); };
  const auto on = [&](std::uint64_t by) {
    if (cursor_ + by < size()) {
      go(cursor_ + by, extend);
    } else if (by == 1 || by == page) {
      go(size() - 1, extend);
    }
  };
  if (plain == "Left") {
    back(cursor_ == 0 ? 0 : 1);
  } else if (plain == "Right") {
    on(1);
  } else if (plain == "Up") {
    back(kWide);
  } else if (plain == "Down") {
    on(kWide);
  } else if (plain == "PageUp") {
    back(page);
  } else if (plain == "PageDown") {
    on(page);
  } else if (plain == "Home") {
    go(cursor_ - cursor_ % kWide, extend);
  } else if (plain == "End") {
    go(cursor_ - cursor_ % kWide + kWide - 1, extend);
  } else if (name == "Ctrl+Home") {
    go(0, false);
  } else if (name == "Ctrl+End") {
    go(size() - 1, false);
  } else if (name == "Backspace" && !typed_.empty()) { // the byte before gets back what it was
    if (!low_ && cursor_ > 0) {
      go(cursor_ - 1, false);
    }
    low_ = false;
    typed_.erase(cursor_);
  } else if (name.size() == 1 && can_change()) {
    const char c = name.front();
    const int digit = c >= '0' && c <= '9' ? c - '0' : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
    if (digit < 0) {
      return false;
    }
    type(digit);
  } else {
    return false;
  }
  return true;
}

void BytePage::write(std::span<const std::uint8_t> bytes) {
  if (!can_change()) {
    throw std::runtime_error(why_not_);
  }
  const auto from = picked().first;
  if (bytes.size() > size() - from) {
    throw std::runtime_error("that goes past the end");
  }
  for (std::size_t i = 0; i < bytes.size(); ++i) {
    typed_[from + i] = bytes[i];
  }
  go(from + bytes.size(), false);
}

void BytePage::fill(std::uint8_t value) {
  constexpr std::uint64_t kMost = 1u << 20;
  if (!can_change()) {
    throw std::runtime_error(why_not_);
  }
  const auto [from, count] = picked();
  if (count > kMost) {
    throw std::runtime_error("that is more than can be filled at once");
  }
  for (std::uint64_t i = 0; i < count; ++i) {
    typed_[from + i] = value;
  }
}

void BytePage::apply() {
  if (typed_.empty()) {
    return;
  }
  if (!can_change()) {
    throw std::runtime_error(why_not_);
  }
  const auto name = std::format("Change {} byte{} of {}", typed_.size(), typed_.size() == 1 ? "" : "s", title_);
  if (what_ == What::Disk) {
    open_->disk()->step(name, [&] {
      for (auto it = typed_.begin(); it != typed_.end();) { // those side by side together
        const auto from = it->first;
        std::vector<std::uint8_t> run;
        while (it != typed_.end() && it->first == from + run.size()) {
          run.push_back(it->second);
          ++it;
        }
        open_->disk()->write(from, run);
      }
    });
  } else {
    auto bytes = source_->bytes(0, static_cast<std::size_t>(size()));
    if (std::vector<std::uint8_t> sink(bytes.size()); !source_->read(0, sink)) {
      throw std::runtime_error("parts of this file can't be read, so it can't be written again");
    }
    for (const auto& [place, value] : typed_) {
      bytes[static_cast<std::size_t>(place)] = value;
    }
    if (what_ == What::File) {
      open_->disk()->step(name, [&] { open_->disk()->replace(volume_, path_, bytes); });
    } else {
      open_->tape()->step(name, [&] { open_->tape()->set_contents(block_, bytes); });
    }
  }
  typed_.clear();
  low_ = false;
  read_again();
}

std::vector<BytePage::Row> BytePage::rows() const {
  std::vector<Row> out;
  const auto [first, count] = picked();
  for (std::uint64_t r = top_; r < top_ + shown_ && r * kWide < size(); ++r) {
    Row row;
    row.at = r * kWide;
    row.count = static_cast<int>(std::min(kWide, size() - row.at));
    (void)source_->read(row.at, std::span(row.bytes).first(static_cast<std::size_t>(row.count)));
    for (std::size_t i = 0; i < static_cast<std::size_t>(row.count); ++i) {
      const auto place = row.at + i;
      const auto typed = typed_.find(place);
      if (typed != typed_.end()) {
        row.bytes[i] = typed->second;
      }
      row.marks[i] = place == cursor_        ? (typed != typed_.end() ? Mark::ChangedCursor : Mark::Cursor)
                     : typed != typed_.end() ? Mark::Changed
                     : place >= first && place < first + count ? Mark::Picked
                                                               : Mark::None;
    }
    out.push_back(row);
  }
  return out;
}

bool BytePage::find(const media::SearchPattern& pattern, bool backwards) {
  const auto from = picked().first;
  auto hit = media::find_bytes(*source_, pattern, backwards ? from : from + (picked().second > 1 || from != 0 ? 1 : 0),
                               backwards);
  if (!hit) {
    hit = media::find_bytes(*source_, pattern, backwards ? size() : 0, backwards);
  }
  if (!hit) {
    return false;
  }
  pick(hit->at, pattern.size());
  return true;
}

std::vector<std::string> BytePage::about_cursor() const {
  const auto place = picked().first;
  std::array<std::uint32_t, 4> b{};
  for (std::size_t i = 0; i < b.size() && place + i < size(); ++i) {
    b[i] = at(place + i);
  }
  std::vector<std::string> out;
  out.push_back(std::format("&{:X} ({}) of {}", place, place, size()));
  const auto signed_byte = static_cast<int>(b[0]) - (b[0] >= 128 ? 256 : 0);
  out.push_back(std::format("Byte: {}{}, %{:08b}", b[0], b[0] >= 128 ? std::format(" or {}", signed_byte) : "", b[0]));
  if (place + 1 < size()) {
    out.push_back(std::format("Word: {} low byte first, {} high first", b[0] | b[1] << 8, b[0] << 8 | b[1]));
  }
  if (place + 3 < size()) {
    out.push_back(std::format("Long: {} low byte first, {} high first", b[0] | b[1] << 8 | b[2] << 16 | b[3] << 24,
                              b[0] << 24 | b[1] << 16 | b[2] << 8 | b[3]));
  }
  if (const auto count = picked().second; count > 1) {
    out.push_back(std::format("{} bytes picked", count));
  }
  return out;
}

} // namespace vitrine::host
