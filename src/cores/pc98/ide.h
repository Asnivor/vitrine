// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/pc98/clock.h"
#include "devices/storage/ide/ide_channel.h"

#include <array>
#include <cstdint>

namespace vitrine::cores::pc98 {

// The built-in IDE interface: two cables behind one set of ports (640 to 64F and 740 to 74F), which ports 430 and 432
// choose between, both on interrupt 9; and the 8 KB of RAM that its BIOS works in, at DA000 when port 1E8E connects it.
class Ide {
public:
  static constexpr std::uint32_t kRamBytes = 0x2000;

  // `cables`: 1 on the machines without a CD-ROM drive.
  explicit Ide(int cables) : cables_(cables) {}

  [[nodiscard]] devices::IdeChannel& cable(int number) { return channels_[static_cast<std::size_t>(number)]; }

  void reset(std::int64_t time);
  void run_to(std::int64_t time);
  [[nodiscard]] std::int64_t next_event() const;
  [[nodiscard]] bool interrupt() const;
  [[nodiscard]] bool active() const;

  [[nodiscard]] static bool has_port(int port) {
    return (port & 0xFFF0) == 0x640 || (port & 0xFFF0) == 0x740 || (port >= 0x430 && port <= 0x435) || port == 0x1E8E;
  }
  std::uint8_t read(int port, std::int64_t time);
  void write(int port, std::uint8_t value, std::int64_t time);
  std::uint16_t read_data(std::int64_t time);
  void write_data(std::uint16_t value, std::int64_t time);

  [[nodiscard]] bool ram_connected() const { return ram_connected_; }
  [[nodiscard]] std::array<std::uint8_t, kRamBytes>& ram() { return ram_; }
  [[nodiscard]] const std::array<std::uint8_t, kRamBytes>& ram() const { return ram_; }

  void sync_state(emu::StateArchive& archive);

private:
  [[nodiscard]] devices::IdeChannel* selected() {
    const int cable = banks_[1] & 1;
    return cable < cables_ ? &channels_[static_cast<std::size_t>(cable)] : nullptr;
  }

  int cables_;
  std::array<devices::IdeChannel, 2> channels_{devices::IdeChannel(kTicksPerSecond),
                                               devices::IdeChannel(kTicksPerSecond)};
  std::array<std::uint8_t, 2> banks_{};
  bool ram_connected_ = false;
  std::array<std::uint8_t, kRamBytes> ram_{};
};

} // namespace vitrine::cores::pc98
