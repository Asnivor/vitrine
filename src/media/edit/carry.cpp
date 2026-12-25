// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "media/edit/carry.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <format>
#include <numeric>
#include <utility>

namespace vitrine::media {
namespace {

using Bytes = std::vector<std::uint8_t>;

constexpr std::size_t kHeading = 128; // +3DOS's and AMSDOS's

struct HomeName {
  std::string_view start; // of FilingSystem::name()
  Home home;
};
constexpr auto kHomes = std::to_array<HomeName>({
    {"FAT", Home::Fat},
    {"AmigaDOS", Home::Amiga},
    {"PFS3", Home::Amiga},
    {"Commodore", Home::Commodore},
    {"Atari DOS", Home::Atari8},
    {"SpartaDOS", Home::Atari8},
    {"Apple DOS", Home::AppleDos},
    {"ProDOS", Home::ProDos},
    {"Acorn DFS", Home::AcornDfs},
    {"ADFS", Home::AcornAdfs},
    {"Acorn", Home::AcornTape},
    {"TR-DOS", Home::TrDos},
    {"+D", Home::Mgt},
    {"SAM DOS", Home::Sam},
    {"Opus", Home::Spectrum},
    {"MDOS", Home::Spectrum},
    {"ZX ", Home::Spectrum},
    {"+3DOS", Home::Plus3},
    {"CP/M (CPC", Home::Cpc},
    {"Amstrad CPC tape", Home::CpcTape},
    {"MSX tape", Home::Msx},
});

bool keeps_dates(Home home) { return home == Home::Fat || home == Home::Amiga || home == Home::ProDos; }

bool says_start(Home home) {
  return home == Home::AcornDfs || home == Home::AcornAdfs || home == Home::AcornTape || home == Home::Cpc ||
         home == Home::Msx;
}

bool says_line(Home home) { return home == Home::Mgt || home == Home::Spectrum || home == Home::Plus3; }

void put16(Bytes& to, std::size_t at, std::uint32_t value) {
  to[at] = static_cast<std::uint8_t>(value);
  to[at + 1] = static_cast<std::uint8_t>(value >> 8);
}

} // namespace

Home home_of(std::string_view filing_system) {
  const auto it = std::ranges::find_if(kHomes, [&](const HomeName& h) { return filing_system.starts_with(h.start); });
  return it != kHomes.end() ? it->home : Home::Other;
}

Machine machine_of(Home home) {
  switch (home) {
  case Home::Commodore:
    return Machine::Commodore;
  case Home::Atari8:
    return Machine::Atari;
  case Home::AppleDos:
  case Home::ProDos:
    return Machine::Apple;
  case Home::AcornDfs:
  case Home::AcornAdfs:
  case Home::AcornTape:
    return Machine::Acorn;
  case Home::TrDos:
  case Home::Mgt:
  case Home::Spectrum:
  case Home::Plus3:
    return Machine::Spectrum;
  case Home::Sam:
    return Machine::Sam;
  case Home::Cpc:
  case Home::CpcTape:
    return Machine::Cpc;
  case Home::Msx:
    return Machine::Msx;
  default:
    return Machine::None;
  }
}

FileMeaning meaning_of(const FileEntry& entry, std::span<const std::uint8_t> bytes, Home from) {
  FileMeaning m;
  m.machine = machine_of(from);
  const char* kind = entry.kind.c_str();
  unsigned a = 0, b = 0, c = 0;
  const auto code = [&](std::uint32_t load) {
    m.sort = FileSort::Code;
    m.load = load;
  };
  if (entry.kind.starts_with("+3DOS ") || entry.kind.starts_with("AMSDOS ")) { // the heading is in the file
    m.heading = std::min(kHeading, bytes.size());
    m.machine = entry.kind.starts_with("+") ? Machine::Spectrum : Machine::Cpc;
    if (std::sscanf(kind, "+3DOS CODE %u", &a) == 1) {
      code(a);
    } else if (entry.kind.starts_with("+3DOS BASIC") || entry.kind.starts_with("AMSDOS BASIC")) {
      m.sort = FileSort::Basic;
      if (std::sscanf(kind, "+3DOS BASIC LINE %u", &a) == 1) {
        m.line = a;
      }
    } else if (entry.kind.starts_with("AMSDOS binary") && bytes.size() >= kHeading) {
      code(le16(bytes, 21));
      m.run = le16(bytes, 26);
    } else if (entry.kind == "AMSDOS ASCII") {
      m.sort = FileSort::Text;
    }
    return m;
  }
  if (from == Home::Commodore || entry.kind.starts_with("PRG")) {
    m.machine = Machine::Commodore;
    if (entry.kind.starts_with("PRG") && bytes.size() >= 2) {
      const auto load = le16(bytes, 0);
      constexpr std::array<std::uint32_t, 6> kBasic = {0x0801, 0x0401, 0x1001, 0x1201, 0x1C01, 0x2001};
      code(load);
      m.sort = std::ranges::find(kBasic, load) != kBasic.end() ? FileSort::Basic : FileSort::Code;
      m.heading = 2;
    } else if (entry.kind == "SEQ") {
      m.sort = FileSort::Text;
    }
    return m;
  }
  if (std::sscanf(kind, "load &%X, run &%X", &a, &b) == 2 || std::sscanf(kind, "load #%X, run #%X", &a, &b) == 2) {
    if (a != 0 || b != 0) {
      code(a);
      m.run = b;
    }
  } else if (std::sscanf(kind, "CODE %u", &a) == 1 || std::sscanf(kind, "code %u,", &a) == 1) {
    code(a);
  } else if (entry.kind.starts_with("SCREEN$")) {
    code(16384);
  } else if (std::sscanf(kind, "binary A$%X", &a) == 1 || std::sscanf(kind, "BIN A$%X", &a) == 1) {
    code(a);
  } else if (std::sscanf(kind, "binary &H%X-&H%X, run &H%X", &a, &b, &c) == 3) {
    code(a);
    m.run = c;
  } else if (std::sscanf(kind, "binary &%X, entry &%X", &a, &b) == 2) {
    code(a);
    m.run = b;
  } else if (entry.kind.starts_with("BASIC") || entry.kind == "BAS" || entry.kind.ends_with(" BASIC")) {
    m.sort = FileSort::Basic;
    if (std::sscanf(kind, "BASIC LINE %u", &a) == 1) {
      m.line = a;
    }
  } else if (entry.kind == "text" || entry.kind == "TXT" || entry.kind == "ASCII") {
    m.sort = FileSort::Text;
  }
  return m;
}

Bytes plus3_heading(const FileMeaning& meaning, std::size_t size) {
  Bytes h(kHeading);
  constexpr std::string_view kMark = "PLUS3DOS\x1A";
  std::ranges::copy(kMark, h.begin());
  h[9] = 1; // the version of it
  const auto whole = static_cast<std::uint32_t>(size + kHeading);
  put16(h, 11, whole);
  put16(h, 13, whole >> 16);
  const bool basic = meaning.sort == FileSort::Basic;
  h[15] = basic ? 0 : 3;
  put16(h, 16, static_cast<std::uint32_t>(size));
  put16(h, 18, basic ? meaning.line.value_or(0x8000) : meaning.load.value_or(0));
  put16(h, 20, basic ? static_cast<std::uint32_t>(size) : 0x8000); // where its variables start: it has none known
  h[127] = static_cast<std::uint8_t>(std::accumulate(h.begin(), h.end() - 1, 0u));
  return h;
}

Bytes amsdos_heading(const FileMeaning& meaning, std::size_t size, std::string_view name) {
  Bytes h(kHeading);
  std::fill_n(h.begin() + 1, 11, std::uint8_t{' '});
  const auto [stem, extension] = split_name(name);
  const auto letters = [](std::string_view s) { return upper(plain_letters(s, ".")); };
  const auto base = letters(stem), end = letters(extension);
  std::copy_n(base.begin(), std::min<std::size_t>(base.size(), 8), h.begin() + 1);
  std::copy_n(end.begin(), std::min<std::size_t>(end.size(), 3), h.begin() + 9);
  h[18] = meaning.sort == FileSort::Basic ? 0 : 2;
  const auto length = static_cast<std::uint32_t>(size);
  const auto load = meaning.load.value_or(meaning.sort == FileSort::Basic ? 0x170 : 0);
  put16(h, 21, load);
  h[23] = 0xFF; // the first block
  put16(h, 24, length);
  put16(h, 26, meaning.run.value_or(load));
  put16(h, 64, length);
  h[66] = static_cast<std::uint8_t>(length >> 16);
  put16(h, 67, std::accumulate(h.begin(), h.begin() + 67, 0u));
  return h;
}

CarriedFile carry(const FileEntry& entry, Bytes bytes, Home from, Home to) {
  CarriedFile out;
  out.file.name = entry.name;
  out.file.date = entry.date;
  const auto m = meaning_of(entry, bytes, from);
  const bool same = from == to && from != Home::Other;
  const auto lose = [&](std::string what) { out.lost.push_back(std::move(what)); };
  if (!entry.date.empty() && !keeps_dates(to)) {
    lose("its date");
  }
  if (!entry.comment.empty()) {
    lose("its comment");
  }
  if (!entry.attributes.empty()) {
    lose("its marks (" + entry.attributes + ")");
  }
  if (same) {
    out.file.kind = entry.kind;
    out.file.bytes = std::move(bytes);
    return out;
  }
  // TR-DOS shows a file's type as the end of its name
  const bool typed_name = from == Home::TrDos && m.sort != FileSort::Unknown && entry.name.size() > 2 &&
                          entry.name[entry.name.size() - 2] == '.';
  if (typed_name) {
    out.file.name.resize(out.file.name.size() - 2);
  }
  const auto machine = machine_of(to);
  const bool same_machine = m.machine == machine && machine != Machine::None;
  const bool basic = m.sort == FileSort::Basic && same_machine;
  const bool code = m.sort != FileSort::Basic && m.load.has_value() && *m.load <= 0xFFFFFF;
  const auto load = m.load.value_or(0);
  bool address = false, type = basic || m.sort == FileSort::Text; // what the other will say
  bool take_heading = false;                                      // off the file: the other says it in its own way
  Bytes before;                                                   // the other's own way, when it is in the file
  switch (to) {
  case Home::AcornDfs:
  case Home::AcornAdfs:
  case Home::AcornTape:
    if (code) {
      out.file.kind = std::format("load &{:X}, run &{:X}", load, m.run.value_or(load));
      address = take_heading = true;
    }
    break;
  case Home::AppleDos:
  case Home::ProDos: {
    const bool dos = to == Home::AppleDos;
    if (code) {
      out.file.kind = std::format("{} A${:04X}", dos ? "binary" : "BIN", load & 0xFFFF);
      address = take_heading = true;
    } else if (basic) {
      const bool integer = entry.kind == "Integer BASIC";
      out.file.kind = dos ? (integer ? "Integer BASIC" : "Applesoft BASIC") : (integer ? "type $FA" : "BAS");
    } else if (m.sort == FileSort::Text) {
      out.file.kind = dos ? "text" : "TXT";
      if (same_machine) { // DOS 3.3 sets every letter's top bit, and ProDOS doesn't
        for (auto& b : bytes) {
          b = static_cast<std::uint8_t>(dos ? (b == 0 ? 0 : b | 0x80) : b & 0x7F);
        }
      }
    }
    break;
  }
  case Home::TrDos:
  case Home::Mgt:
  case Home::Spectrum:
    if (basic) {
      out.file.kind = m.line && says_line(to) ? std::format("BASIC LINE {}", *m.line) : "BASIC";
      take_heading = true;
    } else if (code) {
      out.file.kind = std::format("CODE {}", load & 0xFFFF);
      address = take_heading = true;
    }
    if (to == Home::TrDos && !out.file.kind.empty()) {
      std::ranges::replace(out.file.name, '.', '_'); // or the last letter would be taken for its type
    }
    break;
  case Home::Plus3:
    if (m.heading != kHeading && (basic || (code && m.machine == Machine::Spectrum))) {
      take_heading = true;
      address = code;
      before = plus3_heading(m, bytes.size() - m.heading);
    }
    break;
  case Home::Cpc:
    if (m.heading != kHeading && (basic || code) && bytes.size() - m.heading < 65536) {
      take_heading = true;
      address = code;
      before = amsdos_heading(m, bytes.size() - m.heading, out.file.name);
    }
    break;
  case Home::Commodore:
    if (code) {
      take_heading = m.heading != 0;
      before = {static_cast<std::uint8_t>(load), static_cast<std::uint8_t>(load >> 8)};
      address = true;
      out.file.kind = "PRG";
    } else if (m.sort == FileSort::Text) {
      out.file.kind = "SEQ";
    }
    break;
  case Home::Msx:
    if (basic) {
      out.file.kind = "BASIC";
    } else if (code) {
      out.file.kind = std::format("binary &H{:04X}-&H{:04X}, run &H{:04X}", load & 0xFFFF, load & 0xFFFF,
                                  m.run.value_or(load) & 0xFFFF);
      address = take_heading = true;
    }
    break;
  default:
    break;
  }
  if (take_heading) {
    bytes.erase(bytes.begin(), bytes.begin() + static_cast<std::ptrdiff_t>(std::min(m.heading, bytes.size())));
  }
  bytes.insert(bytes.begin(), before.begin(), before.end());
  const bool still_said = m.heading != 0 && !take_heading; // in the file itself, as it was
  // a Commodore's types are the end of its name on a disk that has none
  if (from == Home::Commodore && out.file.kind.empty() && (to == Home::Fat || to == Home::Amiga || to == Home::Other) &&
      (entry.kind == "PRG" || entry.kind == "SEQ" || entry.kind == "USR")) {
    auto end = entry.kind;
    std::ranges::transform(end, end.begin(), [](char c) { return static_cast<char>(c + 32); });
    out.file.name += "." + end;
    type = true;
  }
  if (m.load && !address && !still_said) {
    lose(std::format("where it loads (&{:04X})", load));
  }
  if (address && load > 0xFFFF && (load & 0xFF0000) != 0xFF0000 && to != Home::AcornDfs && to != Home::AcornAdfs &&
      to != Home::AcornTape) {
    lose(std::format("all of where it loads (&{:X})", load));
  }
  if (m.run && *m.run != load && !still_said && !(address && says_start(to))) {
    lose(std::format("where it starts (&{:04X})", *m.run));
  }
  if (m.line && !still_said && !(basic && says_line(to))) {
    lose(std::format("the line it starts from ({})", *m.line));
  }
  if (!type && !address && !still_said && !m.load && !entry.kind.empty()) {
    lose("its type (" + entry.kind + ")");
  }
  if (m.sort == FileSort::Basic && !same_machine && machine != Machine::None) {
    lose("its use as a program: it is another machine's BASIC");
  }
  out.file.bytes = std::move(bytes);
  return out;
}

} // namespace vitrine::media
