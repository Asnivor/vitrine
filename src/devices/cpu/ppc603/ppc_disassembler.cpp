// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/cpu/ppc603/ppc_disassembler.h"

#include "devices/cpu/ppc603/ppc_decode.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <string_view>
#include <utility>

namespace vitrine::devices {
namespace {

using ppc::Op;

// What follows the mnemonic, after the fields of the instruction: D the register that is written (or stored), A and B
// the others, S as D but written second.
enum class Form : std::uint8_t {
  kNone,
  kDAB,     // add r3,r4,r5
  kDA,      // neg r3,r4
  kDAImm,   // addi r3,r4,-1
  kCompare, // cmpw cr1,r3,r4
  kCompareImm,
  kTrap,
  kTrapImm,
  kASB,    // and r3,r4,r5
  kAS,     // extsb r3,r4
  kASImm,  // ori r3,r4,FFh
  kRotate, // rlwinm r3,r4,0,16,31
  kRotateReg,
  kShift, // srawi r3,r4,2
  kLoad,  // lwz r3,4(r4)
  kLoadX, // lwzx r3,r4,r5
  kFloatLoad,
  kFloatLoadX,
  kString, // lswi r3,r4,8
  kAB,     // dcbf r3,r4
  kB,      // tlbie r3
  kD,      // mfcr r3
  kCrBits, // cror 0,1,2
  kSegment,
  kSegmentIn,
  kFloatDAB,
  kFloatDAC,
  kFloatDACB,
  kFloatDB,
  kFloatCompare,
  kSpecial // spelt out below
};

struct Spelling {
  Op op;
  std::string_view name;
  Form form;
  char tail = ' '; // 'r': a dot when the last bit is set; 'o': an o before it with OE as well; '.': always a dot
};

constexpr Spelling kSpellings[] = {
    {Op::kTwi, "tw", Form::kTrapImm},
    {Op::kMulli, "mulli", Form::kDAImm},
    {Op::kSubfic, "subfic", Form::kDAImm},
    {Op::kCmpli, "cmplwi", Form::kCompareImm},
    {Op::kCmpi, "cmpwi", Form::kCompareImm},
    {Op::kAddic, "addic", Form::kDAImm},
    {Op::kAddicRc, "addic", Form::kDAImm, '.'},
    {Op::kAddi, "addi", Form::kDAImm},
    {Op::kAddis, "addis", Form::kDAImm},
    {Op::kOri, "ori", Form::kASImm},
    {Op::kOris, "oris", Form::kASImm},
    {Op::kXori, "xori", Form::kASImm},
    {Op::kXoris, "xoris", Form::kASImm},
    {Op::kAndiRc, "andi", Form::kASImm, '.'},
    {Op::kAndisRc, "andis", Form::kASImm, '.'},
    {Op::kRlwimi, "rlwimi", Form::kRotate, 'r'},
    {Op::kRlwinm, "rlwinm", Form::kRotate, 'r'},
    {Op::kRlwnm, "rlwnm", Form::kRotateReg, 'r'},
    {Op::kCmp, "cmpw", Form::kCompare},
    {Op::kCmpl, "cmplw", Form::kCompare},
    {Op::kTw, "tw", Form::kTrap},
    {Op::kSubfc, "subfc", Form::kDAB, 'o'},
    {Op::kSubf, "subf", Form::kDAB, 'o'},
    {Op::kNeg, "neg", Form::kDA, 'o'},
    {Op::kSubfe, "subfe", Form::kDAB, 'o'},
    {Op::kSubfze, "subfze", Form::kDA, 'o'},
    {Op::kSubfme, "subfme", Form::kDA, 'o'},
    {Op::kAddc, "addc", Form::kDAB, 'o'},
    {Op::kAdde, "adde", Form::kDAB, 'o'},
    {Op::kAddze, "addze", Form::kDA, 'o'},
    {Op::kAddme, "addme", Form::kDA, 'o'},
    {Op::kAdd, "add", Form::kDAB, 'o'},
    {Op::kMulhwu, "mulhwu", Form::kDAB, 'r'},
    {Op::kMulhw, "mulhw", Form::kDAB, 'r'},
    {Op::kMullw, "mullw", Form::kDAB, 'o'},
    {Op::kDivwu, "divwu", Form::kDAB, 'o'},
    {Op::kDivw, "divw", Form::kDAB, 'o'},
    {Op::kSlw, "slw", Form::kASB, 'r'},
    {Op::kCntlzw, "cntlzw", Form::kAS, 'r'},
    {Op::kAnd, "and", Form::kASB, 'r'},
    {Op::kAndc, "andc", Form::kASB, 'r'},
    {Op::kNor, "nor", Form::kASB, 'r'},
    {Op::kEqv, "eqv", Form::kASB, 'r'},
    {Op::kXor, "xor", Form::kASB, 'r'},
    {Op::kOrc, "orc", Form::kASB, 'r'},
    {Op::kOr, "or", Form::kASB, 'r'},
    {Op::kNand, "nand", Form::kASB, 'r'},
    {Op::kSrw, "srw", Form::kASB, 'r'},
    {Op::kSraw, "sraw", Form::kASB, 'r'},
    {Op::kSrawi, "srawi", Form::kShift, 'r'},
    {Op::kExtsh, "extsh", Form::kAS, 'r'},
    {Op::kExtsb, "extsb", Form::kAS, 'r'},
    {Op::kBc, "bc", Form::kSpecial},
    {Op::kSc, "sc", Form::kNone},
    {Op::kB, "b", Form::kSpecial},
    {Op::kBclr, "bclr", Form::kSpecial},
    {Op::kBcctr, "bcctr", Form::kSpecial},
    {Op::kMcrf, "mcrf", Form::kSpecial},
    {Op::kCrnor, "crnor", Form::kCrBits},
    {Op::kCrandc, "crandc", Form::kCrBits},
    {Op::kCrxor, "crxor", Form::kCrBits},
    {Op::kCrnand, "crnand", Form::kCrBits},
    {Op::kCrand, "crand", Form::kCrBits},
    {Op::kCreqv, "creqv", Form::kCrBits},
    {Op::kCrorc, "crorc", Form::kCrBits},
    {Op::kCror, "cror", Form::kCrBits},
    {Op::kMfcr, "mfcr", Form::kD},
    {Op::kMtcrf, "mtcrf", Form::kSpecial},
    {Op::kMfmsr, "mfmsr", Form::kD},
    {Op::kMtmsr, "mtmsr", Form::kD},
    {Op::kMfspr, "mfspr", Form::kSpecial},
    {Op::kMtspr, "mtspr", Form::kSpecial},
    {Op::kMftb, "mftb", Form::kSpecial},
    {Op::kMcrxr, "mcrxr", Form::kSpecial},
    {Op::kMtsr, "mtsr", Form::kSegment},
    {Op::kMtsrin, "mtsrin", Form::kSegmentIn},
    {Op::kMfsr, "mfsr", Form::kSegment},
    {Op::kMfsrin, "mfsrin", Form::kSegmentIn},
    {Op::kRfi, "rfi", Form::kNone},
    {Op::kIsync, "isync", Form::kNone},
    {Op::kSync, "sync", Form::kNone},
    {Op::kEieio, "eieio", Form::kNone},
    {Op::kTlbie, "tlbie", Form::kB},
    {Op::kTlbsync, "tlbsync", Form::kNone},
    {Op::kTlbld, "tlbld", Form::kB},
    {Op::kTlbli, "tlbli", Form::kB},
    {Op::kDcbst, "dcbst", Form::kAB},
    {Op::kDcbf, "dcbf", Form::kAB},
    {Op::kDcbi, "dcbi", Form::kAB},
    {Op::kDcbt, "dcbt", Form::kAB},
    {Op::kDcbz, "dcbz", Form::kAB},
    {Op::kIcbi, "icbi", Form::kAB},
    {Op::kLwz, "lwz", Form::kLoad},
    {Op::kLwzu, "lwzu", Form::kLoad},
    {Op::kLbz, "lbz", Form::kLoad},
    {Op::kLbzu, "lbzu", Form::kLoad},
    {Op::kStw, "stw", Form::kLoad},
    {Op::kStwu, "stwu", Form::kLoad},
    {Op::kStb, "stb", Form::kLoad},
    {Op::kStbu, "stbu", Form::kLoad},
    {Op::kLhz, "lhz", Form::kLoad},
    {Op::kLhzu, "lhzu", Form::kLoad},
    {Op::kLha, "lha", Form::kLoad},
    {Op::kLhau, "lhau", Form::kLoad},
    {Op::kSth, "sth", Form::kLoad},
    {Op::kSthu, "sthu", Form::kLoad},
    {Op::kLmw, "lmw", Form::kLoad},
    {Op::kStmw, "stmw", Form::kLoad},
    {Op::kLwzx, "lwzx", Form::kLoadX},
    {Op::kLwzux, "lwzux", Form::kLoadX},
    {Op::kLbzx, "lbzx", Form::kLoadX},
    {Op::kLbzux, "lbzux", Form::kLoadX},
    {Op::kStwx, "stwx", Form::kLoadX},
    {Op::kStwux, "stwux", Form::kLoadX},
    {Op::kStbx, "stbx", Form::kLoadX},
    {Op::kStbux, "stbux", Form::kLoadX},
    {Op::kLhzx, "lhzx", Form::kLoadX},
    {Op::kLhzux, "lhzux", Form::kLoadX},
    {Op::kLhax, "lhax", Form::kLoadX},
    {Op::kLhaux, "lhaux", Form::kLoadX},
    {Op::kSthx, "sthx", Form::kLoadX},
    {Op::kSthux, "sthux", Form::kLoadX},
    {Op::kLwarx, "lwarx", Form::kLoadX},
    {Op::kStwcx, "stwcx", Form::kLoadX, '.'},
    {Op::kLwbrx, "lwbrx", Form::kLoadX},
    {Op::kStwbrx, "stwbrx", Form::kLoadX},
    {Op::kLhbrx, "lhbrx", Form::kLoadX},
    {Op::kSthbrx, "sthbrx", Form::kLoadX},
    {Op::kLswx, "lswx", Form::kLoadX},
    {Op::kLswi, "lswi", Form::kString},
    {Op::kStswx, "stswx", Form::kLoadX},
    {Op::kStswi, "stswi", Form::kString},
    {Op::kEciwx, "eciwx", Form::kLoadX},
    {Op::kEcowx, "ecowx", Form::kLoadX},
    {Op::kLfs, "lfs", Form::kFloatLoad},
    {Op::kLfsu, "lfsu", Form::kFloatLoad},
    {Op::kLfd, "lfd", Form::kFloatLoad},
    {Op::kLfdu, "lfdu", Form::kFloatLoad},
    {Op::kStfs, "stfs", Form::kFloatLoad},
    {Op::kStfsu, "stfsu", Form::kFloatLoad},
    {Op::kStfd, "stfd", Form::kFloatLoad},
    {Op::kStfdu, "stfdu", Form::kFloatLoad},
    {Op::kLfsx, "lfsx", Form::kFloatLoadX},
    {Op::kLfsux, "lfsux", Form::kFloatLoadX},
    {Op::kLfdx, "lfdx", Form::kFloatLoadX},
    {Op::kLfdux, "lfdux", Form::kFloatLoadX},
    {Op::kStfsx, "stfsx", Form::kFloatLoadX},
    {Op::kStfsux, "stfsux", Form::kFloatLoadX},
    {Op::kStfdx, "stfdx", Form::kFloatLoadX},
    {Op::kStfdux, "stfdux", Form::kFloatLoadX},
    {Op::kStfiwx, "stfiwx", Form::kFloatLoadX},
    {Op::kFdivs, "fdivs", Form::kFloatDAB, 'r'},
    {Op::kFsubs, "fsubs", Form::kFloatDAB, 'r'},
    {Op::kFadds, "fadds", Form::kFloatDAB, 'r'},
    {Op::kFres, "fres", Form::kFloatDB, 'r'},
    {Op::kFmuls, "fmuls", Form::kFloatDAC, 'r'},
    {Op::kFmsubs, "fmsubs", Form::kFloatDACB, 'r'},
    {Op::kFmadds, "fmadds", Form::kFloatDACB, 'r'},
    {Op::kFnmsubs, "fnmsubs", Form::kFloatDACB, 'r'},
    {Op::kFnmadds, "fnmadds", Form::kFloatDACB, 'r'},
    {Op::kFdiv, "fdiv", Form::kFloatDAB, 'r'},
    {Op::kFsub, "fsub", Form::kFloatDAB, 'r'},
    {Op::kFadd, "fadd", Form::kFloatDAB, 'r'},
    {Op::kFsel, "fsel", Form::kFloatDACB, 'r'},
    {Op::kFmul, "fmul", Form::kFloatDAC, 'r'},
    {Op::kFrsqrte, "frsqrte", Form::kFloatDB, 'r'},
    {Op::kFmsub, "fmsub", Form::kFloatDACB, 'r'},
    {Op::kFmadd, "fmadd", Form::kFloatDACB, 'r'},
    {Op::kFnmsub, "fnmsub", Form::kFloatDACB, 'r'},
    {Op::kFnmadd, "fnmadd", Form::kFloatDACB, 'r'},
    {Op::kFcmpu, "fcmpu", Form::kFloatCompare},
    {Op::kFcmpo, "fcmpo", Form::kFloatCompare},
    {Op::kFrsp, "frsp", Form::kFloatDB, 'r'},
    {Op::kFctiw, "fctiw", Form::kFloatDB, 'r'},
    {Op::kFctiwz, "fctiwz", Form::kFloatDB, 'r'},
    {Op::kFneg, "fneg", Form::kFloatDB, 'r'},
    {Op::kFmr, "fmr", Form::kFloatDB, 'r'},
    {Op::kFnabs, "fnabs", Form::kFloatDB, 'r'},
    {Op::kFabs, "fabs", Form::kFloatDB, 'r'},
    {Op::kMtfsb1, "mtfsb1", Form::kSpecial, 'r'},
    {Op::kMtfsb0, "mtfsb0", Form::kSpecial, 'r'},
    {Op::kMcrfs, "mcrfs", Form::kSpecial},
    {Op::kMtfsfi, "mtfsfi", Form::kSpecial, 'r'},
    {Op::kMffs, "mffs", Form::kSpecial, 'r'},
    {Op::kMtfsf, "mtfsf", Form::kSpecial, 'r'},
};

constexpr auto build_index() {
  std::array<const Spelling*, static_cast<std::size_t>(Op::kCount)> index{};
  for (const Spelling& spelling : kSpellings) {
    index[static_cast<std::size_t>(spelling.op)] = &spelling;
  }
  return index;
}

struct SpecialRegister {
  std::uint32_t number;
  std::string_view name;
};
constexpr SpecialRegister kSpecialRegisters[] = {
    {1, "xer"},      {8, "lr"},       {9, "ctr"},      {18, "dsisr"},   {19, "dar"},     {22, "dec"},
    {25, "sdr1"},    {26, "srr0"},    {27, "srr1"},    {268, "tbl"},    {269, "tbu"},    {272, "sprg0"},
    {273, "sprg1"},  {274, "sprg2"},  {275, "sprg3"},  {282, "ear"},    {284, "tbl"},    {285, "tbu"},
    {287, "pvr"},    {528, "ibat0u"}, {529, "ibat0l"}, {530, "ibat1u"}, {531, "ibat1l"}, {532, "ibat2u"},
    {533, "ibat2l"}, {534, "ibat3u"}, {535, "ibat3l"}, {536, "dbat0u"}, {537, "dbat0l"}, {538, "dbat1u"},
    {539, "dbat1l"}, {540, "dbat2u"}, {541, "dbat2l"}, {542, "dbat3u"}, {543, "dbat3l"}, {976, "dmiss"},
    {977, "dcmp"},   {978, "hash1"},  {979, "hash2"},  {980, "imiss"},  {981, "icmp"},   {982, "rpa"},
    {1008, "hid0"},  {1010, "iabr"},
};

std::string hex(std::uint32_t value) {
  std::string text;
  do {
    text.insert(text.begin(), "0123456789ABCDEF"[value & 15]);
    value >>= 4;
  } while (value != 0);
  return (text[0] > '9' ? "0" : "") + text + "h";
}
std::string offset(std::uint32_t half) {
  constexpr std::uint32_t kNegative = 0x8000;
  constexpr std::uint32_t kPlain = 10;
  const bool negative = (half & kNegative) != 0;
  const std::uint32_t size = negative ? 0x10000 - half : half;
  return (negative ? "-" : "") + (size < kPlain ? std::to_string(size) : hex(size));
}

// One instruction, as its fields.
class Text {
public:
  Text(std::uint32_t address, std::uint32_t word) : address_(address), word_(word) {}

