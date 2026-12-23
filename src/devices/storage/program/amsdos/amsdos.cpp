// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/program/amsdos/amsdos.h"

#include <cctype>
#include <cstddef>

namespace vitrine::devices {

namespace {

std::string trimmed(std::string s) {
  while (!s.empty() && s.back() == ' ') {
    s.pop_back();
  }
  return s;
}

} // namespace

// The header's checksum (bytes 0-66 summed, at 67-68) and a printable name.
bool amsdos_has_header(std::span<const std::uint8_t> d) {
  if (d.size() < 128) {
    return false;
  }
  int sum = 0;
  for (std::size_t i = 0; i <= 66; ++i) {
    sum += d[i];
  }
  if ((sum & 0xFFFF) != (d[67] | (d[68] << 8))) {
    return false;
  }
  bool named = false; // an all-zero block checksums too; a real header has a name
  for (std::size_t i = 1; i <= 8; ++i) {
    named |= d[i] > 0x20 && d[i] < 0x7F;
  }
  return named;
}

AmsdosHeader read_amsdos_header(std::span<const std::uint8_t> d) {
  const auto word = [&](std::size_t at) { return static_cast<std::uint16_t>(d[at] | d[at + 1] << 8); };
  return {d[18], word(21), static_cast<std::uint32_t>(word(64) | d[66] << 16), word(26)};
}

// The 8.3 name, padded, from the header's eleven characters. Some tools store "NAME.EXT" with the dot.
std::pair<std::string, std::string> amsdos_name_parts(std::span<const std::uint8_t> d) {
  std::string all;
  for (std::size_t i = 0; i < 11; ++i) {
    const auto c = d[1 + i];
    all += c > 0x20 && c < 0x7F ? static_cast<char>(std::toupper(c)) : ' ';
  }
  const auto dot = all.find('.');
  if (dot == std::string::npos || dot > 8) {
    return {all.substr(0, 8), all.substr(8, 3)};
  }
  std::string name = all.substr(0, dot);
  while (!name.empty() && name.back() == ' ') {
    name.pop_back();
  }
  std::string ext;
  for (const char c : all.substr(dot + 1)) {
    if (c != '.' && c != ' ') {
      ext += c;
    }
  }
  name.resize(8, ' ');
  ext.resize(3, ' ');
  return {name, ext};
}

std::string amsdos_name(std::span<const std::uint8_t> d) {
  const auto [name, ext] = amsdos_name_parts(d);
  const auto n = trimmed(name), x = trimmed(ext);
  return x.empty() ? n : n + "." + x;
}

} // namespace vitrine::devices
