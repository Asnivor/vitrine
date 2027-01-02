// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/n64/machine.h"

#include <algorithm>

namespace vitrine::cores::n64 {
namespace {
std::uint32_t big_word(const std::uint8_t* bytes) {
  return (static_cast<std::uint32_t>(bytes[0]) << 24) | (static_cast<std::uint32_t>(bytes[1]) << 16) |
         (static_cast<std::uint32_t>(bytes[2]) << 8) | bytes[3];
}
} // namespace

unsigned Machine::sram_offset(std::uint32_t address) const {
  // Larger boards select a 32 KiB bank every 256 KiB on the PI bus.
  const auto bank = sram_size_ > 0x8000 ? (address - kSave) >> 18 : 0;
  return bank * 0x8000 + (address & 0x7fff);
}

void Machine::begin_flash_read(unsigned start) {
  // An invalid status or ID address leaves the output floating until
  // the next command. MX29L1100 mirrors the ID into the upper half.
  if (start >= 0x10000 && (flash_mode_ == 0xd2 || (flash_mode_ == 0xe1 && !word_flash_))) {
    flash_first_mode_ = flash_mode_ = 0;
  }
}

std::uint8_t Machine::flash_byte(unsigned start, unsigned index) const {
  // Only the address phase is word indexed. Data advances one byte at
  // a time, wrapping after 256 pages within the same pair of sectors.
  const auto mode = index < 2 && start < 0x10000 ? flash_first_mode_ : flash_mode_;
  if (mode == 0xe1 && (word_flash_ || start < 0x10000)) {
    const auto id = word_flash_ ? 0x1111800100c2001eull : 0x11118001003200f1ull;
    return static_cast<std::uint8_t>(id >> (56 - 8 * (index & 7)));
  }
  if (mode == 0xd2 && start < 0x10000) {
    return (index & 1) ? flash_status_ : 0;
  }
  if (mode == 0xb4) {
    return flash_buffer_[(start + index) & 127];
  }
  if (mode == 0 || (start >= 0x10000 && (word_flash_ || mode == 0xd2 || mode == 0xe1))) {
    return static_cast<std::uint8_t>(start >> ((index & 1) ? 0 : 8));
  }
  const auto address = word_flash_ ? start * 2 : start;
  return save_data_[(address & 0x18000) | ((address + index) & 0x7fff)];
}

std::uint32_t Machine::flash_word(unsigned start, unsigned index) const {
  std::uint32_t data = 0;
  for (unsigned i = 0; i < 4; ++i) {
    data = (data << 8) | flash_byte(start, index + i);
  }
  return data;
}

std::uint32_t Machine::word(std::uint32_t address) const {
  if (address < kRamConfig) {
    const auto* page = pages_[address / kChipSize];
    if (page == nullptr) {
      return 0;
    }
    const auto* bytes = page + address % kChipSize;
    renderer_.before_read(static_cast<std::uint32_t>(bytes - ram_.data()));
    return big_word(bytes);
  }
  if (address < kSpMemory) {
    return ram_register(address);
  }
  if (address < kSp) {
    return rsp_.word(address);
  }
  if (address >= kDisk && address < kSave) {
    return (address & 0xffff) * 0x10001; // No disk drive or IPL on the PI bus.
  }
  if (address >= kSave && address < kCart) {
    if (has_flash_ && address - kSave < save_data_.size()) {
      return flash_word(address - kSave, 0);
    }
    const auto offset = sram_offset(address);
    return offset < sram_size_ ? big_word(&save_data_[offset]) : (address & 0xffff) * 0x10001;
  }
  if (address >= kCart && address < kPif) {
    if (viewer_enabled_ && address >= kViewer && address - kViewer < viewer_.size()) {
      return big_word(&viewer_[address - kViewer]);
    }
    if (address - kCart < rom_.size()) {
      return big_word(rom_.data() + (address - kCart));
    }
    return (address & 0xffff) * 0x10001; // floating cartridge halfword
  }
  if (address >= kPif && address < kPif + pif_.size()) {
    return locked_ && address < kPifRam ? 0 : big_word(&pif_[address - kPif]);
  }
  const auto index = (address >> 2) & 15;
  switch (address & 0xffff0000) {
  case kSp:
    return sp_[index & 7];
  case kSpPc:
    return (index & 1) == 0 ? rsp_.state().pc : 0;
  case kDp:
    return dp_.read(index);
  case kMi:
    return mi_[index & 3];
  case kVi:
    return vi_[index];
  case kAi:
    return read_ai(index & 7);
  case kPi:
    return pi_[index];
  case kRi:
    return ri_[index & 7];
  case kSi:
    return si_[index & 7];
  default:
    return 0;
  }
}

bool Machine::peek_line(std::uint32_t address, std::span<std::uint32_t> words) const {
  if (address < kRamConfig) {
    const auto* page = pages_[address / kChipSize];
    if (!page) {
      std::fill(words.begin(), words.end(), 0);
      return false;
    }
    const auto* bytes = page + address % kChipSize;
    renderer_.before_read(static_cast<std::uint32_t>(bytes - ram_.data()));
    for (auto& data : words) {
      data = big_word(bytes);
      bytes += 4;
    }
  } else if (has_flash_ && address - kSave < save_data_.size()) {
    unsigned index = 0;
    for (auto& data : words) {
      data = flash_word(address - kSave, index);
      index += 4;
    }
  } else {
    for (auto& data : words) {
      data = word(address);
      address += 4;
    }
  }
  return true;
}

bool Machine::read_line(std::uint32_t address, std::span<std::uint32_t> words) {
  if (has_flash_ && address - kSave < save_data_.size()) {
    begin_flash_read(address - kSave);
    const bool valid = peek_line(address, words);
    flash_first_mode_ = flash_mode_;
    return valid;
  }
  return peek_line(address, words);
}

std::uint32_t Machine::pi_word_clocks(std::uint32_t address) const {
  // One address phase followed by two halfword pulses, timed
  // in RCP clocks. Convert to processor clocks, rounding up.
  const auto domain = address < kIpl || (address >= kSave && address < kCart) ? 9 : 5;
  const auto cycles = pi_[domain] + 15 + 2 * (pi_[domain + 1] + pi_[domain + 3] + 2);
  return (cycles * 3 + 1) / 2;
}

void Machine::finish_pi_write() {
  pi_[4] &= ~2u; // IO_BUSY
  store(pi_address_, pi_latch_);
}

// The SP's transfer: whole doublewords, within a bank of its memory.
void Machine::copy_sp(unsigned count) {
  for (unsigned i = 0; i < count * 8; i += 4) {
    const auto local = kSpMemory + ((sp_[0] & 0x1000) | ((sp_[0] + i) & 0xfff));
    const auto dram = (sp_[1] + i) & 0xffffff;
    if (sp_to_ram_) {
      store(dram, word(local));
    } else {
      const auto value = word(dram);
      for (unsigned lane = 0; lane < 4; ++lane) {
        rsp_.write_byte(local + lane, static_cast<std::uint8_t>(value >> (24 - 8 * lane)));
      }
    }
  }
}

std::uint64_t Machine::read(std::uint32_t address, int size) {
  if (address >= kSpMemory && address < kDisk) {
    catch_up();
  }
  now_ = cpu_.clocks();
  // Approximate uncached latency in processor clocks. Cache fills already
  // charge the VR4300 line cost and must not pay per word here.
  const bool cartridge = address >= kDisk && address < kPif;
  std::uint32_t high;
  if (cartridge && (pi_[4] & 2) != 0) {
    // PI returns the pending data even at another ROM address. The
    // processor waits for the bus, so a second read sees the ROM again.
    high = pi_latch_;
    if (deadlines_[PiWrite] > cpu_.clocks()) {
      cpu_.stall(static_cast<std::uint32_t>(deadlines_[PiWrite] - cpu_.clocks()));
    }
    deadlines_[PiWrite] = UINT64_MAX;
    finish_pi_write();
  } else {
    cpu_.stall(address >= kPif ? 600 : cartridge ? pi_word_clocks(address) : address < kRamConfig ? 32 : 12);
    const bool flash = cartridge && has_flash_ && address - kSave < save_data_.size();
    if (cartridge && address < kSave) {
      high = (address & 0xfffe) * 0x10001;
    } else if (flash) {
      begin_flash_read(address - kSave);
      high = flash_word((address & ~1u) - kSave, 0);
      flash_first_mode_ = flash_mode_;
    } else {
      high = word(address & ~3u);
    }
    if (cartridge && (pi_[4] & 1) == 0) {
      pi_[1] = (address & ~1u) + 4; // two halfwords, also visible through PI_CART_ADDR
    }
    if (cartridge && address >= kSave && !flash && (address & 2) != 0) {
      // PI starts on a halfword boundary but SysAD still selects the
      // low lanes of a full word (N64brew Memory map, PI external bus).
      high = (high << 16) | (word((address & ~3u) + 4) >> 16);
    }
  }
  if (address == kSp + 0x1c) {
    sp_[7] = 1; // SP semaphore is test-and-set, except on debugger peeks.
  }
  if (size == 8) {
    return (static_cast<std::uint64_t>(high) << 32) | word(address + 4);
  }
  if (size == 4) {
    return high;
  }
  const auto shift = (4 - size - static_cast<int>(address & 3)) * 8;
  return (high >> shift) & (size == 1 ? 0xffu : 0xffffu);
}

void Machine::store_byte(std::uint32_t address, std::uint8_t value) {
  if (address < kRamConfig) {
    auto* page = pages_[address / kChipSize];
    if (page) {
      const auto offset = address % kChipSize;
      renderer_.before_write(static_cast<std::uint32_t>(page - ram_.data() + offset));
      page[offset] = value;
      // CPU colour halfwords carry full coverage in the two hidden bits
      // when bit zero is set. Four pairs share one byte of backing store.
      if ((address & 1) != 0) {
        auto& bits = hidden_[static_cast<std::size_t>(page - ram_.data() + offset) >> 3];
        const auto mask = 3u << (address & 6);
        bits = static_cast<std::uint8_t>((bits & ~mask) | ((value & 1) != 0 ? mask : 0));
      }
    }
  } else if (address >= kSpMemory && address < kSp) {
    rsp_.write_byte(address, value);
  } else if (has_flash_ && address >= kSave && address - kSave < save_data_.size()) {
    if (flash_mode_ == 0xb4 && address - kSave < flash_buffer_.size()) {
      auto& byte = flash_buffer_[address - kSave];
      byte = word_flash_ ? value : byte & value;
    } else if (flash_mode_ == 0xd2) {
      if (!word_flash_) {
        flash_status_ &= 0xf3;
      }
    }
  } else if (address >= kSave && address < kCart) {
    const auto offset = sram_offset(address);
    if (offset < sram_size_) {
      save_data_[offset] = value;
    }
  } else if (address >= kPifRam && address < kPif + pif_.size()) {
    pif_[address - kPif] = value;
  } else if (viewer_enabled_ && address >= kViewer && address - kViewer < viewer_.size()) {
    viewer_[address - kViewer] = value;
  }
}

void Machine::write_line(std::uint32_t address, std::span<const std::uint32_t> words) {
  for (const auto value : words) {
    store(address, value);
    address += 4;
  }
}

void Machine::write(std::uint32_t address, int size, std::uint64_t value) {
  if (address >= kSpMemory && address < kDisk) {
    catch_up();
  }
  cpu_.stall(address >= kPif ? 600 : 4);
  now_ = cpu_.clocks();
  if (address >= kDisk && address < kPif) {
    // Only one posted word fits. Even a read-only cartridge occupies PI
    // for the entire external transfer. SD presents the upper word first.
    if ((pi_[4] & 2) == 0) {
      pi_address_ = address & ~3u;
      if ((pi_[4] & 1) == 0) {
        pi_[1] = (address & ~1u) + 4;
      }
      const auto shift = (4 - size - static_cast<int>(address & 3)) * 8;
      pi_latch_ = size == 8 ? static_cast<std::uint32_t>(value >> 32)
                            : static_cast<std::uint32_t>(value) << (static_cast<unsigned>(shift) & 31);
      pi_[4] |= 2;
      schedule(PiWrite, cpu_.clocks() + pi_word_clocks(address));
    }
    return;
  }
  if ((mi_[0] & 0x80) != 0 && address < kSpMemory) {
    // MI Repeat (N64brew MIPS Interface). Only the next Rambus write
    // repeats. The byte count starts at the aligned doubleword and the
    // column counter wraps within a 2 KiB RDRAM row.
    mi_[0] &= ~0x80u;
    if (address < kRamConfig) {
      const auto count = (mi_[0] & 127) + 1;
      if (size < 8) {
        const auto shift = (4 - size - static_cast<int>(address & 3)) * 8;
        const auto pattern = static_cast<std::uint32_t>(value) << (static_cast<unsigned>(shift) & 31);
        value = (static_cast<std::uint64_t>(pattern) << 32) | pattern;
      }
      for (auto lane = address & 7; lane < count; ++lane) {
        const auto column = ((address & 0x7f8) + lane) & 0x7ff;
        store_byte((address & ~0x7ffu) | column, static_cast<std::uint8_t>(value >> (56 - 8 * (lane & 7))));
      }
      return;
    }
  }
  if (size == 8) {
    store(address, static_cast<std::uint32_t>(value >> 32));
    // SP memory, like the RCP registers, accepts only the first word of SD.
    if (address < kSpMemory || address >= kPif) {
      store(address + 4, static_cast<std::uint32_t>(value));
    }
  } else if (size == 4) {
    store(address, static_cast<std::uint32_t>(value));
  } else if (address < kRamConfig) {
    // Includes the partial doublewords of SDL and SDR.
    for (int i = size - 1; i >= 0; --i) {
      store_byte(address++, static_cast<std::uint8_t>(value >> (8 * i)));
    }
  } else if (size <= 2 && (address & 3) + static_cast<unsigned>(size) <= 4) {
    // The RCP sees a complete word on short register and SP memory stores.
    const auto shift = (4 - size - static_cast<int>(address & 3)) * 8;
    store(address & ~3u, static_cast<std::uint32_t>(value) << shift);
  }
}

} // namespace vitrine::cores::n64
