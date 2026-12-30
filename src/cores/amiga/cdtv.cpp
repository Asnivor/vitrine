// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: Minimig-AGA (MiSTer) @ cae1196083
//               rtl/cdtv_bridge.v, rtl/cpu_wrapper.v, rtl/cdtv_nvram.v and Main_MiSTer
// support/minimig/cdtv_cd.cpp (all GPL-3.0-or-later); see cdtv.h.

#include "cores/amiga/cdtv.h"

#include <algorithm>
#include <cstring>

namespace vitrine::cores::amiga {

namespace {

using devices::optical::kRawSectorBytes;
using devices::optical::TrackKind;

// The DMAC's registers (byte offsets in its 64 KB).
constexpr std::uint32_t kIstr = 0x40, kCntr = 0x42, kWtc = 0x80, kWtcLow = 0x82, kAcr = 0x84, kAcrLow = 0x86;
constexpr std::uint32_t kCommand = 0xA0, kDmaStart = 0xE0, kDmaStop = 0xE2, kIstrClear = 0xE4, kFifoToggle = 0xE8;
// CNTR's bits
constexpr std::uint8_t kTcen = 0x80, kPrest = 0x40, kInten = 0x10;
// ISTR's bits
constexpr std::uint8_t kInts = 0x40, kEInt = 0x20, kIntP = 0x10, kFeFlag = 0x01;

// The autoconfig nibbles the board's own window repeats in its first 64 bytes (cpu_wrapper.v's, inverted where the
// protocol inverts them).
constexpr std::array<std::uint8_t, 32> kAutoconfigRom = {
    0xC0, 0x10, 0xF0, 0xC0, 0xB0, 0xF0, 0xFF, 0xFF, 0xF0, 0xD0, 0xF0, 0xD0, 0xF0, 0xF0, 0xF0, 0xF0,
    0xF0, 0xF0, 0xF0, 0xF0, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};

constexpr std::size_t kSectorFifo = 0x1FFF; // the sector FIFO's 8 KB, less one
// The bridge's own subcode clock: 382500 cycles of the 28.375 MHz clock, about 1/74 s.
constexpr std::int64_t kScorNs = 13'480'102;
// One sector at single speed (1/75 s), in ns times 3.
constexpr std::int64_t kSector3Ns = 40'000'000;
constexpr int kStchRetries = 40, kStchRetryMs = 250, kStchPlayendRetries = 400, kStchPlayendMs = 60;
constexpr int kSwapSettleMs = 700;

int command_length(std::uint8_t op) {
  switch (op) {
  case 0x00:
  case 0x80:
    return 2;
  case 0x81:
  case 0x85:
  case 0x86:
  case 0x88:
  case 0xA2:
    return 1;
  case 0x01:
  case 0x02:
  case 0x04:
  case 0x05:
  case 0x09:
  case 0x0A:
  case 0x0B:
  case 0x82:
  case 0x83:
  case 0x84:
  case 0x87:
  case 0x89:
  case 0x8A:
  case 0x8B:
  case 0xA3:
    return 7;
  default:
    return -1;
  }
}

std::uint32_t msf_to_lba(std::uint32_t msf) {
  const std::uint32_t lsn = (((msf >> 16) & 0xFF) * 60 + ((msf >> 8) & 0xFF)) * 75 + (msf & 0xFF);
  return lsn >= 150 ? lsn - 150 : 0;
}

std::uint32_t lba_to_msf(std::uint32_t lba) { return ((lba / 4500) << 16) | (((lba / 75) % 60) << 8) | (lba % 75); }

} // namespace

Cdtv::Cdtv(Bus bus, std::int64_t line_ns) : bus_(bus), line_ns_(line_ns) { reset(); }

void Cdtv::reset() {
  istr_ = cntr_ = 0;
  wtc_ = acr_ = 0;
  dma_ = dma_armed_ = false;
  tp_b_ = tp_ad_ = tp_bd_ = tp_cd_ = tp_cr_ = tp_imask_ = tp_air_ = tp_ilatch_ = tp_ilatch2_ = 0;
  dac_shift_ = volume_ = 0;
  volume_latched_ = false;
  stch_ack_ = false;
  scor_ns_ = 0;
  port_reset();
  last_answer_ = 0;
  // the drive, as cdtv_cd_init
  command_index_ = command_need_ = 0;
  motor_ = ready_ = playing_ = paused_ = error_ = false;
  media_ = disc_ != nullptr;
  finished_ = media_;
  audio_status_ = 0x15;
  last_lba_ = 0;
  play_next_ = play_end_ = -1;
  read_left_ = 0;
  seek_end_ns_ = 0;
  sector_size_ = 2048;
  stch_retries_ = 0;
  if (media_) {
    stch_retries_ = kStchRetries;
    stch_next_ns_ = now_ns_;
  }
  swap_pending_ = false;
  stch_wait_ack_ = stch_playstart_pending_ = false;
  audio_.clear();
  audio_phase_ = 0;
}

void Cdtv::port_reset() {
  command_in_.clear();
  answer_write_ = answer_read_ = 0;
  sectors_.clear();
  sectors_read_ = 0;
}

void Cdtv::insert(std::shared_ptr<const devices::optical::CdImage> disc) {
  // as cdtv_cd_set_cd_path: a disc changed for another is first seen gone, then present once it has settled
  const bool present = disc != nullptr;
  const bool swap = media_ && present && disc != disc_;
  disc_ = std::move(disc);
  media_ = swap ? false : present;
  ready_ = motor_ = playing_ = paused_ = false;
  audio_status_ = 0x15;
  last_lba_ = 0;
  play_next_ = play_end_ = -1;
  read_left_ = 0;
  seek_end_ns_ = 0;
  finished_ = present;
  stch_retries_ = kStchRetries;
  stch_next_ns_ = now_ns_;
  swap_pending_ = swap;
  swap_ready_ns_ = swap ? timer(kSwapSettleMs) : 0;
}

// ---- the bus side (cdtv_bridge.v) ----

std::uint16_t Cdtv::read16(std::uint32_t address) { return access(address & 0xFFFE, Access::Read, 0); }

std::uint8_t Cdtv::read8(std::uint32_t address) {
  const std::uint16_t word = access(address & 0xFFFE, Access::Read, 0);
  return static_cast<std::uint8_t>((address & 1) != 0 ? word : word >> 8);
}

void Cdtv::write16(std::uint32_t address, std::uint16_t value) { access(address & 0xFFFE, Access::WriteWord, value); }

void Cdtv::write8(std::uint32_t address, std::uint8_t value) {
  if ((address & 1) != 0) {
    access(address & 0xFFFE, Access::WriteLow, value);
  } else {
    access(address & 0xFFFE, Access::WriteHigh, static_cast<std::uint16_t>(value << 8));
  }
}

std::uint16_t Cdtv::nvram_read16(std::uint32_t address) const {
  return static_cast<std::uint16_t>(nvram_read8(address & ~1u) << 8 | nvram_read8(address | 1));
}

void Cdtv::nvram_write16(std::uint32_t address, std::uint16_t value) {
  nvram_write8(address & ~1u, static_cast<std::uint8_t>(value >> 8));
  nvram_write8(address | 1, static_cast<std::uint8_t>(value));
}

// One access to the even-aligned `offset`: a read gives the word, its high byte from the even address; a write gives
// the bytes it strobes. Side effects happen once per access, as on the bus.
std::uint16_t Cdtv::access(std::uint32_t offset, Access kind, std::uint16_t value) {
  const bool read = kind == Access::Read;
  const bool high = kind == Access::WriteHigh || kind == Access::WriteWord;
  const bool low = kind == Access::WriteLow || kind == Access::WriteWord;
  const auto hi = static_cast<std::uint8_t>(value >> 8);
  const auto lo = static_cast<std::uint8_t>(value);
  const bool tpi = offset >= 0xB0 && offset <= 0xBE;
  const int reg = static_cast<int>((offset >> 1) & 7);
  std::uint16_t result = 0;
  if (read) {
    std::uint8_t even = 0, odd = 0;
    if (offset < 0x40) {
      even = kAutoconfigRom[offset >> 1];
      odd = 0xFF;
    } else if (offset == kIstr) {
      odd = static_cast<std::uint8_t>(istr_ | ((istr_ & 0xFE) != 0 ? kIntP : 0));
    } else if (offset == kCntr) {
      odd = cntr_;
    } else if (offset == 0xA2 || offset == 0xA4 || offset == 0xA6) {
      odd = 0xFF;
    } else if (offset == kCommand) {
      odd = answer_write_ == answer_read_ ? last_answer_ : answer_[answer_read_ & 31];
    } else if (tpi) {
      even = odd = tpi_read(reg);
    }
    result = static_cast<std::uint16_t>(even << 8 | odd);
    // the read's end
    if (offset == kIstr) {
      istr_ &= 0xF0;
    }
    if (offset == kCommand && answer_write_ != answer_read_) {
      last_answer_ = answer_[answer_read_ & 31];
      answer_read_ = static_cast<std::uint8_t>((answer_read_ + 1) & 31);
      if (answer_write_ != answer_read_) {
        edges(0x08); // STEN: another answer byte is waiting
      }
    }
    if (tpi && reg == 7 && (tp_cr_ & 1) != 0 && (tp_ilatch_ & 0x20) != 0) {
      // reading the active interrupt register acknowledges the interrupt
      if (tp_air_ == 0x04) {
        stch_ack_ = true;
      }
      tp_ilatch_ &= static_cast<std::uint8_t>(~0x20);
      tp_ilatch2_ = 0;
      tp_air_ = 0;
    }
  } else {
    if (offset == kCntr && low) {
      cntr_ = lo;
      if ((lo & kPrest) != 0) {
        // the drive's port reset: the FIFOs emptied, the DMA's drain stopped, a status-change edge
        port_reset();
        edges(0x04);
      }
    }
    if (offset == kIstrClear) {
      istr_ = 0;
    }
    if (offset == kWtc) {
      wtc_ = high ? (wtc_ & 0x00FFFFFF) | std::uint32_t{hi} << 24 : wtc_;
      wtc_ = low ? (wtc_ & 0xFF00FFFF) | std::uint32_t{lo} << 16 : wtc_;
    } else if (offset == kWtcLow) {
      wtc_ = high ? (wtc_ & 0xFFFF00FF) | std::uint32_t{hi} << 8 : wtc_;
      wtc_ = low ? (wtc_ & 0xFFFFFF00) | lo : wtc_;
    } else if (offset == kAcr) {
      acr_ = high ? (acr_ & 0x00FFFFFF) | std::uint32_t{hi} << 24 : acr_;
      acr_ = low ? (acr_ & 0xFF00FFFF) | std::uint32_t{lo} << 16 : acr_;
    } else if (offset == kAcrLow) {
      acr_ = high ? (acr_ & 0xFFFF00FF) | std::uint32_t{hi} << 8 : acr_;
      acr_ = low ? (acr_ & 0xFFFFFF01) | (lo & 0xFE) : acr_;
    }
    if (offset == kDmaStart) {
      dma_ = dma_armed_ = true;
    }
    if (offset == kDmaStop) {
      dma_ = dma_armed_ = false;
    }
    if (offset == kCommand && low) {
      if (command_in_.size() < 32) {
        command_in_.push_back(lo);
      }
    }
    if (tpi) {
      tpi_write(reg, high ? hi : lo);
    }
  }
  if (offset == kFifoToggle) {
    istr_ |= kFeFlag;
  }
  run_dma();
  update_tpi();
  return result;
}

std::uint8_t Cdtv::tpi_read(int reg) const {
  switch (reg) {
  case 0:
    return 0; // port A: the subcode byte, which nothing sends
  case 1:
    return tp_b_;
  case 2:
    if ((tp_cr_ & 1) != 0) {
      return static_cast<std::uint8_t>((tp_ilatch_ & 0xE0) | (~(tp_ilatch_ | tp_ilatch2_) & 0x1F));
    }
    // port C: the answer FIFO empty (bits 3 and 4), bits 1 and 2 high, SBCP (bit 0) idle
    return static_cast<std::uint8_t>((answer_write_ == answer_read_ ? 0x18 : 0x00) | 0x06 | 0x01);
  case 3:
    return tp_ad_;
  case 4:
    return tp_bd_;
  case 5:
    return (tp_cr_ & 1) != 0 ? tp_imask_ : tp_cd_;
  case 6:
    return tp_cr_;
  default:
    return tp_air_;
  }
}

void Cdtv::tpi_write(int reg, std::uint8_t data) {
  switch (reg) {
  case 1:
    // port B: bit 5 shifted into the volume DAC on bit 6's rising edge, latched on bit 7's
    if ((data & 0x40) != 0 && (tp_b_ & 0x40) == 0) {
      dac_shift_ = static_cast<std::uint16_t>(((data >> 5) & 1) << 11 | dac_shift_ >> 1);
    }
    if ((data & 0x80) != 0 && (tp_b_ & 0x80) == 0) {
      volume_ = dac_shift_ & 0x3FF;
      volume_latched_ = true;
    }
    tp_b_ = data;
    break;
  case 2:
    if ((tp_cr_ & 1) != 0) {
      tp_ilatch_ &= static_cast<std::uint8_t>(0xE0 | (data & 0x1F));
    }
    break;
  case 3:
    tp_ad_ = data;
    break;
  case 4:
    tp_bd_ = data;
    break;
  case 5:
    if ((tp_cr_ & 1) != 0) {
      tp_imask_ = data & 0x1F;
    } else {
      tp_cd_ = data;
    }
    break;
  case 6:
    tp_cr_ = data;
    break;
  case 7:
    tp_air_ = data;
    break;
  default:
    break;
  }
}

// Pulses on the TPI's interrupt inputs: SBCP (bit 0), SCOR (1), STCH (2), STEN (3).
void Cdtv::edges(std::uint8_t mask) {
  tp_ilatch_ |= mask & 0x1F;
  update_tpi();
}

// In interrupt mode, the highest pending unmasked input becomes the active interrupt when none is.
void Cdtv::update_tpi() {
  const std::uint8_t active = tp_ilatch_ & tp_imask_ & 0x1F;
  if ((tp_cr_ & 1) == 0 || (tp_ilatch_ & 0x20) != 0 || active == 0) {
    return;
  }
  for (int bit = 4; bit >= 0; --bit) {
    const auto flag = static_cast<std::uint8_t>(1u << bit);
    if ((active & flag) != 0) {
      tp_air_ = flag;
      tp_ilatch_ = static_cast<std::uint8_t>((tp_ilatch_ & ~flag) | 0x20);
      tp_ilatch2_ = flag;
      return;
    }
  }
}

// The DMA drains the sector FIFO a word at a time into memory, at bus speed.
void Cdtv::run_dma() {
  while (dma_ && wtc_ != 0 && sectors_.size() - sectors_read_ >= 2) {
    bus_.write8(bus_.context, acr_ & 0xFFFFFF, sectors_[sectors_read_]);
    bus_.write8(bus_.context, (acr_ + 1) & 0xFFFFFF, sectors_[sectors_read_ + 1]);
    sectors_read_ += 2;
    acr_ += 2;
    --wtc_;
  }
  if (sectors_read_ > 0 && sectors_read_ == sectors_.size()) {
    sectors_.clear();
    sectors_read_ = 0;
  }
  if (dma_ && dma_armed_ && wtc_ == 0) {
    dma_ = dma_armed_ = false;
    if ((cntr_ & kInten) != 0 && (cntr_ & kTcen) != 0) {
      istr_ |= kEInt | kIntP;
    }
  }
}

bool Cdtv::irq() const {
  const bool dmac = (cntr_ & kInten) != 0 && (istr_ & (kEInt | kInts)) != 0;
  return dmac || (tp_ilatch_ & 0x20) != 0;
}

bool Cdtv::tick_line() {
  now_ns_ += line_ns_;
  scor_ns_ += line_ns_;
  if (scor_ns_ >= kScorNs) {
    scor_ns_ -= kScorNs;
    edges(0x02);
  }
  drive_tick();
  run_dma();
  return irq();
}

// ---- the drive (cdtv_cd.cpp) ----

void Cdtv::push_reply(std::span<const std::uint8_t> reply) {
  for (const std::uint8_t byte : reply) {
    answer_[answer_write_ & 31] = byte;
    answer_write_ = static_cast<std::uint8_t>((answer_write_ + 1) & 31);
    edges(0x08); // STEN
  }
}

void Cdtv::push_sector(std::span<const std::uint8_t> bytes) {
  for (const std::uint8_t byte : bytes) {
    if (sectors_.size() - sectors_read_ < kSectorFifo) {
      sectors_.push_back(byte);
    }
  }
  run_dma();
}

bool Cdtv::stch_acked() {
  const bool acked = stch_ack_;
  stch_ack_ = false;
  return acked;
}

std::int32_t Cdtv::leadout() const { return disc_ != nullptr ? disc_->leadout() : 0; }

const devices::optical::CdTrack* Cdtv::track_at(std::int32_t lba) const {
  if (disc_ == nullptr) {
    return nullptr;
  }
  for (const auto& track : disc_->tracks()) {
    if (lba >= track.start && lba < track.end) {
      return &track;
    }
  }
  return nullptr;
}

void Cdtv::stop_play() {
  play_next_ = play_end_ = -1;
  playing_ = paused_ = false;
}

// Audio from here to the disc's end, for the front panel.
void Cdtv::play_from(std::int32_t start) {
  const auto* track = track_at(start);
  if (track == nullptr || track->kind != TrackKind::Audio) {
    return;
  }
  play_next_ = last_lba_ = start;
  play_end_ = leadout();
  paused_ = false;
  playing_ = motor_ = true;
  audio_status_ = 0x11;
  cdda_next_ns_ = now_ns_;
}

void Cdtv::press_panel(PanelKey key, bool held) {
  if (disc_ == nullptr || disc_->tracks().empty()) {
    return;
  }
  const auto& tracks = disc_->tracks();
  const bool audio = play_next_ >= 0;
  if (key == PanelKey::Stop) {
    if (audio) {
      stop_play();
      motor_ = false;
      audio_status_ = 0x15;
    }
    return;
  }
  if (key == PanelKey::Play) {
    if (audio) {
      paused_ = !paused_;
      audio_status_ = paused_ ? 0x12 : 0x11;
      cdda_next_ns_ = now_ns_;
      return;
    }
    const auto first = std::ranges::find(tracks, TrackKind::Audio, &devices::optical::CdTrack::kind);
    if (first != tracks.end()) {
      play_from(static_cast<std::int32_t>(first->start));
    }
    return;
  }
  if (!audio) {
    return;
  }
  const bool forward = key == PanelKey::Forward;
  if (held) { // searching: how fast isn't known, so two seconds of music for each sixth of a second
    const std::int32_t to = play_next_ + (forward ? 150 : -150);
    if (to < leadout()) {
      play_from(std::max(to, static_cast<std::int32_t>(tracks.front().start)));
    }
    return;
  }
  std::size_t index = 0;
  while (index + 1 < tracks.size() && static_cast<std::int32_t>(tracks[index + 1].start) <= play_next_) {
    ++index;
  }
  if (forward ? index + 1 < tracks.size() : index > 0) {
    play_from(static_cast<std::int32_t>(tracks[forward ? index + 1 : index - 1].start));
  }
}

void Cdtv::sync_panel(emu::StateArchive& archive) { archive.sync("panel_on", panel_on_); }

void Cdtv::drive_tick() {
  if (swap_pending_ && now_ns_ >= swap_ready_ns_) {
    swap_pending_ = false;
    media_ = finished_ = true;
    stch_retries_ = kStchRetries;
    stch_next_ns_ = now_ns_;
  }
  if (stch_playstart_pending_) {
    stch_playstart_pending_ = false;
    stch();
  }
  if (stch_retries_ > 0 && now_ns_ >= stch_next_ns_) {
    stch();
    --stch_retries_;
    stch_next_ns_ = timer(stch_wait_ack_ ? kStchPlayendMs : kStchRetryMs);
  }
  cdda_pump();
  read_pump();
  if (seek_end_ns_ != 0 && now_ns_ >= seek_end_ns_) {
    seek_end_ns_ = 0;
    stch();
  }
  if (stch_wait_ack_ && stch_acked()) {
    stch_wait_ack_ = false;
    stch_retries_ = 0;
  }
  for (int guard = 0; guard < 32 && read_left_ == 0 && seek_end_ns_ == 0 && !command_in_.empty(); ++guard) {
    const std::uint8_t byte = command_in_.front();
    command_in_.erase(command_in_.begin());
    if (command_index_ == 0) {
      command_need_ = command_length(byte);
      if (command_need_ < 0) {
        command_need_ = 0;
        continue;
      }
    }
    if (command_index_ < static_cast<int>(command_.size())) {
      command_[static_cast<std::size_t>(command_index_++)] = byte;
    }
    if (command_index_ >= command_need_) {
      dispatch();
    }
  }
}

// CD audio at single speed: a sector each 1/75 s while playing.
void Cdtv::cdda_pump() {
  if (play_next_ < 0 || paused_ || now_ns_ < cdda_next_ns_) {
    return;
  }
  cdda_next_ns_ += kSector3Ns / 3;
  const auto lba = play_next_;
  const devices::optical::CdTrack* track = track_at(lba);
  std::array<std::uint8_t, kRawSectorBytes> sector{};
  if (track == nullptr || track->kind != TrackKind::Audio || !disc_->read_raw(lba, sector)) {
    last_lba_ = lba;
    stop_play();
    finished_ = true;
    audio_status_ = 0x14;
    stch();
    return;
  }
  const std::size_t at = audio_.size();
  audio_.resize(at + kRawSectorBytes / 2);
  for (std::size_t i = 0; i < kRawSectorBytes / 2; ++i) {
    audio_[at + i] = static_cast<std::int16_t>(sector[i * 2] | sector[i * 2 + 1] << 8);
  }
  last_lba_ = lba;
  if (++play_next_ >= play_end_) {
    stop_play();
    finished_ = true;
    audio_status_ = 0x13;
    stch();
    stch_wait_ack_ = true;
    stch_retries_ = kStchPlayendRetries;
    stch_next_ns_ = timer(kStchPlayendMs);
  }
}

void Cdtv::read_pump() {
  if (read_left_ == 0 || now_ns_ < read_next_ns_) {
    return;
  }
  std::array<std::uint8_t, kRawSectorBytes> raw{};
  if (disc_ == nullptr || !disc_->read_raw(static_cast<std::int32_t>(read_lba_ + read_count_), raw)) {
    read_left_ = 0;
    error_ = finished_ = true;
    return;
  }
  std::size_t from = 16;
  std::size_t length = sector_size_;
  if (sector_size_ == 2340) {
    from = 12;
  } else if (sector_size_ == 2352) {
    from = 0;
  }
  length = std::min(length, kRawSectorBytes - from);
  push_sector(std::span(raw).subspan(from, length));
  ++read_count_;
  if (--read_left_ == 0) {
    finished_ = true;
    return;
  }
  const std::int64_t due = read_start_ns_ + static_cast<std::int64_t>(read_count_ + 1) * kSector3Ns / 3;
  read_next_ns_ = std::max(due, timer(2));
}

int Cdtv::cmd_subq(std::uint8_t* out) {
  const bool msf = (command_[1] & 0x02) != 0;
  std::fill_n(out, 13, 0);
  out[0] = audio_status_;
  out[1] = 0x10;
  const std::int32_t pump = play_next_ >= 0 ? play_next_ : last_lba_;
  const auto disc_lba = static_cast<std::uint32_t>(std::max(pump, 0));
  int index = 0;
  std::uint32_t track_start = 0;
  if (disc_ != nullptr) {
    const auto& tracks = disc_->tracks();
    for (std::size_t i = 0; i < tracks.size(); ++i) {
      index = static_cast<int>(i);
      track_start = static_cast<std::uint32_t>(tracks[i].start);
      if (static_cast<std::int32_t>(disc_lba) >= tracks[i].start &&
          static_cast<std::int32_t>(disc_lba) < tracks[i].end) {
        break;
      }
    }
  }
  out[2] = static_cast<std::uint8_t>(index + 1);
  out[3] = 0x01;
  const std::uint32_t track_lba = disc_lba > track_start ? disc_lba - track_start : 0;
  const std::uint32_t disc_pos = msf ? lba_to_msf(disc_lba + 150) : disc_lba;
  const std::uint32_t track_pos = msf ? lba_to_msf(track_lba) : track_lba;
  out[5] = static_cast<std::uint8_t>(disc_pos >> 16);
  out[6] = static_cast<std::uint8_t>(disc_pos >> 8);
  out[7] = static_cast<std::uint8_t>(disc_pos);
  out[9] = static_cast<std::uint8_t>(track_pos >> 16);
  out[10] = static_cast<std::uint8_t>(track_pos >> 8);
  out[11] = static_cast<std::uint8_t>(track_pos);
  return 13;
}

int Cdtv::cmd_read_toc(std::uint8_t* out) {
  if (disc_ == nullptr || disc_->tracks().empty()) {
    error_ = true;
    return -1;
  }
  const auto& tracks = disc_->tracks();
  const std::uint8_t want = command_[2];
  const bool msf = (command_[1] & 0x02) != 0;
  const auto count = static_cast<int>(tracks.size());
  std::uint32_t lba = 0;
  std::uint8_t control = 0x04;
  // the lead-in and lead-out entries describe the disc: one with audio isn't data-only
  for (const auto& track : tracks) {
    if (track.kind == TrackKind::Audio) {
      control = 0x00;
      break;
    }
  }
  if (want == 0xA0) {
    lba = static_cast<std::uint32_t>(tracks.front().number);
  } else if (want == 0xA1) {
    lba = static_cast<std::uint32_t>(count);
  } else if (want == 0xA2) {
    lba = static_cast<std::uint32_t>(leadout());
  } else if (want >= 1 && want <= 99 && want <= count) {
    const auto& track = tracks[static_cast<std::size_t>(want - 1)];
    lba = static_cast<std::uint32_t>(track.start);
    control = track.kind == TrackKind::Audio ? 0x00 : 0x04;
  } else {
    return -1;
  }
  const std::uint32_t address = msf ? lba_to_msf(lba + 150) : lba;
  out[0] = 0;
  out[1] = static_cast<std::uint8_t>(0x10 | control);
  out[2] = want;
  out[3] = static_cast<std::uint8_t>(count);
  out[4] = 0;
  out[5] = static_cast<std::uint8_t>(address >> 16);
  out[6] = static_cast<std::uint8_t>(address >> 8);
  out[7] = static_cast<std::uint8_t>(address);
  finished_ = true;
  return 8;
}

int Cdtv::cmd_info(std::uint8_t* out) {
  if (disc_ == nullptr || disc_->tracks().empty()) {
    error_ = true;
    return -1;
  }
  const std::uint32_t lsn = static_cast<std::uint32_t>(leadout()) + 150;
  out[0] = 1;
  out[1] = static_cast<std::uint8_t>(disc_->tracks().size());
  out[2] = static_cast<std::uint8_t>(lsn / 75 / 60);
  out[3] = static_cast<std::uint8_t>(lsn / 75 % 60);
  out[4] = static_cast<std::uint8_t>(lsn % 75);
  finished_ = true;
  return 5;
}

int Cdtv::cmd_play(std::uint8_t* out) {
  if (disc_ == nullptr || disc_->tracks().empty()) {
    error_ = true;
    out[0] = 0;
    return -1;
  }
  const auto& tracks = disc_->tracks();
  const std::uint8_t op = command_[0];
  std::uint32_t start = 0, end = 0;
  const auto stop = [&] {
    stop_play();
    motor_ = false;
    error_ = true;
    audio_status_ = 0x15;
    out[0] = 0;
    return 1;
  };
  const auto lead_out = static_cast<std::uint32_t>(leadout());
  if (op == 0x0B) {
    const int first = command_[1], last = command_[3];
    if (first == 0 && last == 0) {
      return stop();
    }
    bool found = false;
    std::uint32_t s = 0, e = lead_out;
    for (std::size_t i = 0; i < tracks.size(); ++i) {
      const int number = static_cast<int>(i) + 1;
      if (number == first) {
        s = static_cast<std::uint32_t>(tracks[i].start);
        found = true;
      }
      if (number == last) {
        e = static_cast<std::uint32_t>(tracks[i].start);
      }
    }
    if (!found) {
      error_ = true;
      out[0] = 0;
      return 1;
    }
    start = s;
    end = e;
  } else {
    const std::uint32_t a = std::uint32_t{command_[1]} << 16 | std::uint32_t{command_[2]} << 8 | command_[3];
    const std::uint32_t b = std::uint32_t{command_[4]} << 16 | std::uint32_t{command_[5]} << 8 | command_[6];
    if (op == 0x09) {
      start = a;
      end = a + b;
    } else {
      start = msf_to_lba(a);
      end = b < 0x00FFFFFF ? msf_to_lba(b) : 0xFFFFFFFFu;
    }
    end = std::min(end, lead_out);
  }
  if (start == 0 && end == 0) {
    return stop();
  }
  const devices::optical::CdTrack* track = track_at(static_cast<std::int32_t>(start));
  const bool audio = track != nullptr && track->kind == TrackKind::Audio;
  if (audio && end > start) {
    play_next_ = static_cast<std::int32_t>(start);
    play_end_ = static_cast<std::int32_t>(end);
    last_lba_ = play_next_;
    paused_ = false;
    audio_status_ = 0x11;
    cdda_next_ns_ = now_ns_;
  } else {
    play_next_ = play_end_ = -1;
    audio_status_ = 0x14;
  }
  playing_ = motor_ = true;
  stch_playstart_pending_ = true;
  out[0] = 0x42;
  return 1;
}

void Cdtv::dispatch() {
  const std::uint8_t op = command_[0];
  std::array<std::uint8_t, 16> reply{};
  int length = 0;
  if (op != 0x81 && stch_retries_ > 0) {
    stch_retries_ = 0;
    stch_wait_ack_ = false;
  }
  switch (op) {
  case 0x00:
  case 0x80:
    reply[0] = 0xAA;
    reply[1] = 0x55;
    length = 2;
    break;
  case 0x01: // seek
    finished_ = true;
    seek_end_ns_ = timer(500);
    break;
  case 0x02: { // read
    const std::uint32_t lba = std::uint32_t{command_[1]} << 16 | std::uint32_t{command_[2]} << 8 | command_[3];
    const auto sectors = static_cast<std::uint16_t>(command_[4] << 8 | command_[5]);
    if (disc_ == nullptr) {
      error_ = finished_ = true;
      break;
    }
    if (playing_) {
      stop_play();
      finished_ = true;
    }
    motor_ = true;
    audio_status_ = 0x00;
    read_lba_ = lba;
    read_count_ = 0;
    read_left_ = sectors;
    read_start_ns_ = now_ns_;
    read_next_ns_ = read_start_ns_ + kSector3Ns / 3;
    if (sectors == 0) {
      finished_ = true;
    }
    break;
  }
  case 0x04:
    motor_ = finished_ = true;
    break;
  case 0x05:
    stop_play();
    motor_ = false;
    finished_ = true;
    audio_status_ = 0x15;
    break;
  case 0x09:
  case 0x0A:
  case 0x0B:
    length = std::max(cmd_play(reply.data()), 0);
    break;
  case 0x81: { // status
    std::uint8_t flag = 0;
    flag |= ready_ ? 0 : 0x01;
    flag |= playing_ ? 0x04 : 0;
    flag |= finished_ ? 0x08 : 0;
    flag |= error_ ? 0x10 : 0;
    flag |= motor_ ? 0x20 : 0;
    flag |= media_ ? 0x40 : 0;
    reply[0] = flag;
    length = 1;
    finished_ = false;
    break;
  }
  case 0x82: // the error's details
    if (error_) {
      reply[2] |= 0x10;
    }
    error_ = ready_ = false;
    length = 6;
    finished_ = true;
    break;
  case 0x83: { // the drive's identity
    static constexpr char kModel[] = "MATSHITA0.96";
    std::memcpy(reply.data(), kModel, sizeof(kModel) - 1);
    length = static_cast<int>(sizeof(kModel) - 1);
    finished_ = true;
    break;
  }
  case 0x84: { // the sector size
    const auto size = static_cast<std::uint16_t>(command_[2] << 8 | command_[3]);
    if (size == 512 || size == 1024 || size == 2048 || size == 2052 || size == 2336 || size == 2340) {
      sector_size_ = size;
      finished_ = true;
    } else {
      error_ = true;
    }
    break;
  }
  case 0x85:
    reply[0] = static_cast<std::uint8_t>(sector_size_ >> 8);
    reply[1] = static_cast<std::uint8_t>(sector_size_);
    length = 2;
    break;
  case 0x86: { // the disc's size
    if (disc_ == nullptr) {
      error_ = true;
      break;
    }
    const auto size = static_cast<std::uint32_t>(leadout() - 1);
    reply[0] = static_cast<std::uint8_t>(size >> 16);
    reply[1] = static_cast<std::uint8_t>(size >> 8);
    reply[2] = static_cast<std::uint8_t>(size);
    reply[3] = static_cast<std::uint8_t>(sector_size_ >> 8);
    reply[4] = static_cast<std::uint8_t>(sector_size_);
    length = 5;
    break;
  }
  case 0x87:
    length = cmd_subq(reply.data());
    break;
  case 0x88:
    length = 14;
    break;
  case 0x89:
    length = std::max(cmd_info(reply.data()), 0);
    break;
  case 0x8A:
    length = std::max(cmd_read_toc(reply.data()), 0);
    break;
  case 0x8B: // pause or resume
    paused_ = command_[1] == 0x00;
    if (play_next_ >= 0) {
      audio_status_ = paused_ ? 0x12 : 0x11;
      cdda_next_ns_ = now_ns_;
    }
    finished_ = true;
    break;
  case 0xA2:
    length = 4;
    break;
  case 0xA3:                         // the front panel's keys: to the drive, or to the computer
    panel_on_ = command_[1] == 0x20; // as MAME's cr511b.cpp
    finished_ = true;
    break;
  default:
    error_ = true;
    break;
  }
  if (length > 0) {
    push_reply(std::span(reply.data(), static_cast<std::size_t>(length)));
  }
  command_index_ = command_need_ = 0;
}

// ---- audio ----

void Cdtv::mix_audio(std::span<std::int16_t> out) {
  // 44.1 kHz into 48 kHz, linearly interpolated, at the volume the program shifted into the DAC (full until it has)
  constexpr std::uint64_t kStep = (std::uint64_t{44100} << 32) / 48000;
  const std::int64_t gain = volume_latched_ ? volume_ : 1023;
  const std::size_t source_frames = audio_.size() / 2;
  for (std::size_t frame = 0; frame + 1 < out.size(); frame += 2) {
    const auto at = static_cast<std::size_t>(audio_phase_ >> 32);
    if (at + 1 >= source_frames) {
      break;
    }
    const auto fraction = static_cast<std::int64_t>((audio_phase_ >> 16) & 0xFFFF);
    for (std::size_t channel = 0; channel < 2; ++channel) {
      const std::int64_t a = audio_[at * 2 + channel];
      const std::int64_t b = audio_[(at + 1) * 2 + channel];
      const std::int64_t sample = (a + (((b - a) * fraction) >> 16)) * gain / 1023;
      const std::int64_t mixed = out[frame + channel] + sample / 2; // CD audio at half scale beside Paula
      out[frame + channel] = static_cast<std::int16_t>(std::clamp<std::int64_t>(mixed, -32768, 32767));
    }
    audio_phase_ += kStep;
  }
  const auto used = static_cast<std::size_t>(audio_phase_ >> 32);
  const std::size_t drop = std::min(used, source_frames > 0 ? source_frames - 1 : 0);
  audio_.erase(audio_.begin(), audio_.begin() + static_cast<std::ptrdiff_t>(drop * 2));
  audio_phase_ -= std::uint64_t{drop} << 32;
}

void Cdtv::set_nvram(std::span<const std::uint8_t> data) {
  nvram_.fill(0);
  if (data.size() == nvram_mask_ + 1) {
    std::copy(data.begin(), data.end(), nvram_.begin());
  }
}

void Cdtv::sync_state(emu::StateArchive& archive) {
  archive.sync("istr", istr_);
  archive.sync("cntr", cntr_);
  archive.sync("wtc", wtc_);
  archive.sync("acr", acr_);
  archive.sync("dma", dma_);
  archive.sync("dma_armed", dma_armed_);
  archive.sync("tp_b", tp_b_);
  archive.sync("tp_ad", tp_ad_);
  archive.sync("tp_bd", tp_bd_);
  archive.sync("tp_cd", tp_cd_);
  archive.sync("tp_cr", tp_cr_);
  archive.sync("tp_imask", tp_imask_);
  archive.sync("tp_air", tp_air_);
  archive.sync("tp_ilatch", tp_ilatch_);
  archive.sync("tp_ilatch2", tp_ilatch2_);
  archive.sync("dac_shift", dac_shift_);
  archive.sync("volume", volume_);
  archive.sync("volume_latched", volume_latched_);
  archive.sync("stch_ack", stch_ack_);
  archive.sync("scor_ns", scor_ns_);
  archive.sync_vector("command_in", command_in_);
  archive.sync_array("answer", std::span(answer_));
  archive.sync("answer_write", answer_write_);
  archive.sync("answer_read", answer_read_);
  archive.sync("last_answer", last_answer_);
  archive.sync_vector("sectors", sectors_);
  std::uint64_t sectors_read = sectors_read_;
  archive.sync("sectors_read", sectors_read);
  sectors_read_ = static_cast<std::size_t>(sectors_read);
  archive.sync("now_ns", now_ns_);
  archive.sync_array("command", std::span(command_));
  archive.sync("command_index", command_index_);
  archive.sync("command_need", command_need_);
  archive.sync("motor", motor_);
  archive.sync("ready", ready_);
  archive.sync("media", media_);
  archive.sync("playing", playing_);
  archive.sync("finished", finished_);
  archive.sync("error", error_);
  archive.sync("paused", paused_);
  archive.sync("sector_size", sector_size_);
  archive.sync("audio_status", audio_status_);
  archive.sync("play_next", play_next_);
  archive.sync("play_end", play_end_);
  archive.sync("last_lba", last_lba_);
  archive.sync("cdda_next_ns", cdda_next_ns_);
  archive.sync("read_lba", read_lba_);
  archive.sync("read_count", read_count_);
  archive.sync("read_left", read_left_);
  archive.sync("read_start_ns", read_start_ns_);
  archive.sync("read_next_ns", read_next_ns_);
  archive.sync("seek_end_ns", seek_end_ns_);
  archive.sync("stch_retries", stch_retries_);
  archive.sync("stch_next_ns", stch_next_ns_);
  archive.sync("swap_pending", swap_pending_);
  archive.sync("swap_ready_ns", swap_ready_ns_);
  archive.sync("stch_wait_ack", stch_wait_ack_);
  archive.sync("stch_playstart_pending", stch_playstart_pending_);
  std::vector<std::uint8_t> audio(audio_.size() * 2);
  if (!archive.is_reading() && !audio.empty()) {
    std::memcpy(audio.data(), audio_.data(), audio.size());
  }
  archive.sync_vector("audio", audio);
  if (archive.is_reading()) {
    audio_.resize(audio.size() / 2);
    if (!audio.empty()) {
      std::memcpy(audio_.data(), audio.data(), audio.size());
    }
  }
  archive.sync("audio_phase", audio_phase_);
  archive.sync_array("nvram", std::span(nvram_));
}

} // namespace vitrine::cores::amiga