  std::string make(const Spelling& spelling) {
    name_ = spelling.name;
    const bool dot = (word_ & 1) != 0;
    if (spelling.tail == 'o' && (word_ & 0x400) != 0) {
      name_ += 'o';
    }
    dot_ = spelling.tail == '.' || (dot && (spelling.tail == 'r' || spelling.tail == 'o'));
    if (spelling.form == Form::kSpecial) {
      special(spelling.op);
    } else {
      operands(spelling.op, spelling.form);
    }
    return name_ + (dot_ ? "." : "") + (rest_.empty() ? "" : " " + rest_);
  }

private:
  [[nodiscard]] std::uint32_t d() const { return word_ >> 21 & 31; }
  [[nodiscard]] std::uint32_t a() const { return word_ >> 16 & 31; }
  [[nodiscard]] std::uint32_t b() const { return word_ >> 11 & 31; }
  [[nodiscard]] std::uint32_t c() const { return word_ >> 6 & 31; }
  [[nodiscard]] std::uint32_t last() const { return word_ >> 1 & 31; }
  [[nodiscard]] std::uint32_t half() const { return word_ & 0xFFFF; }

  static std::string r(std::uint32_t number) { return "r" + std::to_string(number); }
  static std::string f(std::uint32_t number) { return "f" + std::to_string(number); }
  // Register 0 as a base is no register but nought.
  static std::string base(std::uint32_t number) { return number == 0 ? "0" : r(number); }

