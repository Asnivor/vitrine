// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/shared/serial_file.h"

#include "common/hash.h"

#include <span>
#include <utility>

namespace vitrine::cores {
namespace {

constexpr std::uint8_t kReturn = 0x0D;
constexpr std::uint8_t kLineFeed = 0x0A;
constexpr std::uint8_t kEndOfFile = 0x1A;
constexpr std::uint8_t kXon = 0x11;
constexpr std::uint8_t kXoff = 0x13;

// The text with every line ended the machine's way, and control-Z after the last.
std::vector<std::uint8_t> as_sent(const std::vector<std::uint8_t>& file, SerialFile::LineEnd line_end) {
  std::vector<std::uint8_t> text;
  const auto end_line = [&] {
    text.push_back(kReturn);
    if (line_end == SerialFile::LineEnd::ReturnLineFeed) {
      text.push_back(kLineFeed);
    }
  };
  bool in_line = false;
  for (std::size_t at = 0; at < file.size() && file[at] != kEndOfFile; ++at) {
    const auto byte = file[at];
    if (byte == kLineFeed && at > 0 && file[at - 1] == kReturn) {
      continue; // the line ended with the return before it
    }
    in_line = byte != kReturn && byte != kLineFeed;
    if (in_line) {
      text.push_back(byte);
    } else {
      end_line();
    }
  }
  if (in_line) {
    end_line();
  }
  text.push_back(kEndOfFile);
  return text;
}

} // namespace

std::size_t SerialFile::add(const std::vector<std::uint8_t>& file, std::string name) {
  const auto hash = fnv1a64(std::as_bytes(std::span(file)));
  const auto index = files_.add(std::move(name), hash, as_sent(file, line_end_));
  if (!files_.current()) {
    select(index);
  }
  return index;
}

void SerialFile::select(std::optional<std::size_t> index) {
  files_.set_current(index);
  rewind();
}

void SerialFile::remove(std::size_t index) {
  if (files_.current() == index) {
    select(std::nullopt);
  }
  files_.remove(index);
}

void SerialFile::rewind() {
  position_ = 0;
  open_ = false;
  held_ = false;
}

std::optional<std::uint8_t> SerialFile::next(std::int64_t time, std::int64_t byte_time, std::int64_t settle, bool open,
                                             bool room) {
  const auto* file = files_.current_entry();
  if (open && !open_) {
    due_ = time + (position_ == 0 ? settle : byte_time);
  }
  open_ = open;
  if (file == nullptr || !open || held_ || !room || time < due_ || position_ >= file->value.size()) {
    return std::nullopt;
  }
  due_ = time + byte_time;
  return file->value[position_++];
}

void SerialFile::heard(std::uint8_t value) {
  if (value == kXon || value == kXoff) {
    held_ = value == kXoff;
  }
}

void SerialFile::sync_state(emu::StateArchive& archive) {
  archive.section("serial_file", 1, [&] {
    files_.sync_state(archive, "serial port");
    archive.sync("position", position_);
    archive.sync("due", due_);
    archive.sync("open", open_);
    archive.sync("held", held_);
  });
}

} // namespace vitrine::cores
