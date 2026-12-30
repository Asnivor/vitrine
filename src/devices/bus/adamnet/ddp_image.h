// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Curt Coder
// Derived from: MAME @ db241df3f0
//               src/lib/formats/adam_cas.cpp (the Digital Data Pack phase-encoded waveform and .ddp layout)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include <array>
#include <cstdint>
#include <memory>
#include <span>
#include <vector>

namespace vitrine::devices {

// A Coleco Adam Digital Data Pack image (.ddp, 256K): two tracks of 128 blocks of 1024 bytes, laid out as
// MAME's adam_cas.cpp reads them, with the phase-encoded waveform the DDP's 6801 reads from the tape head.
//
// The image time axis is in ticks of 1/3 microsecond: a bit cell is 2240 ticks (70 us at the drive's 20 ips
// speed; adam_cas's 20/1.875 speed multiplier). A '0' bit holds its level for the cell and toggles the level
// at the cell boundary; a '1' bit toggles at the boundary and again 992 ticks (31 us) into the cell.
class DdpImage {
public:
  DdpImage() = default;
  // An image from the file's bytes (zero-padded to the 256K layout MAME reads).
  explicit DdpImage(std::span<const std::uint8_t> data);

  // The comparator's output at `ticks` into the image (true: the signal is negative) on channel 0 or 1.
  [[nodiscard]] bool read_bit(int channel, std::int64_t ticks) const;
  [[nodiscard]] std::int64_t length_ticks(int channel) const;
  [[nodiscard]] bool empty() const { return bits_[0].empty() && bits_[1].empty(); }

  // The image's bytes as loaded (for write-back; unchanged until the DDP records on it).
  [[nodiscard]] const std::vector<std::uint8_t>& raw() const { return raw_; }

  static constexpr int kCellTicks = 2240;  // 70 us at 20 ips, in 1/3 us ticks
  static constexpr int kOneMidTicks = 992; // the transition inside a 1 bit (31 us)

private:
  void build_channel(int channel, const std::vector<std::uint8_t>& raw);
  [[nodiscard]] static std::vector<std::uint8_t> track_bytes(const std::vector<std::uint8_t>& raw, int channel);

  std::vector<std::uint8_t> raw_;
  std::array<std::vector<std::uint8_t>, 2> bits_;      // one byte per cell: 0 or 1
  std::array<std::vector<std::int8_t>, 2> start_sign_; // the sample's sign at the start of each cell
};

} // namespace vitrine::devices