  template <class... Parts>
  void add(const Parts&... parts) {
    ((rest_ += rest_.empty() ? std::string(parts) : "," + std::string(parts)), ...);
  }

  void operands(Op op, Form form) {
    switch (form) {
    case Form::kDAB:
      add(r(d()), r(a()), r(b()));
      break;
    case Form::kDA:
      add(r(d()), r(a()));
      break;
    case Form::kDAImm:
      if (op == Op::kAddi && a() == 0) {
        name_ = "li";
        add(r(d()), offset(half()));
      } else if (op == Op::kAddis && a() == 0) {
        name_ = "lis";
        add(r(d()), hex(half()));
      } else {
        add(r(d()), r(a()), op == Op::kAddis ? hex(half()) : offset(half()));
      }
      break;
    case Form::kCompare:
    case Form::kCompareImm:
      if (d() >> 2 != 0) {
        add("cr" + std::to_string(d() >> 2));
      }
      add(r(a()), form == Form::kCompare ? r(b()) : op == Op::kCmpli ? hex(half()) : offset(half()));
      break;
    case Form::kTrap:
    case Form::kTrapImm:
      trap(form == Form::kTrapImm);
      break;
    case Form::kASB:
      if (op == Op::kOr && d() == b()) {
        name_ = "mr";
        add(r(a()), r(d()));
      } else if (op == Op::kNor && d() == b()) {
        name_ = "not";
        add(r(a()), r(d()));
      } else {
        add(r(a()), r(d()), r(b()));
      }
      break;
    case Form::kAS:
      add(r(a()), r(d()));
      break;
    case Form::kASImm:
      if (op == Op::kOri && word_ == kNop) {
        name_ = "nop";
      } else {
        add(r(a()), r(d()), hex(half()));
      }
      break;
    case Form::kRotate:
      rotate(op);
      break;
    case Form::kRotateReg:
      add(r(a()), r(d()), r(b()), std::to_string(c()), std::to_string(last()));
      break;
    case Form::kShift:
      add(r(a()), r(d()), std::to_string(b()));
      break;
    case Form::kLoad:
      add(r(d()), offset(half()) + "(" + base(a()) + ")");
      break;
    case Form::kLoadX:
      add(r(d()), base(a()), r(b()));
      break;
    case Form::kFloatLoad:
      add(f(d()), offset(half()) + "(" + base(a()) + ")");
      break;
    case Form::kFloatLoadX:
      add(f(d()), base(a()), r(b()));
      break;
    case Form::kString:
      add(r(d()), base(a()), std::to_string(b() == 0 ? 32 : b()));
      break;
    case Form::kAB:
      add(base(a()), r(b()));
      break;
    case Form::kB:
      add(r(b()));
      break;
    case Form::kD:
      add(r(d()));
      break;
    case Form::kCrBits:
      add(std::to_string(d()), std::to_string(a()), std::to_string(b()));
      break;
    case Form::kSegment: {
      const std::string segment = std::to_string(a() & 15);
      op == Op::kMtsr ? add(segment, r(d())) : add(r(d()), segment);
      break;
    }
    case Form::kSegmentIn:
      add(r(d()), r(b()));
      break;
    case Form::kFloatDAB:
      add(f(d()), f(a()), f(b()));
      break;
    case Form::kFloatDAC:
      add(f(d()), f(a()), f(c()));
      break;
    case Form::kFloatDACB:
      add(f(d()), f(a()), f(c()), f(b()));
      break;
    case Form::kFloatDB:
      add(f(d()), f(b()));
      break;
    case Form::kFloatCompare:
      add("cr" + std::to_string(d() >> 2), f(a()), f(b()));
      break;
    default:
      break;
    }
  }

