// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "emu/state_archive.h"

#include <format>

namespace vitrine::emu {

void StateArchive::write_uint(std::uint64_t value, std::size_t bytes) {
  for (std::size_t i = 0; i < bytes; ++i) {
    out_->push_back(static_cast<std::byte>((value >> (8 * i)) & 0xFF));
  }
}

void StateArchive::require(std::size_t bytes, std::string_view name) const {
  if (pos_ + bytes > in_.size()) {
    fail(name, "unexpected end of state data");
  }
  if (!sections_.empty() && pos_ + bytes > sections_.back().start) {
    fail(name, "read past the end of the section");
  }
}

std::uint64_t StateArchive::read_uint(std::size_t bytes, std::string_view name) {
  require(bytes, name);
  std::uint64_t value = 0;
  for (std::size_t i = 0; i < bytes; ++i) {
    value |= static_cast<std::uint64_t>(in_[pos_ + i]) << (8 * i);
  }
  pos_ += bytes;
  return value;
}

void StateArchive::write_text_line(std::string_view name, std::string_view value) {
  text_->append(sections_.size() * 2, ' ');
  text_->append(name);
  text_->push_back(' ');
  text_->append(value);
  text_->push_back('\n');
}

std::string StateArchive::context(std::string_view name) const {
  std::string where;
  for (const auto& s : sections_) {
    where += s.tag;
    where += '/';
  }
  where += name;
  return where;
}

void StateArchive::fail(std::string_view name, std::string_view what) const {
  throw StateError(std::format("state {}: {}", context(name), what));
}

void StateArchive::sync(std::string_view name, std::string& value) {
  switch (mode_) {
  case Mode::Write:
    write_uint(value.size(), 4);
    for (const char c : value) {
      out_->push_back(static_cast<std::byte>(c));
    }
    break;
  case Mode::Read: {
    const auto len = static_cast<std::size_t>(read_uint(4, name));
    require(len, name);
    value.assign(reinterpret_cast<const char*>(in_.data() + pos_), len);
    pos_ += len;
    break;
  }
  case Mode::Text: write_text_line(name, '"' + value + '"'); break;
  }
}

void StateArchive::sync_vector(std::string_view name, std::vector<std::uint8_t>& values) {
  if (mode_ == Mode::Read) {
    const auto len = static_cast<std::size_t>(read_uint(4, name));
    require(len, name);
    values.resize(len);
    pos_ -= 4;  // re-read the length through sync_array, which also validates it
  }
  sync_array(name, std::span<std::uint8_t>(values));
}

void StateArchive::begin_section(std::string_view tag, std::uint16_t version) {
  switch (mode_) {
  case Mode::Write: {
    if (tag.size() > 255) {
      fail(tag, "section tag longer than 255 bytes");
    }
    write_uint(tag.size(), 1);
    for (const char c : tag) {
      out_->push_back(static_cast<std::byte>(c));
    }
    write_uint(version, 2);
    sections_.push_back({std::string(tag), version, out_->size()});
    write_uint(0, 4);  // payload length, patched in end_section()
    break;
  }
  case Mode::Read: {
    const auto tag_len = static_cast<std::size_t>(read_uint(1, tag));
    require(tag_len, tag);
    const std::string_view found(reinterpret_cast<const char*>(in_.data() + pos_), tag_len);
    if (found != tag) {
      fail(tag, std::format("expected section '{}' but found '{}'", tag, found));
    }
    pos_ += tag_len;
    const auto stored_version = static_cast<std::uint16_t>(read_uint(2, tag));
    if (stored_version > version) {
      fail(tag, std::format("section version {} is newer than this build supports ({})", stored_version, version));
    }
    const auto len = static_cast<std::size_t>(read_uint(4, tag));
    require(len, tag);
    sections_.push_back({std::string(tag), stored_version, pos_ + len});
    break;
  }
  case Mode::Text:
    text_->append(sections_.size() * 2, ' ');
    *text_ += std::format("[{} v{}]\n", tag, version);
    sections_.push_back({std::string(tag), version, 0});
    break;
  }
}

void StateArchive::end_section() {
  const OpenSection s = sections_.back();
  switch (mode_) {
  case Mode::Write: {
    const std::size_t len = out_->size() - s.start - 4;
    for (std::size_t i = 0; i < 4; ++i) {
      (*out_)[s.start + i] = static_cast<std::byte>((len >> (8 * i)) & 0xFF);
    }
    sections_.pop_back();
    break;
  }
  case Mode::Read:
    if (pos_ != s.start) {
      fail("", std::format("{} unread bytes at end of section", s.start - pos_));
    }
    sections_.pop_back();
    break;
  case Mode::Text:
    sections_.pop_back();
    text_->append(sections_.size() * 2, ' ');
    *text_ += std::format("[/{}]\n", s.tag);
    break;
  }
}

std::uint16_t StateArchive::section_version() const { return sections_.empty() ? 0 : sections_.back().version; }

void StateArchive::finish() const {
  if (mode_ == Mode::Read && pos_ != in_.size()) {
    throw StateError(std::format("state: {} unread bytes after the last section", in_.size() - pos_));
  }
}

} // namespace vitrine::emu
