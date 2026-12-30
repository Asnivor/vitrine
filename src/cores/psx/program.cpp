// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
#include "cores/psx/program.h"

#include "cores/psx/board.h"

#include <algorithm>
#include <stdexcept>
#include <string_view>

namespace vitrine::cores::psx {
namespace {

constexpr unsigned kRam = 0x200000;

void check_range(unsigned address, unsigned length) {
  const unsigned base = address & 0x1fffffff;
  if (address >= 0xc0000000 || base >= kRam || length > kRam - base) {
    throw std::runtime_error("The PlayStation program extends outside main RAM.");
  }
}

unsigned little(std::span<const std::uint8_t> bytes, std::size_t offset, unsigned width = 4) {
  if (offset > bytes.size() || width > bytes.size() - offset) {
    throw std::runtime_error("Incomplete PlayStation executable header.");
  }
  unsigned value = 0;
  for (unsigned i = 0; i < width; ++i) {
    value |= static_cast<unsigned>(bytes[offset + i]) << (8 * i);
  }
  return value;
}

} // namespace

Program::Program(std::span<const std::uint8_t> bytes) {
  constexpr std::string_view kSignature = "PS-X EXE";
  if (bytes.size() >= 2048 && std::equal(kSignature.begin(), kSignature.end(), bytes.begin())) {
    exe(bytes);
  } else if (little(bytes, 0) == 0x01455043) {
    cpe(bytes);
  } else {
    throw std::runtime_error("The PlayStation needs a PS-X EXE or PsyQ CPE program.");
  }
  if (pc_ == 0 || (pc_ & 3) != 0 || segments_.empty()) {
    throw std::runtime_error("Missing PlayStation program data or invalid entry point.");
  }
  check_range(pc_, 4);
}

void Program::segment(unsigned address, std::span<const std::uint8_t> data) {
  if (data.size() > kRam) {
    throw std::runtime_error("PlayStation program segment exceeds 2 MiB.");
  }
  check_range(address, static_cast<unsigned>(data.size()));
  if (!data.empty()) {
    segments_.push_back({address, {data.begin(), data.end()}});
  }
}

void Program::exe(std::span<const std::uint8_t> bytes) {
  constexpr unsigned kHeader = 2048;
  const unsigned length = little(bytes, 0x1c);
  if (length > bytes.size() - kHeader) {
    throw std::runtime_error("Incomplete PS-X EXE payload.");
  }
  segment(little(bytes, 0x18), bytes.subspan(kHeader, length));
  pc_ = little(bytes, 0x10);
  registers_[28] = little(bytes, 0x14); // GP
  initialise_ = 1u << 28;
  zero_start_ = little(bytes, 0x28);
  zero_length_ = little(bytes, 0x2c);
  if (zero_length_ != 0) {
    check_range(zero_start_, zero_length_);
  }
  const auto stack = little(bytes, 0x30);
  if (stack != 0) {
    registers_[29] = registers_[30] = stack + little(bytes, 0x34);
    initialise_ |= 3u << 29;
  }
}

void Program::cpe(std::span<const std::uint8_t> bytes) {
  // psx-spx CDROM File PsyQ .CPE Files. The entry point is a register
  // assignment. Chunk 02h has a separate address which does not set PC.
  std::size_t cursor = 4;
  const auto take = [&](unsigned width) {
    const auto value = little(bytes, cursor, width);
    cursor += width;
    return value;
  };
  for (;;) {
    const unsigned kind = take(1);
    if (kind == 0) {
      return;
    }
    if (kind == 1) {
      const unsigned address = take(4);
      const unsigned size = take(4);
      if (size > bytes.size() - cursor) {
        throw std::runtime_error("Incomplete CPE data chunk.");
      }
      segment(address, bytes.subspan(cursor, size));
      cursor += size;
    } else if (kind >= 3 && kind <= 6) {
      constexpr unsigned kWidths[] = {4, 2, 1, 3};
      const auto reg = take(2);
      const auto value = take(kWidths[kind - 3]);
      if (reg == 0x90) {
        pc_ = value;
      } else if (reg < 128 && (reg & 3) == 0) {
        registers_[reg / 4] = value;
        initialise_ |= 1u << (reg / 4);
      }
    } else if (kind == 2 || kind == 7 || kind == 8) {
      take(kind == 8 ? 1 : 4);
    } else {
      throw std::runtime_error("Unknown PlayStation CPE chunk.");
    }
  }
}

void Program::install(Board& board) const {
  for (const auto& part : segments_) {
    auto address = part.address;
    for (auto byte : part.bytes) {
      board.poke(address++, byte);
    }
  }
  for (unsigned i = 0; i < zero_length_; ++i) {
    board.poke(zero_start_ + i, 0);
  }
  auto& cpu = board.cpu();
  for (unsigned i = 1; i < registers_.size(); ++i) {
    if ((initialise_ & (1u << i)) != 0) {
      cpu.set_register(i, registers_[i]);
    }
  }
  cpu.enter(pc_);
}

} // namespace vitrine::cores::psx
