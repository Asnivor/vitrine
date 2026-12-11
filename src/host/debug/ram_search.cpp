// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "host/debug/ram_search.h"

#include <algorithm>

namespace vitrine::host {

namespace {

emu::MemoryDomain* find_domain(emu::MemoryDomains* domains, const std::string& name) {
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

int bytes_of(Watch::Size s) { return s == Watch::Size::DWord ? 4 : s == Watch::Size::Word ? 2 : 1; }

bool compare(std::int64_t a, RamSearch::Op op, std::int64_t b, std::int64_t by) {
  switch (op) {
  case RamSearch::Op::Less: return a < b;
  case RamSearch::Op::Greater: return a > b;
  case RamSearch::Op::LessOrEqual: return a <= b;
  case RamSearch::Op::GreaterOrEqual: return a >= b;
  case RamSearch::Op::Equal: return a == b;
  case RamSearch::Op::NotEqual: return a != b;
  case RamSearch::Op::DifferentBy: return a - b == by || b - a == by;
  }
  return false;
}

} // namespace

std::optional<std::uint32_t> RamSearch::read(emu::MemoryDomain& d, std::uint64_t address) const {
  const auto n = static_cast<std::uint64_t>(bytes_of(size_));
  if (address + n > d.size()) {
    return std::nullopt;
  }
  std::uint32_t v = 0;
  for (std::uint64_t i = 0; i < n; ++i) {
    const std::uint32_t b = d.peek(address + i);
    v |= big_endian_ ? b << (8 * (n - 1 - i)) : b << (8 * i);
  }
  return v;
}

std::int64_t RamSearch::as_number(std::uint32_t raw) const {
  if (display_ != Watch::Display::Signed) {
    return raw;
  }
  switch (size_) {
  case Watch::Size::Byte: return static_cast<std::int8_t>(raw);
  case Watch::Size::Word: return static_cast<std::int16_t>(raw);
  default: return static_cast<std::int32_t>(raw);
  }
}

bool RamSearch::start(emu::MemoryDomains* domains, std::string domain, Watch::Size size, Watch::Display display,
                      bool big_endian, bool aligned) {
  reset();
  auto* d = find_domain(domains, domain);
  if (d == nullptr || size == Watch::Size::Separator) {
    return false;
  }
  domain_ = std::move(domain);
  size_ = size;
  display_ = display;
  big_endian_ = big_endian;
  const auto n = static_cast<std::uint64_t>(bytes_of(size));
  const std::uint64_t step = aligned ? n : 1;
  candidates_.reserve(static_cast<std::size_t>(d->size() / step));
  for (std::uint64_t a = 0; a + n <= d->size(); a += step) {
    const auto v = *read(*d, a);
    candidates_.push_back({a, v, v, 0});
  }
  started_ = true;
  return true;
}

void RamSearch::update(emu::MemoryDomains* domains) {
  if (!started_) {
    return;
  }
  auto* d = find_domain(domains, domain_);
  if (d == nullptr) {
    return;
  }
  for (auto& c : candidates_) {
    if (const auto v = read(*d, c.address)) {
      if (*v != c.value) {
        ++c.changes;
        c.value = *v;
      }
    }
  }
}

std::size_t RamSearch::search(Compare what, Op op, std::int64_t operand) {
  if (!started_) {
    return 0;
  }
  history_.push_back(candidates_);
  std::vector<Candidate> kept;
  kept.reserve(candidates_.size());
  for (const auto& c : candidates_) {
    const auto value = as_number(c.value);
    const auto previous = as_number(c.previous);
    bool keep = false;
    switch (what) {
    case Compare::Previous: keep = compare(value, op, previous, operand); break;
    case Compare::Value: keep = compare(value, op, operand, operand); break;
    case Compare::Address:
      keep = compare(static_cast<std::int64_t>(c.address), op, operand, operand);
      break;
    case Compare::Changes: keep = compare(c.changes, op, operand, operand); break;
    case Compare::Difference: keep = compare(value - previous, op, operand, operand); break;
    }
    if (keep) {
      kept.push_back(c);
    }
  }
  // the next search compares with the values now
  for (auto& c : kept) {
    c.previous = c.value;
  }
  candidates_ = std::move(kept);
  return candidates_.size();
}

bool RamSearch::undo() {
  if (history_.empty()) {
    return false;
  }
  candidates_ = std::move(history_.back());
  history_.pop_back();
  return true;
}

void RamSearch::clear_changes() {
  for (auto& c : candidates_) {
    c.changes = 0;
  }
}

Watch RamSearch::watch(const Candidate& c) const {
  Watch w;
  w.size = size_;
  w.display = display_;
  w.big_endian = big_endian_;
  w.domain = domain_;
  w.address = c.address;
  return w;
}

} // namespace vitrine::host
