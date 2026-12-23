// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/cpu/arm/arm32.h"

#include <algorithm>
#include <span>
#include <utility>

namespace vitrine::devices {

void Arm32Cache::flush() { tags_.fill(0); }

bool Arm32Cache::search(std::uint32_t address) {
  const std::uint32_t tag = tag_of(address);
  const unsigned first = (address >> 4) % sets_ * ways_;
  for (unsigned way = 0; way < ways_; ++way) {
    if (tags_[first + way] == tag) {
      hints_[hint_of(address)] = static_cast<std::uint16_t>(first + way);
      return true;
    }
  }
  return false;
}

std::uint32_t Arm32Cache::install(std::uint32_t address) {
  // The data sheets say only that the choice is random.
  random_ = (random_ >> 1) ^ ((random_ & 1) != 0 ? 0xA3000000u : 0u);
  const unsigned slot = (address >> 4) % sets_ * ways_ + (random_ & (ways_ - 1));
  hints_[hint_of(address)] = static_cast<std::uint16_t>(slot);
  return std::exchange(tags_[slot], tag_of(address));
}

void Arm32Cache::sync_state(emu::StateArchive& archive) {
  archive.section("Cache", 1, [&] {
    archive.sync_array("Tags", std::span(tags_));
    archive.sync("Random", random_);
  });
}

unsigned Arm32State::bank_of(std::uint32_t psr) {
  switch (psr & 0x0F) {
  case 0x1:
    return 1;
  case 0x2:
    return 2;
  case 0x3:
    return 3;
  case 0x7:
    return 4;
  case 0xB:
    return 5;
  default:
    return 0;
  }
}

void Arm32State::change_mode(std::uint32_t mode) {
  const unsigned from = bank_of(cpsr_);
  const unsigned to = bank_of(mode);
  if (from == to) {
    return;
  }
  banked_[from] = {r_[13], r_[14]};
  r_[13] = banked_[to][0];
  r_[14] = banked_[to][1];
  if (from == 1 || to == 1) {
    for (unsigned i = 0; i < fiq_high_.size(); ++i) {
      std::swap(r_[8 + i], fiq_high_[i]);
    }
  }
}

std::uint32_t& Arm32State::user_reg(unsigned index) {
  const unsigned bank = bank_of(cpsr_);
  if (bank != 0 && (index == 13 || index == 14)) {
    return banked_[0][index - 13];
  }
  if (bank == 1 && index >= 8 && index <= 12) {
    return fiq_high_[index - 8];
  }
  return r_[index];
}

std::uint8_t Arm32State::rights(const Translation& entry, std::uint32_t address, std::uint8_t& fault) const {
  const std::uint8_t page = entry.page != 0 ? kPageFault : std::uint8_t{0};
  switch (domains_ >> (entry.domain * 2) & 3) {
  case 1: // a client: the permissions count
    break;
  case 3: // a manager: they don't
    return kAllRights;
  default:
    fault = kDomainFault | page;
    return 0;
  }
  fault = kPermissionFault | page;
  const unsigned quarter = entry.page != 0 ? (address & ~entry.mask) / ((~entry.mask + 1) / 4) : 0;
  switch (entry.permissions >> (quarter * 2) & 3) {
  case 1:
    return kPrivilegedRead | kPrivilegedWrite;
  case 2:
    return kPrivilegedRead | kPrivilegedWrite | kUserRead;
  case 3:
    return kAllRights;
  default:
    switch (control_ & (kSystemBit | kRomBit)) {
    case kSystemBit:
      return kPrivilegedRead;
    case kRomBit:
      return kPrivilegedRead | kUserRead;
    default:
      return 0;
    }
  }
}

Arm32State::Translation* Arm32State::find_translation(std::uint32_t address) {
  for (unsigned i = 0; i < model_.tlb_entries; ++i) {
    Translation& entry = tlb_[i];
    if (entry.mask != 0 && (address & entry.mask) == entry.virtual_base) {
      return &entry;
    }
  }
  return nullptr;
}

void Arm32State::sync_registers(emu::StateArchive& archive) {
  archive.sync_array("Registers", std::span(r_));
  archive.sync("Next", next_);
  archive.sync("CPSR", cpsr_);
  archive.sync_array("SPSR", std::span(spsr_));
  for (auto& bank : banked_) {
    archive.sync_array("Bank", std::span(bank));
  }
  archive.sync_array("FiqHigh", std::span(fiq_high_));
  archive.sync("Time", time_);
  archive.sync("Control", control_);
  archive.sync("TableBase", table_base_);
  archive.sync("Domains", domains_);
  archive.sync("FaultStatus", fault_status_);
  archive.sync("FaultAddress", fault_address_);
  for (Translation& entry : tlb_) {
    archive.sync("Mask", entry.mask);
    archive.sync("Virtual", entry.virtual_base);
    archive.sync("Physical", entry.physical_base);
    archive.sync("Permissions", entry.permissions);
    archive.sync("Domain", entry.domain);
    archive.sync("Cached", entry.cached);
    archive.sync("Page", entry.page);
  }
  archive.sync("TlbNext", tlb_next_);
  cache_.sync_state(archive);
  for (PendingWrite& write : pending_) {
    archive.sync("Done", write.done);
    archive.sync("Words", write.words);
  }
  archive.sync("PendingNext", pending_next_);
  archive.sync("BusFree", bus_free_);
  archive.sync("BusTime", bus_time_);
  archive.sync_array("Pipeline", std::span(pipeline_));
  archive.sync("PipelineCount", pipeline_count_);
  archive.sync("Sequential", sequential_);
  if (archive.is_reading()) {
    tlb_next_ %= model_.tlb_entries;
    pending_next_ %= kWriteSlots;
    pipeline_count_ = std::min<unsigned>(pipeline_count_, 2);
  }
}

} // namespace vitrine::devices
