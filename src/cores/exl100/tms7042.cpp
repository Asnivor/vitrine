// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Shaeon (Carlos Palmero)
// Derived from: MiSTer EXL100_MiSTer @ eb89b79071 rtl/exl100/tools/hacer_7042.py and docs/EXELTEL.md
//               (the rebuilt TMS7042 internal ROM: the un-swapped TMS7041 plus the Exeltel
//               patches the system ROM expects)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/exl100/tms7042.h"

#include "common/sha1.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <map>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace vitrine::cores::exl100 {
namespace {

constexpr std::size_t kRomSize = 4096;

// Source: MiSTer EXL100_MiSTer docs/EXELTEL.md, "La ROM del '7042' de MAME es un 7041 mal
// volcado", and hacer_7042.py lines 6-9. The dumped file has its second and third 1 KiB blocks
// swapped (crossed address lines); swapping them back gives a byte-for-byte copy of the good
// TMS7041. The SHA-1s are the local firmware files' (and MAME's exeltel/exl100 sets).
constexpr std::string_view kSwapped7042DumpSha1 = "8452849df7eac8a89cf03ee98e2306047c1c4c38";
constexpr std::string_view kTms7041DumpSha1 = "b71d545664a974d8ad39bdf600c5b9884c3efab6";

// The order table is at F1E5 (14 entries in the 7041), the dispatcher at F1D0-F1DF, and the
// rebuilt image puts the extended table and the new handlers where the EXL 100's logo was
// (FC18-FFED), which the Exeltel does not send (hacer_7042.py lines 68-70 and 122-134).
constexpr std::uint16_t kOrderTable = 0xfc18;
constexpr std::uint16_t kNewCode = 0xfc48;
constexpr std::uint16_t kReturn = 0xf1c7;
constexpr std::uint16_t kSendMailbox = 0xf1a1;
constexpr std::size_t kOldOrderCount = 14;
constexpr std::size_t kNewOrderCount = 24;
constexpr std::size_t kFontBase = 0x72c;
constexpr std::size_t kFontGlyphSize = 10;

// hacer_7042.py's tiny assembler (lines 17-32): just enough for the new handlers, with byte
// labels, one-byte relative branches and three-byte CALL.
class Assembler {
public:
  explicit Assembler(std::uint16_t origin) : origin_(origin) {}

  [[nodiscard]] std::uint16_t pc() const { return static_cast<std::uint16_t>(origin_ + code_.size()); }

  void label(const std::string& name) { labels_[name] = pc(); }

  [[nodiscard]] std::uint16_t address(const std::string& name) const { return labels_.at(name); }

  void bytes(std::initializer_list<std::uint8_t> values) { code_.insert(code_.end(), values.begin(), values.end()); }

  void relative(std::initializer_list<std::uint8_t> opcode, const std::string& destination) {
    code_.insert(code_.end(), opcode.begin(), opcode.end());
    code_.push_back(0);
    pending_.push_back({true, code_.size() - 1, destination});
  }

  void call_absolute(std::uint16_t destination) {
    code_.push_back(0x8e);
    code_.push_back(static_cast<std::uint8_t>(destination >> 8));
    code_.push_back(static_cast<std::uint8_t>(destination & 0xff));
  }

  void call(const std::string& destination) {
    code_.push_back(0x8e);
    code_.push_back(0);
    code_.push_back(0);
    pending_.push_back({false, code_.size() - 2, destination});
  }

  void resolve() {
    for (const auto& item : pending_) {
      const std::uint16_t target = labels_.at(item.label);
      if (item.relative) {
        const int delta = static_cast<int>(target) - static_cast<int>(origin_ + item.index + 1);
        if (delta < -128 || delta > 127) {
          throw std::runtime_error("TMS7042 handler branch out of range");
        }
        code_[item.index] = static_cast<std::uint8_t>(delta & 0xff);
      } else {
        code_[item.index] = static_cast<std::uint8_t>(target >> 8);
        code_[item.index + 1] = static_cast<std::uint8_t>(target & 0xff);
      }
    }
  }

  [[nodiscard]] const std::vector<std::uint8_t>& code() const { return code_; }

private:
  struct Pending {
    bool relative;
    std::size_t index;
    std::string label;
  };

