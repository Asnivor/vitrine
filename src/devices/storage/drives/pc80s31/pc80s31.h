// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/cpu/z80/z80.h"
#include "devices/io/ppi8255/ppi8255.h"
#include "devices/storage/floppy/controllers/upd765/upd765.h"

namespace vitrine::devices {

// NEC intelligent minifloppy unit. The main computer supplies one clock
// per disk CPU T-state and accesses only the host end of the parallel cable.
class Pc80s31 {
public:
  // Density belongs to the mounted image, independently of the
  // drive speed selected by the K firmware.
  struct Disk : FluxDisk {
    bool high_density_ = false;
  };
  Disk decode(std::vector<std::uint8_t> image) const;
  static std::vector<std::uint8_t> encode(const Disk& disk);
  Pc80s31();
  void install(std::span<const std::uint8_t> data);
  void reset();
  void clock();
  std::uint8_t read(int port);
  void write(int port, std::uint8_t value);
  void sync_state(emu::StateArchive& archive);
  bool active() const { return fdc_.active(); }
  std::array<FloppyDrive, 2> drives_{FloppyDrive(FloppyDriveProfile::kFloppy525),
                                     FloppyDrive(FloppyDriveProfile::kFloppy525)};

  // Port F4: each drive's speed, and the controller's clock. The PC-88VA's processor takes the drives over as this has
  // them, and gives them back.
  [[nodiscard]] std::uint8_t drive_mode() const { return mode_; }
  void drive_mode(std::uint8_t value);

private:
  struct Cable {
    Cable* peer_ = nullptr;
    int data_a_ = 0, data_b_ = 0, handshake_ = 0;
    int ppi_port_a_input() const { return peer_->data_b_; }
    int ppi_port_b_input() const { return peer_->data_a_; }
    int ppi_port_c_pins() const { return peer_->handshake_; }
    void ppi_port_a_output(int value) { data_a_ = value; }
    void ppi_port_b_output(int value) { data_b_ = value; }
    void ppi_port_c_output(int value, bool, bool upper);
  };
  struct Link {
    Pc80s31* unit_;
    std::uint8_t FetchMemory(std::uint16_t address) { return ReadMemory(address); }
    std::uint8_t ReadMemory(std::uint16_t address);
    void WriteMemory(std::uint16_t address, std::uint8_t value);
    std::uint8_t ReadHardware(std::uint16_t port);
    void WriteHardware(std::uint16_t port, std::uint8_t value);
    std::uint8_t FetchDB();
    void OnExecFetch(std::uint16_t) {}
    void IRQCallback() {}
    void NMICallback() {}
    void IRQACKCallback() {}
  };
  Cable host_{&disk_}, disk_{&host_};
  Ppi8255<Cable> host_ppi_{host_}, disk_ppi_{disk_};
  Z80<Link> cpu_{Link{this}};
  Upd765 fdc_;
  std::array<std::uint8_t, 8192> rom_{};
  std::array<std::uint8_t, 16384> ram_{};
  std::uint8_t vector_ = 0;
  int elapsed_ = 0;
  std::uint8_t mode_ = 0;
  bool installed_ = false, high_density_ = false;
};
} // namespace vitrine::devices
