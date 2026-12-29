// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/cpu/sh2/sh_disassembler.h"

#include <cstddef>
#include <string_view>

namespace vitrine::devices {
namespace {

// In a form's text: N and M are the two registers, I a value with its sign and U one without; B, W and L the distance
// in the lowest four bits, in bytes, words or long words, and b, w and l in the lowest eight; P, Q and R are addresses
// near the program (words, long words, a jump's eight bits), S that of a long jump.
struct Form {
  std::uint16_t mask;
  std::uint16_t code;
  bool newer; // than the SH-1
  std::string_view text;
};

constexpr std::uint16_t kTwo = 0xF00F, kOne = 0xF0FF, kWide = 0xF000, kEight = 0xFF00, kAll = 0xFFFF;

constexpr Form kForms[] = {
    {kOne, 0x0002, false, "stc sr, N"},
    {kOne, 0x0012, false, "stc gbr, N"},
    {kOne, 0x0022, false, "stc vbr, N"},
    {kOne, 0x0003, true, "bsrf N"},
    {kOne, 0x0023, true, "braf N"},
    {kTwo, 0x0004, false, "mov.b M, @(r0,N)"},
    {kTwo, 0x0005, false, "mov.w M, @(r0,N)"},
    {kTwo, 0x0006, false, "mov.l M, @(r0,N)"},
    {kTwo, 0x0007, true, "mul.l M, N"},
    {kAll, 0x0008, false, "clrt"},
    {kAll, 0x0018, false, "sett"},
    {kAll, 0x0028, false, "clrmac"},
    {kAll, 0x0009, false, "nop"},
    {kAll, 0x0019, false, "div0u"},
    {kOne, 0x0029, false, "movt N"},
    {kOne, 0x000A, false, "sts mach, N"},
    {kOne, 0x001A, false, "sts macl, N"},
    {kOne, 0x002A, false, "sts pr, N"},
    {kAll, 0x000B, false, "rts"},
    {kAll, 0x001B, false, "sleep"},
    {kAll, 0x002B, false, "rte"},
    {kTwo, 0x000C, false, "mov.b @(r0,M), N"},
    {kTwo, 0x000D, false, "mov.w @(r0,M), N"},
    {kTwo, 0x000E, false, "mov.l @(r0,M), N"},
    {kTwo, 0x000F, true, "mac.l @M+, @N+"},
    {kWide, 0x1000, false, "mov.l M, @(L,N)"},
    {kTwo, 0x2000, false, "mov.b M, @N"},
    {kTwo, 0x2001, false, "mov.w M, @N"},
    {kTwo, 0x2002, false, "mov.l M, @N"},
    {kTwo, 0x2004, false, "mov.b M, @-N"},
    {kTwo, 0x2005, false, "mov.w M, @-N"},
    {kTwo, 0x2006, false, "mov.l M, @-N"},
    {kTwo, 0x2007, false, "div0s M, N"},
    {kTwo, 0x2008, false, "tst M, N"},
    {kTwo, 0x2009, false, "and M, N"},
    {kTwo, 0x200A, false, "xor M, N"},
    {kTwo, 0x200B, false, "or M, N"},
    {kTwo, 0x200C, false, "cmp/str M, N"},
    {kTwo, 0x200D, false, "xtrct M, N"},
    {kTwo, 0x200E, false, "mulu.w M, N"},
    {kTwo, 0x200F, false, "muls.w M, N"},
    {kTwo, 0x3000, false, "cmp/eq M, N"},
    {kTwo, 0x3002, false, "cmp/hs M, N"},
    {kTwo, 0x3003, false, "cmp/ge M, N"},
    {kTwo, 0x3004, false, "div1 M, N"},
    {kTwo, 0x3005, true, "dmulu.l M, N"},
    {kTwo, 0x3006, false, "cmp/hi M, N"},
    {kTwo, 0x3007, false, "cmp/gt M, N"},
    {kTwo, 0x3008, false, "sub M, N"},
    {kTwo, 0x300A, false, "subc M, N"},
    {kTwo, 0x300B, false, "subv M, N"},
    {kTwo, 0x300C, false, "add M, N"},
    {kTwo, 0x300D, true, "dmuls.l M, N"},
    {kTwo, 0x300E, false, "addc M, N"},
    {kTwo, 0x300F, false, "addv M, N"},
    {kOne, 0x4000, false, "shll N"},
    {kOne, 0x4010, true, "dt N"},
    {kOne, 0x4020, false, "shal N"},
    {kOne, 0x4001, false, "shlr N"},
    {kOne, 0x4011, false, "cmp/pz N"},
    {kOne, 0x4021, false, "shar N"},
    {kOne, 0x4002, false, "sts.l mach, @-N"},
    {kOne, 0x4012, false, "sts.l macl, @-N"},
    {kOne, 0x4022, false, "sts.l pr, @-N"},
    {kOne, 0x4003, false, "stc.l sr, @-N"},
    {kOne, 0x4013, false, "stc.l gbr, @-N"},
    {kOne, 0x4023, false, "stc.l vbr, @-N"},
    {kOne, 0x4004, false, "rotl N"},
    {kOne, 0x4024, false, "rotcl N"},
    {kOne, 0x4005, false, "rotr N"},
    {kOne, 0x4015, false, "cmp/pl N"},
    {kOne, 0x4025, false, "rotcr N"},
    {kOne, 0x4006, false, "lds.l @N+, mach"},
    {kOne, 0x4016, false, "lds.l @N+, macl"},
    {kOne, 0x4026, false, "lds.l @N+, pr"},
    {kOne, 0x4007, false, "ldc.l @N+, sr"},
    {kOne, 0x4017, false, "ldc.l @N+, gbr"},
    {kOne, 0x4027, false, "ldc.l @N+, vbr"},
    {kOne, 0x4008, false, "shll2 N"},
    {kOne, 0x4018, false, "shll8 N"},
    {kOne, 0x4028, false, "shll16 N"},
    {kOne, 0x4009, false, "shlr2 N"},
    {kOne, 0x4019, false, "shlr8 N"},
    {kOne, 0x4029, false, "shlr16 N"},
    {kOne, 0x400A, false, "lds N, mach"},
    {kOne, 0x401A, false, "lds N, macl"},
    {kOne, 0x402A, false, "lds N, pr"},
    {kOne, 0x400B, false, "jsr @N"},
    {kOne, 0x401B, false, "tas.b @N"},
    {kOne, 0x402B, false, "jmp @N"},
    {kOne, 0x400E, false, "ldc N, sr"},
    {kOne, 0x401E, false, "ldc N, gbr"},
    {kOne, 0x402E, false, "ldc N, vbr"},
    {kTwo, 0x400F, false, "mac.w @M+, @N+"},
    {kWide, 0x5000, false, "mov.l @(L,M), N"},
    {kTwo, 0x6000, false, "mov.b @M, N"},
    {kTwo, 0x6001, false, "mov.w @M, N"},
    {kTwo, 0x6002, false, "mov.l @M, N"},
    {kTwo, 0x6003, false, "mov M, N"},
    {kTwo, 0x6004, false, "mov.b @M+, N"},
    {kTwo, 0x6005, false, "mov.w @M+, N"},
    {kTwo, 0x6006, false, "mov.l @M+, N"},
    {kTwo, 0x6007, false, "not M, N"},
    {kTwo, 0x6008, false, "swap.b M, N"},
    {kTwo, 0x6009, false, "swap.w M, N"},
    {kTwo, 0x600A, false, "negc M, N"},
    {kTwo, 0x600B, false, "neg M, N"},
    {kTwo, 0x600C, false, "extu.b M, N"},
    {kTwo, 0x600D, false, "extu.w M, N"},
    {kTwo, 0x600E, false, "exts.b M, N"},
    {kTwo, 0x600F, false, "exts.w M, N"},
    {kWide, 0x7000, false, "add I, N"},
    {kEight, 0x8000, false, "mov.b r0, @(B,M)"},
    {kEight, 0x8100, false, "mov.w r0, @(W,M)"},
    {kEight, 0x8400, false, "mov.b @(B,M), r0"},
    {kEight, 0x8500, false, "mov.w @(W,M), r0"},
    {kEight, 0x8800, false, "cmp/eq I, r0"},
    {kEight, 0x8900, false, "bt R"},
    {kEight, 0x8B00, false, "bf R"},
    {kEight, 0x8D00, true, "bt/s R"},
    {kEight, 0x8F00, true, "bf/s R"},
    {kWide, 0x9000, false, "mov.w @P, N"},
    {kWide, 0xA000, false, "bra S"},
    {kWide, 0xB000, false, "bsr S"},
    {kEight, 0xC000, false, "mov.b r0, @(b,gbr)"},
    {kEight, 0xC100, false, "mov.w r0, @(w,gbr)"},
    {kEight, 0xC200, false, "mov.l r0, @(l,gbr)"},
    {kEight, 0xC300, false, "trapa U"},
    {kEight, 0xC400, false, "mov.b @(b,gbr), r0"},
    {kEight, 0xC500, false, "mov.w @(w,gbr), r0"},
    {kEight, 0xC600, false, "mov.l @(l,gbr), r0"},
    {kEight, 0xC700, false, "mova @Q, r0"},
    {kEight, 0xC800, false, "tst U, r0"},
    {kEight, 0xC900, false, "and U, r0"},
    {kEight, 0xCA00, false, "xor U, r0"},
    {kEight, 0xCB00, false, "or U, r0"},
    {kEight, 0xCC00, false, "tst.b U, @(r0,gbr)"},
    {kEight, 0xCD00, false, "and.b U, @(r0,gbr)"},
    {kEight, 0xCE00, false, "xor.b U, @(r0,gbr)"},
    {kEight, 0xCF00, false, "or.b U, @(r0,gbr)"},
    {kWide, 0xD000, false, "mov.l @Q, N"},
    {kWide, 0xE000, false, "mov I, N"},
};

std::string hex(std::uint32_t value, int digits) {
  static constexpr char kDigits[] = "0123456789ABCDEF";
  std::string text;
  for (int shift = (digits - 1) * 4; shift >= 0; shift -= 4) {
    text += kDigits[value >> shift & 15];
  }
  return text + "h";
}

std::string operand(char letter, std::uint32_t address, std::uint32_t code) {
  constexpr int kAddress = 8;
  const std::uint32_t low = code & 0xFF;
  const std::uint32_t place = code & 15;
  const std::uint32_t here = address + 4;
  const int value = low >= 0x80 ? static_cast<int>(low) - 0x100 : static_cast<int>(low);
  switch (letter) {
  case 'N':
    return "r" + std::to_string(code >> 8 & 15);
  case 'M':
    return "r" + std::to_string(code >> 4 & 15);
  case 'I':
    return "#" + std::to_string(value);
  case 'U':
    return "#" + hex(low, 2);
  case 'B':
    return std::to_string(place);
  case 'W':
    return std::to_string(place * 2);
  case 'L':
    return std::to_string(place * 4);
  case 'b':
    return hex(low, 3);
  case 'w':
    return hex(low * 2, 3);
  case 'l':
    return hex(low * 4, 3);
  case 'P':
    return hex(here + low * 2, kAddress);
  case 'Q':
    return hex((here & ~3U) + low * 4, kAddress);
  case 'R':
    return hex(here + static_cast<std::uint32_t>(value) * 2, kAddress);
  default: // S
    return hex(here + ((code & 0xFFF) ^ 0x800) * 2 - 0x1000, kAddress);
  }
}

// Where the operands begin, small letters are only distances within brackets.
bool is_operand(std::string_view text, std::size_t at) {
  constexpr std::string_view kCapitals = "NMIUBWLPQRS";
  constexpr std::string_view kSmall = "bwl";
  return kCapitals.find(text[at]) != std::string_view::npos ||
         (kSmall.find(text[at]) != std::string_view::npos && at > 0 && text[at - 1] == '(');
}

} // namespace

std::string sh_disassemble(std::uint32_t address, std::uint32_t code, bool second) {
  for (const Form& form : kForms) {
    if ((code & form.mask) != form.code || (form.newer && !second)) {
      continue;
    }
    std::string text;
    for (std::size_t at = 0; at < form.text.size(); ++at) {
      if (is_operand(form.text, at)) {
        text += operand(form.text[at], address, code);
      } else {
        text += form.text[at];
      }
    }
    return text;
  }
  return "???";
}

} // namespace vitrine::devices
