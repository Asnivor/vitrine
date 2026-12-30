// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
#pragma once

#include "emu/state_archive.h"

#include "cores/psx/models.h"
#include "cores/psx/xa.h"
#include "devices/storage/optical/cd_image/cd_image.h"

#include <array>
#include <cstdint>
#include <initializer_list>

namespace vitrine::cores::psx {

class Cdrom {
public:
  using Disc = devices::optical::CdImage;
  static constexpr unsigned kSector = 451584;
  static unsigned disc_region(const Disc& disc);
  void configure(const Model& model) { model_ = &model; }
  void insert(const Disc* disc, bool restored, bool cold);
  void advance(unsigned clocks);
  unsigned read(unsigned port);
  void write(unsigned port, unsigned value);
  bool irq() const { return (enable_ & interrupt_) != 0; }
  unsigned command() const { return command_; }
  unsigned status() const { return status_; }
  unsigned mode() const { return mode_; }
  unsigned interrupt() const { return interrupt_; }
  int position() const { return position_; }
  bool request() const { return remaining_ != 0; }
  unsigned dma_read();
  std::array<int, 2> sample();
  void sync_state(emu::StateArchive& archive);

private:
  using Sector = std::array<std::uint8_t, devices::optical::kRawSectorBytes>;
  void respond(unsigned code, std::initializer_list<unsigned> bytes);
  void error(unsigned reason);
  void execute();
  void complete();
  void sector();
  void test();
  void stop();
  void seek();
  unsigned seek_time() const;
  unsigned period() const;
  unsigned data();

  const Disc* disc_ = nullptr;
  const Model* model_ = &kModels[0];
  unsigned region_ = 0;
  unsigned marks_ = 0, mark_delay_ = 0;
  bool lead_in_ = false;
  std::array<std::uint8_t, 16> parameters_{}, response_{};
  unsigned index_ = 0, enable_ = 0, interrupt_ = 0;
  unsigned count_ = 0, head_ = 0, size_ = 0;
  unsigned command_ = 0, second_ = 0, status_ = 0, mode_ = 0x20;
  unsigned file_ = 0, channel_ = 0;
  unsigned ack_delay_ = 0, second_delay_ = 0, sector_delay_ = 0;
  unsigned seeking_ = 0;
  int target_ = 0, position_ = 0, last_ = 0;
  bool pending_ = false, valid_ = false, open_ = false;
  Sector buffer_{}, fifo_{};
  unsigned offset_ = 0, remaining_ = 0;
  std::array<unsigned, 4> volume_{128, 0, 0, 128}, pending_volume_{128, 0, 0, 128};
  unsigned audio_ = 0;
  Xa xa_;
  bool xa_muted_ = false;
  bool muted_ = false;
  int step_ = 1;
};

} // namespace vitrine::cores::psx
