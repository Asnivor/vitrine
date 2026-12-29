// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/cpu/ppc603/ppc_decode.h"

#include <algorithm>
#include <span>

namespace vitrine::devices::ppc {
namespace {

struct Extended {
  int code;
  Op op;
};

constexpr std::array<Op, 64> primary() {
  std::array<Op, 64> t{};
  t[3] = Op::kTwi, t[7] = Op::kMulli, t[8] = Op::kSubfic, t[10] = Op::kCmpli, t[11] = Op::kCmpi;
  t[12] = Op::kAddic, t[13] = Op::kAddicRc, t[14] = Op::kAddi, t[15] = Op::kAddis;
  t[16] = Op::kBc, t[17] = Op::kSc, t[18] = Op::kB, t[20] = Op::kRlwimi, t[21] = Op::kRlwinm, t[23] = Op::kRlwnm;
  t[24] = Op::kOri, t[25] = Op::kOris, t[26] = Op::kXori, t[27] = Op::kXoris, t[28] = Op::kAndiRc, t[29] = Op::kAndisRc;
  t[32] = Op::kLwz, t[33] = Op::kLwzu, t[34] = Op::kLbz, t[35] = Op::kLbzu;
  t[36] = Op::kStw, t[37] = Op::kStwu, t[38] = Op::kStb, t[39] = Op::kStbu;
  t[40] = Op::kLhz, t[41] = Op::kLhzu, t[42] = Op::kLha, t[43] = Op::kLhau;
  t[44] = Op::kSth, t[45] = Op::kSthu, t[46] = Op::kLmw, t[47] = Op::kStmw;
  t[48] = Op::kLfs, t[49] = Op::kLfsu, t[50] = Op::kLfd, t[51] = Op::kLfdu;
  t[52] = Op::kStfs, t[53] = Op::kStfsu, t[54] = Op::kStfd, t[55] = Op::kStfdu;
  return t;
}

constexpr Extended kGroup19[] = {
    {0, Op::kMcrf},    {16, Op::kBclr},   {33, Op::kCrnor},   {50, Op::kRfi},    {129, Op::kCrandc},
    {150, Op::kIsync}, {193, Op::kCrxor}, {225, Op::kCrnand}, {257, Op::kCrand}, {289, Op::kCreqv},
    {417, Op::kCrorc}, {449, Op::kCror},  {528, Op::kBcctr},
};

// The top bit of the ten is OE for these.
constexpr Extended kArithmetic[] = {
    {8, Op::kSubfc},   {10, Op::kAddc},    {40, Op::kSubf},   {104, Op::kNeg},    {136, Op::kSubfe},
    {138, Op::kAdde},  {200, Op::kSubfze}, {202, Op::kAddze}, {232, Op::kSubfme}, {234, Op::kAddme},
    {235, Op::kMullw}, {266, Op::kAdd},    {459, Op::kDivwu}, {491, Op::kDivw},
};

constexpr Extended kGroup31[] = {
    {0, Op::kCmp},      {4, Op::kTw},       {11, Op::kMulhwu},  {19, Op::kMfcr},     {20, Op::kLwarx},
    {23, Op::kLwzx},    {24, Op::kSlw},     {26, Op::kCntlzw},  {28, Op::kAnd},      {32, Op::kCmpl},
    {54, Op::kDcbst},   {55, Op::kLwzux},   {60, Op::kAndc},    {75, Op::kMulhw},    {83, Op::kMfmsr},
    {86, Op::kDcbf},    {87, Op::kLbzx},    {119, Op::kLbzux},  {124, Op::kNor},     {144, Op::kMtcrf},
    {146, Op::kMtmsr},  {150, Op::kStwcx},  {151, Op::kStwx},   {183, Op::kStwux},   {210, Op::kMtsr},
    {215, Op::kStbx},   {242, Op::kMtsrin}, {246, Op::kDcbt},   {247, Op::kStbux},   {278, Op::kDcbt},
    {279, Op::kLhzx},   {284, Op::kEqv},    {306, Op::kTlbie},  {310, Op::kEciwx},   {311, Op::kLhzux},
    {316, Op::kXor},    {339, Op::kMfspr},  {343, Op::kLhax},   {371, Op::kMftb},    {375, Op::kLhaux},
    {407, Op::kSthx},   {412, Op::kOrc},    {438, Op::kEcowx},  {439, Op::kSthux},   {444, Op::kOr},
    {467, Op::kMtspr},  {470, Op::kDcbi},   {476, Op::kNand},   {512, Op::kMcrxr},   {533, Op::kLswx},
    {534, Op::kLwbrx},  {535, Op::kLfsx},   {536, Op::kSrw},    {566, Op::kTlbsync}, {567, Op::kLfsux},
    {595, Op::kMfsr},   {597, Op::kLswi},   {598, Op::kSync},   {599, Op::kLfdx},    {631, Op::kLfdux},
    {659, Op::kMfsrin}, {661, Op::kStswx},  {662, Op::kStwbrx}, {663, Op::kStfsx},   {695, Op::kStfsux},
    {725, Op::kStswi},  {727, Op::kStfdx},  {759, Op::kStfdux}, {790, Op::kLhbrx},   {792, Op::kSraw},
    {824, Op::kSrawi},  {854, Op::kEieio},  {918, Op::kSthbrx}, {922, Op::kExtsh},   {954, Op::kExtsb},
    {978, Op::kTlbld},  {982, Op::kIcbi},   {983, Op::kStfiwx}, {1010, Op::kTlbli},  {1014, Op::kDcbz},
};

// By their last five bits: the others are a register.
constexpr Extended kGroup59[] = {
    {18, Op::kFdivs},  {20, Op::kFsubs},  {21, Op::kFadds},   {24, Op::kFres},    {25, Op::kFmuls},
    {28, Op::kFmsubs}, {29, Op::kFmadds}, {30, Op::kFnmsubs}, {31, Op::kFnmadds},
};
constexpr Extended kGroup63Short[] = {
    {18, Op::kFdiv},    {20, Op::kFsub},  {21, Op::kFadd},  {23, Op::kFsel},   {25, Op::kFmul},
    {26, Op::kFrsqrte}, {28, Op::kFmsub}, {29, Op::kFmadd}, {30, Op::kFnmsub}, {31, Op::kFnmadd},
};
constexpr Extended kGroup63[] = {
    {0, Op::kFcmpu},    {12, Op::kFrsp},   {14, Op::kFctiw}, {15, Op::kFctiwz}, {32, Op::kFcmpo},
    {38, Op::kMtfsb1},  {40, Op::kFneg},   {64, Op::kMcrfs}, {70, Op::kMtfsb0}, {72, Op::kFmr},
    {134, Op::kMtfsfi}, {136, Op::kFnabs}, {264, Op::kFabs}, {583, Op::kMffs},  {711, Op::kMtfsf},
};

constexpr std::array<std::uint8_t, static_cast<std::size_t>(Op::kCount)> build_clocks() {
  std::array<std::uint8_t, static_cast<std::size_t>(Op::kCount)> t{};
  const auto set = [&t](std::uint8_t clocks, std::initializer_list<Op> ops) {
    for (const Op op : ops) {
      t[static_cast<std::size_t>(op)] = clocks;
    }
  };
  set(2, {Op::kMulli, Op::kMtmsr, Op::kSc, Op::kRfi, Op::kSync});
  set(4, {Op::kMullw, Op::kMulhw, Op::kMulhwu});
  set(36, {Op::kDivw, Op::kDivwu});
  set(1, {Op::kFmul, Op::kFmadd, Op::kFmsub, Op::kFnmadd, Op::kFnmsub, Op::kMfspr, Op::kMtspr, Op::kMtsr, Op::kMtsrin,
          Op::kMfsr, Op::kMfsrin, Op::kFcmpu, Op::kFcmpo, Op::kFrsp, Op::kFctiw, Op::kFctiwz});
  set(17, {Op::kFdivs, Op::kFres});
  set(32, {Op::kFdiv});
  set(7, {Op::kStwcx});
  return t;
}

} // namespace

DecodeTable::DecodeTable() {
  constexpr auto kPrimary = primary();
  std::ranges::copy(kPrimary, ops_.begin());
  for (std::size_t code = 0; code < kPrimaries; ++code) {
    first_[code] = static_cast<std::uint16_t>(code);
  }
  std::size_t group = kPrimaries;
  const auto add = [&](std::size_t primary, std::span<const Extended> list, std::size_t stride) {
    if (mask_[primary] == 0) {
      first_[primary] = static_cast<std::uint16_t>(group);
      mask_[primary] = kGroupSize - 1;
      group += kGroupSize;
    }
    for (const auto& entry : list) {
      for (auto code = static_cast<std::size_t>(entry.code); code < kGroupSize; code += stride) {
        ops_[first_[primary] + code] = entry.op;
      }
    }
  };
  constexpr std::size_t kWithOverflow = 0x200, kWithRegister = 0x20; // bits that aren't part of the code
  add(19, kGroup19, kGroupSize);
  add(31, kArithmetic, kWithOverflow);
  add(31, kGroup31, kGroupSize);
  add(59, kGroup59, kWithRegister);
  add(63, kGroup63Short, kWithRegister);
  add(63, kGroup63, kGroupSize);
}

const DecodeTable& decode_table() {
  static const DecodeTable table;
  return table;
}

const std::array<std::uint8_t, static_cast<std::size_t>(Op::kCount)>& extra_clocks() {
  static constexpr auto kClocks = build_clocks();
  return kClocks;
}

} // namespace vitrine::devices::ppc
