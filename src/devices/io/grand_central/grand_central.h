// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright (c) R. Belmont
// Derived from: MAME @ 0e74339f6b src/mame/apple/heathrow.cpp (when an event is latched and what a write to the clear
//               register takes with it)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#pragma once

#include "emu/state_archive.h"

#include <cstdint>

namespace vitrine::devices {

// The interrupt controller of Apple's Grand Central, the input and output chip of the first PCI Power Macintoshes and
// the Pippin (README.md): 32 lines, of which each change that counts is latched as an event.
class GrandCentralInterrupts {
public:
  enum Line : int {
    kScsiDma = 0,
    kFloppyDma = 1,
    kEthernetOutDma = 2,
    kEthernetInDma = 3,
    kSerialDma = 4, // and the three after it
    kSoundOutDma = 8,
    kSoundInDma = 9,
    kMeshDma = 10,
    kScsi = 12,
    kMesh = 13,
    kEthernet = 14,
    kSerialA = 15,
    kSerialB = 16,
    kSound = 17,
    kVia = 18,
    kFloppy = 19,
    kExternal0 = 20 // and the ten after it
  };

  void reset() { *this = {}; }

  // The registers at 20 to 2C.
  [[nodiscard]] std::uint32_t read(std::uint32_t offset) const {
    switch (offset) {
    case 0x20:
      return events_ & mask_;
    case 0x24:
      return mask_;
    case 0x2c:
      return levels_;
    default:
      return 0;
    }
  }
  void write(std::uint32_t offset, std::uint32_t value) {
    if (offset == 0x24) {
      mask_ = value;
    } else if (offset == 0x28) {
      clear(value);
    }
  }

  void set_line(int line, bool on) {
    const std::uint32_t bit = std::uint32_t{1} << line;
    const bool was = (levels_ & bit) != 0;
    if (on == was) {
      return;
    }
    levels_ ^= bit;
    // In the 68K emulator's mode the end of a request counts as well.
    if (on || (mask_ & kEmulatorMode) != 0) {
      events_ |= bit;
    } else {
      events_ &= ~bit;
    }
  }
  // A DMA channel's request is an edge: its line falls again when the event is cleared.
  void raise(int line) {
    const std::uint32_t bit = std::uint32_t{1} << line;
    levels_ |= bit;
    events_ |= bit;
  }

  [[nodiscard]] bool interrupt() const { return (events_ & mask_ & ~kEmulatorMode) != 0; }

  void sync_state(emu::StateArchive& archive) {
    archive.section("GrandCentral", 1, [&] {
      archive.sync("Events", events_);
      archive.sync("Mask", mask_);
      archive.sync("Levels", levels_);
    });
  }

private:
  static constexpr std::uint32_t kEmulatorMode = 0x8000'0000; // in the mask
  static constexpr std::uint32_t kDmaLines = 0x0000'07ff;

  void clear(std::uint32_t value) {
    if ((mask_ & kEmulatorMode) != 0 && (value & kEmulatorMode) != 0) {
      events_ = 0;
      return;
    }
    events_ &= ~value;
    if ((mask_ & kEmulatorMode) != 0) {
      // a DMA line that is still up falls now, which is an event in this mode
      events_ |= levels_ & value & kDmaLines;
    }
    levels_ &= ~(value & kDmaLines);
  }

  std::uint32_t events_ = 0;
  std::uint32_t mask_ = 0;
  std::uint32_t levels_ = 0;
};

} // namespace vitrine::devices
