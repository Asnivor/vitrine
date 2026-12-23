// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/ibmpc/time.h"
#include "emu/services.h"
#include "emu/state_archive.h"

#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::cores::ibmpc {

// The printer port with a printer on it, which is always ready.
class ParallelPort final : public emu::Printer {
public:
  // `unused` is what the top three bits of the control register read as.
  explicit ParallelPort(std::uint8_t unused);

  void reset();
  [[nodiscard]] std::uint8_t read(int port) const;
  void write(int port, std::uint8_t value, std::int64_t time);
  // The byte on the data lines, for what else can be plugged in here.
  [[nodiscard]] std::uint8_t data() const { return data_; }

  void run_to(std::int64_t time);
  [[nodiscard]] std::int64_t next_event() const { return event_; }
  [[nodiscard]] bool interrupt() const { return interrupt_; }

  void begin_frame() { printed_.clear(); }
  [[nodiscard]] std::span<const std::uint8_t> printed() const override { return printed_; }

  void sync_state(emu::StateArchive& archive);

private:
  std::uint8_t unused_;
  std::uint8_t data_ = 0;
  std::uint8_t control_ = 0;
  bool interrupt_ = false;
  std::int64_t event_ = kNever; // the end of the acknowledge pulse
  std::vector<std::uint8_t> printed_;
};

} // namespace vitrine::cores::ibmpc
