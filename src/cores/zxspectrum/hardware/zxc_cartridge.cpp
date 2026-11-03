// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/zxspectrum/hardware/zxc_cartridge.h"

namespace vitrine::cores::zx {

std::size_t ZxcCartridge::capacity(Board board) {
  switch (board) {
    case Board::Zxc2: return 256 * 1024;
    case Board::Zxc3: return 128 * 1024;
    case Board::Zxc4: return 4096 * 1024;
  }
  return 0;
}

ZxcCartridge::ZxcCartridge(Board board, std::span<const std::uint8_t> image, std::uint32_t cpu_hz) : board_(board) {
  if (board_ == Board::Zxc2) {
    eprom_.assign(image.begin(), image.end());
    if (eprom_.empty()) {
      eprom_.assign(0x4000, 0xFF);
    }
  } else {
    flash_ = std::make_unique<devices::Am29f040>(
        cpu_hz, board_ == Board::Zxc3 ? devices::Am29f040::Chip::Am29F010B : devices::Am29f040::Chip::Am29F032B);
    flash_->load(image);
  }
}

void ZxcCartridge::reset() {
  bank_ = 0;
  bank_set_ = 0;
  write_ = page_out_ = lock_ = lower_ = false;
  if1_traps_ = cassette_traps_ = false;
  trap_ = Trap::None;
}

std::uint8_t ZxcCartridge::bank() const {
  if (trap_ == Trap::If1 && if1_traps_) {
    return 2;
  }
  if (trap_ == Trap::Cassette && cassette_traps_) {
    return 3;
  }
  return bank_;
}

std::uint32_t ZxcCartridge::flash_address(std::uint16_t addr) const {
  const std::uint32_t bank = board_ == Board::Zxc4 ? bank_set_ * 8u + this->bank() : bank_;
  return bank * 0x4000u + (addr & 0x3FFFu);
}

bool ZxcCartridge::control_area(std::uint16_t addr) const { return lower_ ? addr < 0x2000 : addr >= 0x3FC0 && addr < 0x4000; }

void ZxcCartridge::catch_up(std::int64_t now) {
  if (flash_ != nullptr && now > flash_time_) {
    flash_->advance(static_cast<std::uint64_t>(now - flash_time_));
  }
  flash_time_ = now;
}

std::uint8_t ZxcCartridge::peek(std::uint16_t addr) const {
  if (flash_ == nullptr) {
    return eprom_[(bank_ * 0x4000u + (addr & 0x3FFFu)) % eprom_.size()];
  }
  return flash_->peek(flash_address(addr));
}

std::uint8_t ZxcCartridge::read(std::uint16_t addr, std::int64_t now) {
  catch_up(now);
  if (flash_ == nullptr) {
    return peek(addr);
  }
  const auto a = flash_address(addr);
  return flash_->reads_array() ? flash_->data()[a] : flash_->read(a);  // (a status read toggles DQ6)
}

void ZxcCartridge::access(std::uint16_t addr, std::int64_t now) {
  catch_up(now);
  decode(addr);
}

void ZxcCartridge::write(std::uint16_t addr, std::uint8_t value, std::int64_t now) {
  catch_up(now);
  // with /WE held by the latch, a write to the cartridge's addresses (not its control area) reaches the flash
  if (flash_ != nullptr && write_ && paged() && !control_area(addr)) {
    flash_->write(flash_address(addr), value);
  }
  decode(addr);
}

void ZxcCartridge::decode(std::uint16_t addr) {
  const bool trapped = trap_ != Trap::None;  // (the lock gives way while a trap's bank is in)
  if (board_ == Board::Zxc4) {
    // the traps, whatever the lock; one trap's bank isn't overridden by the other's addresses
    if (if1_traps_ && trap_ != Trap::Cassette) {
      if (addr == 0x0008 || addr == 0x1708) {
        trap_ = Trap::If1;
      } else if (addr == 0x0700) {
        trap_ = Trap::None;
      }
    }
    if (cassette_traps_ && trap_ != Trap::If1) {
      if (trap_ == Trap::Cassette) {
        if (addr == 0x04C2 || addr == 0x0556 || addr == 0x0555) {
          trap_ = Trap::None;
        }
      } else if (addr == 0x04C2 || addr == 0x0556) {
        trap_ = Trap::Cassette;
      }
    }
  }
  if ((lock_ && !trapped) || !control_area(addr)) {
    return;
  }
  if (board_ == Board::Zxc2) {
    bank_ = static_cast<std::uint8_t>(addr & 0x0F);
  } else if (!lower_) {
    if (board_ == Board::Zxc4 && (addr & 0x38) == 0x18) {
      lower_ = true;  // (write and page out, unlocked: the control area moves down; nothing else changes)
      return;
    }
    bank_ = static_cast<std::uint8_t>(addr & 0x07);
    write_ = (addr & 0x08) != 0;
  } else {
    if ((addr & 0x38) == 0x28) {
      lower_ = false;  // (lock and write, paged in: back to the top)
      return;
    }
    bank_ = static_cast<std::uint8_t>(addr & 0x07);
    write_ = (addr & 0x08) != 0;
    bank_set_ = static_cast<std::uint8_t>((addr >> 6) & 0x1F);
    cassette_traps_ = (addr & 0x0800) != 0;
    if1_traps_ = (addr & 0x1000) != 0;
  }
  page_out_ = (addr & 0x10) != 0;
  lock_ = (addr & 0x20) != 0;
}

std::vector<std::uint8_t> ZxcCartridge::contents() const {
  if (flash_ == nullptr) {
    return eprom_;
  }
  return {flash_->data(), flash_->data() + flash_->size()};
}

void ZxcCartridge::sync_state(emu::StateArchive& ar) {
  ar.section("ZxcCartridge", 1, [&] {
    ar.sync("bank", bank_);
    ar.sync("bank_set", bank_set_);
    ar.sync("write", write_);
    ar.sync("page_out", page_out_);
    ar.sync("lock", lock_);
    ar.sync("lower", lower_);
    ar.sync("if1_traps", if1_traps_);
    ar.sync("cassette_traps", cassette_traps_);
    ar.sync("trap", trap_);
    ar.sync("flash_time", flash_time_);
    if (flash_ != nullptr) {
      flash_->sync_state(ar, "ZxcFlash");
    }
  });
}

} // namespace vitrine::cores::zx
