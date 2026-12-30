// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "host/typing/apple2_tapes.h"

#include "devices/storage/tape/formats/tape_formats.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <exception>
#include <format>
#include <iterator>
#include <string_view>
#include <vector>

namespace vitrine::host {

namespace {

using devices::Apple2TapeKind;
using devices::Apple2TapeRecord;

constexpr std::size_t kRecords = 8; // most tapes have their program twice
constexpr std::int64_t kTapeClock = 3'500'000;
constexpr std::int64_t kFrames = 60;

// Tapes whose first record's place can't be seen from it, by its first bytes, with the monitor's line that loads and
// starts them. From the notes in MAME's software list of Apple II cassettes (apple2_cass.xml, CC0-1.0), but MicroChess,
// which is from the tape's own first part.
struct KnownTape {
  std::array<std::uint8_t, 4> start;
  std::string_view line;
  std::string_view then = {}; // typed once it is in
};
constexpr KnownTape kKnown[] = {
    {{0x4C, 0x4D, 0x29, 0x2E}, "2400.3340R 2400G"},          // Air Traffic Controller
    {{0x4C, 0x00, 0x10, 0xA0}, "200.C000R"},                 // Bomber
    {{0x20, 0x43, 0x08, 0xA0}, "800.3FA4R 800G"},            // Acquire
    {{0xA9, 0x00, 0x85, 0x00}, "800.1FFFR 1000G"},           // Galaxian
    {{0x20, 0x00, 0xFF, 0xAA}, "30.3FFFR"},                  // Bridge Challenger, whose first record is short
    {{0xFF, 0xFF, 0xFF, 0xBA}, "30.7FFFR"},                  // Missile Command
    {{0xA9, 0x00, 0xA2, 0x89}, "4000.85FFR 4000G"},          // Othello
    {{0xAD, 0x52, 0xC0, 0xA9}, "800.1E66R 800G"},            // Planetoids
    {{0xA0, 0x00, 0x84, 0x3C}, "100.140R 800.9600R 100G"},   // Raster Blaster
    {{0xFF, 0xFF, 0xFF, 0xFF}, "3F0.2000R", "{Ctrl+Y}~5\n"}, // Tank War, whose text asks for it
    {{0x38, 0xE9, 0xB0, 0xC9}, "300.1B00R"},                 // Music Box, U-Draw
    {{0xA2, 0x00, 0x20, 0x58}, "300.3CFR"},                  // Revive
    {{0x20, 0x84, 0xFE, 0x20}, "2000.2200R 2000G"},          // MicroChess 2.0, whose loader goes on by itself
};

// What the monitor's line does after it: text that was typed when the tape was made, and is typed again as the tape
// fills the keyboard's buffer at &0200. Letters and digits have their top bit set.
bool typed_text(std::span<const std::uint8_t> data) {
  constexpr std::size_t kShown = 4;
  return data.size() > kShown &&
         std::ranges::all_of(data.first(kShown), [](std::uint8_t byte) { return byte >= 0xA0 && byte < 0xE0; });
}

// The monitor's own cells from &0030: normal letters (&FF at 32) and its prompt (&AA, "*", at 33). A tape that fills
// them goes on into the stack, and so starts itself.
bool monitor_cells(std::span<const std::uint8_t> data) {
  constexpr std::size_t kLetters = 2;
  constexpr std::size_t kPrompt = 3;
  return data.size() > kPrompt && data[kLetters] == 0xFF && data[kPrompt] == 0xAA;
}

// BASIC's pointers from &004A to &00FF, before a program that was saved with them: Integer BASIC goes on with it.
bool basic_pointers(std::span<const Apple2TapeRecord> records) {
  constexpr std::size_t kPointers = 0x100 - 0x4A;
  return records.size() > 1 && records[0].data.size() == kPointers;
}

std::string range(unsigned from, std::size_t size) { return std::format("{:X}.{:X}R", from, from + size - 1); }

const KnownTape* known_tape(std::span<const std::uint8_t> data) {
  const auto* found = std::ranges::find_if(kKnown, [&](const KnownTape& known) {
    return data.size() >= known.start.size() && std::ranges::equal(known.start, data.first(known.start.size()));
  });
  return found != std::end(kKnown) ? found : nullptr;
}

// The monitor's line for a part of the memory, or nothing.
std::string memory_line(std::span<const Apple2TapeRecord> records) {
  const auto& data = records.front().data;
  if (const KnownTape* known = known_tape(data)) {
    return std::string(known->line);
  }
  if (typed_text(data)) {
    return range(0x200, data.size());
  }
  if (monitor_cells(data)) {
    return range(0x30, data.size());
  }
  // A jump into itself, from where programs usually begin
  constexpr std::uint8_t kJump = 0x4C;
  constexpr unsigned kPrograms = 0x800;
  if (data.size() > 2 && data[0] == kJump) {
    const unsigned target = data[1] | data[2] << 8;
    if (target >= kPrograms && target < kPrograms + data.size()) {
      return range(kPrograms, data.size()) + " 800G";
    }
  }
  return {};
}

// The records from the first copy that can be read. Many a recording has lost some of its first one, where the ROM says
// ERR; the second was made for that.
std::span<const Apple2TapeRecord> whole_copy(std::span<const Apple2TapeRecord> records) {
  if (!records.empty() && records.front().good && devices::apple2_tape_kind(records) == Apple2TapeKind::kMemory &&
      !memory_line(records).empty()) {
    return records; // a loader, whatever follows
  }
  for (std::size_t at = 0; at + 1 < records.size(); ++at) {
    const auto rest = records.subspan(at);
    if (devices::apple2_tape_kind(rest) != Apple2TapeKind::kMemory && rest[0].good && rest[1].good) {
      return rest;
    }
  }
  if (devices::apple2_tape_kind(records) == Apple2TapeKind::kMemory && !records.front().good) {
    const auto& first = records.front().data;
    constexpr std::size_t kSame = 4; // bytes at the start that show another copy of the same
    for (std::size_t at = 1; at < records.size(); ++at) {
      const auto& data = records[at].data;
      if (records[at].good && data.size() >= std::max(first.size(), kSame) && first.size() >= kSame &&
          std::equal(first.begin(), first.begin() + kSame, data.begin())) {
        return records.subspan(at);
      }
    }
    for (std::size_t at = 1; at < records.size(); ++at) {
      if (records[at].good && !memory_line(records.subspan(at)).empty()) {
        return records.subspan(at); // the spoilt one lacks its beginning too
      }
    }
  }
  return records;
}

std::int64_t frames(std::int64_t clocks) { return clocks * kFrames / kTapeClock; }

// Play, and RETURN when the record's tone has begun, as the manual says: the ROM looks for the end of the tone three
// and a half seconds after the first sound that it hears, which mustn't be what lies before.
std::string play_to(const Apple2TapeRecord& record) {
  constexpr std::int64_t kBefore = 13 * kFrames / 2; // a ROM's tone is ten seconds long
  return std::format("{{Play}}~{}\n", std::max<std::int64_t>(frames(record.start) - kBefore, 1));
}

// Until the end of a record, and a little for the ROM to look at its sum.
std::string wait_for(const Apple2TapeRecord& last) {
  constexpr std::int64_t kAfter = 2;
  return std::format("{{Tape@{}}}", last.end / kTapeClock + kAfter);
}

} // namespace

std::vector<Apple2TapeRecord> apple2_records(std::span<const std::uint8_t> image, bool csw) {
  try {
    return devices::read_apple2_tape(csw ? devices::read_csw(image) : devices::read_apple2_wav(image), kRecords);
  } catch (const std::exception&) {
    return {}; // inserting it said why
  }
}

std::string apple2_tape_script(std::span<const Apple2TapeRecord> tape, bool integer) {
  // The first Apple II waits in the monitor after Reset; the others look for a disk until then.
  const std::string start = integer ? "~100{Reset}~60" : "~100{Ctrl+Reset}~60";
  const auto records = whole_copy(tape);
  switch (devices::apple2_tape_kind(records)) {
  case Apple2TapeKind::kNothing:
    return {};
  case Apple2TapeKind::kIntegerBasic:
    return integer ? start + "E000G\n~30LOAD" + play_to(records[0]) + wait_for(records[1]) + "RUN\n" : "";
  case Apple2TapeKind::kApplesoft: {
    if (integer) {
      return {};
    }
    constexpr std::uint8_t kRunsItself = 0x80;
    const bool runs = (records[0].data[2] & kRunsItself) != 0;
    return start + "LOAD" + play_to(records[0]) + (runs ? "" : wait_for(records[1]) + "RUN\n");
  }
  case Apple2TapeKind::kMemory:
    break;
  }
  if (basic_pointers(records)) {
    if (!integer) {
      return {};
    }
    return start + "{}4A.FFR " + range(0x800, records[1].data.size()) + play_to(records[0]) + wait_for(records[1]) +
           "{Ctrl+C}~5\n~30RUN\n";
  }
  const std::string line = memory_line(records);
  const std::string to_monitor = integer ? "" : "CALL -151\n~30";
  if (line.empty()) {
    return {};
  }
  const KnownTape* known = known_tape(records.front().data);
  const std::string then =
      known != nullptr && !known->then.empty() ? wait_for(records[0]) + std::string(known->then) : "";
  return start + to_monitor + "{}" + line + play_to(records[0]) + then;
}

bool wants_first_apple2(std::span<const Apple2TapeRecord> records) {
  const auto kind = devices::apple2_tape_kind(whole_copy(records));
  return kind == Apple2TapeKind::kIntegerBasic || kind == Apple2TapeKind::kMemory;
}

// A tape's addresses from what is on it. Apple's BASIC tapes begin with BASIC's own page from 004A: the end of its
// memory is there, and the program lies right before it. The others are known by some of their bytes.
Apple1Tape apple1_tape(std::span<const Apple2TapeRecord> records) {
  if (records.empty()) {
    return {};
  }
  // the interface writes no sum: what the reader takes for one is the last byte
  const auto size = [](const Apple2TapeRecord& record) { return record.data.size() + 1; };
  const auto& first = records.front();
  constexpr std::size_t kBasicPage = 0x100 - 0x4A;
  if (size(first) == kBasicPage && records.size() > 1) {
    const std::size_t end = first.data[2] | first.data[3] << 8;
    const std::size_t length = size(records[1]);
    constexpr std::size_t kProgram = 0xCA - 0x4A; // where BASIC keeps the program's start
    const std::size_t program = first.data[kProgram] | first.data[kProgram + 1] << 8;
    // a program that begins before the tape's bytes do isn't whole on it
    if (end > length + 0x100 && program >= end - length && program < end) {
      return {std::format("004A.00FFR{:04X}.{:04X}R", end - length, end - 1), "E2B3R"};
    }
    return {};
  }
  struct Known {
    std::size_t size;
    std::size_t at;
    std::array<std::uint8_t, 4> bytes;
    std::string_view ranges, start;
  };
  static constexpr Known kKnown[] = {
      {0x1000, 0, {0x4C, 0xB0, 0xE2, 0xAD}, "E000.EFFFR", "E000R"},   // Integer BASIC
      {0x800, 0, {0x4A, 0x08, 0x20, 0x46}, "0800.0FFFR", "0F3DR"},    // Extended Monitor
      {0x680, 0x20, {0x8D, 0xFC, 0x02, 0x8E}, "0280.08FFR", "0400R"}, // Life, of 1.6K
      {0x200, 0, {0xA2, 0x00, 0xA9, 0xA0}, "2000.21FFR", "2000R"},    // Life, of 512 bytes
      {0x100, 0, {0xA2, 0x08, 0xBD, 0x91}, "0300.03FFR", "0300R"},    // Mastermind
  };
  for (const Known& known : kKnown) {
    const bool right_size = size(first) == known.size || size(first) == known.size + 1; // a click at the end
    if (right_size && std::ranges::equal(known.bytes, std::span(first.data).subspan(known.at, 4))) {
      return {std::string(known.ranges), std::string(known.start)};
    }
  }
  return {};
}

} // namespace vitrine::host
