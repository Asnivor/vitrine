// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "media/preview/basic_listing.h"

#include "media/preview/basic_words.h"
#include "media/volume/source.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdlib>
#include <format>
#include <numeric>

namespace vitrine::media {
namespace basic {

std::string_view Words::of(int byte) const {
  std::size_t at = 0;
  for (int n = first; byte >= n; ++n) {
    const auto end = std::min(words.find('|', at), words.size());
    if (n == byte) {
      return words.substr(at, end - at);
    }
    if (end == words.size()) {
      break;
    }
    at = end + 1;
  }
  return {};
}

} // namespace basic

namespace {

using basic::Words;
using Data = std::span<const std::uint8_t>;

std::string unknown(int byte) { return std::format("{{{:02X}}}", byte); }
bool is_letter(char c) { return c >= 'A' && c <= 'Z'; }

// The byte of a word; -1 if there is none.
int byte_of(const Words& words, std::string_view word) {
  int b = words.first;
  for (std::size_t at = 0; at <= words.words.size(); ++b) {
    const auto end = std::min(words.words.find('|', at), words.words.size());
    if (words.words.substr(at, end - at) == word) {
      return b;
    }
    at = end + 1;
  }
  return -1;
}

struct Builder {
  Listing out;
  std::size_t most;
  int last = -1;
  bool rising = true;
  void add(int number, std::string text) {
    rising = rising && number > last;
    last = number;
    if (out.lines.size() < most) {
      out.lines.push_back(std::format("{} {}", number, text));
    } else {
      out.more = true;
    }
  }
  void damaged() { out.problem = last < 0 ? "it is damaged" : std::format("it is damaged after line {}", last); }
  // `sure`: something else says that it is a program, and not only that it looks like one.
  [[nodiscard]] std::optional<Listing> done(bool sure) {
    if (out.lines.empty() || (!sure && (!rising || !out.problem.empty()))) {
      return std::nullopt;
    }
    return std::move(out);
  }
};

// Microsoft's: lines linked by address, each to a zero.

enum class Numbers : std::uint8_t { Text, Decimal, Binary }; // as typed; the MSX's; the PC's

struct Dialect {
  const char* name;
  const Words* words;
  Characters set;
  bool big = false; // words have their high byte first
  Numbers numbers = Numbers::Text;
  bool spaced = false; // listed with spaces round the words
  struct More {
    int byte;
    const Words* words;
  };
  std::array<More, 3> more = {}; // bytes that have a second one after them
  const Words* other = nullptr;  // these come before `words`
};
struct Marks { // the words that change how what follows is read
  int remark, quote, other, data;
  explicit Marks(const Words& words)
      : remark(byte_of(words, "REM")), quote(byte_of(words, "'")), other(byte_of(words, "ELSE")),
        data(byte_of(words, "DATA")) {}
};

// The MSX's: digits in pairs after an exponent.
std::string decimal(Data d) {
  if (d[0] == 0) {
    return "0";
  }
  std::string digits;
  for (const auto b : d.subspan(1)) {
    digits += static_cast<char>('0' + (b >> 4));
    digits += static_cast<char>('0' + (b & 15));
  }
  digits.erase(digits.find_last_not_of('0') + 1);
  const int point = (d[0] & 0x7F) - 0x40; // digits before it
  const auto count = static_cast<int>(digits.size());
  if (count == 0) {
    return "0";
  }
  if (point > 14 || point < -2) {
    return digits.substr(0, 1) + (count > 1 ? "." + digits.substr(1) : "") + std::format("E{:+03}", point - 1);
  }
  if (point <= 0) {
    return "." + std::string(static_cast<std::size_t>(-point), '0') + digits;
  }
  if (count <= point) {
    return digits + std::string(static_cast<std::size_t>(point - count), '0');
  }
  digits.insert(static_cast<std::size_t>(point), ".");
  return digits;
}

// Microsoft's binary numbers: an exponent last, the sign in place of the mantissa's top bit.
double binary(Data d) {
  const auto exponent = d.back();
  if (exponent == 0) {
    return 0;
  }
  double value = 0;
  for (std::size_t i = 0; i + 1 < d.size(); ++i) {
    const int b = i + 2 == d.size() ? d[i] | 0x80 : d[i];
    value = (value + b) / 256;
  }
  return std::ldexp((d[d.size() - 2] & 0x80) != 0 ? -value : value, exponent - 128);
}

std::string number_text(double value, int digits) {
  auto text = std::format("{:.{}G}", value, digits);
  if (text.starts_with("0.")) {
    text.erase(0, 1);
  }
  return text;
}

// A number kept as such at `at`, which goes on after it; false if it isn't one.
bool kept_number(Data d, std::size_t& at, Numbers kind, std::string& out) {
  const auto b = d[at];
  const std::size_t size = b == 0x0B || b == 0x0C || b == 0x0D || b == 0x0E || b == 0x1C ? 2
                           : b == 0x0F                                                   ? 1
                           : b == 0x1D                                                   ? 4
                           : b == 0x1F                                                   ? 8
                                                                                         : 0;
  if (b >= 0x11 && b <= 0x1B) {
    out += std::to_string(b - 0x11);
    ++at;
    return true;
  }
  if (size == 0 || at + 1 + size > d.size()) {
    return false;
  }
  const auto value = d.subspan(at + 1, size);
  switch (b) {
  case 0x0B:
    out += std::format("&O{:o}", le16(value, 0));
    break;
  case 0x0C:
    out += std::format("&H{:X}", le16(value, 0));
    break;
  case 0x0D:
  case 0x0E:
    out += std::to_string(le16(value, 0));
    break;
  case 0x0F:
    out += std::to_string(value[0]);
    break;
  case 0x1C:
    out += std::to_string(static_cast<std::int16_t>(le16(value, 0)));
    break;
  default: {
    const bool single = b == 0x1D;
    const auto text = kind == Numbers::Decimal ? decimal(value) : number_text(binary(value), single ? 7 : 16);
    const bool whole = text.find_first_of(".E") == std::string::npos;
    // the usual kind has a mark only where it would pass for an integer
    const bool usual = single == (kind == Numbers::Binary);
    out += text + (!usual                                                ? (single ? "!" : "#")
                   : whole && std::abs(std::atof(text.c_str())) <= 32767 ? (single ? "!" : "#")
                                                                         : "");
    break;
  }
  }
  at += 1 + size;
  return true;
}

// The line at `at`; gives where the next begins, or nothing if it has no end.
std::optional<std::size_t> linked_line(Data d, std::size_t at, const Dialect& l, const Marks& marks, std::string& out) {
  bool quoted = false, remarked = false, data = false;
  const auto next = [&](std::size_t n) { return at + n < d.size() ? static_cast<int>(d[at + n]) : -2; };
  while (at < d.size()) {
    const auto b = d[at];
    if (b == 0) {
      return at + 1;
    }
    if (quoted || remarked || (data && b != ':')) {
      quoted = quoted != (b == '"' && !remarked);
      out += character(b, l.set);
      ++at;
      continue;
    }
    if (b == ':') {
      data = false;
      if (next(1) >= 0x80 &&
          (next(1) == marks.other || next(1) == marks.quote)) { // these are kept with a colon that isn't listed
        ++at;
        continue;
      }
      if (next(1) >= 0x80 && next(1) == marks.remark && next(2) == marks.quote) {
        at += 2;
        continue;
      }
    }
    if (l.numbers != Numbers::Text && b < 0x20 && kept_number(d, at, l.numbers, out)) {
      continue;
    }
    if (b < 0x80) {
      quoted = b == '"';
      out += character(b, l.set);
      ++at;
      continue;
    }
    if (l.set == Characters::Petscii && b == 0xFF) {
      out += "π";
      ++at;
      continue;
    }
    const auto more = std::ranges::find_if(l.more, [&](const auto& m) { return m.words != nullptr && m.byte == b; });
    const bool two = more != l.more.end() && at + 1 < d.size() && !more->words->of(d[at + 1]).empty();
    auto word = two ? more->words->of(d[at + 1]) : l.other != nullptr ? l.other->of(b) : std::string_view{};
    word = word.empty() ? l.words->of(b) : word;
    if (word.empty()) {
      out += unknown(b);
    } else if (l.spaced) {
      out += (out.empty() || out.back() == ' ' ? "" : " ") + std::string(word) + " ";
    } else {
      out += word;
    }
    remarked = !two && (b == marks.remark || b == marks.quote);
    data = !two && b == marks.data;
    at += two ? 2 : 1;
    if (l.numbers == Numbers::Binary && word == "WHILE" && at < d.size() && l.words->of(d[at]) == "+") {
      ++at; // it is always there and never listed
    }
  }
  return std::nullopt;
}

std::optional<Listing> linked(Data d, std::size_t at, const Dialect& l, bool sure, std::size_t most) {
  Builder lines{{l.name, {}, false, {}}, most};
  const Marks marks(*l.words);
  std::optional<int> base; // the address of the file's first byte, as the links have it
  bool agree = true;
  const auto word = [&](std::size_t n) { return l.big ? d[n] << 8 | d[n + 1] : static_cast<int>(le16(d, n)); };
  while (true) {
    if (at + 2 > d.size()) {
      if (at < d.size() || !sure) {
        lines.damaged();
      }
      break;
    }
    const int link = word(at);
    if (link == 0 || (sure && (l.big ? d[at] : d[at + 1]) == 0)) {
      break;
    }
    if (at + 4 > d.size()) {
      lines.damaged();
      break;
    }
    const int number = word(at + 2);
    std::string text;
    const auto next = linked_line(d, at + 4, l, marks, text);
    if (!next) {
      lines.damaged();
      break;
    }
    const int its = (link - static_cast<int>(*next)) & 0xFFFF;
    agree = agree && (!base || *base == its);
    base = its;
    lines.add(number, std::move(text));
    at = *next;
  }
  return !sure && !agree ? std::nullopt : lines.done(sure);
}

// The KC 85's and 87's BASIC on tape: "SSS" three times over and the name, eleven bytes that a file may have or not;
// the program's length; then its lines.
std::optional<Listing> kc(Data d, const Dialect& l, bool sure, std::size_t most) {
  const bool named = d.size() > 11 && d[0] == 0xD3 && d[1] == 0xD3 && d[2] == 0xD3;
  const std::size_t at = named ? 13 : 2;
  return at < d.size() ? linked(d, at, l, sure, most) : std::nullopt;
}

// Sinclair's: each line has its length, and numbers follow their digits in binary.

void sinclair_word(std::string& out, std::string_view word) {
  if (is_letter(word.front()) && !out.empty() && out.back() != ' ') {
    out += ' ';
  }
  out += word;
  if ((is_letter(word.back()) || word.back() == '$') && word != "RND" && word != "INKEY$" && word != "PI") {
    out += ' ';
  }
}

std::string sinclair_line(Data line, bool sam) {
  const auto& words = sam ? basic::kSam : basic::kSpectrum;
  std::string out;
  for (std::size_t i = 0; i < line.size(); ++i) {
    const auto b = line[i];
    if (b == 0x0E) {
      i += 5;
    } else if (b >= 0x10 && b <= 0x17) { // colours and places
      i += b >= 0x16 ? 2 : 1;
    } else if (sam && b == 0xFF && i + 1 < line.size()) {
      const auto word = words.of(line[++i]);
      if (word.empty()) {
        out += unknown(line[i]);
      } else {
        sinclair_word(out, word);
      }
    } else if (const auto word = b >= (sam ? 0x85 : 0xA3) ? words.of(b) : std::string_view{}; !word.empty()) {
      sinclair_word(out, word);
    } else if (b >= 0x20) {
      out += character(b, Characters::Spectrum);
    }
  }
  return out;
}

std::string zx81_line(Data line) {
  std::string out;
  for (std::size_t i = 0; i < line.size(); ++i) {
    const auto b = line[i];
    if (b == 0x7E) {
      i += 5;
    } else if (b >= 0xC0 || (b >= 0x40 && b <= 0x42)) {
      static constexpr std::array<std::string_view, 3> kFirst = {"RND", "INKEY$", "PI"};
      const auto word = b < 0xC0 ? kFirst[b - 0x40u] : basic::kZx81.of(b);
      if (word.empty()) {
        out += unknown(b);
      } else {
        sinclair_word(out, word);
      }
    } else {
      out += character(b >= 0x80 ? b & 0x3F : b, Characters::Zx81); // the inverse ones as they are
    }
  }
  return out;
}

enum class Sinclair : std::uint8_t { Spectrum, Sam, Zx81 };
std::optional<Listing> sinclair(Data d, Sinclair machine, bool sure, std::size_t most) {
  static constexpr std::array<const char*, 3> kNames = {"Spectrum BASIC", "SAM BASIC", "ZX81 BASIC"};
  Builder lines{{kNames[static_cast<std::size_t>(machine)], {}, false, {}}, most};
  const bool zx81 = machine == Sinclair::Zx81;
  std::size_t at = 0;
  if (zx81) { // the machine's own variables come first, from 4009h
    if (d.size() < 0x80 || d[0] != 0) {
      return std::nullopt;
    }
    const auto screen = le16(d, 3);
    if (screen < 0x407D || screen - 0x4009u > d.size()) {
      return std::nullopt;
    }
    d = d.first(screen - 0x4009u);
    at = 0x74;
  }
  while (at + 4 <= d.size()) {
    const int number = d[at] << 8 | d[at + 1];
    if (number > (machine == Sinclair::Sam ? 0xFEFF : 0x3FFF)) {
      break; // the variables
    }
    const std::size_t length = le16(d, at + 2);
    if (length == 0 || at + 4 + length > d.size() || d[at + 3 + length] != (zx81 ? 0x76 : 0x0D)) {
      lines.damaged();
      break;
    }
    const auto line = d.subspan(at + 4, length - 1);
    lines.add(number, zx81 ? zx81_line(line) : sinclair_line(line, machine == Sinclair::Sam));
    at += 4 + length;
  }
  return lines.done(sure);
}

// Locomotive's, of the CPC.

std::string locomotive_line(Data line) {
  std::string out;
  bool quoted = false, remarked = false;
  const auto left = [&](std::size_t i, std::size_t n) { return i + n < line.size(); };
  for (std::size_t i = 0; i < line.size(); ++i) {
    const auto b = line[i];
    if (quoted || remarked) {
      quoted = quoted != (b == '"' && !remarked);
      out += character(b, Characters::Ascii);
    } else if (b == 1) { // between statements; not listed before ELSE and '
      out += left(i, 1) && (line[i + 1] == 0x97 || line[i + 1] == 0xC0) ? "" : ":";
    } else if ((b >= 0x02 && b <= 0x0D) || b == 0x7C) { // a name, after where its value was
      i += b == 0x7C ? 1 : 2;
      out += b == 0x7C ? "|" : "";
      while (left(i, 1)) {
        const auto c = line[++i];
        out += character(c & 0x7F, Characters::Ascii);
        if ((c & 0x80) != 0) {
          break;
        }
      }
      out += b == 2 ? "%" : b == 3 ? "$" : b == 4 ? "!" : "";
    } else if (b >= 0x0E && b <= 0x18) {
      out += std::to_string(b - 0x0E);
    } else if (b == 0x19 && left(i, 1)) {
      out += std::to_string(line[++i]);
    } else if (b >= 0x1A && b <= 0x1E && left(i, 2)) {
      const auto value = le16(line, i + 1);
      out += b == 0x1B ? std::format("&X{:b}", value) : b == 0x1C ? std::format("&{:X}", value) : std::to_string(value);
      i += 2;
    } else if (b == 0x1F && left(i, 5)) {
      out += number_text(binary(line.subspan(i + 1, 5)), 9);
      i += 5;
    } else if (b == 0xFF && left(i, 1)) {
      const auto word = basic::kLocomotiveFunctions.of(line[++i]);
      out += word.empty() ? unknown(line[i]) : std::string(word);
    } else if (b >= 0x80) {
      const auto word = basic::kLocomotive.of(b);
      out += word.empty() ? unknown(b) : std::string(word);
      remarked = word == "REM" || word == "'";
    } else {
      quoted = b == '"';
      out += character(b, Characters::Ascii);
    }
  }
  return out;
}

std::optional<Listing> locomotive(Data d, bool sure, std::size_t most) {
  Builder lines{{"Locomotive BASIC", {}, false, {}}, most};
  for (std::size_t at = 0; at + 2 <= d.size();) {
    const std::size_t length = le16(d, at);
    if (length == 0) {
      break;
    }
    if (length < 5 || at + length > d.size() || d[at + length - 1] != 0) {
      lines.damaged();
      break;
    }
    lines.add(static_cast<int>(le16(d, at + 2)), locomotive_line(d.subspan(at + 4, length - 5)));
    at += length;
  }
  return lines.done(sure);
}

// The BBC's.

std::string bbc_line(Data line) {
  std::string out;
  bool quoted = false, remarked = false;
  for (std::size_t i = 0; i < line.size(); ++i) {
    const auto b = line[i];
    if (quoted || remarked || (b < 0x7F && b != '"')) {
      quoted = quoted != (b == '"' && !remarked);
      out += character(b, Characters::Bbc);
      continue;
    }
    if (b == '"') {
      quoted = true;
      out += '"';
      continue;
    }
    if (b == 0x8D && i + 3 < line.size()) { // a line's number, kept free of control codes
      const int low = line[i + 2] ^ (line[i + 1] & 0x30) << 2, high = line[i + 3] ^ (line[i + 1] & 0x0C) << 4;
      out += std::to_string((high & 0xFF) << 8 | (low & 0xFF));
      i += 3;
      continue;
    }
    std::string_view word;
    if (b >= 0xC6 && b <= 0xC8 && i + 1 < line.size()) { // BASIC V's
      const auto& more = b == 0xC6 ? basic::kBbcFunctions : b == 0xC7 ? basic::kBbcCommands : basic::kBbcStatements;
      word = more.of(line[i + 1]);
      i += word.empty() ? 0 : 1;
    } else {
      word = basic::kBbc.of(b);
    }
    out += word.empty() ? unknown(b) : std::string(word);
    remarked = word == "REM" || word == "DATA";
  }
  return out;
}

std::optional<Listing> bbc(Data d, bool sure, std::size_t most) {
  Builder lines{{"BBC BASIC", {}, false, {}}, most};
  std::size_t at = 0;
  while (true) {
    if (at + 2 > d.size() || d[at] != 0x0D) {
      lines.damaged();
      break;
    }
    if (d[at + 1] >= 0x80) {
      break; // the end
    }
    const std::size_t length = at + 4 <= d.size() ? d[at + 3] : 0;
    if (length < 4 || at + length > d.size()) {
      lines.damaged();
      break;
    }
    lines.add(d[at + 1] << 8 | d[at + 2], bbc_line(d.subspan(at + 4, length - 4)));
    at += length;
  }
  return lines.done(sure);
}

// Apple's Integer BASIC.

std::optional<Listing> integer(Data d, bool sure, std::size_t most) {
  Builder lines{{"Integer BASIC", {}, false, {}}, most};
  for (std::size_t at = 0; at < d.size() && d[at] != 0;) {
    const std::size_t length = d[at];
    if (length < 4 || at + length > d.size() || d[at + length - 1] != 1) {
      lines.damaged();
      break;
    }
    const auto line = d.subspan(at + 3, length - 4);
    std::string out;
    bool quoted = false, remarked = false, name = false;
    for (std::size_t i = 0; i < line.size(); ++i) {
      const auto b = line[i];
      if (b >= 0x80) {
        const bool digit = b >= 0xB0 && b <= 0xB9;
        if (digit && !name && !quoted && !remarked && i + 2 < line.size()) {
          out += std::to_string(le16(line, i + 1));
          i += 2;
          continue;
        }
        name = true;
        out += character(b, Characters::Apple);
        continue;
      }
      name = false;
      const auto word = basic::kInteger.of(b);
      if (remarked || word.empty()) {
        out += unknown(b);
      } else if (is_letter(word.front())) {
        out += (out.empty() || out.back() == ' ' ? "" : " ") + std::string(word) + (word.back() == '(' ? "" : " ");
      } else {
        out += word;
      }
      quoted = b == 0x28 || (quoted && b != 0x29);
      remarked = remarked || b == 0x5D;
    }
    lines.add(static_cast<int>(le16(d, at + 1)), std::move(out));
    at += length;
  }
  return lines.done(sure);
}

// Atari's: the names of its variables are kept apart, and each statement says how long it is.

std::string atari_number(Data d) { // six bytes: an exponent of 100, and five pairs of digits
  if (d[0] == 0) {
    return "0";
  }
  double value = 0;
  for (std::size_t i = 1; i < 6; ++i) {
    value = value * 100 + (d[i] >> 4) * 10 + (d[i] & 15);
  }
  return number_text(value * std::pow(100.0, (d[0] & 0x7F) - 0x40 - 4), 10);
}

std::optional<Listing> atari(Data d, bool sure, std::size_t most) {
  if (d.size() < 20 || le16(d, 0) != 0) {
    return std::nullopt;
  }
  const auto names_at = le16(d, 2), names_end = le16(d, 4), table = le16(d, 8);
  const auto place = [&](std::uint32_t address) { return static_cast<std::size_t>(address) - names_at + 14; };
  if (names_at < 14 || names_end < names_at || table < names_end || place(table) >= d.size()) {
    return std::nullopt;
  }
  std::vector<std::string> names;
  std::string name;
  for (const auto b : d.subspan(14, place(names_end) - 14)) {
    name += character(b & 0x7F, Characters::Atascii);
    if ((b & 0x80) != 0) {
      names.push_back(std::move(name));
      name.clear();
    }
  }
  Builder lines{{"Atari BASIC", {}, false, {}}, most};
  for (auto at = place(table); at + 3 <= d.size();) {
    const auto number = le16(d, at);
    const std::size_t length = d[at + 2];
    if (number >= 0x8000) {
      break; // what was typed last
    }
    if (length < 5 || at + length > d.size()) {
      lines.damaged();
      break;
    }
    const auto line = d.subspan(at, length);
    std::string out;
    for (std::size_t i = 3; i + 1 < length;) {
      const std::size_t end = line[i];
      if (end <= i + 1 || end > length) {
        lines.damaged();
        break;
      }
      const int statement = line[i + 1];
      const auto word = basic::kAtari.of(statement);
      out += word.empty() ? "" : std::string(word) + (word.back() == ' ' ? "" : " ");
      i += 2;
      if (statement < 2 || statement == 0x37) { // the rest is as typed
        for (; i < end && line[i] != 0x9B; ++i) {
          out += character(line[i], Characters::Atascii);
        }
        i = end;
        continue;
      }
      while (i < end) {
        const auto b = line[i++];
        if (b >= 0x80) {
          out += b - 0x80u < names.size() ? names[b - 0x80u] : unknown(b);
        } else if (b == 0x0E && i + 6 <= end) {
          out += atari_number(line.subspan(i, 6));
          i += 6;
        } else if (b == 0x0F && i < end) {
          const auto size = std::min<std::size_t>(line[i], end - i - 1);
          out += '"';
          for (std::size_t n = 0; n < size; ++n) {
            out += character(line[i + 1 + n], Characters::Atascii);
          }
          out += '"';
          i += 1 + size;
        } else {
          const auto symbol = basic::kAtariOperators.of(b);
          const bool between = (b >= 0x17 && b <= 0x1B) || (b >= 0x28 && b <= 0x2A);
          out += between ? " " + std::string(symbol) + " " : std::string(symbol);
        }
      }
    }
    lines.add(static_cast<int>(number), std::move(out));
    at += length;
  }
  return lines.done(sure);
}

const Dialect kCommodore35{"Commodore BASIC", &basic::kCommodore, Characters::Petscii};
const Dialect kCommodore7{"Commodore BASIC 7",
                          &basic::kCommodore,
                          Characters::Petscii,
                          false,
                          Numbers::Text,
                          false,
                          {{{0xCE, &basic::kBasic7Functions}, {0xFE, &basic::kBasic7}, {}}}};
// Commodore's versions share their first words: BASIC 4 has others from CCh on.
const Dialect kCommodore4{"Commodore BASIC 4", &basic::kCommodore, Characters::Petscii, false, Numbers::Text, false, {},
                          &basic::kBasic4};
const Dialect kCommodore10{"Commodore BASIC 10",
                           &basic::kCommodore,
                           Characters::Petscii,
                           false,
                           Numbers::Text,
                           false,
                           {{{0xCE, &basic::kBasic10Functions}, {0xFE, &basic::kBasic10Commands}, {}}},
                           &basic::kBasic10};
const Dialect kApplesoft{"Applesoft BASIC", &basic::kApplesoft, Characters::Apple, false, Numbers::Text, true};
const Dialect kOric{"Oric BASIC", &basic::kOric, Characters::Ascii};
const Dialect kTrs80{"TRS-80 BASIC", &basic::kTrs80, Characters::Ascii};
const Dialect kDragon{"Dragon BASIC",
                      &basic::kDragon,
                      Characters::Ascii,
                      true,
                      Numbers::Text,
                      false,
                      {{{0xFF, &basic::kDragonFunctions}, {}, {}}}};
const Dialect kColor{"Color BASIC",
                     &basic::kColor,
                     Characters::Ascii,
                     true,
                     Numbers::Text,
                     false,
                     {{{0xFF, &basic::kColorFunctions}, {}, {}}}};
const Dialect kThomson{"Thomson BASIC",
                       &basic::kThomson,
                       Characters::Ascii,
                       true,
                       Numbers::Text,
                       false,
                       {{{0xFF, &basic::kThomsonFunctions}, {}, {}}}};
const Dialect kMsx{"MSX BASIC",
                   &basic::kMsx,
                   Characters::Ascii,
                   false,
                   Numbers::Decimal,
                   false,
                   {{{0xFF, &basic::kMsxFunctions}, {}, {}}}};
const Dialect kGw{"GW-BASIC",
                  &basic::kGw,
                  Characters::Pc,
                  false,
                  Numbers::Binary,
                  false,
                  {{{0xFD, &basic::kGwFiles}, {0xFE, &basic::kGwStatements}, {0xFF, &basic::kGwFunctions}}}};
const Dialect kKc85{"KC 85 BASIC", &basic::kKc85, Characters::Ascii};
const Dialect kKc87{"KC 87 BASIC", &basic::kKc87, Characters::Ascii};

std::optional<Listing> commodore(Data d, const std::string& kind, bool sure, std::size_t most) {
  if (d.size() < 6) {
    return std::nullopt;
  }
  auto address = le16(d, 0);
  std::size_t at = 2;
  if (const auto mark = kind.find('$'); mark != std::string::npos) { // a tape's: the address isn't in the file
    unsigned told = 0;
    for (const char c : kind.substr(mark + 1, 4)) {
      told = told * 16 + static_cast<unsigned>(c <= '9' ? c - '0' : c - 'A' + 10);
    }
    at = told == address ? 2 : 0;
    address = static_cast<decltype(address)>(told);
  }
  static constexpr std::array<unsigned, 7> kStarts = {0x0401, 0x0801, 0x1001, 0x1201, 0x1C01, 0x2001, 0x4001};
  const auto link = le16(d, at);
  if (std::ranges::find(kStarts, address) == kStarts.end() || link <= address + 4u || link > address + 0x100u) {
    return std::nullopt;
  }
  return linked(d, at,
                address == 0x1C01 || address == 0x4001 ? kCommodore7
                : address == 0x2001                    ? kCommodore10
                : address == 0x0401                    ? kCommodore4
                                                       : kCommodore35,
                sure, most);
}

bool contains(std::string_view text, std::string_view part) { return text.find(part) != std::string_view::npos; }

// +3DOS's or AMSDOS's own header, which such a disk's files have before their contents.
Data without_header(Data d) {
  if (d.size() < 128) {
    return d;
  }
  if (std::equal(d.begin(), d.begin() + 9, "PLUS3DOS\x1A")) {
    return d.subspan(128);
  }
  const auto sum = std::accumulate(d.begin(), d.begin() + 67, 0u);
  return sum != 0 && le16(d, 67) == (sum & 0xFFFF) ? d.subspan(128) : d;
}

} // namespace

std::optional<Listing> list_basic(Data file, const FileAbout& a, std::size_t most) {
  const auto d = without_header(file);
  const bool header = d.size() != file.size();
  const auto extension = [&](std::string_view e) {
    return a.name.size() > e.size() &&
           std::ranges::equal(a.name.substr(a.name.size() - e.size()), e,
                              [](char x, char y) { return (x >= 'a' && x <= 'z' ? x - 32 : x) == y; });
  };
  const bool program = contains(a.kind, "BASIC") || a.kind == "BAS";
  const bool perhaps = program || extension(".BAS"); // of an unknown machine: only what is right in every way
  if (d.size() < 5 || contains(a.kind, "array") || contains(a.kind, "as text") || contains(a.kind, "protected")) {
    return std::nullopt;
  }
  if (contains(a.system, "Commodore") || a.kind.starts_with("PRG") || extension(".PRG")) {
    return commodore(d, a.kind, false, most);
  }
  if (contains(a.system, "Apple DOS") || contains(a.system, "ProDOS")) {
    if (contains(a.kind, "Integer") || a.kind == "INT") {
      return integer(d, true, most);
    }
    return program ? linked(d, 0, kApplesoft, true, most) : std::nullopt;
  }
  if (contains(a.kind, "SAM BASIC")) {
    return sinclair(d, Sinclair::Sam, true, most);
  }
  if ((a.for_machine("kc85") || a.for_machine("kc87")) && extension(".SSS")) {
    return kc(d, a.for_machine("kc85") ? kKc85 : kKc87, true, most);
  }
  if (contains(a.kind, "AMSDOS")) {
    return program ? locomotive(d, true, most) : std::nullopt;
  }
  if (contains(a.kind, "+3DOS") || contains(a.system, "TR-DOS")) {
    return program ? sinclair(d, Sinclair::Spectrum, true, most) : std::nullopt;
  }
  if (contains(a.system, "Acorn") || contains(a.system, "ADFS") || a.for_machine("bbcmicro") ||
      a.for_machine("electron")) {
    return d[0] == 0x0D ? bbc(d, false, most) : std::nullopt;
  }
  if (contains(a.system, "Atari DOS") || contains(a.system, "SpartaDOS") || a.for_machine("atari800")) {
    return atari(d, false, most);
  }
  if (a.for_machine("zxspectrum")) {
    return program ? sinclair(d, Sinclair::Spectrum, true, most) : std::nullopt;
  }
  if (a.for_machine("zx81") || extension(".P")) {
    return sinclair(d, Sinclair::Zx81, false, most);
  }
  if (a.for_machine("oric")) {
    return program ? linked(d, 0, kOric, true, most) : std::nullopt;
  }
  if (a.for_machine("trs80") || contains(a.system, "TRSDOS")) {
    return d[0] == 0xFF ? linked(d, 1, kTrs80, false, most)
           : program    ? linked(d, 0, kTrs80, false, most)
                        : std::nullopt;
  }
  // the Color Computer's, the Dragon's and Thomson's disks have a mark and a length first
  if (const bool colour = contains(a.system, "Color") || contains(a.system, "RS-DOS"),
      thomson = contains(a.system, "Thomson");
      program && (colour || thomson || a.for_machine("dragon") || a.for_machine("coco") || a.for_machine("thomson"))) {
    const std::size_t at = d[0] == 0xFF ? 3 : d[0] == 0x55 && d.size() > 14 ? 9 : 0; // 55h: DragonDOS's
    const bool dragon = d[0] == 0x55 || (!colour && !thomson && !a.for_machine("coco"));
    return linked(d, at, thomson || a.for_machine("thomson") ? kThomson : dragon ? kDragon : kColor, true, most);
  }
  if (d[0] == 0xFF && perhaps) { // the MSX's programs are at 8000h and above, and the PC's far below
    const auto link = d.size() > 3 ? le16(d, 1) : 0u;
    return linked(d, 1, a.for_machine("msx") || link >= 0x8000 ? kMsx : kGw, false, most);
  }
  if (!perhaps) {
    return std::nullopt;
  }
  if (header) {
    return locomotive(d, false, most);
  }
  if (auto found = sinclair(d, Sinclair::Spectrum, false, most)) {
    return found;
  }
  if (auto found = locomotive(d, false, most)) {
    return found;
  }
  if (auto found = linked(d, 0, kMsx, false, most)) { // a tape's, without the mark
    return found;
  }
  return bbc(d, false, most);
}

} // namespace vitrine::media
