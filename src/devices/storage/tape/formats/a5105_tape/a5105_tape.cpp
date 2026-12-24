// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// What CSAVE writes is read off the machine's ROM (&7347 the first block, &7360 the program).

#include "devices/storage/tape/formats/a5105_tape/a5105_tape.h"

#include "devices/storage/tape/formats/tape_formats.h"

#include <algorithm>
#include <array>
#include <string>

namespace vitrine::devices {
namespace {

constexpr std::uint8_t kSavedProgram = 0xFF;
constexpr std::size_t kProgramBase = 0x8001;
constexpr std::array<std::uint8_t, 8> kCasMarker = {0x1F, 0xA6, 0xDE, 0xBA, 0xCC, 0x13, 0x7D, 0x74};
constexpr std::uint8_t kProgramMark = 0xD3;
constexpr std::size_t kMarks = 10;
constexpr std::size_t kNameLength = 6;
constexpr std::size_t kZerosAtEnd = 7;

void begin_block(std::vector<std::uint8_t>& cas) {
  while (cas.size() % kCasMarker.size() != 0) {
    cas.push_back(0);
  }
  cas.insert(cas.end(), kCasMarker.begin(), kCasMarker.end());
}

// A file's name as CLOAD can be asked for it.
std::string tape_name(std::string_view file) {
  const auto folder = file.find_last_of("/\\");
  std::string name(folder == std::string_view::npos ? file : file.substr(folder + 1));
  name = name.substr(0, std::min(name.rfind('.'), kNameLength));
  std::ranges::transform(name, name.begin(), [](char c) { return c >= 'a' && c <= 'z' ? static_cast<char>(c - 32) : c; });
  name.resize(kNameLength, ' ');
  return name;
}

} // namespace

std::optional<std::size_t> a5105_program_length(std::span<const std::uint8_t> file) {
  constexpr std::size_t kLineHeader = 4; // the next line's address and this one's number
  if (file.empty() || file[0] != kSavedProgram) {
    return std::nullopt;
  }
  const auto program = file.subspan(1);
  std::size_t at = 0;
  while (at + 2 <= program.size()) {
    const std::size_t next = static_cast<std::size_t>(program[at]) | static_cast<std::size_t>(program[at + 1]) << 8;
    if (next == 0) {
      return at == 0 ? std::nullopt : std::optional<std::size_t>(at + 2);
    }
    // each line ends in a zero, where the next begins
    if (next < kProgramBase + at + kLineHeader + 1 || next - kProgramBase > program.size() ||
        program[next - kProgramBase - 1] != 0) {
      return std::nullopt;
    }
    at = next - kProgramBase;
  }
  return std::nullopt;
}

std::vector<TapeBlock> read_a5105_tape(std::span<const std::uint8_t> file, std::string_view name) {
  if (is_msx_cas(file)) {
    return read_msx_cas(file);
  }
  const auto length = a5105_program_length(file);
  if (!length) {
    throw TapeFormatError("Not an A 5105 recording: it must be a CAS file or a tokenised RBASIC program");
  }
  std::vector<std::uint8_t> cas;
  begin_block(cas);
  cas.insert(cas.end(), kMarks, kProgramMark);
  const std::string on_tape = tape_name(name);
  cas.insert(cas.end(), on_tape.begin(), on_tape.end());
  begin_block(cas);
  const auto program = file.subspan(1, *length);
  cas.insert(cas.end(), program.begin(), program.end());
  cas.insert(cas.end(), kZerosAtEnd, std::uint8_t{0});
  return read_msx_cas(cas);
}

} // namespace vitrine::devices
