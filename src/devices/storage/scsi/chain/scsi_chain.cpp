// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/scsi/chain/scsi_chain.h"

#include <climits>

namespace vitrine::devices {

ScsiChain::ScsiChain(std::int64_t access, std::int64_t byte, std::int64_t clock_hz)
    : disks_{ScsiDisk(0, access, byte), ScsiDisk(1, access, byte), ScsiDisk(2, access, byte),
             ScsiDisk(3, access, byte), ScsiDisk(4, access, byte), ScsiDisk(5, access, byte),
             ScsiDisk(6, access, byte), ScsiDisk(7, access, byte)},
      cdrom_(0, clock_hz, byte) {}

void ScsiChain::set_cdrom(std::optional<int> id) {
  cdrom_fitted_ = id.has_value();
  cdrom_.set_id(id.value_or(0));
}

void ScsiChain::reset() {
  for (ScsiDisk& target : disks_) {
    target.reset();
  }
  cdrom_.reset();
  active_ = kNobody;
}

bool ScsiChain::select(int id, bool attention, std::int64_t clock) {
  const auto line = static_cast<std::uint8_t>(1 << id);
  if (disks_[static_cast<std::size_t>(id)].select(line, attention, clock, media_[static_cast<std::size_t>(id)])) {
    active_ = id;
    return true;
  }
  if (cdrom_fitted_ && cdrom_.select(line, attention, clock)) {
    active_ = kCdrom;
    return true;
  }
  return false;
}

bool ScsiChain::busy() const {
  if (active_ == kNobody) {
    return false;
  }
  return active_ == kCdrom ? cdrom_.busy() : disk().busy();
}

ScsiChain::Phase ScsiChain::phase() const {
  if (active_ == kNobody) {
    return ScsiDisk::kDataOut;
  }
  return active_ == kCdrom ? cdrom_.phase() : disk().phase();
}

bool ScsiChain::request() const {
  if (active_ == kNobody) {
    return false;
  }
  return active_ == kCdrom ? cdrom_.request() : disk().request();
}

std::uint8_t ScsiChain::data() const {
  if (active_ == kNobody) {
    return 0;
  }
  return active_ == kCdrom ? cdrom_.data() : disk().data();
}

void ScsiChain::set_attention(bool on) {
  if (active_ == kCdrom) {
    cdrom_.set_attention(on);
  } else if (active_ != kNobody) {
    disk().set_attention(on);
  }
}

void ScsiChain::acknowledge(std::uint8_t value) {
  if (active_ == kCdrom) {
    cdrom_.acknowledge(value);
  } else if (active_ != kNobody) {
    disk().acknowledge(value);
  }
}

void ScsiChain::release_acknowledge(std::int64_t clock) {
  if (active_ == kCdrom) {
    cdrom_.release_acknowledge(clock);
  } else if (active_ != kNobody) {
    disk().release_acknowledge(clock, media_[static_cast<std::size_t>(active_)]);
  }
}

std::int64_t ScsiChain::next_event() const {
  if (active_ == kNobody) {
    return INT64_MAX;
  }
  return active_ == kCdrom ? cdrom_.next_event() : disk().next_event();
}

void ScsiChain::run_to(std::int64_t clock) {
  if (active_ == kCdrom) {
    cdrom_.run_to(clock);
  } else if (active_ != kNobody) {
    disk().run_to(clock);
  }
}

void ScsiChain::sync_state(emu::StateArchive& archive) {
  archive.section("scsi_chain", 1, [&] {
    archive.sync("active", active_);
    for (ScsiDisk& target : disks_) {
      target.sync_state(archive);
    }
    cdrom_.sync_state(archive);
    if (active_ < kNobody || active_ > kCdrom) {
      active_ = kNobody; // a damaged state
    }
  });
}

} // namespace vitrine::devices
