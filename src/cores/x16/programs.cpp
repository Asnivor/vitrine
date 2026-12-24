// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/x16/programs.h"

#include "devices/storage/sd_card/fat32_card.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <string>
#include <utility>

namespace vitrine::cores::x16 {
namespace {

using devices::CardFile;
using Bytes = std::vector<std::uint8_t>;

constexpr std::string_view kStartFile = "AUTOBOOT.X16";
// Copies under names that BASIC can type, whatever the program's own is.
constexpr std::string_view kProgramCopy = "VITRINE.BIN";
constexpr std::string_view kScriptCopy = "VITRINE.TXT";
constexpr std::string_view kSourceCopy = "VITRINE.BASL";
constexpr int kBasicStart = 0x0801;
// Of the 64 that every machine has. BASLOAD works in the first ones, so its script waits out of its way.
constexpr int kFarBank = 60;

// BASIC's words, as numbers; the X16's own come after CE.
constexpr std::string_view kBload = "\xCE\x95";
constexpr std::string_view kExec = "\xCE\xB8";
constexpr char kSys = '\x9E';
constexpr char kNew = '\xA2';

std::string lower(std::string_view text) {
  std::string out(text);
  std::ranges::transform(out, out.begin(),
                         [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; });
  return out;
}

bool ends_with_any(std::string_view name, std::span<const std::string_view> endings) {
  const std::string small = lower(name);
  return std::ranges::any_of(endings, [&](std::string_view ending) { return small.ends_with(ending); });
}

bool is_text_name(std::string_view name) {
  static constexpr std::array<std::string_view, 2> kEndings{".bas", ".basl"};
  return ends_with_any(name, kEndings);
}

int load_address(std::span<const std::uint8_t> program) {
  return program.size() < 2 ? 0 : program[0] | (program[1] << 8);
}

// A BASIC program as it is in memory, with its address before it.
class BasicProgram {
public:
  void line(int number, std::string_view text) {
    const auto next = static_cast<int>(kBasicStart + bytes_.size() - 2 + 4 + text.size() + 1);
    word(next);
    word(number);
    for (const char c : text) {
      bytes_.push_back(static_cast<std::uint8_t>(c));
    }
    bytes_.push_back(0);
  }
  [[nodiscard]] Bytes take() {
    word(0);
    return std::move(bytes_);
  }

private:
  void word(int value) {
    bytes_.push_back(static_cast<std::uint8_t>(value & 0xFF));
    bytes_.push_back(static_cast<std::uint8_t>(value >> 8));
  }
  Bytes bytes_{kBasicStart & 0xFF, kBasicStart >> 8};
};

std::string quoted(std::string_view name) { return "\"" + std::string(name) + "\""; }

// Machine code somewhere else than at BASIC's start.
Bytes loader_for(int address) {
  BasicProgram program;
  program.line(10, std::string(kBload) + quoted(kProgramCopy) + ",8,1," + std::to_string(address));
  program.line(20, std::string{kSys} + std::to_string(address));
  return program.take();
}

// Types the script file into BASIC's editor, as the reference guide does it (EXEC).
Bytes script_player(int bank) {
  const std::string number = std::to_string(bank);
  BasicProgram program;
  program.line(10, std::string(kBload) + quoted(kScriptCopy) + ",8," + number + ",$A000");
  program.line(20, std::string(kExec) + "$A000," + number);
  program.line(30, std::string{kNew});
  return program.take();
}

Bytes bytes_of(std::string_view text) { return {text.begin(), text.end()}; }

// Text into what the keyboard would give: capitals, and one character at a line's end.
Bytes typed(std::span<const std::uint8_t> text) {
  Bytes out;
  for (std::size_t index = 0; index < text.size(); ++index) {
    std::uint8_t c = text[index];
    if (c == '\n') {
      if (index > 0 && text[index - 1] == '\r') {
        continue;
      }
      c = '\r';
    } else if (c >= 'a' && c <= 'z') {
      c = static_cast<std::uint8_t>(c - 'a' + 'A');
    } else if (c == '\t') {
      c = ' ';
    } else if (c == 0) {
      break;
    }
    out.push_back(c);
  }
  return out;
}

bool has_line_numbers(std::span<const std::uint8_t> text) {
  const auto first = std::ranges::find_if(text, [](std::uint8_t c) { return c > ' '; });
  return first != text.end() && *first >= '0' && *first <= '9';
}

// How soon a program is chosen: lower is sooner.
int rank(const CardFile& file) {
  constexpr int kDeeper = 10;
  const auto depth = static_cast<int>(std::ranges::count(file.name, '/'));
  int kind = 1;
  if (load_address(file.data) == kBasicStart) {
    kind = 0;
  } else if (is_text_name(file.name)) {
    kind = 2;
  }
  return depth * kDeeper + kind;
}

void add_starter(std::vector<CardFile>& files, const CardFile& program) {
  const auto put = [&](std::string_view name, Bytes data) { files.push_back({std::string(name), std::move(data)}); };
  const int address = load_address(program.data);
  if (address == kBasicStart) {
    put(kStartFile, program.data);
    return;
  }
  if (!is_text_name(program.name)) {
    Bytes copy(program.data.begin() + std::min<std::ptrdiff_t>(2, std::ssize(program.data)), program.data.end());
    put(kProgramCopy, std::move(copy)); // without its address, which BLOAD doesn't look for
    put(kStartFile, loader_for(address));
    return;
  }
  Bytes script;
  int bank = 1;
  if (has_line_numbers(program.data)) {
    script = typed(program.data);
  } else {
    Bytes copy = program.data;
    put(kSourceCopy, std::move(copy));
    bank = kFarBank;
    script = bytes_of("BASLOAD" + quoted(kSourceCopy));
  }
  constexpr std::string_view kRun = "\rRUN\r";
  script.insert(script.end(), kRun.begin(), kRun.end());
  script.push_back(0);
  put(kScriptCopy, std::move(script));
  put(kStartFile, script_player(bank));
}

} // namespace

bool is_card_image(std::span<const std::uint8_t> bytes) {
  constexpr std::size_t kBlock = 512;
  return bytes.size() > kBlock && bytes.size() % kBlock == 0 && bytes[kBlock - 2] == 0x55 && bytes[kBlock - 1] == 0xAA;
}

bool is_program_name(std::string_view name) {
  static constexpr std::array<std::string_view, 5> kEndings{".prg", ".cx16", ".bas", ".basl", ".x16"};
  return ends_with_any(name, kEndings);
}

std::optional<std::vector<std::uint8_t>> card_with(std::span<const emu::NamedFile> files) {
  std::vector<CardFile> on_card;
  for (const emu::NamedFile& file : files) {
    if (!file.name.empty() && file.name.back() != '/') {
      on_card.push_back({file.name, {file.data.begin(), file.data.end()}});
    }
  }
  if (std::ranges::none_of(on_card, [](const CardFile& file) { return is_program_name(file.name); })) {
    return std::nullopt;
  }
  for (;;) {
    const auto slash = on_card.front().name.find('/');
    if (slash == std::string::npos) {
      break;
    }
    const std::string folder = on_card.front().name.substr(0, slash + 1);
    if (!std::ranges::all_of(on_card, [&](const CardFile& file) { return file.name.starts_with(folder); })) {
      break;
    }
    for (CardFile& file : on_card) {
      file.name.erase(0, folder.size());
    }
  }
  const bool starts_itself =
      std::ranges::any_of(on_card, [](const CardFile& file) { return lower(file.name) == lower(kStartFile); });
  if (!starts_itself) {
    const CardFile* first = nullptr;
    for (const CardFile& file : on_card) {
      if (is_program_name(file.name) && (first == nullptr || rank(file) < rank(*first))) {
        first = &file;
      }
    }
    const CardFile program = *first;
    add_starter(on_card, program);
  }
  return devices::make_fat32_card(on_card);
}

} // namespace vitrine::cores::x16
