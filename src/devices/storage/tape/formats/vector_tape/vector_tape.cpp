// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The layouts are documented by Improver's "Formats.txt" and the comments of the BOOT26 boot ROM's source
// (github.com/ImproverX, GPL-3.0). The boot tape's bytes and speed are those of ivagor's recording of
// "Undefined 2023", which this writer reproduces byte for byte.

#include "devices/storage/tape/formats/vector_tape/vector_tape.h"

#include "devices/storage/tape/formats/tape_formats.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <numeric>
#include <string>
#include <utility>

namespace vitrine::devices {
namespace {

constexpr std::int64_t kTapeHz = 3'500'000;
constexpr int kBootHalfBit = 227;  // microseconds: five samples at 22050 Hz
constexpr int kBasicHalfBit = 365; // as BASIC's CSAVE and the Monitor write
constexpr std::uint8_t kSync = 0xE6;
constexpr std::uint8_t kPilot = 0x55;
constexpr std::size_t kPage = 256;
constexpr std::size_t kNameLength = 25;
constexpr std::size_t kLineLength = 32;
constexpr std::uint8_t kFirstLine = 0x80;
constexpr int kEndMilliseconds = 1000;

using Bytes = std::vector<std::uint8_t>;

void fill(Bytes& out, std::size_t count, std::uint8_t value) { out.insert(out.end(), count, value); }

std::uint8_t sum(std::span<const std::uint8_t> bytes) {
  return static_cast<std::uint8_t>(std::accumulate(bytes.begin(), bytes.end(), 0u));
}

// Bytes as the levels on the tape.
TapeBlock signal(Bytes bytes, int half_bit_microseconds, std::string title, std::size_t program_bytes) {
  TapeBlock block;
  block.type = TapeBlockType::DirectRecording;
  const std::int64_t half = kTapeHz * half_bit_microseconds; // in millionths of a period unit
  std::int64_t remainder = 0;
  std::int64_t run = 0;
  bool level = false;
  const auto close_run = [&] {
    if (run > 0) {
      const std::int64_t length = run * half + remainder;
      block.add_period(static_cast<int>(length / 1'000'000), level);
      remainder = length % 1'000'000;
      run = 0;
    }
  };
  const auto half_bit = [&](bool next) {
    if (next != level) {
      close_run();
      level = next;
    }
    ++run;
  };
  for (const std::uint8_t byte : bytes) {
    for (int bit = 7; bit >= 0; --bit) {
      const bool one = ((byte >> bit) & 1) != 0;
      half_bit(!one);
      half_bit(one);
    }
  }
  close_run();
  block.add_info(TapeInfo::Title, std::move(title));
  block.add_info(TapeInfo::DataBytes, std::to_string(program_bytes) + " bytes");
  block.data = std::move(bytes);
  return block;
}

// The name without its folders and extension, in the characters a header may have.
std::string plain_name(std::string_view name, std::size_t longest) {
  const std::size_t slash = name.find_last_of("/\\");
  name = slash == std::string_view::npos ? name : name.substr(slash + 1);
  name = name.substr(0, name.find_last_of('.'));
  std::string plain;
  for (const char character : name.substr(0, longest)) {
    const bool printable = character >= ' ' && character < 0x7F;
    const bool lower = character >= 'a' && character <= 'z';
    plain += !printable ? '_' : lower ? static_cast<char>(character - 'a' + 'A') : character;
  }
  return plain;
}

} // namespace

std::vector<TapeBlock> vector_boot_tape(std::span<const std::uint8_t> program, std::uint8_t start_page,
                                        std::string_view name) {
  const std::size_t blocks = (program.size() + kPage - 1) / kPage;
  if (blocks == 0 || blocks + start_page > kPage) {
    throw TapeFormatError("A Vector-06C program has between 1 and 65536 bytes");
  }
  const std::string title = plain_name(name, kNameLength);
  Bytes tape;
  for (int group = 0; group < 4; ++group) {
    fill(tape, 25, 0);
    fill(tape, 25, kPilot);
  }
  for (std::size_t block = 0; block < blocks; ++block) {
    fill(tape, 16, 0);
    fill(tape, 4, kPilot);
    tape.push_back(kSync);
    fill(tape, 4, 0);
    Bytes header(title.begin(), title.end());
    header.resize(kNameLength, ' ');
    header.insert(header.end(), {0, 0, start_page, static_cast<std::uint8_t>(blocks),
                                 static_cast<std::uint8_t>(blocks - block)});
    const std::uint8_t header_sum = sum(header);
    tape.insert(tape.end(), header.begin(), header.end());
    tape.push_back(header_sum);

    std::array<std::uint8_t, kPage> page{};
    const auto part = program.subspan(block * kPage, std::min(kPage, program.size() - block * kPage));
    std::copy(part.begin(), part.end(), page.begin());
    for (std::size_t line = 0; line < kPage / kLineLength; ++line) {
      const auto number = static_cast<std::uint8_t>(kFirstLine + line);
      const auto data = std::span(page).subspan(line * kLineLength, kLineLength);
      fill(tape, 4, 0);
      tape.insert(tape.end(), {kSync, number, header_sum});
      tape.insert(tape.end(), data.begin(), data.end());
      tape.push_back(static_cast<std::uint8_t>(number + header_sum + sum(data)));
    }
  }
  fill(tape, 32, 0);
  auto out = signal(std::move(tape), kBootHalfBit, title, program.size());
  out.pause_ms = kEndMilliseconds;
  return {std::move(out)};
}

std::vector<TapeBlock> vector_basic_tape(std::span<const std::uint8_t> image, std::string_view name) {
  constexpr std::array<std::uint8_t, 4> kProgram = {0xD3, 0xD3, 0xD3, 0xD3};
  constexpr std::size_t kLeader = 256;
  constexpr std::size_t kMiddleLeader = 768;
  if (image.size() < 3) {
    throw TapeFormatError("The BASIC program is empty");
  }
  Bytes tape(kLeader, 0);
  tape.push_back(kSync);
  std::string title;
  if (image.size() > kProgram.size() && std::equal(kProgram.begin(), kProgram.end(), image.begin())) {
    for (std::size_t index = kProgram.size(); index < image.size() && image[index] != 0; ++index) {
      title += static_cast<char>(image[index]);
    }
    tape.insert(tape.end(), image.begin(), image.end());
  } else {
    title = plain_name(name, 6);
    tape.insert(tape.end(), kProgram.begin(), kProgram.end());
    tape.insert(tape.end(), title.begin(), title.end());
    fill(tape, 3, 0);
    fill(tape, kMiddleLeader, kPilot);
    tape.insert(tape.end(), {kSync, 0xD3, 0xD3, 0xD3, 0});
    tape.insert(tape.end(), image.begin(), image.end());
    fill(tape, 3, 0);
    const unsigned total = std::accumulate(image.begin(), image.end(), 0u);
    tape.push_back(static_cast<std::uint8_t>(total & 0xFF));
    tape.push_back(static_cast<std::uint8_t>((total >> 8) & 0xFF));
  }
  fill(tape, 4, 0);
  auto out = signal(std::move(tape), kBasicHalfBit, std::move(title), image.size());
  out.pause_ms = kEndMilliseconds;
  return {std::move(out)};
}

} // namespace vitrine::devices
