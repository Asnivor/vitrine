// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/atarist/acsi.h"

namespace vitrine::cores::atarist {
namespace {
using Phase = devices::ScsiDisk::Phase;
constexpr std::uint8_t kIcdPrefix = 0x1f;
} // namespace

void Acsi::reset() {
  for (auto& disk : disks_) {
    disk.reset();
  }
  selected_ = -1;
  irq_ = false;
  waiting_ = false;
  fifo_length_ = 0;
}

void Acsi::write(bool first, std::uint8_t value) {
  irq_ = false;
  if (first) {
    if (selected_ >= 0) {
      disk().reset(); // a new command ends one that never finished
    }
    waiting_ = false;
    const int id = value >> 5;
    selected_ = -1;
    if (id >= static_cast<int>(kDisks) || media[static_cast<std::size_t>(id)] == nullptr) {
      return; // nobody answers
    }
    selected_ = id;
    disk().select(static_cast<std::uint8_t>(1 << id), false, clock_, media[static_cast<std::size_t>(id)]);
    value &= 0x1f;
    if (value == kIcdPrefix) {
      irq_ = true;
      return;
    }
  }
  if (selected_ >= 0) {
    byte_ = value;
    waiting_ = true;
  }
}

std::uint8_t Acsi::read_status() {
  irq_ = false;
  return status_;
}

void Acsi::hand_over(std::uint8_t value) {
  disk().acknowledge(value);
  disk().release_acknowledge(clock_, media[static_cast<std::size_t>(selected_)]);
}

void Acsi::advance(int cycles, bool dma, bool writing, std::uint32_t& address, unsigned& remaining,
                   std::span<std::uint8_t> ram) {
  clock_ += cycles;
  if (selected_ < 0) {
    return;
  }
  disk().run_to(clock_);
  if (!disk().request()) {
    return;
  }
  switch (disk().phase()) {
  case Phase::kCommand:
    if (waiting_) {
      waiting_ = false;
      hand_over(byte_);
      // The byte is taken; the last one is answered when the command has ended.
      irq_ = disk().phase() == Phase::kCommand;
    }
    break;
  case Phase::kDataIn:
    if (dma && !writing && remaining > 0) {
      fifo_[fifo_length_++] = disk().data();
      hand_over(0);
      if (fifo_length_ == kBurst) {
        fifo_length_ = 0;
        for (const auto byte : fifo_) {
          if (address < ram.size()) {
            ram[address] = byte;
          }
          address = (address + 1) & 0xffffff;
        }
        remaining -= kBurst;
      }
    }
    break;
  case Phase::kDataOut:
    if (dma && writing && remaining > 0) {
      hand_over(address < ram.size() ? ram[address] : 0xff);
      address = (address + 1) & 0xffffff;
      --remaining;
    }
    break;
  case Phase::kStatus:
    status_ = disk().data();
    hand_over(0);
    break;
  case Phase::kMessageIn:
    hand_over(0);
    selected_ = -1;
    irq_ = true;
    break;
  case Phase::kMessageOut:
    break; // the port has no attention line
  }
}

void Acsi::sync_state(emu::StateArchive& archive) {
  archive.section("acsi", 1, [&] {
    archive.sync("clock", clock_);
    archive.sync("selected", selected_);
    archive.sync("irq", irq_);
    archive.sync("waiting", waiting_);
    archive.sync("byte", byte_);
    archive.sync("status", status_);
    archive.sync_array("fifo", std::span(fifo_));
    archive.sync("fifo_length", fifo_length_);
    for (auto& disk : disks_) {
      disk.sync_state(archive);
    }
  });
}

} // namespace vitrine::cores::atarist
