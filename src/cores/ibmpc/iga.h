// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "common/rational.h"
#include "cores/ibmpc/cga.h"
#include "cores/ibmpc/mda.h"
#include "cores/ibmpc/time.h"
#include "devices/video/ega_vga/ega_vga.h"
#include "emu/state_archive.h"
#include "emu/types.h"

#include <cstdint>
#include <optional>
#include <span>

namespace vitrine::cores::ibmpc {

// The Amstrad PC1640's Internal Graphics Adapter, built on Paradise's PEGA1A: an EGA of 256 KB that a switch and a
// register turn into a CGA, or with the monochrome monitor into a Hercules card, down to the 6845's own registers. Its
// ROM does that as it starts, by what the switch says, and then leaves the display to the machine's BIOS. What the
// register does is from that ROM (40100): two reads of the mode control port open 3DBh, whose bit 6 chooses.
class Iga {
public:
  enum class Monitor : std::uint8_t { kEnhanced, kColor, kMonochrome };

  // `emulating` is the switch. `rom` is the adapter's, for its characters.
  Iga(Monitor monitor, bool emulating, std::span<const std::uint8_t> rom);

  void reset(std::int64_t time);
  void clear_memory();
  void set_phosphor(Mda::Phosphor phosphor);

  void run_to(std::int64_t time);
  [[nodiscard]] std::int64_t next_event() const { return next_event_; }
  [[nodiscard]] bool interrupt() const { return !old_ && ega_.interrupt(); }

  // Ports 3B0h to 3DFh without the printer's, and A0000h to BFFFFh. Run to the time of the access first.
  std::uint8_t read_port(int port);
  void write_port(int port, std::uint8_t value);
  std::uint8_t read_memory(std::uint32_t address, std::int64_t time);
  void write_memory(std::uint32_t address, std::uint8_t value, std::int64_t time);
  [[nodiscard]] std::uint8_t peek_memory(std::uint32_t address) const;

  [[nodiscard]] std::uint32_t fields() const;
  [[nodiscard]] emu::VideoView video() const;
  [[nodiscard]] Rational refresh_rate() const;
  [[nodiscard]] std::span<std::uint8_t> memory() { return ega_.memory(); }

  void sync_state(emu::StateArchive& archive);

private:
  void set_old(bool old);

  Monitor monitor_;
  bool emulating_;
  devices::EgaVga ega_;
  std::optional<Cga> color_; // one of these by the monitor
  std::optional<Mda> monochrome_;
  std::int64_t now_ = 0;
  std::int64_t next_event_ = 0;
  int opening_ = 0;  // reads of the mode control port, one after the other
  bool old_ = false; // it is a CGA or a Hercules card
};

} // namespace vitrine::cores::ibmpc
