// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The tokens and the forms of the numbers were read from the PC-8201's ROM (the words from &014A).

#include "cores/m100/nec_basic.h"

#include <array>
#include <charconv>
#include <cmath>
#include <map>
#include <utility>
#include <vector>

namespace vitrine::cores::m100 {
namespace {

constexpr std::size_t kLetterTable = 0x014A; // a pointer for each letter to the words that start with it
constexpr std::size_t kSymbolTable = 0x039C; // the operators, each with its token
constexpr int kLetters = 26;

constexpr std::uint8_t kFirstToken = 0x80;
constexpr std::uint8_t kData = 0x84;
constexpr std::uint8_t kRem = 0x8F;
constexpr std::uint8_t kElse = 0xA1;
constexpr std::uint8_t kQuoteRem = 0xE4;
constexpr std::uint8_t kFunction = 0xFF; // before a function's token

// What comes before a number.
constexpr std::uint8_t kOctal = 0x0B;
constexpr std::uint8_t kHex = 0x0C;
constexpr std::uint8_t kLineAddress = 0x0D;
constexpr std::uint8_t kLineNumber = 0x0E;
constexpr std::uint8_t kByte = 0x0F;
constexpr std::uint8_t kZero = 0x11; // the ten digits have tokens of their own
constexpr std::uint8_t kNine = 0x1A;
constexpr std::uint8_t kInteger = 0x1C;
constexpr std::uint8_t kSingle = 0x1D;
constexpr std::uint8_t kDouble = 0x1F;

struct Words {
  std::array<std::string, 256> statements;
  std::array<std::string, 256> functions;
};

Words read_words(std::span<const std::uint8_t> rom) {
  Words words;
  const auto at = [&](std::size_t address) { return address < rom.size() ? rom[address] : std::uint8_t{0}; };
  for (int letter = 0; letter < kLetters; ++letter) {
    const std::size_t entry = kLetterTable + 2 * static_cast<std::size_t>(letter);
    std::size_t address = static_cast<std::size_t>(at(entry) | (at(entry + 1) << 8));
    std::string word(1, static_cast<char>('A' + letter));
    for (; at(address) != 0; ++address) {
      const std::uint8_t letter_code = at(address);
      word += static_cast<char>(letter_code & 0x7F);
      if ((letter_code & 0x80) != 0) { // the last letter; the token follows
        ++address;
        const std::uint8_t token = at(address);
        auto& list = (token & kFirstToken) != 0 ? words.statements : words.functions;
        list[token | kFirstToken] = word == "GO TO" ? "GOTO" : word;
        word.resize(1);
      }
    }
  }
  for (std::size_t address = kSymbolTable; (at(address) & 0x80) != 0; address += 2) {
    words.statements[at(address + 1)] = std::string(1, static_cast<char>(at(address) & 0x7F));
  }
  return words;
}

// A number as Microsoft's BASICs keep one: the mantissa, lowest byte first, with the sign in its top bit, and the
// exponent.
std::string real_number(std::span<const std::uint8_t> bytes) {
  const int exponent = bytes.back();
  if (exponent == 0) {
    return "0";
  }
  const std::size_t digits = bytes.size() - 1;
  std::uint64_t mantissa = 0;
  for (std::size_t index = digits; index-- > 0;) {
    mantissa = (mantissa << 8) | bytes[index];
  }
  const std::uint64_t top = std::uint64_t{1} << (8 * digits - 1);
  const bool negative = (mantissa & top) != 0;
  constexpr int kBias = 128;
  const double value = std::ldexp(static_cast<double>(mantissa | top), exponent - kBias - static_cast<int>(8 * digits));

  const bool is_double = digits > 3;
  constexpr int kSingleDigits = 7;
  constexpr int kDoubleDigits = 16;
  std::array<char, 40> text{};
  const auto end = std::to_chars(text.data(), text.data() + text.size(), negative ? -value : value,
                                 std::chars_format::general, is_double ? kDoubleDigits : kSingleDigits);
  std::string out(text.data(), end.ptr);
  const std::size_t power = out.find('e');
  if (power != std::string::npos) {
    out[power] = is_double ? 'D' : 'E';
  } else {
    out += is_double ? "#" : (out.find('.') == std::string::npos ? "!" : "");
  }
  return out;
}

std::string based_number(int value, int base) {
  std::array<char, 8> text{};
  const auto end = std::to_chars(text.data(), text.data() + text.size(), value, base);
  std::string out(text.data(), end.ptr);
  for (char& c : out) {
    c = c >= 'a' ? static_cast<char>(c - 'a' + 'A') : c;
  }
  return out;
}

// How many bytes follow a number's token.
std::size_t number_size(std::uint8_t token) {
  switch (token) {
  case kOctal:
  case kHex:
  case kLineAddress:
  case kLineNumber:
  case kInteger:
    return 2;
  case kByte:
    return 1;
  case kSingle:
    return 4;
  case kDouble:
    return 8;
  default:
    return 0;
  }
}

class Lister {
public:
  Lister(std::span<const std::uint8_t> file, const Words& words) : file_(file), words_(words) {}