  std::uint16_t origin_;
  std::vector<std::uint8_t> code_;
  std::map<std::string, std::uint16_t> labels_;
  std::vector<Pending> pending_;
};

[[nodiscard]] std::vector<std::uint8_t> call_bytes(std::uint16_t destination) {
  return {0x8e, static_cast<std::uint8_t>(destination >> 8), static_cast<std::uint8_t>(destination & 0xff)};
}

[[nodiscard]] std::string describe(const char* what) {
  return std::string("Unrecognised Exeltel TMS7042 source ROM: ") + what;
}

void expect_bytes(const std::vector<std::uint8_t>& rom, std::size_t offset, std::initializer_list<std::uint8_t> expected,
                  const char* what) {
  if (offset + expected.size() > rom.size() || !std::equal(expected.begin(), expected.end(), rom.begin() + offset)) {
    throw std::runtime_error(describe(what));
  }
}

void copy_bytes(std::vector<std::uint8_t>& rom, std::size_t offset, const std::vector<std::uint8_t>& bytes) {
  if (offset + bytes.size() > rom.size()) {
    throw std::runtime_error(describe("patch outside the ROM"));
  }
  std::copy(bytes.begin(), bytes.end(), rom.begin() + offset);
}

// Undo the crossed address lines of the known bad dump. Only the file with that exact SHA-1 is
// touched; a good TMS7041 is left alone.
void repair_swapped_dump(std::vector<std::uint8_t>& rom) {
  const auto sha1 = sha1_hex(std::as_bytes(std::span<const std::uint8_t>(rom)));
  if (sha1 == kSwapped7042DumpSha1) {
    std::swap_ranges(rom.begin() + 0x400, rom.begin() + 0x800, rom.begin() + 0x800);
  } else if (sha1 != kTms7041DumpSha1) {
    throw std::runtime_error(describe("expected the address-swapped TMS7041 dump or a good TMS7041"));
  }
}

// Patch 1 (hacer_7042.py lines 39-46, EXELTEL.md "1. Orden 01"): on the Exeltel command 01 has
// no parameter and means "re-enable the keyboard and joysticks" (the main CPU sends it after
// every key click). The 7041 takes a parameter byte whose bit 0 enables or disables those
// interrupts, so without a parameter it swallowed the following command. Replace the wait and
// read of the parameter (F361-F367) with MOV %>01,B and NOPs; the rest of the 7041 handler
// stays.
void patch_command_01(std::vector<std::uint8_t>& rom) {
  constexpr std::size_t kOffset = 0x361;
  expect_bytes(rom, kOffset, {0xa7, 0x04, 0x04, 0xfc, 0x8e, 0xf1, 0x77}, "command 01 handler at F361");
  constexpr std::array<std::uint8_t, 7> kReplacement{0x52, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00};
  std::copy(kReplacement.begin(), kReplacement.end(), rom.begin() + kOffset);
}

// Patch 2 (hacer_7042.py lines 47-53, EXELTEL.md "2. Orden 0B"): the Exeltel system ROM checks
// that the "A" arrives at offset 0x280 of the received character set (and resets the I/O CPU
// with command 40 and retries if it does not). In the 7041 the "A" is at 0x28A from F722; the
// TMS7042 sends the font from F72C, one character further on, so that the "A" lands at 0x280.
void patch_command_0b(std::vector<std::uint8_t>& rom) {
  constexpr std::size_t kOffset = 0x2eb;
  expect_bytes(rom, kOffset, {0x88, 0xf7, 0x22, 0x11}, "command 0B font pointer at F2EB");
  rom[0x2ed] = 0x2c; // MOVD %>F722,R17 -> MOVD %>F72C,R17
}

// Patch 3 (hacer_7042.py lines 54-61, EXELTEL.md "3. Tres caracteres de la fuente"): three
// characters of the font differ in the Exeltel; the glyphs come from DCexeltel (Daniel Coulom,
// dcexel.free.fr), which carries the font and sends it from the same shifted position (which
// confirms patch 2). Code 126 is the (c) of "(c) 1987 EXELVISION" (a graphic in the 7041),
// code 27 a u with an acute accent (grave in the 7041) and code 19 the c cedilla.
void patch_exeltel_glyphs(std::vector<std::uint8_t>& rom) {
  struct Replacement {
    std::size_t code;
    std::array<std::uint8_t, kFontGlyphSize> glyph;
  };
  constexpr Replacement kReplacements[] = {
      {19, {0x18, 0x08, 0x1e, 0x20, 0x20, 0x22, 0x1c, 0x00, 0x00, 0x00}},
      {27, {0x00, 0x00, 0x1a, 0x26, 0x22, 0x22, 0x22, 0x00, 0x0c, 0x10}},
      {126, {0x00, 0x3c, 0x42, 0x99, 0xa1, 0xa1, 0x99, 0x42, 0x3c, 0x00}},
  };
  for (const auto& replacement : kReplacements) {
    const std::size_t offset = kFontBase + kFontGlyphSize * replacement.code;
    if (offset + kFontGlyphSize > rom.size()) {
      throw std::runtime_error(describe("glyph patch outside the ROM"));
    }
    std::copy(replacement.glyph.begin(), replacement.glyph.end(), rom.begin() + offset);
  }
}

// Patch 4 (hacer_7042.py lines 63-134, EXELTEL.md "Paso 1: ordenes propias del 7042"): the
// Exeltel's own commands. The extended 24-entry order table and the new handlers go in the
// space freed by the EXL 100's logo (FC18-FFED). Routines of the 7041 used: F177 reads the next
// byte from the mailbox into B, F1A1 sends B, F1C7 is RETS. The 7040 expects 0E + one byte ->
// R14 and end of wait, 0F + 16 KiB -> the speech ROM dump. New handlers:
//   0C: CRC of the I/O CPU, answers 0E 00 so the 7040 does not wait.
//   0D: 24 bytes of descriptor (16-bit phrase numbers, FF ends) -> speak those phrases, then 04.
//   07: parameter; 0F + the 16 KiB of the speech ROM (zeroed until the speech ROM is read).
//   13: mailbox test, echoes the received byte through 0E.
//   15: voice ROM country code through 0E (00 for now).
//   17: two address bytes, speak from that address, then 04.
//   0E behaves like 0A (more voice data); 0F-12, 14, 16 do nothing.
// The speech-player path is the MiSTer core's ports 0120-0123 (rtl/exl_vsm.v): 0120/0121 =
// address or phrase, 0122 = order (1 speak address, 2 speak phrase, 3 seek), status bit 0 busy,
// 0123 = read.
void patch_exeltel_commands(std::vector<std::uint8_t>& rom) {
  std::map<std::string, std::uint16_t> handlers;
  std::vector<std::uint8_t> code;

  const auto add_handler = [&](const std::string& name, const std::vector<std::uint8_t>& bytes) {
    handlers[name] = static_cast<std::uint16_t>(kNewCode + code.size());
    code.insert(code.end(), bytes.begin(), bytes.end());
  };

  // LEE (hacer_7042.py lines 78-82): wait for the main CPU to leave the byte (REV2, A2 = 1) and
  // read it with F177. F177 reads immediately; the 7041 always waits for A2 first (as in its
  // command 01). Without this it read stale data and broke the handshake.
  // Hex: BTJZP %>04,P4,$ (loops until A2 is 1); BR @F177.
  add_handler("LEE", {0xa7, 0x04, 0x04, 0xfc, 0x8c, 0xf1, 0x77});
  const std::uint16_t read_mailbox = handlers.at("LEE");

  // 0C (lines 83-84): answer 0E 00 (send 0E, send 00, RETS).
  {
    std::vector<std::uint8_t> bytes{0x52, 0x0e};
    const auto send = call_bytes(kSendMailbox);
    bytes.insert(bytes.end(), send.begin(), send.end());
    bytes.push_back(0xc5);
    bytes.insert(bytes.end(), send.begin(), send.end());
    bytes.push_back(0x0a);
    add_handler("0C", bytes);
  }

  // 13 (lines 85-86): read a byte with LEE, send 0E, send it, RETS.
  {
    std::vector<std::uint8_t> bytes = call_bytes(read_mailbox);
    bytes.insert(bytes.end(), {0xc8, 0x52, 0x0e});
    const auto send = call_bytes(kSendMailbox);
    bytes.insert(bytes.end(), send.begin(), send.end());
    bytes.push_back(0xc9);
    bytes.insert(bytes.end(), send.begin(), send.end());
    bytes.push_back(0x0a);
    add_handler("13", bytes);
  }

  // 15 (lines 87-88, PAIS = 0): send 0E, send the country code, RETS.
  {
    std::vector<std::uint8_t> bytes{0x52, 0x0e};
    const auto send = call_bytes(kSendMailbox);
    bytes.insert(bytes.end(), send.begin(), send.end());
    bytes.insert(bytes.end(), {0x52, 0x00});
    bytes.insert(bytes.end(), send.begin(), send.end());
    bytes.push_back(0x0a);
    add_handler("15", bytes);
  }

  // The handlers below have forward references, so they are assembled together
  // (hacer_7042.py lines 89-117).
  Assembler assembler(static_cast<std::uint16_t>(kNewCode + code.size()));

  // HABLA (lines 92-95): A = order; R28:R29 = address/phrase. Wait until done.
  assembler.label("HABLA");
  assembler.bytes({0xb8, 0x12, 0x1c, 0x8b, 0x01, 0x20, 0x12, 0x1d, 0x8b, 0x01, 0x21, 0xb9, 0x8b, 0x01, 0x22});
  assembler.label("ESP");
  assembler.bytes({0x8a, 0x01, 0x22});
  assembler.relative({0x26, 0x01}, "ESP");
  assembler.bytes({0x0a});

  // 17 (lines 96-98): two address bytes, speak from that address, answer 04.
  assembler.label("H17");
  assembler.call_absolute(read_mailbox);
  assembler.bytes({0xd1, 0x1c});
  assembler.call_absolute(read_mailbox);
  assembler.bytes({0xd1, 0x1d, 0x22, 0x01});
  assembler.call("HABLA");
  assembler.bytes({0x52, 0x04});
  assembler.call_absolute(kSendMailbox);
  assembler.bytes({0x0a});

  // 0D (lines 99-110): 24 bytes of descriptor (16-bit phrase numbers, FF ends). The first 8 are
  // saved in R20-R27 and spoken, then answer 04.
  assembler.label("H0D");
  assembler.bytes({0xd5, 0x1e}); // CLR R30
  assembler.label("L0D");
  assembler.call_absolute(read_mailbox);
  assembler.bytes({0x62, 0x32, 0x1e, 0x5d, 0x08}); // B = byte; A = B; B = R30; CMP 8,B
  assembler.relative({0xe3}, "S0D");
  assembler.bytes({0xab, 0x00, 0x14}); // STA @>0014(B)
  assembler.label("S0D");
  assembler.bytes({0xd3, 0x1e, 0x7d, 0x18, 0x1e}); // INC R30; CMP 24,R30
  assembler.relative({0xe6}, "L0D");               // JNZ
  assembler.bytes({0xd5, 0x1e});                    // CLR R30
  assembler.label("P0D");
  assembler.bytes({0x32, 0x1e, 0x5d, 0x08}); // B = R30; CMP 8,B
  assembler.relative({0xe3}, "F0D");         // JC fin
  assembler.bytes({0xaa, 0x00, 0x14, 0x2d, 0xff}); // LDA R20+B; CMP FF
  assembler.relative({0xe2}, "F0D");               // JZ fin
  assembler.bytes({0xd0, 0x1c, 0xc3, 0xaa, 0x00, 0x14, 0xd0, 0x1d, 0x22, 0x02}); // R28=A; INC B; R29=..; A=2
  assembler.call("HABLA");
  assembler.bytes({0xd3, 0x1e, 0xd3, 0x1e}); // INC R30 x2
  assembler.relative({0xe0}, "P0D");         // JMP
  assembler.label("F0D");
  assembler.bytes({0x52, 0x04});
  assembler.call_absolute(kSendMailbox);
  assembler.bytes({0x0a}); // 04 = end of speech

  // 07 (lines 111-116): parameter; 0F + the 16 KiB of the speech ROM.
  assembler.label("H07");
  assembler.call_absolute(read_mailbox);
  assembler.bytes({0x52, 0x0f});
  assembler.call_absolute(kSendMailbox);
  assembler.bytes({0x22, 0x00, 0x8b, 0x01, 0x20, 0x8b, 0x01, 0x21, 0x22, 0x03, 0x8b, 0x01, 0x22});
  assembler.bytes({0x88, 0x3f, 0xff, 0x1d}); // MOVD %>3FFF,R29
  assembler.label("L07");
  assembler.bytes({0x8a, 0x01, 0x23, 0xc0});
  assembler.call_absolute(kSendMailbox);
  assembler.bytes({0xdb, 0x1d});
  assembler.relative({0xe3}, "L07");
  assembler.bytes({0x0a});
  assembler.resolve();

  handlers["17"] = assembler.address("H17");
  handlers["0D"] = assembler.address("H0D");
  handlers["07"] = assembler.address("H07");
  code.insert(code.end(), assembler.code().begin(), assembler.code().end());

  if (kNewCode + code.size() > 0xffee) {
    throw std::runtime_error("TMS7042 rebuilt handler code overflows the logo space");
  }
  copy_bytes(rom, kNewCode - 0xf000, code);

  // The dispatcher (F1D0-F1DF) now uses the new table and accepts orders up to 17
  // (hacer_7042.py lines 122-134).
  std::array<std::uint16_t, kOldOrderCount> old_orders{};
  for (std::size_t i = 0; i < kOldOrderCount; ++i) {
    old_orders[i] = static_cast<std::uint16_t>((rom[0x1e5 + 2 * i] << 8) | rom[0x1e6 + 2 * i]);
  }
  std::array<std::uint16_t, kNewOrderCount> new_orders{};
  new_orders.fill(kReturn);
  for (std::size_t i = 0; i < kOldOrderCount; ++i) {
    new_orders[i] = old_orders[i];
  }
  new_orders[0x07] = handlers.at("07");
  new_orders[0x0c] = handlers.at("0C");
  new_orders[0x0d] = handlers.at("0D");
  new_orders[0x0e] = old_orders[0x0a];
  new_orders[0x13] = handlers.at("13");
  new_orders[0x15] = handlers.at("15");
  new_orders[0x17] = handlers.at("17");
  std::vector<std::uint8_t> table;
  for (const std::uint16_t entry : new_orders) {
    table.push_back(static_cast<std::uint8_t>(entry >> 8));
    table.push_back(static_cast<std::uint8_t>(entry & 0xff));
  }
  copy_bytes(rom, kOrderTable - 0xf000, table);

  expect_bytes(rom, 0x1d0, {0x5d, 0x0e}, "dispatcher order limit at F1D0");
  expect_bytes(rom, 0x1d8, {0xaa, 0xf1, 0xe5}, "dispatcher table pointer at F1D8");
  rom[0x1d1] = 0x18;
  rom[0x1d9] = static_cast<std::uint8_t>(kOrderTable >> 8);
  rom[0x1da] = static_cast<std::uint8_t>(kOrderTable & 0xff);
  rom[0x1de] = static_cast<std::uint8_t>((kOrderTable + 1) >> 8);
  rom[0x1df] = static_cast<std::uint8_t>((kOrderTable + 1) & 0xff);
}

// Patch 5 (hacer_7042.py lines 136-169, EXELTEL.md "Paso 3: teclado espanol"): the Amper's
// Spanish characters. Its 7042 had a Spanish keyboard part that has never been dumped, so the
// glyphs are drawn from the font's own letters (n~ N~ !~ ?~ at the ISO 646 Spanish positions
// of | \ [ ] and a/i/o with acute accents and u with diaeresis instead of the French a^ e^ e"
// i"). They are typed with CTL + key, on the free entries of the 7041's CTL table.
using GlyphRows = std::vector<std::string>;

[[nodiscard]] GlyphRows glyph_rows(const std::vector<std::uint8_t>& rom, std::size_t code) {
  GlyphRows rows;
  rows.reserve(kFontGlyphSize);
  for (std::size_t i = 0; i < kFontGlyphSize; ++i) {
    const std::size_t offset = kFontBase + (code - 1) * kFontGlyphSize + (kFontGlyphSize - 1 - i);
    const std::uint8_t value = rom[offset];
    std::string row;
    row.reserve(8);
    for (int bit = 7; bit >= 0; --bit) {
      row.push_back(((value >> bit) & 1) != 0 ? '#' : '.');
    }
    rows.push_back(std::move(row));
  }
  return rows;
}

void put_glyph_rows(std::vector<std::uint8_t>& rom, std::size_t code, const GlyphRows& rows) {
  if (rows.size() != kFontGlyphSize) {
    throw std::runtime_error(describe("glyph does not have ten rows"));
  }
  std::vector<std::uint8_t> bytes;
  bytes.reserve(kFontGlyphSize);
  for (const auto& row : rows) {
    std::uint8_t value = 0;
    for (const char bit : row) {
      value = static_cast<std::uint8_t>((value << 1) | (bit == '#' ? 1 : 0));
    }
    bytes.push_back(value);
  }
  std::reverse(bytes.begin(), bytes.end());
  const std::size_t offset = kFontBase + (code - 1) * kFontGlyphSize;
  copy_bytes(rom, offset, bytes);
}

[[nodiscard]] GlyphRows slice_rows(const GlyphRows& rows, std::size_t from) {
  if (from > rows.size()) {
    throw std::runtime_error(describe("glyph slice out of range"));
  }
  return {rows.begin() + static_cast<std::ptrdiff_t>(from), rows.end()};
}

[[nodiscard]] GlyphRows join_rows(std::initializer_list<GlyphRows> parts) {
  GlyphRows rows;
  for (const auto& part : parts) {
    rows.insert(rows.end(), part.begin(), part.end());
  }
  return rows;
}

void patch_spanish_characters(std::vector<std::uint8_t>& rom) {
  // Read every source glyph before writing any: the script builds its whole `nuevos` table
  // first and only then writes it (hacer_7042.py lines 142-163).
  const GlyphRows e_acute = glyph_rows(rom, 0x11);
  const GlyphRows e_diaeresis = glyph_rows(rom, 0x15);
  const GlyphRows acute_top{e_acute.begin(), e_acute.begin() + 2};
  const GlyphRows diaeresis_top{e_diaeresis.begin(), e_diaeresis.begin() + 2};
  const GlyphRows tilde{"...##.#.", "..#.##.."};
  const std::string blank_row = "........";
  const GlyphRows a_rows = glyph_rows(rom, 'a');
  const GlyphRows i_rows = glyph_rows(rom, 'i');
  const GlyphRows o_rows = glyph_rows(rom, 'o');
  const GlyphRows u_rows = glyph_rows(rom, 'u');
  const GlyphRows n_rows = glyph_rows(rom, 'n');
  const GlyphRows upper_n = glyph_rows(rom, 'N');
  const GlyphRows question = glyph_rows(rom, '?');
  GlyphRows mirrored_question;
  for (auto it = question.rbegin(); it != question.rend(); ++it) {
    const std::string reversed(it->rbegin(), it->rend());
    mirrored_question.push_back("." + reversed.substr(0, reversed.size() - 1));
  }
  GlyphRows inverted_exclamation = glyph_rows(rom, '!');
  std::reverse(inverted_exclamation.begin(), inverted_exclamation.end());

  // Glyphs from the script's `nuevos` table (hacer_7042.py lines 151-161).
  put_glyph_rows(rom, 0x0f, join_rows({acute_top, slice_rows(a_rows, 2)}));
  put_glyph_rows(rom, 0x12, join_rows({acute_top, GlyphRows{blank_row}, slice_rows(i_rows, 3)}));
  put_glyph_rows(rom, 0x15, join_rows({acute_top, slice_rows(o_rows, 2)}));
  put_glyph_rows(rom, 0x1a, join_rows({diaeresis_top, slice_rows(u_rows, 2)}));
  put_glyph_rows(rom, 0x7c, join_rows({tilde, slice_rows(n_rows, 2)}));
  put_glyph_rows(rom, 0x5c,
                 join_rows({tilde, GlyphRows{blank_row},
                            GlyphRows{upper_n[1], upper_n[3], upper_n[4], upper_n[5], upper_n[7]},
                            GlyphRows{blank_row, blank_row}}));
  put_glyph_rows(rom, 0x5d, mirrored_question);
  put_glyph_rows(rom, 0x1c, join_rows({acute_top, slice_rows(u_rows, 2)}));
  put_glyph_rows(rom, 0x5b, inverted_exclamation);

  // CTL + key (MC14497 channel) -> Spanish character (hacer_7042.py lines 164-169). The 7041's
  // CTL table is at F662 and the nine channels hold $5A (no code) there.
  constexpr std::size_t kControlTable = 0x662;
  constexpr std::pair<std::size_t, std::uint8_t> kControlChars[] = {
      {7, static_cast<std::uint8_t>(0x7c)},  {11, static_cast<std::uint8_t>(0x5c)},
      {19, static_cast<std::uint8_t>(0x5b)}, {14, static_cast<std::uint8_t>(0x5d)},
      {27, static_cast<std::uint8_t>(0x0f)}, {31, static_cast<std::uint8_t>(0x12)},
      {45, static_cast<std::uint8_t>(0x15)}, {6, static_cast<std::uint8_t>(0x1c)},
      {25, static_cast<std::uint8_t>(0x1a)},
  };
  for (const auto& [channel, code] : kControlChars) {
    if (rom[kControlTable + channel] != 0x5a) {
      throw std::runtime_error(describe("CTL table channel already used"));
    }
    rom[kControlTable + channel] = code;
  }
}

} // namespace

std::vector<std::uint8_t> build_tms7042(std::vector<std::uint8_t> dump) {
  if (dump.size() != kRomSize) {
    throw std::runtime_error(describe("the ROM must be 4096 bytes"));
  }
  repair_swapped_dump(dump);
  patch_command_01(dump);
  patch_command_0b(dump);
  patch_exeltel_glyphs(dump);
  patch_exeltel_commands(dump);
  patch_spanish_characters(dump);
  return dump;
}

} // namespace vitrine::cores::exl100
