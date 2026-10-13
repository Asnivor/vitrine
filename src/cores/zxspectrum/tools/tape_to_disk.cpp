// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/zxspectrum/tools/tape_to_disk.h"

#include "devices/storage/tape/formats/tape_formats.h"

#include <iterator>
#include <set>
#include <stdexcept>

namespace vitrine::cores::zx {

namespace {

using devices::plus3dos::FileType;

// The Spectrum's keyword tokens, &A3 (SPECTRUM) to &FF (COPY).
constexpr const char* kTokens[] = {
    "SPECTRUM", "PLAY",   "RND",     "INKEY$",  "PI",     "FN",      "POINT",   "SCREEN$", "ATTR",   "AT",     "TAB",
    "VAL$",     "CODE",   "VAL",     "LEN",     "SIN",    "COS",     "TAN",     "ASN",     "ACS",    "ATN",    "LN",
    "EXP",      "INT",    "SQR",     "SGN",     "ABS",    "PEEK",    "IN",      "USR",     "STR$",   "CHR$",   "NOT",
    "BIN",      "OR",     "AND",     "<=",      ">=",     "<>",      "LINE",    "THEN",    "TO",     "STEP",   "DEF FN",
    "CAT",      "FORMAT", "MOVE",    "ERASE",   "OPEN #", "CLOSE #", "MERGE",   "VERIFY",  "BEEP",   "CIRCLE", "INK",
    "PAPER",    "FLASH",  "BRIGHT",  "INVERSE", "OVER",   "OUT",     "LPRINT",  "LLIST",   "STOP",   "READ",   "DATA",
    "RESTORE",  "NEW",    "BORDER",  "CONTINUE", "DIM",   "REM",     "FOR",     "GO TO",   "GO SUB", "INPUT",  "LOAD",
    "LIST",     "LET",    "PAUSE",   "NEXT",    "POKE",   "PRINT",   "PLOT",    "RUN",     "SAVE",   "RANDOMIZE", "IF",
    "CLS",      "DRAW",   "CLEAR",   "RETURN",  "COPY"};

static_assert(std::size(kTokens) == 0x100 - 0xA3, "one name per token, &A3 to &FF");

constexpr std::uint8_t kLoad = 0xEF;
constexpr std::uint8_t kMerge = 0xD5;
constexpr std::uint8_t kCode = 0xAF;
constexpr std::uint8_t kScreen = 0xAA;
constexpr std::uint8_t kData = 0xE4;
constexpr std::uint8_t kRem = 0xEA;
constexpr std::uint8_t kNumber = 0x0E;  // five bytes of the number follow

std::string trim(std::string s) {
  while (!s.empty() && s.back() == ' ') {
    s.pop_back();
  }
  return s;
}

// The program's lines: number, then the line's bytes (without the length, with the ENTER).
struct Line {
  int number;
  std::vector<std::uint8_t> body;
};

std::vector<Line> lines_of(std::span<const std::uint8_t> p) {
  std::vector<Line> out;
  std::size_t at = 0;
  while (at + 4 <= p.size()) {
    const int number = (p[at] << 8) | p[at + 1];
    const std::size_t length = p[at + 2] | (p[at + 3] << 8);
    if (number > 9999 || at + 4 + length > p.size()) {
      break;  // the variables, or the end
    }
    out.push_back({number, {p.begin() + static_cast<std::ptrdiff_t>(at + 4), p.begin() + static_cast<std::ptrdiff_t>(at + 4 + length)}});
    at += 4 + length;
  }
  return out;
}

} // namespace

std::vector<std::string> basic_listing(std::span<const std::uint8_t> program) {
  std::vector<std::string> out;
  for (const auto& line : lines_of(program)) {
    std::string text = std::to_string(line.number) + " ";
    bool in_rem = false;
    bool in_string = false;
    for (std::size_t i = 0; i < line.body.size(); ++i) {
      const auto b = line.body[i];
      if (b == 0x0D) {
        break;
      }
      if (b == kNumber && !in_string && !in_rem) {
        i += 5;  // the number's text is already there; skip its binary form
        continue;
      }
      if (b == '"' && !in_rem) {
        in_string = !in_string;
      }
      if (b >= 0xA3 && !in_string && !in_rem) {
        const std::string token = kTokens[b - 0xA3];
        if (!text.empty() && text.back() != ' ') {
          text += ' ';
        }
        text += token + " ";
        in_rem = b == kRem;
      } else if (b >= 32 && b < 127) {
        text += static_cast<char>(b);
      } else if (b == 0x60) {
        text += "\xC2\xA3";
      } else {
        text += '?';
      }
    }
    out.push_back(trim(text));
  }
  return out;
}

std::vector<std::uint8_t> rewrite_loads(std::span<const std::uint8_t> program, const std::vector<TapeFile>& files,
                                        std::size_t& next) {
  // the rest of the program (its variables) is copied as it is
  std::vector<std::uint8_t> out;
  std::size_t consumed = 0;
  for (auto line : lines_of(program)) {
    consumed += 4 + line.body.size();
    std::vector<std::uint8_t> body;
    bool in_rem = false;
    for (std::size_t i = 0; i < line.body.size(); ++i) {
      const auto b = line.body[i];
      if (b == kNumber && !in_rem) {
        body.insert(body.end(), line.body.begin() + static_cast<std::ptrdiff_t>(i),
                    line.body.begin() + static_cast<std::ptrdiff_t>(std::min(i + 6, line.body.size())));
        i += 5;
        continue;
      }
      body.push_back(b);
      if (b == kRem) {
        in_rem = true;
      }
      if (in_rem || (b != kLoad && b != kMerge)) {
        continue;
      }
      // LOAD / MERGE: spaces, then a string literal to replace
      std::size_t j = i + 1;
      while (j < line.body.size() && line.body[j] == ' ') {
        body.push_back(line.body[j++]);
      }
      if (j >= line.body.size() || line.body[j] != '"') {
        continue;  // LOAD a$ and the like: left alone
      }
      std::size_t end = j + 1;
      while (end < line.body.size() && line.body[end] != '"') {
        ++end;
      }
      // what follows the name says what is loaded
      std::size_t k = end + 1;
      while (k < line.body.size() && line.body[k] == ' ') {
        ++k;
      }
      const auto what = k < line.body.size() ? line.body[k] : 0;
      const bool code = what == kCode || what == kScreen;
      const bool data = what == kData;
      std::string name;
      for (std::size_t f = next; f < files.size(); ++f) {
        const auto t = files[f].type;
        const bool fits = code ? t == FileType::Code
                          : data ? (t == FileType::NumberArray || t == FileType::CharacterArray)
                                 : t == FileType::Basic;
        if (fits) {
          name = files[f].disk_name;
          next = f + 1;
          break;
        }
      }
      body.push_back('"');
      if (name.empty()) {
        // no file left of that type: keep what the tape asked for
        body.insert(body.end(), line.body.begin() + static_cast<std::ptrdiff_t>(j + 1),
                    line.body.begin() + static_cast<std::ptrdiff_t>(end));
      } else {
        body.insert(body.end(), name.begin(), name.end());
      }
      body.push_back('"');
      i = end;
    }
    out.push_back(static_cast<std::uint8_t>(line.number >> 8));
    out.push_back(static_cast<std::uint8_t>(line.number & 0xFF));
    out.push_back(static_cast<std::uint8_t>(body.size() & 0xFF));
    out.push_back(static_cast<std::uint8_t>(body.size() >> 8));
    out.insert(out.end(), body.begin(), body.end());
  }
  out.insert(out.end(), program.begin() + static_cast<std::ptrdiff_t>(std::min(consumed, program.size())), program.end());
  return out;
}

std::vector<std::uint32_t> render_screen(std::span<const std::uint8_t> screen) {
  std::vector<std::uint32_t> out(256 * 192, 0xFF000000);
  if (screen.size() < 6912) {
    return out;
  }
  const auto colour = [](int c, bool bright) {
    const std::uint32_t on = bright ? 0xFF : 0xD7;
    return 0xFF000000 | ((c & 2) != 0 ? on << 16 : 0) | ((c & 4) != 0 ? on << 8 : 0) | ((c & 1) != 0 ? on : 0);
  };
  for (int y = 0; y < 192; ++y) {
    for (int col = 0; col < 32; ++col) {
      const auto bits = screen[static_cast<std::size_t>(((y & 0xC0) << 5) | ((y & 7) << 8) | ((y & 0x38) << 2) | col)];
      const auto attr = screen[static_cast<std::size_t>(6144 + (y / 8) * 32 + col)];
      const bool bright = (attr & 0x40) != 0;
      const auto ink = colour(attr & 7, bright);
      const auto paper = colour((attr >> 3) & 7, bright);
      for (int bit = 0; bit < 8; ++bit) {
        out[static_cast<std::size_t>(y * 256 + col * 8 + bit)] = (bits & (0x80 >> bit)) != 0 ? ink : paper;
      }
    }
  }
  return out;
}

TapeToDiskPlan plan_tape_to_disk(std::span<const std::uint8_t> tape) {
  using devices::TapeBlockType;
  TapeToDiskPlan plan;
  std::vector<devices::TapeBlock> blocks;
  try {
    blocks = devices::read_tape(tape);
  } catch (const std::exception& e) {
    plan.notes.push_back(std::string("The tape could not be read: ") + e.what());
    return plan;
  }
  bool custom = false;
  int headerless = 0;
  std::optional<TapeFile> pending;  // a header waiting for its data
  for (std::size_t i = 0; i < blocks.size(); ++i) {
    const auto& b = blocks[i];
    const auto& d = b.data;
    const bool rom_block = b.type == TapeBlockType::StandardSpeedData || (b.block_id < 0 && !d.empty());
    if (!rom_block) {
      const bool harmless = d.empty() && b.type != TapeBlockType::TurboSpeedData && b.type != TapeBlockType::PureData &&
                            b.type != TapeBlockType::PureTone && b.type != TapeBlockType::PulseSequence &&
                            b.type != TapeBlockType::DirectRecording && b.type != TapeBlockType::GeneralizedData &&
                            b.type != TapeBlockType::CswRecording && b.type != TapeBlockType::WavRecording &&
                            b.type != TapeBlockType::PzxPulses && b.type != TapeBlockType::PzxData;
      custom = custom || !harmless;
      continue;
    }
    std::uint8_t x = 0;
    for (const auto v : d) {
      x ^= v;
    }
    if (d.size() == 19 && d[0] == 0x00) {
      TapeFile f;
      f.tape_name = trim(std::string(reinterpret_cast<const char*>(d.data() + 2), 10));
      f.type = static_cast<FileType>(std::min<int>(d[1], 3));
      f.param1 = static_cast<std::uint16_t>(d[14] | (d[15] << 8));
      f.param2 = static_cast<std::uint16_t>(d[16] | (d[17] << 8));
      f.header_block = static_cast<int>(i);
      f.checksum_ok = x == 0;
      pending = f;
    } else if (pending && d.size() >= 2 && d[0] == 0xFF) {
      pending->data.assign(d.begin() + 1, d.end() - 1);
      pending->data_block = static_cast<int>(i);
      pending->checksum_ok = pending->checksum_ok && x == 0;
      plan.files.push_back(std::move(*pending));
      pending.reset();
    } else {
      ++headerless;
    }
  }

  // names on the disk: the first program is DISK, the +3 Loader's
  std::set<std::string> used{"DISK"};
  bool have_disk = false;
  for (std::size_t i = 0; i < plan.files.size(); ++i) {
    auto& f = plan.files[i];
    if (!have_disk && f.type == FileType::Basic) {
      f.disk_name = "DISK";
      have_disk = true;
    } else {
      f.disk_name = devices::plus3dos::directory_name(f.tape_name, used);
    }
    if (f.type == FileType::Code && f.data.size() == 6912 && f.param1 == 16384 && !plan.screen) {
      plan.screen = static_cast<int>(i);
    }
  }
  // a screen saved from elsewhere and put up with LOAD "" SCREEN$ (which ignores the address)
  for (std::size_t i = 0; i < plan.files.size() && !plan.screen; ++i) {
    if (plan.files[i].type == FileType::Code && plan.files[i].data.size() == 6912) {
      plan.screen = static_cast<int>(i);
    }
  }

  plan.standard = !plan.files.empty() && have_disk && !custom && headerless == 0;
  if (plan.files.empty()) {
    plan.notes.push_back("No ROM-loaded files on this tape.");
  }
  if (!have_disk && !plan.files.empty()) {
    plan.notes.push_back("No BASIC program to start from.");
  }
  if (custom) {
    plan.notes.push_back("Turbo or custom-loader blocks: a protected or fast loader, which a file copy can't reproduce. "
                         "The snapshot route handles these.");
  }
  if (headerless > 0) {
    plan.notes.push_back(std::to_string(headerless) +
                         " headerless block(s): loaded by machine code, not by BASIC's LOAD, so a file copy can't "
                         "redirect them. The snapshot route handles these.");
  }
  for (const auto& f : plan.files) {
    if (!f.checksum_ok) {
      plan.notes.push_back("\"" + f.tape_name + "\" has a bad checksum: the tape may be damaged.");
    }
  }
  if (plan.standard) {
    // rewrite every BASIC program's loads, in tape order; DISK's listing for the user to check
    std::size_t next = 0;
    for (std::size_t i = 0; i < plan.files.size(); ++i) {
      auto& f = plan.files[i];
      if (f.type == FileType::Basic) {
        next = std::max(next, i + 1);
        const auto before = f.data.size();
        f.data = rewrite_loads(f.data, plan.files, next);
        // the second parameter is the program's length without its variables: it moves with the lines
        f.param2 = static_cast<std::uint16_t>(f.param2 + f.data.size() - before);
        if (f.disk_name == "DISK") {
          plan.listing = basic_listing(f.data);
        }
      }
    }
    plan.notes.push_back("Every file loads through the ROM: they are copied to the disk and the loader rewritten to "
                         "load them from it.");
  }
  return plan;
}

std::vector<std::uint8_t> make_tape_disk(const TapeToDiskPlan& plan) {
  if (!plan.standard) {
    throw std::runtime_error("this tape needs the snapshot route: its loader isn't the ROM's");
  }
  std::vector<devices::plus3dos::File> files;
  for (const auto& f : plan.files) {
    files.push_back({f.disk_name, f.type, f.data, f.param1, f.param2});
  }
  return devices::plus3dos::make_disk(files);
}

} // namespace vitrine::cores::zx
