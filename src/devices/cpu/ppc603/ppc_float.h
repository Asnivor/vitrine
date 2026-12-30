// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <bit>
#include <cstdint>

namespace vitrine::devices::ppc {

// The PowerPC's floating point on the host's: registers hold doubles as bits, so that a NaN's bits stay as they are.
inline constexpr std::uint64_t kSign = 0x8000000000000000ull;
inline constexpr std::uint64_t kInfinity = 0x7FF0000000000000ull;
inline constexpr std::uint64_t kQuiet = 0x0008000000000000ull;
inline constexpr std::uint64_t kDefaultNan = 0x7FF8000000000000ull;

[[nodiscard]] constexpr bool is_nan(std::uint64_t bits) { return (bits & ~kSign) > kInfinity; }
[[nodiscard]] constexpr bool is_signalling(std::uint64_t bits) { return is_nan(bits) && (bits & kQuiet) == 0; }
[[nodiscard]] constexpr bool is_infinite(std::uint64_t bits) { return (bits & ~kSign) == kInfinity; }
[[nodiscard]] constexpr bool is_zero(std::uint64_t bits) { return (bits & ~kSign) == 0; }

// What lfs and stfs do to a number: no rounding, and nothing is signalled.
[[nodiscard]] std::uint64_t single_to_register(std::uint32_t single);
[[nodiscard]] std::uint32_t register_to_single(std::uint64_t bits);

// The five bits FPRF: the class and the sign of a result.
[[nodiscard]] std::uint32_t result_class(std::uint64_t bits, bool single);

// The FPSCR.
namespace fpscr {
inline constexpr std::uint32_t kFx = 0x80000000u, kFex = 0x40000000u, kVx = 0x20000000u, kOx = 0x10000000u,
                               kUx = 0x08000000u, kZx = 0x04000000u, kXx = 0x02000000u, kVxSnan = 0x01000000u,
                               kVxIsi = 0x00800000u, kVxIdi = 0x00400000u, kVxZdz = 0x00200000u, kVxImz = 0x00100000u,
                               kVxVc = 0x00080000u, kFr = 0x00040000u, kFi = 0x00020000u, kFprf = 0x0001F000u,
                               kVxSoft = 0x00000400u, kVxSqrt = 0x00000200u, kVxCvi = 0x00000100u, kVe = 0x80u,
                               kOe = 0x40u, kUe = 0x20u, kZe = 0x10u, kXe = 0x08u, kRound = 0x03u;
inline constexpr std::uint32_t kInvalid =
    kVxSnan | kVxIsi | kVxIdi | kVxZdz | kVxImz | kVxVc | kVxSoft | kVxSqrt | kVxCvi;
inline constexpr std::uint32_t kSticky = kOx | kUx | kZx | kXx | kInvalid;
} // namespace fpscr

// The host's rounding set to one of the PowerPC's four modes for as long as this lives, and put back.
class RoundingScope {
public:
  explicit RoundingScope(std::uint32_t mode);
  ~RoundingScope();
  RoundingScope(const RoundingScope&) = delete;
  RoundingScope& operator=(const RoundingScope&) = delete;

private:
  int before_;
};
void set_rounding(std::uint32_t mode);

} // namespace vitrine::devices::ppc
