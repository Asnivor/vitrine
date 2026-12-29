// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace vitrine::devices::ppc {

// Every instruction of the PowerPC 603, by its mnemonic.
enum class Op : std::uint8_t {
  kIllegal,
  // integer arithmetic and logic
  kTwi,
  kMulli,
  kSubfic,
  kCmpli,
  kCmpi,
  kAddic,
  kAddicRc,
  kAddi,
  kAddis,
  kOri,
  kOris,
  kXori,
  kXoris,
  kAndiRc,
  kAndisRc,
  kRlwimi,
  kRlwinm,
  kRlwnm,
  kCmp,
  kCmpl,
  kTw,
  kSubfc,
  kSubf,
  kNeg,
  kSubfe,
  kSubfze,
  kSubfme,
  kAddc,
  kAdde,
  kAddze,
  kAddme,
  kAdd,
  kMulhwu,
  kMulhw,
  kMullw,
  kDivwu,
  kDivw,
  kSlw,
  kCntlzw,
  kAnd,
  kAndc,
  kNor,
  kEqv,
  kXor,
  kOrc,
  kOr,
  kNand,
  kSrw,
  kSraw,
  kSrawi,
  kExtsh,
  kExtsb,
  // branches and the condition register
  kBc,
  kSc,
  kB,
  kBclr,
  kBcctr,
  kMcrf,
  kCrnor,
  kCrandc,
  kCrxor,
  kCrnand,
  kCrand,
  kCreqv,
  kCrorc,
  kCror,
  // the system's registers, and synchronising
  kMfcr,
  kMtcrf,
  kMfmsr,
  kMtmsr,
  kMfspr,
  kMtspr,
  kMftb,
  kMcrxr,
  kMtsr,
  kMtsrin,
  kMfsr,
  kMfsrin,
  kRfi,
  kIsync,
  kSync,
  kEieio,
  kTlbie,
  kTlbsync,
  kTlbld,
  kTlbli,
  // the caches
  kDcbst,
  kDcbf,
  kDcbi,
  kDcbt,
  kDcbz,
  kIcbi,
  // loads and stores
  kLwz,
  kLwzu,
  kLbz,
  kLbzu,
  kStw,
  kStwu,
  kStb,
  kStbu,
  kLhz,
  kLhzu,
  kLha,
  kLhau,
  kSth,
  kSthu,
  kLmw,
  kStmw,
  kLwzx,
  kLwzux,
  kLbzx,
  kLbzux,
  kStwx,
  kStwux,
  kStbx,
  kStbux,
  kLhzx,
  kLhzux,
  kLhax,
  kLhaux,
  kSthx,
  kSthux,
  kLwarx,
  kStwcx,
  kLwbrx,
  kStwbrx,
  kLhbrx,
  kSthbrx,
  kLswx,
  kLswi,
  kStswx,
  kStswi,
  kEciwx,
  kEcowx,
  kLfs,
  kLfsu,
  kLfd,
  kLfdu,
  kStfs,
  kStfsu,
  kStfd,
  kStfdu,
  kLfsx,
  kLfsux,
  kLfdx,
  kLfdux,
  kStfsx,
  kStfsux,
  kStfdx,
  kStfdux,
  kStfiwx,
  // floating point
  kFdivs,
  kFsubs,
  kFadds,
  kFres,
  kFmuls,
  kFmsubs,
  kFmadds,
  kFnmsubs,
  kFnmadds,
  kFdiv,
  kFsub,
  kFadd,
  kFsel,
  kFmul,
  kFrsqrte,
  kFmsub,
  kFmadd,
  kFnmsub,
  kFnmadd,
  kFcmpu,
  kFcmpo,
  kFrsp,
  kFctiw,
  kFctiwz,
  kFneg,
  kFmr,
  kFnabs,
  kFabs,
  kMtfsb1,
  kMtfsb0,
  kMcrfs,
  kMtfsfi,
  kMffs,
  kMtfsf,
  kCount
};

// The instruction for a word: by its primary opcode alone, or in four groups by the ten bits before its last too. Only
// the groups have a thousand places each, so that what is looked up often stays in the computer's nearest cache.
class DecodeTable {
public:
  DecodeTable();
  [[nodiscard]] Op operator()(std::uint32_t word) const {
    const std::size_t primary = word >> 26;
    return ops_[first_[primary] + (word >> 1 & mask_[primary])];
  }

private:
  static constexpr std::size_t kPrimaries = 64;
  static constexpr std::size_t kGroups = 4;
  static constexpr std::size_t kGroupSize = 1024;

  std::array<std::uint16_t, kPrimaries> first_{};
  std::array<std::uint16_t, kPrimaries> mask_{};
  std::array<Op, kPrimaries + kGroups * kGroupSize> ops_{};
};
[[nodiscard]] const DecodeTable& decode_table();

// The clocks beyond one that an instruction keeps the next waiting for (the 603's user's manual, table of latencies;
// multiplications by their longest).
[[nodiscard]] const std::array<std::uint8_t, static_cast<std::size_t>(Op::kCount)>& extra_clocks();

} // namespace vitrine::devices::ppc