  void trap(bool immediate) {
    static constexpr std::pair<std::uint32_t, std::string_view> kConditions[] = {
        {31, ""},   {4, "eq"},  {24, "ne"}, {16, "lt"}, {20, "le"}, {8, "gt"},
        {12, "ge"}, {2, "llt"}, {1, "lgt"}, {5, "lge"}, {6, "lle"}};
    const auto* found = std::ranges::find(kConditions, d(), &std::pair<std::uint32_t, std::string_view>::first);
    if (found != std::end(kConditions) && !found->second.empty()) {
      name_ += found->second;
    } else if (!immediate && d() == 31 && a() == 0 && b() == 0) {
      name_ = "trap";
      return;
    }
    if (immediate) {
      name_ += "i";
    }
    if (found == std::end(kConditions) || found->second.empty()) {
      add(std::to_string(d()));
    }
    add(r(a()), immediate ? offset(half()) : r(b()));
  }

  void rotate(Op op) {
    const std::uint32_t shift = b();
    const std::uint32_t first = c();
    const std::uint32_t end = last();
    if (op == Op::kRlwinm && first == 0 && end == 31 - shift && shift != 0) {
      name_ = "slwi";
      add(r(a()), r(d()), std::to_string(shift));
    } else if (op == Op::kRlwinm && end == 31 && first != 0 && shift == 32 - first) {
      name_ = "srwi";
      add(r(a()), r(d()), std::to_string(first));
    } else {
      add(r(a()), r(d()), std::to_string(shift), std::to_string(first), std::to_string(end));
    }
  }

