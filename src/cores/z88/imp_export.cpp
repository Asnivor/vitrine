// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/z88/imp_export.h"

#include <algorithm>

namespace vitrine::cores::z88 {
namespace {

constexpr std::uint8_t kEscape = 0x1B;
constexpr std::uint8_t kXon = 0x11;
constexpr std::uint8_t kXoff = 0x13;
constexpr std::size_t kNameLength = 12;
constexpr std::size_t kExtensionLength = 3;

bool is_name_character(char c) {
  return (c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '-';
}

// OZ's names: up to twelve letters, digits and hyphens, and three more for the extension.
std::string file_name(std::string_view name) {
  const std::size_t slash = name.find_last_of("/\\");
  if (slash != std::string_view::npos) {
    name.remove_prefix(slash + 1);
  }
  const std::size_t dot = name.rfind('.');
  std::string stem(name.substr(0, dot).substr(0, kNameLength));
  std::string extension(dot == std::string_view::npos ? std::string_view{}
                                                      : name.substr(dot + 1).substr(0, kExtensionLength));
  const auto tidy = [](std::string& text) {
    std::replace_if(text.begin(), text.end(), [](char c) { return !is_name_character(c); }, '-');
  };
  tidy(stem);
  tidy(extension);
  if (stem.empty()) {
    stem = "file";
  }
  return extension.empty() ? stem : stem + "." + extension;
}

} // namespace

void ImpExport::insert(std::span<const std::uint8_t> file, std::string_view name) {
  stream_.clear();
  rewind();
  if (name.empty() && file.empty()) {
    return;
  }
  const auto command = [&](char code) {
    stream_.push_back(kEscape);
    stream_.push_back(static_cast<std::uint8_t>(code));
  };
  command('N');
  for (const char c : file_name(name)) {
    stream_.push_back(static_cast<std::uint8_t>(c));
  }
  command('F');
  constexpr std::string_view kDigits = "0123456789ABCDEF";
  for (const std::uint8_t byte : file) {
    const bool text = (byte >= 0x20 && byte < 0x7F) || byte == '\t' || byte == '\n' || byte == '\r';
    if (text) {
      stream_.push_back(byte);
    } else {
      command('B');
      stream_.push_back(static_cast<std::uint8_t>(kDigits[byte >> 4]));
      stream_.push_back(static_cast<std::uint8_t>(kDigits[byte & 15]));
    }
  }
  command('E');
  command('Z');
}

void ImpExport::rewind() {
  position_ = 0;
  byte_left_ = kCyclesPerByte;
  held_ = false;
}

void ImpExport::step(Blink& blink) {
  if (sending() && !held_ && blink.ready_to_receive()) {
    blink.receive(stream_[position_]);
    ++position_;
  }
}

bool ImpExport::heard(std::uint8_t value) {
  if (!sending() || (value != kXon && value != kXoff)) {
    return false;
  }
  held_ = value == kXoff;
  return true;
}

void ImpExport::sync_state(emu::StateArchive& archive) {
  archive.section("imp_export", 1, [&] {
    archive.sync("position", position_);
    archive.sync("byte_left", byte_left_);
    archive.sync("held", held_);
  });
}

} // namespace vitrine::cores::z88
