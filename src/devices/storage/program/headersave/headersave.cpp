// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/program/headersave/headersave.h"

#include "devices/storage/tape/formats/tape_formats.h"

#include <algorithm>
#include <cstddef>
#include <utility>

namespace vitrine::devices {
namespace {

constexpr std::size_t kHeaderSize = 32;
constexpr std::uint8_t kHeaderMark = 0xD3;

constexpr std::string_view kKcTapSignature = "\xC3KC-TAPE by AF. ";
constexpr std::size_t kKcRecordSize = 129; // a record number and 128 bytes

std::uint16_t word(std::span<const std::uint8_t> bytes, std::size_t offset) {
  return static_cast<std::uint16_t>(bytes[offset] | (bytes[offset + 1] << 8));
}

std::string printable(std::span<const std::uint8_t> bytes) {
  std::string text;
  for (const std::uint8_t byte : bytes) {
    text += byte >= 0x20 && byte < 0x7F ? static_cast<char>(byte) : ' ';
  }
  while (!text.empty() && text.back() == ' ') {
    text.pop_back();
  }
  return text;
}

HeadersaveProgram read_kc_tap(std::span<const std::uint8_t> image) {
  std::vector<std::uint8_t> bytes;
  for (std::size_t offset = kKcTapSignature.size(); offset + kKcRecordSize <= image.size(); offset += kKcRecordSize) {
    const auto record = image.subspan(offset + 1, kKcRecordSize - 1);
    bytes.insert(bytes.end(), record.begin(), record.end());
  }
  constexpr std::size_t kKcHeader = 128;
  if (bytes.size() <= kKcHeader) {
    throw TapeFormatError("The tape holds no program");
  }
  // the KC's file control block: the name, then at 16 the number of addresses and the addresses
  HeadersaveProgram program;
  program.name = printable(std::span(bytes).first(8));
  program.load = word(bytes, 17);
  program.end = static_cast<std::uint16_t>(word(bytes, 19) - 1); // the KC gives the address after the last
  program.start = bytes[16] >= 3 ? word(bytes, 21) : program.load;
  program.type = 'C';
  bytes.erase(bytes.begin(), bytes.begin() + kKcHeader);
  if (program.end < program.load) {
    throw TapeFormatError("The tape's program has no length");
  }
  bytes.resize(static_cast<std::size_t>(program.end - program.load) + 1, 0);
  program.data = std::move(bytes);

  program.header.assign(kHeaderSize, 0x20);
  const auto put = [&](std::size_t offset, std::uint16_t value) {
    program.header[offset] = static_cast<std::uint8_t>(value & 0xFF);
    program.header[offset + 1] = static_cast<std::uint8_t>(value >> 8);
  };
  put(0, program.load);
  put(2, program.end);
  put(4, program.start);
  program.header[12] = static_cast<std::uint8_t>(program.type);
  std::fill_n(program.header.begin() + 13, 3, kHeaderMark);
  std::copy(program.name.begin(), program.name.end(), program.header.begin() + 16);
  return program;
}

} // namespace

bool is_headersave(std::span<const std::uint8_t> image) {
  return image.size() > kHeaderSize && image[13] == kHeaderMark && image[14] == kHeaderMark &&
         image[15] == kHeaderMark && word(image, 2) >= word(image, 0);
}

bool is_z1013_kc_tap(std::span<const std::uint8_t> image) {
  return image.size() > kKcTapSignature.size() &&
         std::equal(kKcTapSignature.begin(), kKcTapSignature.end(), image.begin(),
                    [](char expected, std::uint8_t byte) { return static_cast<std::uint8_t>(expected) == byte; });
}

HeadersaveProgram read_headersave(std::span<const std::uint8_t> image, std::string_view name) {
  if (is_z1013_kc_tap(image)) {
    return read_kc_tap(image);
  }
  // Text files made by other programs leave the three marks out, but keep the addresses.
  if (image.size() <= kHeaderSize || word(image, 2) < word(image, 0)) {
    throw TapeFormatError(std::string(name) + " is not a Z 1013 program: it has no Headersave header");
  }
  HeadersaveProgram program;
  program.load = word(image, 0);
  program.end = word(image, 2);
  program.start = word(image, 4);
  program.type = image[12] >= 0x20 && image[12] < 0x7F ? static_cast<char>(image[12]) : ' ';
  program.name = printable(image.subspan(16, 16));
  program.header.assign(image.begin(), image.begin() + kHeaderSize);
  const std::size_t length = static_cast<std::size_t>(program.end - program.load) + 1;
  const auto body = image.subspan(kHeaderSize);
  program.data.assign(body.begin(), body.begin() + static_cast<std::ptrdiff_t>(std::min(length, body.size())));
  return program;
}

} // namespace vitrine::devices
