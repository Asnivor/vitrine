// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/ut88/tape.h"

#include "devices/storage/tape/formats/tape_formats.h"


namespace vitrine::cores::ut88 {
namespace {

constexpr std::size_t kHeader = 4; // the first address and the last, high bytes first
constexpr std::uint8_t kSync = 0xE6;

void add_word(std::vector<std::uint8_t>& out, int value) {
  out.push_back(static_cast<std::uint8_t>(value >> 8));
  out.push_back(static_cast<std::uint8_t>(value & 0xFF));
}

// Monitor F's: the bytes added up.
int plain_sum(std::span<const std::uint8_t> bytes) {
  int sum = 0;
  for (const std::uint8_t byte : bytes) {
    sum = (sum + byte) & 0xFFFF;
  }
  return sum;
}
// The Radio-86RK's: each byte in both halves of the sum, the last only in the lower.
int radio_86_sum(std::span<const std::uint8_t> bytes) {
  constexpr int kBothHalves = 0x101;
  int total = 0;
  for (const std::uint8_t byte : bytes.first(bytes.size() - 1)) {
    total = (total + byte * kBothHalves) & 0xFFFF;
  }
  return (total & 0xFF00) | ((total + bytes.back()) & 0xFF);
}
// The Kristall-2's: every other byte in each half, with the carry between them.
int kristall_sum(std::span<const std::uint8_t> bytes) {
  int low = 0;
  int high = 0;
  int carry = 0;
  for (std::size_t index = 0; index < bytes.size(); ++index) {
    if (index % 2 == 0) {
      low += bytes[index];
      carry = low >> 8;
      low &= 0xFF;
    } else {
      high = (high + bytes[index] + carry) & 0xFF;
    }
  }
  return (high << 8) | low;
}

devices::RkFormat speed_of(TapeKind kind) {
  switch (kind) {
  case TapeKind::Micro80: return devices::RkFormat::Rk60;
  case TapeKind::Ut88Board: return devices::RkFormat::Rk14;
  case TapeKind::Kristall2: return devices::RkFormat::Rk10;
  case TapeKind::Ut88:
  case TapeKind::Radio86:
  default: return devices::RkFormat::Rk20;
  }
}

} // namespace

std::vector<std::string> tape_extensions() { return {"rku", "rk8", "rk", "pki", "gam"}; }

std::vector<devices::TapeBlock> read_tape(std::span<const std::uint8_t> image, std::string_view name, TapeKind kind) {
  // Some files begin with the byte that ends the leader and some with the first address.
  const bool has_sync = !image.empty() && image[0] == kSync;
  if (image.size() <= kHeader + (has_sync ? 1 : 0)) {
    throw devices::TapeFormatError("Not a tape of this machine: it is too short");
  }
  const auto bytes = has_sync ? image.subspan(1) : image;
  const int first = (bytes[0] << 8) | bytes[1];
  const int last = (bytes[2] << 8) | bytes[3];
  if (last < first || static_cast<std::size_t>(last - first + 1) > bytes.size() - kHeader) {
    throw devices::TapeFormatError("Not a tape of this machine: its addresses don't fit its length");
  }
  const auto program = bytes.subspan(kHeader, static_cast<std::size_t>(last - first + 1));
  const auto rest = bytes.subspan(kHeader + program.size());

  std::vector<std::uint8_t> tape(bytes.begin(), bytes.begin() + kHeader);
  if (kind == TapeKind::Kristall2) {
    tape.push_back(0); // no name
    tape.insert(tape.end(), program.begin(), program.end());
    add_word(tape, kristall_sum(program));
  } else {
    tape.insert(tape.end(), program.begin(), program.end());
    constexpr std::size_t kTrailer = 5; // two zeros, the sync byte and the sum
    if (rest.size() >= kTrailer) {
      tape.insert(tape.end(), rest.begin(), rest.end());
    } else { // without a sum the monitor would wait for one for ever
      tape.insert(tape.end(), {0, 0, kSync});
      add_word(tape, kind == TapeKind::Radio86 ? radio_86_sum(program) : plain_sum(program));
    }
  }
  auto blocks = devices::read_rk_cas(tape, speed_of(kind));
  for (auto& block : blocks) {
    block.add_info(devices::TapeInfo::Title, std::string(name));
  }
  return blocks;
}

} // namespace vitrine::cores::ut88
