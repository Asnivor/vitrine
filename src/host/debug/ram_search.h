// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "host/debug/ram_watch.h"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace vitrine::host {

// BizHawk's RAM Search: finds where a game keeps a value by narrowing down a memory domain. Start takes every
// address of the domain (bytes, words or double words, aligned or not); each search keeps the candidates whose
// value compares as asked (with the previous value, a number, an address, a change count, or a difference),
// and Undo steps back. The previous value is the one at the last search (or the start).
class RamSearch {
public:
  enum class Compare { Previous, Value, Address, Changes, Difference };
  enum class Op { Less, Greater, LessOrEqual, GreaterOrEqual, Equal, NotEqual, DifferentBy };

  struct Candidate {
    std::uint64_t address = 0;
    std::uint32_t value = 0;
    std::uint32_t previous = 0;
    std::uint32_t changes = 0;
  };

  // Every address of the domain ("" = main memory) as a candidate, read now. False if there is no such domain.
  bool start(emu::MemoryDomains* domains, std::string domain, Watch::Size size, Watch::Display display,
             bool big_endian, bool aligned);
  [[nodiscard]] bool started() const { return started_; }
  void reset() { *this = RamSearch{}; }

  // Reads the candidates again (once a frame): their values and change counts.
  void update(emu::MemoryDomains* domains);
  // Keeps the candidates that compare as asked. `operand` is the number for Value, Address (which also
  // takes the operator), Changes and Difference (value - previous), and the amount for DifferentBy.
  // Returns how many are left.
  std::size_t search(Compare what, Op op, std::int64_t operand = 0);
  bool undo();
  [[nodiscard]] bool can_undo() const { return !history_.empty(); }
  void clear_changes();

  [[nodiscard]] const std::vector<Candidate>& candidates() const { return candidates_; }
  // A candidate as a watch (to add it to RAM Watch).
  [[nodiscard]] Watch watch(const Candidate& c) const;
  [[nodiscard]] const std::string& domain() const { return domain_; }
  [[nodiscard]] Watch::Size size() const { return size_; }
  [[nodiscard]] Watch::Display display() const { return display_; }

private:
  [[nodiscard]] std::int64_t as_number(std::uint32_t raw) const;  // signed when the display is
  [[nodiscard]] std::optional<std::uint32_t> read(emu::MemoryDomain& d, std::uint64_t address) const;

  bool started_ = false;
  std::string domain_;
  Watch::Size size_ = Watch::Size::Byte;
  Watch::Display display_ = Watch::Display::Unsigned;
  bool big_endian_ = false;
  std::vector<Candidate> candidates_;
  std::vector<std::vector<Candidate>> history_;
};

} // namespace vitrine::host
