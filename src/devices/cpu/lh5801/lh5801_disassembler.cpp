// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/cpu/lh5801/lh5801_disassembler.h"

#include <array>
#include <format>
#include <string_view>

namespace vitrine::devices {
namespace {

// Sharp's notation, with # before an address in the second space (ME1). In a pattern, n is a byte and w a word that
// follow, and + and - a branch forwards and backwards. An empty one is no instruction.
constexpr std::array<const char*, 256> kFirstPage = {
    // clang-format off
    "SBC XL", "SBC (X)", "ADC XL", "ADC (X)", "LDA XL", "LDA (X)", "CPA XL", "CPA (X)",
    "STA XH", "AND (X)", "STA XL", "ORA (X)", "DCS (X)", "EOR (X)", "STA (X)", "BIT (X)",
    "SBC YL", "SBC (Y)", "ADC YL", "ADC (Y)", "LDA YL", "LDA (Y)", "CPA YL", "CPA (Y)",
    "STA YH", "AND (Y)", "STA YL", "ORA (Y)", "DCS (Y)", "EOR (Y)", "STA (Y)", "BIT (Y)",
    "SBC UL", "SBC (U)", "ADC UL", "ADC (U)", "LDA UL", "LDA (U)", "CPA UL", "CPA (U)",
    "STA UH", "AND (U)", "STA UL", "ORA (U)", "DCS (U)", "EOR (U)", "STA (U)", "BIT (U)",
    "", "", "", "", "", "", "", "",
    "NOP", "", "", "", "", "", "", "",
    "INC XL", "SIN X", "DEC XL", "SDE X", "INC X", "LIN X", "DEC X", "LDE X",
    "LDI XH,$n", "ANI (X),$n", "LDI XL,$n", "ORI (X),$n", "CPI XH,$n", "BII (X),$n", "CPI XL,$n", "ADI (X),$n",
    "INC YL", "SIN Y", "DEC YL", "SDE Y", "INC Y", "LIN Y", "DEC Y", "LDE Y",
    "LDI YH,$n", "ANI (Y),$n", "LDI YL,$n", "ORI (Y),$n", "CPI YH,$n", "BII (Y),$n", "CPI YL,$n", "ADI (Y),$n",
    "INC UL", "SIN U", "DEC UL", "SDE U", "INC U", "LIN U", "DEC U", "LDE U",
    "LDI UH,$n", "ANI (U),$n", "LDI UL,$n", "ORI (U),$n", "CPI UH,$n", "BII (U),$n", "CPI UL,$n", "ADI (U),$n",
    "", "", "", "", "", "", "", "",
    "", "", "", "", "", "", "", "",
    "SBC XH", "BCR +", "ADC XH", "BCS +", "LDA XH", "BHR +", "CPA XH", "BHS +",
    "LOP UL,-", "BZR +", "RTI", "BZS +", "DCA (X)", "BVR +", "BCH +", "BVS +",
    "SBC YH", "BCR -", "ADC YH", "BCS -", "LDA YH", "BHR -", "CPA YH", "BHS -",
    "", "BZR -", "RTN", "BZS -", "DCA (Y)", "BVR -", "BCH -", "BVS -",
    "SBC UH", "SBC ($w)", "ADC UH", "ADC ($w)", "LDA UH", "LDA ($w)", "CPA UH", "CPA ($w)",
    "SPV", "AND ($w)", "LDI S,$w", "ORA ($w)", "DCA (U)", "EOR ($w)", "STA ($w)", "BIT ($w)",
    "", "SBI A,$n", "", "ADI A,$n", "", "LDI A,$n", "", "CPI A,$n",
    "RPV", "ANI A,$n", "JMP $w", "ORI A,$n", "", "EAI A,$n", "SJP $w", "BII A,$n",
    "VEJ ($C0)", "VCR ($n)", "VEJ ($C2)", "VCS ($n)", "VEJ ($C4)", "VHR ($n)", "VEJ ($C6)", "VHS ($n)",
    "VEJ ($C8)", "VZR ($n)", "VEJ ($CA)", "VZS ($n)", "VEJ ($CC)", "VMJ ($n)", "VEJ ($CE)", "VVS ($n)",
    "VEJ ($D0)", "ROR", "VEJ ($D2)", "DRR (X)", "VEJ ($D4)", "SHR", "VEJ ($D6)", "DRL (X)",
    "VEJ ($D8)", "SHL", "VEJ ($DA)", "ROL", "VEJ ($DC)", "INC A", "VEJ ($DE)", "DEC A",
    "VEJ ($E0)", "SPU", "VEJ ($E2)", "RPU", "VEJ ($E4)", "", "VEJ ($E6)", "",
    "VEJ ($E8)", "ANI ($w),$n", "VEJ ($EA)", "ORI ($w),$n", "VEJ ($EC)", "BII ($w),$n", "VEJ ($EE)", "ADI ($w),$n",
    "VEJ ($F0)", "AEX", "VEJ ($F2)", "", "VEJ ($F4)", "TIN", "VEJ ($F6)", "CIN",
    "VEJ ($F8)", "REC", "VEJ ($FA)", "SEC", "VEJ ($FC)", "", "VEJ ($FE)", "",
    // clang-format on
};

// After FD.
constexpr std::array<const char*, 256> kSecondPage = {
    // clang-format off
    "", "SBC #(X)", "", "ADC #(X)", "", "LDA #(X)", "", "CPA #(X)",
    "LDX X", "AND #(X)", "POP X", "ORA #(X)", "DCS #(X)", "EOR #(X)", "STA #(X)", "BIT #(X)",
    "", "SBC #(Y)", "", "ADC #(Y)", "", "LDA #(Y)", "", "CPA #(Y)",
    "LDX Y", "AND #(Y)", "POP Y", "ORA #(Y)", "DCS #(Y)", "EOR #(Y)", "STA #(Y)", "BIT #(Y)",
    "", "SBC #(U)", "", "ADC #(U)", "", "LDA #(U)", "", "CPA #(U)",
    "LDX U", "AND #(U)", "POP U", "ORA #(U)", "DCS #(U)", "EOR #(U)", "STA #(U)", "BIT #(U)",
    "", "", "", "", "", "", "", "",
    "", "", "", "", "", "", "", "",
    "INC XH", "", "DEC XH", "", "", "", "", "",
    "LDX S", "ANI #(X),$n", "STX X", "ORI #(X),$n", "OFF", "BII #(X),$n", "STX S", "ADI #(X),$n",
    "INC YH", "", "DEC YH", "", "", "", "", "",
    "LDX P", "ANI #(Y),$n", "STX Y", "ORI #(Y),$n", "", "BII #(Y),$n", "STX P", "ADI #(Y),$n",
    "INC UH", "", "DEC UH", "", "", "", "", "",
    "", "ANI #(U),$n", "STX U", "ORI #(U),$n", "", "BII #(U),$n", "", "ADI #(U),$n",
    "", "", "", "", "", "", "", "",
    "", "", "", "", "", "", "", "",
    "", "SIE", "", "", "", "", "", "",
    "PSH X", "", "POP A", "", "DCA #(X)", "", "CDV", "",
    "", "", "", "", "", "", "", "",
    "PSH Y", "", "", "", "DCA #(Y)", "", "", "",
    "", "SBC #($w)", "", "ADC #($w)", "", "LDA #($w)", "", "CPA #($w)",
    "PSH U", "AND #($w)", "LDA T", "ORA #($w)", "DCA #(U)", "EOR #($w)", "STA #($w)", "BIT #($w)",
    "", "HLT", "", "", "", "", "", "",
    "", "", "ITA", "", "", "", "RIE", "",
    "RDP", "SDP", "", "", "", "", "", "",
    "PSH A", "", "ADR X", "", "ATP", "", "AM0", "",
    "", "", "", "DRR #(X)", "", "", "", "DRL #(X)",
    "", "", "ADR Y", "", "", "", "AM1", "",
    "", "", "", "", "", "", "", "",
    "", "ANI #($w),$n", "ADR U", "ORI #($w),$n", "ATT", "BII #($w),$n", "", "ADI #($w),$n",
    "", "", "", "", "", "", "", "",
    "", "", "", "", "", "", "", "",
    // clang-format on
};

} // namespace

Lh5801Disassembly disassemble_lh5801(std::uint16_t address, const std::function<std::uint8_t(std::uint16_t)>& peek) {
  std::uint16_t at = address;
  const auto next = [&] { return peek(at++); };
  const std::uint8_t first = next();
  const bool second_page = first == 0xFD;
  const std::uint8_t code = second_page ? next() : first;
  const std::string_view pattern = (second_page ? kSecondPage : kFirstPage)[code];
  Lh5801Disassembly out;
  if (pattern.empty()) {
    out.text = second_page ? std::format("DB $FD,${:02X}", code) : std::format("DB ${:02X}", code);
  }
  for (const char c : pattern) {
    switch (c) {
    case 'n':
      out.text += std::format("{:02X}", next());
      break;
    case 'w': {
      const int high = next();
      out.text += std::format("{:04X}", high << 8 | next());
      break;
    }
    case '+':
    case '-': {
      const int distance = next();
      out.text += std::format("${:04X}", static_cast<std::uint16_t>(c == '+' ? at + distance : at - distance));
      break;
    }
    default:
      out.text += c;
      break;
    }
  }
  out.length = static_cast<std::uint16_t>(at - address);
  return out;
}

} // namespace vitrine::devices