  // The mnemonic of a branch that depends on one condition or on the counter, before its l or a. False: neither.
  bool condition(std::string_view tail) {
    static constexpr std::string_view kSet[] = {"lt", "gt", "eq", "so"};
    static constexpr std::string_view kClear[] = {"ge", "le", "ne", "ns"};
    const std::uint32_t when = d();
    const std::uint32_t bit = a();
    std::string field;
    if ((when & 0x14) == 0x14) { // always
      name_ = "b" + std::string(tail);
      return true;
    }
    if ((when & 0x14) == 4) {
      name_ = "b" + std::string((when & 8) != 0 ? kSet[bit & 3] : kClear[bit & 3]) + std::string(tail);
    } else if ((when & 0x14) == 0x10) {
      name_ = ((when & 2) != 0 ? "bdz" : "bdnz") + std::string(tail);
      return true;
    } else {
      return false;
    }
    if (bit >> 2 != 0) {
      add("cr" + std::to_string(bit >> 2));
    }
    return true;
  }

  void special(Op op) {
    const std::string link = (word_ & 1) != 0 ? "l" : "";
    const std::string absolute = (word_ & 2) != 0 ? "a" : "";
    switch (op) {
    case Op::kB: {
      const std::uint32_t distance = (word_ & 0x3FFFFFC) | ((word_ & 0x2000000) != 0 ? 0xFC000000 : 0);
      name_ = "b" + link + absolute;
      add(hex(distance + (absolute.empty() ? address_ : 0)));
      break;
    }
    case Op::kBc: {
      const std::uint32_t distance = (word_ & 0xFFFC) | ((word_ & 0x8000) != 0 ? 0xFFFF0000 : 0);
      if (!condition(link + absolute)) {
        name_ += link + absolute;
        add(std::to_string(d()), std::to_string(a()));
      }
      add(hex(distance + (absolute.empty() ? address_ : 0)));
      break;
    }
    case Op::kBclr:
    case Op::kBcctr:
      if (!condition((op == Op::kBclr ? "lr" : "ctr") + link)) {
        name_ += link;
        add(std::to_string(d()), std::to_string(a()));
      }
      break;
    case Op::kMcrf:
    case Op::kMcrfs:
      add("cr" + std::to_string(d() >> 2), "cr" + std::to_string(a() >> 2));
      break;
    case Op::kMcrxr:
      add("cr" + std::to_string(d() >> 2));
      break;
    case Op::kMtcrf:
      add(hex(word_ >> 12 & 0xFF), r(d()));
      break;
    case Op::kMfspr:
    case Op::kMtspr:
    case Op::kMftb: {
      const std::uint32_t number = b() << 5 | a();
      const auto* found = std::ranges::find(kSpecialRegisters, number, &SpecialRegister::number);
      if (found != std::end(kSpecialRegisters)) {
        name_ = (op == Op::kMtspr ? "mt" : "mf") + std::string(found->name);
        add(r(d()));
      } else if (op == Op::kMtspr) {
        add(std::to_string(number), r(d()));
      } else {
        add(r(d()), std::to_string(number));
      }
      break;
    }
    case Op::kMtfsb0:
    case Op::kMtfsb1:
      add(std::to_string(d()));
      break;
    case Op::kMtfsfi:
      add("cr" + std::to_string(d() >> 2), std::to_string(b() >> 1));
      break;
    case Op::kMffs:
      add(f(d()));
      break;
    case Op::kMtfsf:
      add(hex(word_ >> 17 & 0xFF), f(b()));
      break;
    default:
      break;
    }
  }

  static constexpr std::uint32_t kNop = 0x60000000;

  std::uint32_t address_;
  std::uint32_t word_;
  std::string name_;
  std::string rest_;
  bool dot_ = false;
};

} // namespace

std::string ppc_disassemble(std::uint32_t address, std::uint32_t word) {
  static constexpr auto kIndex = build_index();
  const Spelling* const spelling = kIndex[static_cast<std::size_t>(ppc::decode_table()(word))];
  if (spelling == nullptr) {
    return ".long " + hex(word);
  }
  return Text(address, word).make(*spelling);
}

} // namespace vitrine::devices
