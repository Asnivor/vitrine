// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/m100/serial_computer.h"

#include "cores/m100/nec_basic.h"

#include <algorithm>
#include <array>

namespace vitrine::cores::m100 {
namespace {

constexpr std::uint8_t kReturn = 0x0D;
constexpr std::uint8_t kLineFeed = 0x0A;
constexpr std::uint8_t kEndOfFile = 0x1A;
constexpr std::uint8_t kXon = 0x11;
constexpr std::uint8_t kXoff = 0x13;
constexpr int kClocksPerByte = 16 * 11; // with its start bit, and two at the end to be safe

constexpr std::uint8_t kFirstToken = 0x80;
constexpr std::uint8_t kData = 0x83;
constexpr std::uint8_t kRem = 0x8E;
constexpr std::uint8_t kElse = 0x91;
constexpr std::uint8_t kQuoteRem = 0xFF;
constexpr std::uint16_t kWordsAt = 0x0080; // in every one of these ROMs

// The words of BASIC, in the order of their tokens: each starts with bit 7 set.
std::vector<std::string> read_words(std::span<const std::uint8_t> rom) {
  std::vector<std::string> words;
  constexpr std::size_t kCount = 128;
  for (std::size_t at = kWordsAt; at < rom.size() && words.size() <= kCount; ++at) {
    if ((rom[at] & 0x80) != 0) {
      words.emplace_back();
    }
    if (words.empty()) {
      break;
    }
    words.back() += static_cast<char>(rom[at] & 0x7F);
  }
  words.resize(kCount);
  return words;
}

} // namespace

std::optional<std::string> list_program(std::span<const std::uint8_t> file, std::span<const std::uint8_t> rom) {
  // Each line: the address of the next, its number, its tokens and a 0. The machine's memory starts at &8000.
  constexpr std::size_t kHeader = 4;
  if (file.size() < kHeader + 1 || file[1] < 0x80) {
    return std::nullopt;
  }
  const auto words = read_words(rom);
  std::string out;
  std::size_t at = 0;
  while (at + kHeader < file.size() && (file[at] | file[at + 1]) != 0) {
    out += std::to_string(file[at + 2] | (file[at + 3] << 8)) + " ";
    at += kHeader;
    bool quoted = false;
    bool plain = false; // after REM or DATA there are no tokens
    for (; at < file.size() && file[at] != 0; ++at) {
      const std::uint8_t byte = file[at];
      if (byte == '"') {
        quoted = !quoted;
      }
      if (byte == ':' && !quoted) {
        if (at + 2 < file.size() && file[at + 1] == kRem && file[at + 2] == kQuoteRem) {
          out += '\'';
          at += 2;
          plain = true;
          continue;
        }
        if (at + 1 < file.size() && file[at + 1] == kElse && !plain) {
          continue; // ELSE is kept with a colon before it, which LIST leaves out
        }
      }
      if (byte < kFirstToken || quoted || plain) {
        out += static_cast<char>(byte);
        continue;
      }
      out += words[byte - kFirstToken];
      plain = byte == kRem || byte == kData;
    }
    ++at;
    out += "\r\n";
  }
  return out;
}

void SerialComputer::insert(std::span<const std::uint8_t> file, std::span<const std::uint8_t> rom, bool nec) {
  text_.clear();
  rewind();
  if (file.empty()) {
    return;
  }
  const auto listing = nec ? list_nec_program(file, rom) : list_program(file, rom);
  const auto send = [&](std::uint8_t byte) {
    if (byte != kLineFeed && byte != kEndOfFile) {
      text_.push_back(byte);
    }
  };
  if (listing) {
    for (const char c : *listing) {
      send(static_cast<std::uint8_t>(c));
    }
  } else {
    for (std::size_t at = 0; at < file.size(); ++at) {
      // A line feed alone ends a line too.
      send(file[at] == kLineFeed && (at == 0 || file[at - 1] != kReturn) ? kReturn : file[at]);
    }
  }
  if (!text_.empty() && text_.back() != kReturn) {
    text_.push_back(kReturn);
  }
  text_.push_back(kEndOfFile);
}

void SerialComputer::rewind() {
  position_ = 0;
  held_ = false;
}

void SerialComputer::set_open(bool open) {
  if (open && !open_) {
    rewind();
  }
  open_ = open;
}

std::optional<std::uint8_t> SerialComputer::next(std::int64_t clock, bool ready) {
  if (!open_ || held_ || !ready || position_ >= text_.size() || clock < due_) {
    return std::nullopt;
  }
  due_ = clock + kClocksPerByte;
  return text_[position_++];
}

bool SerialComputer::heard(std::uint8_t value) {
  if (position_ >= text_.size() || (value != kXon && value != kXoff)) {
    return false;
  }
  held_ = value == kXoff;
  return true;
}

void SerialComputer::sync_state(emu::StateArchive& archive) {
  archive.section("serial_computer", 1, [&] {
    archive.sync("position", position_);
    archive.sync("due", due_);
    archive.sync("open", open_);
    archive.sync("held", held_);
  });
}

} // namespace vitrine::cores::m100
