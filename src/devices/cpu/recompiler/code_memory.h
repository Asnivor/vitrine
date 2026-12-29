// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstddef>
#include <cstdint>

namespace vitrine::devices::recompiler {

// Memory for code made at run time. It is taken once and filled from the start; when it is full, whoever uses it drops
// everything and begins again. Where the host has a way, the memory is mapped twice, once to write and once to run, so
// that no page can be both; the two are `offset()` apart.
class CodeMemory {
public:
  // Without memory, available() is false: the host doesn't allow it, or there is no code generator for it.
  explicit CodeMemory(std::size_t bytes);
  ~CodeMemory();
  CodeMemory(const CodeMemory&) = delete;
  CodeMemory& operator=(const CodeMemory&) = delete;

  [[nodiscard]] bool available() const { return write_ != nullptr; }
  [[nodiscard]] std::uint8_t* room() const { return write_ + used_; } // where to write next
  [[nodiscard]] std::size_t left() const { return size_ - used_; }
  [[nodiscard]] std::ptrdiff_t offset() const { return run_ - write_; }
  [[nodiscard]] std::size_t used() const { return used_; }

  // Around each time that something is written: on Apple's own processors a thread may either write or run.
  void begin_writing();
  void end_writing();

  void take(std::size_t bytes);
  // What is there now stays when the rest is dropped.
  void keep() { kept_ = used_; }
  void drop() { used_ = kept_; }

private:
  std::size_t size_ = 0;
  std::size_t used_ = 0;
  std::size_t kept_ = 0;
  std::uint8_t* write_ = nullptr;
  std::uint8_t* run_ = nullptr;
};

} // namespace vitrine::devices::recompiler
