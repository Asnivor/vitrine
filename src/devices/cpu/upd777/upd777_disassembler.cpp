// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders:Vas Crabb
// Derived from: MAME @ db241df3f0 src/devices/cpu/upd777/upd777dasm.cpp (the list of the instructions)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later. Written anew, in a shorter form.

#include "devices/cpu/upd777/upd777_disassembler.h"

#include <array>
#include <cstddef>
#include <cstdio>

namespace vitrine::devices {
namespace {

std::string hex(unsigned value, int digits) {
  std::array<char, 12> text{};
  std::snprintf(text.data(), text.size(), "$%0*X", digits, value);
  return text.data();
}
std::string new_l(unsigned l) { return ", L=" + std::to_string(l); }

constexpr std::array<const char*, 4> kPlaces{"A1", "A2", "M", "H"};

const char* place(unsigned word) { return kPlaces[word >> 6 & 3]; }
const char* with(unsigned word) { return kPlaces[word >> 4 & 1]; }

std::string control(unsigned word) {
  if ((word & 0xB3) == 0x30)
    return "sk PD" + std::to_string((word >> 2 & 3) + 1) + ((word & 0x40) != 0 ? "=0" : "=1");
  switch (word) {
  case 0x00:
    return "nop";
  case 0x04:
    return "sk GPL";
  case 0x08:
    return "H->NRM";
  case 0x18:
    return "H<->X";
  case 0x20:
    return "ret";
  case 0x60:
    return "ret sk";
  case 0x28:
    return "0->STB";
  case 0x29:
    return "1->STB";
  case 0x49:
    return "sk 4HBLK";
  case 0x4A:
    return "sk VBLK";
  case 0x4C:
    return "sk GPSW/";
  case 0x54:
    return "A->MA";
  case 0x58:
    return "MA->A";
  case 0x5C:
    return "MA<->A";
  default:
    return "?" + hex(word, 3);
  }
}

std::string compare(unsigned word) {
  constexpr std::array<const char*, 4> kTests{"&", "?", "=", "<"};
  return std::string("sk ") + ((word & 0x20) != 0 ? "not " : "") + place(word) + kTests[word >> 2 & 3] + with(word) +
         new_l(word & 3);
}

std::string calculate(unsigned word) {
  constexpr std::array<const char*, 4> kSigns{"&", "+", "|", "-"};
  const unsigned kind = word >> 2 & 3;
  const bool skips = kind == 3 || (kind == 1 && (word >> 6 & 3) == 2);
  return std::string(place(word)) + kSigns[kind] + with(word) + "->" + place(word) + (skips ? " sk" : "") +
         new_l(word & 3);
}

std::string move(unsigned word) {
  const unsigned which = word & 3;
  constexpr std::array<const char*, 4> kOutputs{"FLS", "FRS", "MODE", "MODE"};
  switch (word & 0x3FC) {
  case 0x300:
    return "L=" + std::to_string(which);
  case 0x310:
  case 0x34C:
    return "A2->A1" + new_l(which);
  case 0x340:
    return "A1->A2" + new_l(which);
  case 0x31C:
    return "A1-A2->A2 sk" + new_l(which);
  case 0x318:
  case 0x358:
  case 0x398:
    return std::string(place(word)) + ">>1" + new_l(which);
  case 0x308:
  case 0x348:
  case 0x388:
    return std::string(place(word)) + "->" + kOutputs[which] + new_l(which);
  case 0x380:
  case 0x390:
    return std::string(with(word)) + "->M" + new_l(which);
  case 0x384:
  case 0x394:
    return std::string("M<->") + with(word) + new_l(which);
  case 0x38C:
  case 0x39C:
    return std::string("M->") + with(word) + new_l(which);
  case 0x3C0:
  case 0x3D0:
    return std::string(with(word)) + "->H" + new_l(which);
  case 0x3CC:
  case 0x3DC:
    return std::string("H->") + with(word) + new_l(which);
  default:
    return "?" + hex(word, 3) + new_l(which);
  }
}

} // namespace

std::string disassemble_upd777(std::uint16_t whole, std::uint16_t address) {
  const unsigned word = whole & 0xFFFU;
  const unsigned low = word & 31;
  const unsigned seven = word & 0x7F;
  const unsigned l = word >> 5 & 3;
  if (word >= 0xC00)
    return "js " + hex(word & 0x3FF, 3);
  if (word >= 0x800)
    return "jp " + hex((address & 0x400U) | (word & 0x3FF), 3);
  if (word >= 0x600)
    return hex(seven, 2) + "->A" + std::to_string((word >> 7 & 3) + 1);
  if (word >= 0x580)
    return hex(low, 2) + "->H" + new_l(l);
  if (word >= 0x500)
    return hex(seven, 2) + "->M";
  if (word >= 0x4C0)
    return "H+" + hex(low, 2) + "->H";
  if (word >= 0x480)
    return "H-" + hex(low, 2) + "->H sk";
  if (word >= 0x440) {
    std::string text = "set";
    text += (word & 0x20) != 0 ? " DISP" : "";
    text += (word & 0x10) != 0 ? " GPE" : "";
    text += (word & 0x08) != 0 ? " KIE" : "";
    text += (word & 0x04) != 0 ? " SME" : "";
    return text + ", A11=" + std::to_string(word & 1);
  }
  if (word >= 0x400)
    return ((word & 2) != 0 ? "jpm A11=" : "A11=") + std::to_string(word & 1);
  if (word >= 0x300)
    return (word & 0x20) != 0 ? calculate(word) : move(word);
  if (word >= 0x200)
    return compare(word);
  if (word >= 0x180)
    return "M-" + hex(low, 2) + "->M sk" + new_l(l);
  if (word >= 0x100)
    return "M+" + hex(low, 2) + "->M sk" + new_l(l);
  if (word >= 0x80)
    return "sk M<" + hex(seven, 2);
  return control(word);
}

} // namespace vitrine::devices
