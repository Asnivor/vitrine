// SPDX-License-Identifier: GPL-2.0-or-later
// copyright-holders: Juergen Buchmueller, Nigel Barnes
// Derived from: MAME @ db241df3f0 src/mame/tangerine/microtan_m.cpp (the .m65 and .dmp snapshots and the .hex files)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "devices/storage/snapshot/microtan/microtan_snapshot.h"

#include <algorithm>
#include <cctype>
#include <string_view>
#include <vector>

namespace vitrine::devices {

namespace {

bool is_hex_digit(char c) { return std::isxdigit(static_cast<unsigned char>(c)) != 0; }

// A token that is a Zillion byte: one or two hex digits.
bool parse_byte_token(std::string_view token, std::uint8_t& value) {
  if (token.empty() || token.size() > 2) {
    return false;
  }
  int result = 0;
  for (const char c : token) {
    if (!is_hex_digit(c)) {
      return false;
    }
    result = result * 16 + (std::isdigit(static_cast<unsigned char>(c)) != 0
                                ? c - '0'
                                : (std::tolower(static_cast<unsigned char>(c)) - 'a' + 10));
  }
  value = static_cast<std::uint8_t>(result);
  return true;
}

bool parse_hex_number(std::string_view token, std::uint32_t& value, std::size_t max_digits = 8) {
  if (token.empty() || token.size() > max_digits) {
    return false;
  }
  std::uint32_t result = 0;
  for (const char c : token) {
    if (!is_hex_digit(c)) {
      return false;
    }
    result = result * 16 + (std::isdigit(static_cast<unsigned char>(c)) != 0
                                ? c - '0'
                                : (std::tolower(static_cast<unsigned char>(c)) - 'a' + 10));
  }
  value = result;
  return true;
}

std::string_view trim(std::string_view text) {
  while (!text.empty() && (text.front() == ' ' || text.front() == '\t')) {
    text.remove_prefix(1);
  }
  while (!text.empty() && (text.back() == ' ' || text.back() == '\t' || text.back() == '\r')) {
    text.remove_suffix(1);
  }
  return text;
}

// The Intel HEX reader: standard data records (type 0); a seven-byte record is taken as the CPU
// registers, as MAME's quickload_cb treats it.
void parse_intel_hex(MicrotanDump& buffer, std::string_view text) {
  std::size_t start = 0;
  std::uint32_t last_address = 0;
  std::size_t last_size = 0;
  while (start <= text.size()) {
    const auto end = text.find('\n', start);
    const auto line = trim(text.substr(start, end == std::string_view::npos ? text.size() - start : end - start));
    if (!line.empty() && line.front() == ':') {
      std::uint32_t count = 0, address = 0, type = 0;
      if (line.size() >= 11 && parse_hex_number(line.substr(1, 2), count) &&
          parse_hex_number(line.substr(3, 4), address) && parse_hex_number(line.substr(7, 2), type) &&
          line.size() >= 9 + count * 2 + 2) {
        std::array<std::uint8_t, 256> bytes{};
        bool ok = true;
        for (std::uint32_t i = 0; i < count; ++i) {
          std::uint8_t b = 0;
          if (!parse_byte_token(line.substr(9 + i * 2, 2), b)) {
            ok = false;
            break;
          }
          bytes[i] = b;
        }
        if (ok && type == 0) {
          last_address = address;
          last_size = count;
          for (std::uint32_t i = 0; i < count && address + i < buffer.size(); ++i) {
            buffer[address + i] = bytes[i];
          }
        }
      }
    }
    if (end == std::string_view::npos) {
      break;
    }
    start = end + 1;
  }
  if (last_size == 7 && last_address + 7 <= buffer.size() && last_address != 0) {
    for (std::size_t i = 0; i < 7; ++i) {
      buffer[8192 + 64 + i] = buffer[last_address + i];
    }
  }
}

// The Zillion hex format: lines "G<hex>" give the go address; between { } each line begins with an
// address then up to eight hex bytes (a label or mnemonic may follow).
void parse_zillion_hex(MicrotanDump& buffer, std::string_view text) {
  bool parsing = false;
  std::size_t start = 0;
  while (start <= text.size()) {
    const auto end = text.find('\n', start);
    std::string_view line = text.substr(start, end == std::string_view::npos ? text.size() - start : end - start);
    if (!line.empty() && line.back() == '\r') {
      line.remove_suffix(1);
    }
    if (!parsing) {
      const auto brace = line.find('{');
      if (brace != std::string_view::npos) {
        parsing = true;
        line = line.substr(0, brace);
      }
      const auto t = trim(line);
      if (t.size() >= 2 && t.front() == 'G') {
        std::size_t length = 0;
        std::uint32_t address = 0;
        while (length + 1 < t.size() && is_hex_digit(t[length + 1])) {
          ++length;
        }
        if (length > 0 && length <= 4 && parse_hex_number(t.substr(1, length), address, 4)) {
          if (buffer[8192 + 64] == 0 && buffer[8192 + 64 + 1] == 0) {
            buffer[8192 + 64] = static_cast<std::uint8_t>(address & 0xFF);
            buffer[8192 + 64 + 1] = static_cast<std::uint8_t>((address >> 8) & 0xFF);
          }
        }
      }
    } else {
      const auto close = line.find('}');
      if (close != std::string_view::npos) {
        parsing = false;
        line = line.substr(0, close);
      }
      std::vector<std::string_view> tokens;
      std::size_t pos = 0;
      while (pos < line.size()) {
        while (pos < line.size() && (line[pos] == ' ' || line[pos] == '\t')) {
          ++pos;
        }
        const std::size_t begin = pos;
        while (pos < line.size() && line[pos] != ' ' && line[pos] != '\t') {
          ++pos;
        }
        if (pos > begin) {
          tokens.push_back(line.substr(begin, pos - begin));
        }
      }
      if (tokens.size() >= 2) {
        std::uint32_t address = 0;
        if (parse_hex_number(tokens[0], address, 4)) {
          for (std::size_t i = 1; i < tokens.size(); ++i) {
            std::uint8_t byte = 0;
            if (!parse_byte_token(tokens[i], byte)) {
              break;
            }
            if (address < 8192) {
              buffer[address] = byte;
            }
            ++address;
          }
        }
      }
    }
    if (end == std::string_view::npos) {
      break;
    }
    start = end + 1;
  }
}

} // namespace

bool is_microtan_snapshot(std::span<const std::uint8_t> data) {
  if (data.size() == kMicrotanDump) {
    return true;
  }
  if (data.size() < 4 || data.size() >= 66000) {
    return false;
  }
  const std::uint32_t ramend = data[2] | (static_cast<std::uint32_t>(data[3]) << 8);
  const std::uint64_t expected = 4 + (static_cast<std::uint64_t>(ramend) + 1) + 16 + 16 + 16 + 1 + 1 + 16 + 16 + 64 + 7;
  return data.size() == expected;
}

MicrotanSnapshot read_microtan_snapshot(std::span<const std::uint8_t> image) {
  MicrotanSnapshot s;
  std::size_t at = 0;
  const auto take = [&](std::size_t count) {
    const auto part = image.subspan(at, count);
    at += count;
    return part;
  };
  s.whole = image.size() != kMicrotanDump;
  if (!s.whole) {
    s.memory = take(kMicrotanRam);
  } else {
    const auto end = static_cast<std::size_t>(image[2] | image[3] << 8); // the last address of its memory
    at = 4;
    s.memory = take(end + 1);
    s.via0 = take(16);
    s.via1 = take(16);
    s.latches = take(16).first(4);
    s.sound_control = take(1)[0];
    s.chunky_on = take(1)[0] != 0;
    s.sound0 = take(16);
    s.sound1 = take(16);
  }
  s.chunky = take(kMicrotanChunky);
  s.registers = take(kMicrotanRegisters);
  return s;
}

MicrotanDump read_microtan_hex(std::span<const std::uint8_t> image) {
  MicrotanDump dump{};
  const auto text = std::string_view(reinterpret_cast<const char*>(image.data()), image.size());
  if (!text.empty() && text.front() == ':') {
    parse_intel_hex(dump, text);
  } else {
    parse_zillion_hex(dump, text);
  }
  return dump;
}

} // namespace vitrine::devices
