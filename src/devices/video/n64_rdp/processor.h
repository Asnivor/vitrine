// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <array>
#include <cstdint>
#include <span>

namespace vitrine::devices::n64_rdp {

// A command is one to 22 doublewords, in bus order. Triangle flags
// select complete groups of shade, texture and depth coefficients.
constexpr unsigned length(unsigned opcode) {
  if (opcode >= 8 && opcode < 16) {
    return 4 + ((opcode & 4) ? 8 : 0) + ((opcode & 2) ? 8 : 0) + ((opcode & 1) ? 2 : 0);
  }
  return opcode == 0x24 || opcode == 0x25 ? 2 : 1;
}

struct Command {
  std::array<std::uint64_t, 22> words{};
  unsigned opcode() const { return static_cast<unsigned>(words[0] >> 56) & 63; }
};

// DPC register semantics and XBUS addressing follow N64brew, Reality
// Display Processor Interface. Keep a command across END extensions.
class Processor {
public:
  std::uint32_t read(unsigned index) const { return registers_[index & 7]; }
  bool active() const { return (registers_[3] & 6) == 0 && registers_[2] < registers_[1]; }
  bool xbus() const { return (registers_[3] & 1) != 0; }
  std::uint32_t address() const { return registers_[2] & (xbus() ? 4095 : 0xffffff); }

  void write(unsigned index, std::uint32_t value) {
    auto& status = registers_[3];
    if (index == 0 && !(status & 0x400)) {
      registers_[0] = value & 0xfffff8;
      status |= 0x400;
    } else if (index == 1) {
      // The pipe clock starts even on an empty, unfrozen list. Draining
      // the fetch queue leaves it running until a Full Sync.
      if ((status & 6) == 0) {
        status |= 0x28;
      }
      if ((status & 0x400) && registers_[2] < registers_[1]) {
        pending_end_ = value & 0xfffff8;
        status |= 0x200;
      } else {
        start(value & 0xfffff8);
      }
    } else if (index == 3) {
      for (unsigned bit = 0; bit < 3; ++bit) {
        const auto pair = (value >> (2 * bit)) & 3;
        if (pair == 1) {
          status &= ~(1u << bit);
        } else if (pair == 2) {
          status |= 1u << bit;
        }
      }
      for (unsigned n = 0; n < 4; ++n) {
        if (value & (64u << n)) {
          registers_[7 - n] = 0;
        }
      }
      if (status & 4) {
        buffered_ = 0;
        registers_[2] = registers_[1];
        status &= ~0x7f8u;
      }
    }
    busy();
  }

  // One transfer per call. Only complete commands cross the drawing
  // interface. A full sync can interrupt after all writes are visible.
  template <class Renderer>
  bool accept(std::uint64_t word, Renderer& renderer) {
    if (!active()) {
      return false;
    }
    registers_[2] += 8;
    registers_[3] |= 0x28;
    registers_[4] = (registers_[4] + 1) & 0xffffff;
    ++registers_[5];
    command_.words[buffered_++] = word;
    bool interrupt = false;
    if (buffered_ == length(command_.opcode())) {
      renderer.submit(command_);
      buffered_ = 0;
      if (command_.opcode() == 0x29) {
        renderer.finish();
        registers_[3] &= ~0x28u;
        interrupt = true;
      }
    }
    if (registers_[2] == registers_[1] && (registers_[3] & 0x200)) {
      start(pending_end_);
    }
    busy();
    return interrupt;
  }

  template <class Archive>
  void sync_state(Archive& archive) {
    archive.sync_array("dp", std::span(registers_));
    archive.sync("pending_end", pending_end_);
    archive.sync_array("command", std::span(command_.words));
    archive.sync("buffered", buffered_);
    if (archive.is_reading() && buffered_ >= length(command_.opcode())) {
      buffered_ = 0;
    }
  }

private:
  void start(std::uint32_t end) {
    if (registers_[3] & 0x400) {
      registers_[2] = registers_[0];
      registers_[3] &= ~0x600u;
    }
    registers_[1] = end;
  }
  void busy() {
    registers_[3] &= ~0x140u;
    if (active()) {
      registers_[3] |= 0x140;
    } else if (buffered_) {
      registers_[3] |= 0x40;
    }
  }

  std::array<std::uint32_t, 8> registers_{0, 0, 0, 0x80};
  std::uint32_t pending_end_ = 0;
  Command command_;
  unsigned buffered_ = 0;
};

} // namespace vitrine::devices::n64_rdp
