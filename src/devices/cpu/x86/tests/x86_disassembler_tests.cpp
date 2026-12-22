// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/cpu/x86/tests/moo_reader.h"
#include "devices/cpu/x86/x86_disassembler.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <initializer_list>
#include <string>
#include <vector>

namespace vitrine::devices {

namespace {

struct Listing {
  std::string text;
  int length;
};

Listing listing(std::initializer_list<int> bytes, X86Model model = X86Model::k8086, bool code32 = false) {
  const std::vector<int> code(bytes);
  const auto result = disassemble_x86(
      0x100,
      [&code](std::uint32_t offset) {
        const std::size_t index = offset - 0x100;
        return static_cast<std::uint8_t>(index < code.size() ? code[index] : 0x90);
      },
      model, code32);
  return {result.text, result.length};
}

std::string text(std::initializer_list<int> bytes, X86Model model = X86Model::k8086, bool code32 = false) {
  const Listing result = listing(bytes, model, code32);
  CHECK(result.length == static_cast<int>(bytes.size()));
  return result.text;
}

} // namespace

TEST_CASE("x86 disassembler: 8086 instructions", "[devices][x86]") {
  CHECK(text({0x89, 0xD8}) == "MOV AX, BX");
  CHECK(text({0x8A, 0x40, 0xF2}) == "MOV AL, [BX+SI-0Eh]");
  CHECK(text({0xC6, 0x06, 0x34, 0x12, 0x56}) == "MOV BYTE [1234h], 56h");
  CHECK(text({0x26, 0x83, 0x3F, 0xFF}) == "CMP WORD [ES:BX], -01h");
  CHECK(text({0xF3, 0xA5}) == "REP MOVSW");
  CHECK(text({0xF3, 0xA6}) == "REPZ CMPSB");
  CHECK(text({0x2E, 0xAC}) == "CS: LODSB");
  CHECK(text({0x75, 0xFE}) == "JNZ 0100h");
  CHECK(text({0x65, 0x10}) == "JNZ 0112h"); // an alias of 75
  CHECK(text({0xEA, 0x5B, 0xE0, 0x00, 0xF0}) == "JMP F000:E05Bh");
  CHECK(text({0xE8, 0x00, 0x10}) == "CALL 1103h");
  CHECK(text({0xFF, 0x1E, 0x00, 0x01}) == "CALL FAR WORD [0100h]");
  CHECK(text({0xF7, 0x07, 0x01, 0x80}) == "TEST WORD [BX], 8001h");
  CHECK(text({0xD3, 0xE0}) == "SHL AX, CL");
  CHECK(text({0xD0, 0xF0}) == "SETMO AL, 1");
  CHECK(text({0x8E, 0xD8}) == "MOV DS, AX");
  CHECK(text({0x0F}) == "POP CS");
  CHECK(text({0xC0, 0x02, 0x00}) == "RET 02h");
  CHECK(text({0xD8, 0x07}) == "FADD DWORD [BX]");
  CHECK(text({0xDE, 0xC9}) == "FMULP ST(1), ST");
  CHECK(text({0xDB, 0xE3}) == "FINIT");
}

TEST_CASE("x86 disassembler: later processors", "[devices][x86]") {
  CHECK(text({0x60}, X86Model::k80186) == "PUSHA");
  CHECK(text({0x6B, 0xC3, 0xFE}, X86Model::k80186) == "IMUL AX, BX, -02h");
  CHECK(text({0xC1, 0xE0, 0x04}, X86Model::k80186) == "SHL AX, 04h");
  CHECK(text({0xC8, 0x10, 0x00, 0x01}, X86Model::k80186) == "ENTER 10h, 01h");
  CHECK(text({0x0F, 0x01, 0x16, 0x00, 0x20}, X86Model::k80286) == "LGDT [2000h]");
  CHECK(text({0x0F, 0x01, 0xF0}, X86Model::k80286) == "LMSW AX");
  CHECK(text({0x0F, 0x05}, X86Model::k80286) == "LOADALL");
  CHECK(text({0x0F, 0x20}, X86Model::kV20) == "ADD4S");
  CHECK(text({0x0F, 0x1B, 0xC0, 0x05}, X86Model::kV20) == "CLR1 AX, 05h");
  CHECK(text({0x65, 0xA4}, X86Model::kV20) == "REPC MOVSB");
  CHECK(text({0x0F, 0x20, 0xC0}, X86Model::k80386) == "MOV EAX, CR0");
  CHECK(text({0x66, 0x8B, 0x04, 0x8B}, X86Model::k80386, true) == "MOV AX, [EBX+ECX*4]");
  CHECK(text({0x8B, 0x84, 0x24, 0x00, 0x01, 0x00, 0x00}, X86Model::k80386, true) == "MOV EAX, [ESP+100h]");
  CHECK(text({0x67, 0x66, 0xC7, 0x05, 1, 0, 0, 0, 2, 0, 0, 0}, X86Model::k80386) == "MOV DWORD [00000001h], 02h");
  CHECK(text({0x0F, 0xB6, 0x07}, X86Model::k80386) == "MOVZX AX, BYTE [BX]");
  CHECK(text({0x64, 0xA1, 0x18, 0, 0, 0}, X86Model::k80386, true) == "MOV EAX, [FS:00000018h]");
  CHECK(text({0x0F, 0xC8}, X86Model::k80486) == "BSWAP EAX");
  CHECK(listing({0x0F, 0xC8}, X86Model::k80386).text == "DB 0Fh");
}

// The suites give every instruction's bytes, so its length can be checked for all of them.
TEST_CASE("x86 disassembler: the length of every instruction in the suites (local)", "[devices][x86]") {
  struct Suite {
    const char* folder;
    X86Model model;
    bool ends_in_halt; // the recording's own HLT follows the instruction
  };
  bool found = false;
  for (const Suite& suite : {Suite{"8088/v2_binary", X86Model::k8086, false}, Suite{"v20/v1_native_binary", X86Model::kV20, false},
                             Suite{"80286/v1_real_mode", X86Model::k80286, true},
                             Suite{"80386/v1_ex_real_mode", X86Model::k80386, true}}) {
    const auto folder = x86_tests::moo_suite(suite.folder);
    for (const auto& path : x86_tests::moo_files(folder)) {
      found = true;
      x86_tests::MooFile file;
      REQUIRE(file.open(path, 40000));
      x86_tests::MooTest test;
      for (int i = 0; i < 8 && file.next(test); ++i) {
        const auto result = disassemble_x86(
            0,
            [&test](std::uint32_t offset) { return offset < test.bytes.size() ? test.bytes[offset] : std::uint8_t{0x90}; },
            suite.model);
        const int expected = static_cast<int>(test.bytes.size()) - (suite.ends_in_halt ? 1 : 0);
        if (test.name.starts_with("(bad)")) {
          continue; // an undefined instruction, whose length the suite doesn't know
        }
        if (result.length != expected) {
          FAIL_CHECK(path.filename().string() << ": " << test.name << ": " << result.text << ", " << result.length
                                              << " bytes, not " << expected);
        }
      }
    }
  }
  if (!found) {
    SKIP("no SingleStepTests suite in tests/data/local/x86 (local)");
  }
}

} // namespace vitrine::devices
