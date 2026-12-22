// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "host/debug/ram_watch.h"

#include <algorithm>
#include <bit>
#include <charconv>
#include <cstring>
#include <format>
#include <fstream>
#include <sstream>
#include <stdexcept>

namespace vitrine::host {

namespace {

std::uint32_t mask(const Watch& w) {
  return w.size == Watch::Size::DWord ? 0xFFFF'FFFFu : w.size == Watch::Size::Word ? 0xFFFFu : 0xFFu;
}

std::int64_t as_signed(const Watch& w, std::uint32_t raw) {
  switch (w.size) {
  case Watch::Size::Byte: return static_cast<std::int8_t>(raw);
  case Watch::Size::Word: return static_cast<std::int16_t>(raw);
  default: return static_cast<std::int32_t>(raw);
  }
}

char size_char(Watch::Size s) {
  switch (s) {
  case Watch::Size::Byte: return 'b';
  case Watch::Size::Word: return 'w';
  case Watch::Size::DWord: return 'd';
  default: return 'S';
  }
}

char display_char(const Watch& w) {
  if (w.is_separator()) {
    return '_';
  }
  switch (w.display) {
  case Watch::Display::Unsigned: return 'u';
  case Watch::Display::Signed: return 's';
  case Watch::Display::Hex: return 'h';
  case Watch::Display::Binary: return 'b';
  case Watch::Display::Fixed12_4: return '1';
  case Watch::Display::Fixed20_12: return '2';
  case Watch::Display::Fixed16_16: return '3';
  case Watch::Display::Float: return 'f';
  }
  return 'u';
}

std::optional<Watch::Display> display_from(char c) {
  switch (c) {
  case 'u': return Watch::Display::Unsigned;
  case 's': return Watch::Display::Signed;
  case 'h': return Watch::Display::Hex;
  case 'b': return Watch::Display::Binary;
  case '1': return Watch::Display::Fixed12_4;
  case '2': return Watch::Display::Fixed20_12;
  case '3': return Watch::Display::Fixed16_16;
  case 'f': return Watch::Display::Float;
  default: return std::nullopt;
  }
}

std::vector<std::string_view> split_tabs(std::string_view line) {
  std::vector<std::string_view> out;
  std::size_t start = 0;
  while (true) {
    const auto tab = line.find('\t', start);
    out.push_back(line.substr(start, tab == std::string_view::npos ? std::string_view::npos : tab - start));
    if (tab == std::string_view::npos) {
      return out;
    }
    start = tab + 1;
  }
}

double fixed_scale(Watch::Display d) {
  switch (d) {
  case Watch::Display::Fixed12_4: return 16.0;
  case Watch::Display::Fixed20_12: return 4096.0;
  case Watch::Display::Fixed16_16: return 65536.0;
  default: return 1.0;
  }
}

} // namespace

std::string format_watch_value(const Watch& w, std::uint32_t raw) {
  raw &= mask(w);
  switch (w.display) {
  case Watch::Display::Unsigned: return std::to_string(raw);
  case Watch::Display::Signed: return std::to_string(as_signed(w, raw));
  case Watch::Display::Hex: return std::format("{:0{}X}", raw, w.bytes() * 2);
  case Watch::Display::Binary: {
    std::string out;
    for (int bit = w.bytes() * 8 - 1; bit >= 0; --bit) {
      out.push_back(((raw >> bit) & 1u) != 0 ? '1' : '0');
      if (bit % 4 == 0 && bit != 0) {
        out.push_back(' ');
      }
    }
    return out;
  }
  case Watch::Display::Fixed12_4:
  case Watch::Display::Fixed20_12:
  case Watch::Display::Fixed16_16:
    return std::format("{:g}", static_cast<double>(as_signed(w, raw)) / fixed_scale(w.display));
  case Watch::Display::Float: {
    if (w.size != Watch::Size::DWord) {
      return std::to_string(raw);
    }
    return std::format("{:g}", std::bit_cast<float>(raw));
  }
  }
  return std::to_string(raw);
}

std::optional<std::uint32_t> parse_watch_value(const Watch& w, std::string_view text) {
  while (!text.empty() && text.front() == ' ') {
    text.remove_prefix(1);
  }
  while (!text.empty() && text.back() == ' ') {
    text.remove_suffix(1);
  }
  if (text.empty()) {
    return std::nullopt;
  }
  const auto m = mask(w);
  switch (w.display) {
  case Watch::Display::Hex: {
    if (text.starts_with("0x") || text.starts_with("0X") || text.starts_with("$") || text.starts_with("&")) {
      text.remove_prefix(text[0] == '0' ? 2 : 1);
    }
    std::uint32_t v = 0;
    const auto [p, ec] = std::from_chars(text.data(), text.data() + text.size(), v, 16);
    if (ec != std::errc{} || p != text.data() + text.size() || v > m) {
      return std::nullopt;
    }
    return v;
  }
  case Watch::Display::Binary: {
    std::uint64_t v = 0;
    int digits = 0;
    for (const char c : text) {
      if (c == ' ') {
        continue;
      }
      if (c != '0' && c != '1') {
        return std::nullopt;
      }
      v = (v << 1) | static_cast<std::uint64_t>(c - '0');
      ++digits;
    }
    if (digits == 0 || v > m) {
      return std::nullopt;
    }
    return static_cast<std::uint32_t>(v);
  }
  case Watch::Display::Signed:
  case Watch::Display::Unsigned: {
    std::int64_t v = 0;
    const auto [p, ec] = std::from_chars(text.data(), text.data() + text.size(), v, 10);
    if (ec != std::errc{} || p != text.data() + text.size()) {
      return std::nullopt;
    }
    const std::int64_t lo = w.display == Watch::Display::Signed ? -static_cast<std::int64_t>(m / 2) - 1 : 0;
    const std::int64_t hi = w.display == Watch::Display::Signed ? static_cast<std::int64_t>(m / 2) : static_cast<std::int64_t>(m);
    if (v < lo || v > hi) {
      return std::nullopt;
    }
    return static_cast<std::uint32_t>(v) & m;
  }
  case Watch::Display::Fixed12_4:
  case Watch::Display::Fixed20_12:
  case Watch::Display::Fixed16_16:
  case Watch::Display::Float: {
    double d = 0;
    std::istringstream in{std::string(text)};
    in >> d;
    if (in.fail() || !in.eof()) {
      return std::nullopt;
    }
    if (w.display == Watch::Display::Float) {
      if (w.size != Watch::Size::DWord) {
        return std::nullopt;
      }
      return std::bit_cast<std::uint32_t>(static_cast<float>(d));
    }
    const auto scaled = static_cast<std::int64_t>(d * fixed_scale(w.display) + (d < 0 ? -0.5 : 0.5));
    return static_cast<std::uint32_t>(scaled) & m;
  }
  }
  return std::nullopt;
}

void RamWatch::add(Watch w) { watches_.push_back(std::move(w)); }

void RamWatch::remove(std::size_t index) {
  if (index < watches_.size()) {
    watches_.erase(watches_.begin() + static_cast<std::ptrdiff_t>(index));
  }
}

void RamWatch::move(std::size_t from, std::size_t to) {
  if (from >= watches_.size() || to >= watches_.size() || from == to) {
    return;
  }
  auto w = std::move(watches_[from]);
  watches_.erase(watches_.begin() + static_cast<std::ptrdiff_t>(from));
  watches_.insert(watches_.begin() + static_cast<std::ptrdiff_t>(to), std::move(w));
}

emu::MemoryDomain* RamWatch::find(emu::MemoryDomains* domains, const std::string& name) {
  if (domains == nullptr) {
    return nullptr;
  }
  if (name.empty()) {
    return domains->main_memory();
  }
  for (auto* d : domains->domains()) {
    if (d->name() == name) {
      return d;
    }
  }
  return nullptr;
}

std::optional<std::uint32_t> RamWatch::read(emu::MemoryDomain& d, const Watch& w) {
  const auto n = static_cast<std::uint64_t>(w.bytes());
  if (n == 0 || w.address + n > d.size()) {
    return std::nullopt;
  }
  std::uint32_t v = 0;
  for (std::uint64_t i = 0; i < n; ++i) {
    const std::uint32_t b = d.peek(w.address + i);
    v |= w.big_endian ? b << (8 * (n - 1 - i)) : b << (8 * i);
  }
  return v;
}

void RamWatch::update(emu::MemoryDomains* domains) {
  for (auto& w : watches_) {
    if (w.is_separator()) {
      continue;
    }
    auto* d = find(domains, w.domain);
    const auto v = d != nullptr ? read(*d, w) : std::nullopt;
    if (!v) {
      w.valid = false;
      continue;
    }
    if (!w.valid) {
      // first reading: nothing to compare with
      w.valid = true;
      w.value = *v;
      w.previous = *v;
      continue;
    }
    const bool changed = *v != w.value;
    if (changed) {
      ++w.changes;
    }
    switch (previous_mode_) {
    case PreviousMode::LastFrame: w.previous = w.value; break;
    case PreviousMode::LastChange:
      if (changed) {
        w.previous = w.value;
      }
      break;
    case PreviousMode::Original: break;
    }
    w.value = *v;
  }
}

bool RamWatch::write(emu::MemoryDomains* domains, std::size_t index, std::uint32_t value) const {
  if (index >= watches_.size()) {
    return false;
  }
  const auto& w = watches_[index];
  auto* d = find(domains, w.domain);
  const auto n = static_cast<std::uint64_t>(w.bytes());
  if (d == nullptr || n == 0 || w.address + n > d->size() || !d->writable()) {
    return false;
  }
  for (std::uint64_t i = 0; i < n; ++i) {
    const auto shift = w.big_endian ? 8 * (n - 1 - i) : 8 * i;
    d->poke(w.address + i, static_cast<std::uint8_t>(value >> shift));
  }
  return true;
}

bool RamWatch::apply_freezes(emu::MemoryDomains* domains) const {
  bool any = false;
  for (std::size_t i = 0; i < watches_.size(); ++i) {
    if (watches_[i].frozen && !watches_[i].is_separator()) {
      any = write(domains, i, watches_[i].freeze_value) || any;
    }
  }
  return any;
}

void RamWatch::clear_change_counts() {
  for (auto& w : watches_) {
    w.changes = 0;
  }
}

std::string RamWatch::to_wch(std::string_view system_id) const {
  std::string out = std::format("SystemID {}\n", system_id);
  for (const auto& w : watches_) {
    if (w.is_separator()) {
      out += std::format("0\tS\t_\t0\t\t{}\n", w.notes);
      continue;
    }
    out += std::format("{:04X}\t{}\t{}\t{}\t{}\t{}\n", w.address, size_char(w.size), display_char(w),
                       w.big_endian ? 1 : 0, w.domain, w.notes);
  }
  return out;
}

std::size_t RamWatch::from_wch(std::string_view text, bool append) {
  if (!append) {
    watches_.clear();
  }
  std::size_t loaded = 0;
  std::size_t start = 0;
  while (start < text.size()) {
    auto end = text.find('\n', start);
    if (end == std::string_view::npos) {
      end = text.size();
    }
    auto line = text.substr(start, end - start);
    start = end + 1;
    if (!line.empty() && line.back() == '\r') {
      line.remove_suffix(1);
    }
    if (line.size() < 5 || line.starts_with("SystemID") || line.starts_with("Domain")) {
      continue;
    }
    auto f = split_tabs(line);
    if (f.size() == 7) {
      f.erase(f.begin());  // an older file's leading position number
    }
    if (f.size() != 6 || f[1].empty() || f[2].empty() || f[3].empty()) {
      continue;
    }
    Watch w;
    switch (f[1][0]) {
    case 'b': w.size = Watch::Size::Byte; break;
    case 'w': w.size = Watch::Size::Word; break;
    case 'd': w.size = Watch::Size::DWord; break;
    case 'S': w.size = Watch::Size::Separator; break;
    default: continue;
    }
    w.notes = std::string(f[5]);
    if (!w.is_separator()) {
      std::uint64_t a = 0;
      const auto [p, ec] = std::from_chars(f[0].data(), f[0].data() + f[0].size(), a, 16);
      const auto d = display_from(f[2][0]);
      if (ec != std::errc{} || p != f[0].data() + f[0].size() || !d) {
        continue;
      }
      w.address = a;
      w.display = *d;
      w.big_endian = f[3][0] == '1';
      w.domain = std::string(f[4]);
    }
    watches_.push_back(std::move(w));
    ++loaded;
  }
  return loaded;
}

void RamWatch::save(const std::filesystem::path& path, std::string_view system_id) const {
  std::ofstream out(path, std::ios::binary);
  const auto text = to_wch(system_id);
  out.write(text.data(), static_cast<std::streamsize>(text.size()));
  if (!out) {
    throw std::runtime_error("could not write " + path.string());
  }
}

std::size_t RamWatch::load(const std::filesystem::path& path, bool append) {
  std::ifstream in(path, std::ios::binary);
  if (!in) {
    throw std::runtime_error("could not read " + path.string());
  }
  std::ostringstream s;
  s << in.rdbuf();
  return from_wch(s.str(), append);
}

} // namespace vitrine::host