  std::optional<std::string> list() {
    if (!find_lines()) {
      return std::nullopt;
    }
    for (const Line& line : lines_) {
      out_ += std::to_string(line.number) + " ";
      body(line);
      out_ += "\r\n";
    }
    return std::move(out_);
  }

private:
  struct Line {
    int number = 0;
    std::size_t begin = 0;
    std::size_t end = 0;
  };
  static constexpr std::size_t kHeader = 4; // the next line's address, and the line's number

  [[nodiscard]] int word(std::size_t at) const {
    return at + 1 < file_.size() ? file_[at] | (file_[at + 1] << 8) : 0;
  }

  // The lines by their links: each must be as long as the next one's link says, except the first, whose own address
  // isn't in the file.
  bool find_lines() {
    if (file_.size() <= kHeader || file_[1] < 0x80) {
      return false;
    }
    std::size_t at = 0;
    int address = 0;
    while (word(at) != 0) {
      const int next = word(at);
      Line line;
      line.number = word(at + 2);
      line.begin = at + kHeader;
      line.end = end_of_line(line.begin);
      if (line.end >= file_.size()) {
        break; // cut short
      }
      const int length = static_cast<int>(line.end + 1 - at);
      if (address == 0) {
        address = next - length;
      }
      if (next != address + length) {
        return false;
      }
      numbers_[address] = line.number;
      lines_.push_back(line);
      address = next;
      at = line.end + 1;
    }
    return !lines_.empty();
  }

  // The 0 at the end of a line, not one within a number.
  [[nodiscard]] std::size_t end_of_line(std::size_t at) const {
    bool quoted = false;
    bool plain = false;
    for (; at < file_.size() && file_[at] != 0; ++at) {
      const std::uint8_t byte = file_[at];
      if (byte == '"') {
        quoted = !quoted;
      }
      if (!quoted && !plain) {
        at += number_size(byte);
        plain = byte == kRem;
      }
    }
    return at;
  }

  void body(const Line& line) {
    bool quoted = false;
    bool remark = false;
    bool data = false;
    for (std::size_t at = line.begin; at < line.end; ++at) {
      const std::uint8_t byte = file_[at];
      if (byte == '"') {
        quoted = !quoted;
      }
      if (quoted || remark || byte == '"') {
        out_ += static_cast<char>(byte);
        continue;
      }
      if (byte == ':') {
        data = false;
        if (at + 2 < line.end && file_[at + 1] == kRem && file_[at + 2] == kQuoteRem) {
          out_ += '\'';
          at += 2;
          remark = true;
          continue;
        }
        if (at + 1 < line.end && file_[at + 1] == kElse) {
          continue; // ELSE is kept with a colon before it, which LIST leaves out
        }
      }
      if (data) {
        out_ += static_cast<char>(byte);
        continue;
      }
      if (byte == kFunction && at + 1 < line.end) {
        ++at;
        out_ += words_.functions[file_[at] | kFirstToken];
        continue;
      }
      if (byte >= kFirstToken) {
        out_ += words_.statements[byte];
        remark = byte == kRem;
        data = byte == kData;
        continue;
      }
      if (byte < ' ') {
        number(at);
        at += number_size(byte);
        continue;
      }
      out_ += static_cast<char>(byte);
    }
  }

  void number(std::size_t at) {
    const std::uint8_t token = file_[at];
    const int value = word(at + 1);
    if (token >= kZero && token <= kNine) {
      out_ += static_cast<char>('0' + token - kZero);
      return;
    }
    constexpr int kOctalBase = 8;
    constexpr int kHexBase = 16;
    switch (token) {
    case kOctal:
      out_ += "&O" + based_number(value, kOctalBase);
      break;
    case kHex:
      out_ += "&H" + based_number(value, kHexBase);
      break;
    case kLineAddress:
      out_ += std::to_string(line_at(value));
      break;
    case kLineNumber:
      out_ += std::to_string(value);
      break;
    case kByte:
      out_ += std::to_string(value & 0xFF);
      break;
    case kInteger:
      out_ += std::to_string(static_cast<std::int16_t>(value));
      break;
    case kSingle:
    case kDouble:
      out_ += real_number(file_.subspan(at + 1, number_size(token)));
      break;
    default:
      out_ += static_cast<char>(token); // a tab
      break;
    }
  }

  // A program that has run has the addresses of lines in place of their numbers, or of the byte before.
  [[nodiscard]] int line_at(int address) const {
    for (const int candidate : {address, address + 1}) {
      const auto found = numbers_.find(candidate);
      if (found != numbers_.end()) {
        return found->second;
      }
    }
    return 0;
  }

  std::span<const std::uint8_t> file_;
  const Words& words_;
  std::vector<Line> lines_;
  std::map<int, int> numbers_; // by the lines' addresses
  std::string out_;
};

} // namespace

std::optional<std::string> list_nec_program(std::span<const std::uint8_t> file, std::span<const std::uint8_t> rom) {
  const Words words = read_words(rom);
  return Lister(file, words).list();
}

} // namespace vitrine::cores::m100
