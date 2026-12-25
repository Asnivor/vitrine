// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/zxspectrum/machine/clones.h"

#include <cstdint>

namespace vitrine::cores::zx {

// Sergey Zonov's Leningrad (1988), written from its circuit (docs/zxspectrum.md, "The Leningrad"): a 48K of some forty
// plain chips that people soldered at home. It saves on decoding: A0 alone chooses between the keyboard and the
// joystick, and an OUT to any port at all is one to the border and the speaker. Its video never holds the processor,
// but an instruction's fetch from RAM waits for its turn, an even T-state (CpuLink::OnExecFetch).
class Leningrad final : public Clone48 {
public:
  explicit Leningrad(const MachineConfig& config) : Clone48(config) { even_fetches_from_ = 0x4000; }

  [[nodiscard]] bool is_contended(std::uint16_t) const override { return false; }
  [[nodiscard]] std::uint8_t read_port(std::uint16_t port) override;
  void write_port(std::uint16_t port, std::uint8_t value) override;
};

} // namespace vitrine::cores::zx
