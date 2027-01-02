// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/n64/machine.h"

#include <algorithm>
#include <array>
#include <cstring>

namespace vitrine::cores::n64 {
namespace {
constexpr std::uint32_t kSpBlock = 8; // doublewords
constexpr std::uint64_t cpu_time(std::uint64_t rcp_clock) { return (3 * rcp_clock + 1) / 2; }

// MI and SP use successive clear/set pairs. Writing both leaves a bit alone.
void change_bits(std::uint32_t& field, std::uint32_t pairs, unsigned first, unsigned count) {
  for (unsigned bit = first; bit < first + count; ++bit) {
    if ((pairs & 3) == 1) {
      field &= ~(1u << bit);
    } else if ((pairs & 3) == 2) {
      field |= 1u << bit;
    }
    pairs >>= 2;
  }
}
} // namespace

void Machine::store(std::uint32_t address, std::uint32_t value) {
  if (address < kRamConfig) {
    if (auto* page = pages_[address / kChipSize]; page != nullptr) {
      const auto offset = (address % kChipSize) & ~3u;
      renderer_.before_write(static_cast<std::uint32_t>(page - ram_.data() + offset));
      page[offset] = static_cast<std::uint8_t>(value >> 24);
      page[offset + 1] = static_cast<std::uint8_t>(value >> 16);
      page[offset + 2] = static_cast<std::uint8_t>(value >> 8);
      page[offset + 3] = static_cast<std::uint8_t>(value);
      // Two halfwords' hidden bits, as in store_byte().
      auto& bits = hidden_[static_cast<std::size_t>(page - ram_.data() + offset) >> 3];
      const auto shift = offset & 4;
      const auto pair = ((value >> 16) & 1) * 3 + (value & 1) * 12;
      bits = static_cast<std::uint8_t>((bits & ~(15u << shift)) | (pair << shift));
    }
    return;
  }
  if (address >= kRamConfig && address < kSpMemory) {
    configure_ram(address, value);
    return;
  }
  if (has_flash_ && address == kSave + 0x10000) {
    flash_command(value);
    return;
  }
  if (address < kSp || address >= kSave) {
    for (unsigned i = 0; i < 4; ++i) {
      store_byte(address + i, static_cast<std::uint8_t>(value >> (24 - 8 * i)));
    }
    if (address == kPifRam + 60) {
      pif_command();
    } else if (viewer_enabled_ && address == kViewer + 0x14) {
      const auto count = std::min(value, 0x200u);
      if (message_size_ + count <= messages_.size()) {
        std::copy_n(viewer_.begin() + 0x20, count, messages_.begin() + message_size_);
        message_size_ += count;
      }
    }
    return;
  }
  const auto index = (address >> 2) & 15;
  switch (address & 0xffff0000) {
  case kSpPc:
    if ((index & 1) == 0) {
      rsp_.set_pc(value);
    }
    break;
  case kSp:
    switch (index) {
    case 0:
      sp_pending_[0] = value & 0x1ff8;
      break;
    case 1:
      sp_pending_[1] = value & 0xfffff8;
      break;
    case 2: // RD_LEN
    case 3: // WR_LEN
      if (sp_[5] == 0) {
        sp_pending_[2] = value & 0xff8ffff8;
        pending_to_ram_ = index == 3;
        if (sp_[6] != 0) {
          sp_[4] |= 8; // DMA_FULL
          sp_[5] = 1;
        } else {
          start_sp(now_);
        }
      }
      break;
    case 4:
      change_bits(sp_[4], value, 0, 1); // HALT
      if ((value & 4) != 0) {
        sp_[4] &= ~2u; // BROKE
      }
      if ((value & 24) == 8 || (value & 24) == 16) {
        interrupt(Sp, (value & 16) != 0);
      }
      change_bits(sp_[4], value >> 5, 5, 10); // SSTEP, INTR_BREAK, SIG0..7
      if ((sp_[4] & 1) != 0) {
        deadlines_[RspIssue] = kNever;
      } else if (deadlines_[RspIssue] == kNever) {
        schedule(RspIssue, now_ + 1);
      }
      break;
    case 7:
      sp_[7] = 0;
      break;
    }
    break;
  case kDp:
    dp_.write(index, value);
    if (!dp_.active()) {
      deadlines_[DpFetch] = kNever;
    } else if (deadlines_[DpFetch] == kNever) {
      schedule(DpFetch, now_ + 3);
    }
    break;
  case kMi:
    if (index == 0) {
      mi_[0] = (mi_[0] & ~127u) | (value & 127);
      change_bits(mi_[0], value >> 7, 7, 2); // INIT, EBUS
      change_bits(mi_[0], value >> 12, 9, 1); // RDRAM register mode
      if ((value & 0x800) != 0) {
        interrupt(Dp, false);
      }
    } else if (index == 3) {
      change_bits(mi_[3], value, 0, 6);
      cpu_.set_interrupt(0, (mi_[2] & mi_[3]) != 0);
    }
    break;
  case kVi:
    if (index == 4) {
      interrupt(Vi, false); // CURRENT
    } else {
      // The origin register drops the segment bits of a CPU address.
      // The same field widths apply to CPU reads and debugger peeks.
      static constexpr std::uint32_t kMasks[16]{
          0xffffffff, 0x00ffffff, 0x00000fff, 0x000003ff, 0,          0x3fffffff, 0x000003ff, 0x001f0fff,
          0x0fff0fff, 0x03ff03ff, 0x03ff03ff, 0x03ff03ff, 0x0fff0fff, 0x0fff0fff, 0,          0};
      vi_[index] = value & kMasks[index];
      if (index == 7 && deadlines_[ViLine] == UINT64_MAX) {
        schedule_line(now_);
      }
    }
    break;
  case kAi:
    write_ai(index & 7, value);
    break;
  case kPi:
    if (index == 4) {
      if ((value & 1) != 0) { // Reset DMA and clear error.
        pi_[4] &= 8;
        deadlines_[PiDone] = UINT64_MAX;
        deadlines_[PiWrite] = UINT64_MAX;
        pi_remaining_ = 0;
      }
      if ((value & 2) != 0) {
        pi_[4] &= ~8u;
        interrupt(Pi, false);
      }
    } else if (index >= 5 && index <= 12) {
      constexpr std::uint32_t kMasks[]{255, 255, 15, 3}; // LAT, PWD, PGS, RLS
      pi_[index] = value & kMasks[(index - 5) % 4];
    } else if ((pi_[4] & 3) != 0) {
      pi_[4] |= 4; // ERROR
    } else if (index < 2) {
      pi_[index] = value & (index == 0 ? 0xfffffeu : 0xfffffffeu);
    } else if (index == 2 || index == 3) {
      pi_remaining_ = (value & 0xffffff) + 1;
      pi_first_ = true;
      pi_to_ram_ = index == 3;
      pi_[4] |= 1; // DMA_BUSY
      pi_[index] = 127 - (pi_remaining_ < 8 ? pi_[0] & 7 : 0);
      start_pi_block(now_);
    }
    break;
  case kRi:
    ri_[index & 7] = value;
    break;
  case kSi:
    if (index == 0) {
      si_[0] = value & 0xfffff8;
    } else if (index == 1 || index == 4) {
      si_to_ram_ = index == 1;
      si_[6] |= 1; // DMA_BUSY
      schedule(SiDone, now_ + 6000);
    } else if (index == 6) {
      si_[6] &= ~0x1000u;
      interrupt(Si, false);
    }
    break;
  }
}

void Machine::schedule_line(std::uint64_t now) {
  // VI_H_TOTAL is one less than the number of video clocks per scanline.
  // Carry the fractional CPU clock across horizontal and vertical blanking.
  const auto total = vi_[7] & 0xfff;
  if (total != 0) {
    video_remainder_ += (total + 1) * 93750000ull;
    schedule(ViLine, now + video_remainder_ / video_hz_);
    video_remainder_ %= video_hz_;
  }
}

void Machine::next_line(std::uint64_t now) {
  // N64brew VI_V_CURRENT and VI_V_INTR. Even V_TOTAL alternates fields.
  // In an odd field, an even interrupt target matches one scanline early.
  const auto total = vi_[6] & 0x3ff;
  const bool interlace = (total & 1) == 0;
  auto& current = vi_[4];
  current += 2;
  if (current > total) {
    current = (current & 1) ^ static_cast<unsigned>(interlace);
    if (now >= field_from_ && field_end_ == 0) {
      field_end_ = now;
    }
  }
  const auto target = vi_[3] & 0x3ff;
  bool match = (current >> 1) == (target >> 1);
  if (interlace && (target & 1) == 0) {
    match = current == target || current + 1 == target || (target == 0 && current == total);
  }
  if (match) {
    interrupt(Vi, true);
  }
  if (video_) {
    const auto [from, size] = Video::reads(vi_);
    static_assert(sizeof(vi_) <= sizeof(devices::n64_rdp::Command::words));
    devices::n64_rdp::Command registers;
    std::memcpy(registers.words.data(), vi_.data(), sizeof(vi_));
    picture_order_ = renderer_.look(
        from, size,
        [](void* machine, const devices::n64_rdp::Command& data) {
          auto& self = *static_cast<Machine*>(machine);
          std::array<std::uint32_t, 16> vi;
          std::memcpy(vi.data(), data.words.data(), sizeof(vi));
          self.video_->line(vi, self.ram_, self.hidden_);
        },
        this, registers);
  }
  schedule_line(now);
}

// N64brew Flash. MX29L1100 takes about 3.5 ms to program and 85 ms
// to erase. Use the documented upper bounds for MN63F8MPN.
void Machine::flash_command(std::uint32_t value) {
  if (flash_status_ & 3) {
    return;
  }
  const auto command = static_cast<std::uint8_t>(value >> 24);
  const auto previous = flash_mode_;
  switch (command) {
  case 0x3c:
  case 0x4b:
    flash_page_ = value & 1023;
    flash_mode_ = command;
    break;
  case 0x78:
    if (flash_mode_ == 0x3c || flash_mode_ == 0x4b) {
      flash_chip_erase_ = flash_mode_ == 0x3c;
      flash_status_ = word_flash_ ? 0x0e : 2;
      flash_mode_ = 0xd2;
      const unsigned clocks = word_flash_ ? 7968750 : flash_chip_erase_ ? 28125000 : 26250000;
      schedule(FlashDone, now_ + clocks);
    }
    break;
  case 0xa5:
    flash_page_ = value & 1023;
    flash_status_ = word_flash_ ? 0x0d : 1;
    flash_mode_ = 0xd2;
    schedule(FlashDone, now_ + (word_flash_ ? 328125 : 28125));
    break;
  case 0xb4:
  case 0xd2:
  case 0xe1:
  case 0xf0:
    flash_mode_ = command;
    break;
  default:
    return;
  }
  // MX29L1100 drives one more halfword from the previous mode when
  // entering status. A second status command removes that delay.
  flash_first_mode_ = word_flash_ && flash_mode_ == 0xd2 ? previous : flash_mode_;
}

void Machine::finish_flash() {
  const auto offset = (flash_page_ & 1023u) * 128;
  if (flash_status_ & 1) {
    for (unsigned i = 0; i < flash_buffer_.size(); ++i) {
      save_data_[offset + i] &= flash_buffer_[i];
    }
    flash_buffer_.fill(0xff);
    flash_status_ = word_flash_ ? 0x8c : 0x84;
  } else {
    if (flash_chip_erase_) {
      save_data_.fill(0xff);
    } else {
      std::fill_n(save_data_.begin() + (offset & ~0x3fffu), 0x4000, 0xff);
    }
    flash_status_ = word_flash_ ? 0x8c : 0x88;
  }
}

void Machine::start_pi_block(std::uint64_t now) {
  // N64brew Parallel Interface. The PI buffer cannot cross a 2 KiB
  // RDRAM row. Cartridge page boundaries restart the address phase.
  pi_count_ = std::min({pi_remaining_, 128 - (pi_[0] & 7), 2048 - (pi_[0] & 2047)});
  const auto cart = pi_[1];
  const auto domain = (cart >= kSave && cart < kCart) || cart < kIpl ? 9 : 5;
  const auto page = 4u << pi_[domain + 2];
  const auto halfwords = (pi_count_ + 1) / 2;
  const auto starts = ((cart % page) + 2 * halfwords - 1) / page + (pi_first_ || cart % page == 0 ? 1u : 0u);
  const auto cycles = starts * (pi_[domain] + 15) + halfwords * (pi_[domain + 1] + pi_[domain + 3] + 2);
  schedule(PiDone, now + (cycles * 3 + 1) / 2);
}

void Machine::finish_pi_block(std::uint64_t now) {
  const auto skip = pi_[0] & 7;
  const auto fetched = (pi_count_ + 1) & ~1u;
  // Only the first block masks the extra byte of an odd length, and
  // even there the last halfword of the buffer is always written whole.
  const auto end = pi_first_ && fetched + skip < 128 ? pi_count_ : fetched;
  for (auto i = skip; i < end; ++i) {
    const auto from = (pi_to_ram_ ? pi_[1] : pi_[0]) + i - skip;
    const auto to = (pi_to_ram_ ? pi_[0] : pi_[1]) + i - skip;
    if (from >= kDisk && from < kSave) {
      // Only the first halfword address of each PI page reaches the pins.
      const auto page = 4u << pi_[from < kIpl ? 11 : 7];
      if ((pi_first_ && i == skip) || (from & (page - 1)) == 0) {
        pi_burst_ = from;
      }
      store_byte(to, static_cast<std::uint8_t>(pi_burst_ >> ((from & 1) ? 0 : 8)));
    } else if (has_flash_ && from >= kSave && from - kSave < save_data_.size()) {
      // A PI buffer boundary need not start a new address phase.
      const auto page = 4u << pi_[11];
      if ((pi_first_ && i == skip) || (from & (page - 1)) == 0) {
        pi_burst_ = from;
        begin_flash_read(from - kSave);
      }
      store_byte(to, flash_byte(pi_burst_ - kSave, from - pi_burst_));
      if (from == pi_burst_ + 1) {
        flash_first_mode_ = flash_mode_;
      }
    } else if (has_flash_ && !pi_to_ram_ && to == kSave + 0x10000) {
      // The command register takes a complete big-endian word, unlike
      // the individually writable bytes in the page buffer.
      if (end - i >= 4) {
        auto command = word(from & ~3u);
        if (from & 2) {
          command = (command << 16) | (word(from + 2) >> 16);
        }
        flash_command(command);
        i += 3;
      } else {
        break;
      }
    } else {
      store_byte(to, static_cast<std::uint8_t>(word(from & ~3u) >> (24 - 8 * (from & 3))));
    }
  }
  pi_[0] = (pi_[0] + fetched + 7) & 0xfffff8;
  pi_[1] += fetched;
  pi_remaining_ -= pi_count_;
  pi_first_ = false;
  if (pi_remaining_ != 0) {
    start_pi_block(now);
  } else {
    pi_[4] = (pi_[4] & ~1u) | 8;
    interrupt(Pi, true);
  }
}

void Machine::start_sp(std::uint64_t now) {
  // N64brew RSP Interface. Writes stage the next request. Only the
  // active counters are visible through either length register.
  std::copy(sp_pending_.begin(), sp_pending_.end(), sp_.begin());
  sp_[3] = sp_[2];
  sp_row_length_ = sp_[2] & 0xff8;
  sp_to_ram_ = pending_to_ram_;
  sp_[4] = (sp_[4] & ~8u) | 4; // clear FULL, set BUSY
  sp_[5] = 0;
  sp_[6] = 1;
  schedule(SpDone, now + 12 + 3 * std::min(sp_row_length_ / 8 + 1, kSpBlock));
}

std::uint32_t Machine::rsp_read(unsigned index) {
  if (index >= 8) {
    run_dp(cpu_time(rsp_start_ + rsp_.elapsed()));
    return dp_.read(index - 8);
  }
  const auto value = sp_[index];
  if (index == 7) {
    sp_[7] = 1;
  }
  return value;
}

// The RSP's run ends with this instruction, and run_rsp() carries it out.
void Machine::rsp_write(unsigned index, std::uint32_t value) {
  if (index >= 8) {
    run_dp(cpu_time(rsp_start_ + rsp_.elapsed()));
  }
  rsp_target_ = index;
  rsp_control_ = value;
}

void Machine::rsp_break() {
  sp_[4] |= 3; // HALT and BROKE
  if (sp_[4] & 0x40) {
    interrupt(Sp, true);
  }
}

void Machine::transfer_sp(std::uint64_t now) {
  // Up to eight doublewords at the time of the last. The SP pointer wraps within its original bank. The DRAM stride
  // applies only between rows.
  const auto count = std::min((sp_[2] & 0xff8) / 8 + 1, kSpBlock);
  copy_sp(count);
  sp_[0] = (sp_[0] & 0x1000) | ((sp_[0] + 8 * count) & 0xfff);
  sp_[1] = (sp_[1] + 8 * count) & 0xfffff8;
  const auto left = (sp_[2] & 0xff8) / 8 + 1 - count; // of this row
  if (left != 0) {
    sp_[2] -= 8 * count;
    sp_[3] = sp_[2];
    schedule(SpDone, now + 3 * std::min(left, kSpBlock));
    return;
  }
  sp_[2] -= 8 * (count - 1); // the row's count is at nothing
  if ((sp_[2] & 0xff000) != 0) {
    sp_[1] = (sp_[1] + (sp_[2] >> 20)) & 0xfffff8;
    sp_[2] = sp_[3] = sp_[2] - 0x1000 + sp_row_length_;
    schedule(SpDone, now + 3 * std::min(sp_row_length_ / 8 + 1, kSpBlock));
    return;
  }
  if (sp_[5] != 0) {
    start_sp(now);
    return;
  }
  sp_[2] = sp_[3] = (sp_[2] & 0xfff00000) | 0xff8;
  sp_[4] &= ~4u;
  sp_[6] = 0;
}

void Machine::pif_command() {
  auto& command = pif_.back();
  if (phase_ == BootPhase::LockRom && (command & 0x10) != 0) {
    locked_ = true;
    phase_ = BootPhase::Acquire;
  } else if (phase_ == BootPhase::Acquire && (command & 0x20) != 0) {
    // IPL2 hands the six checksum bytes to the PIF, which withdraws
    // both those bytes and its boot parameters from the external RAM.
    for (unsigned i = 0x7f2; i < 0x7f8; ++i) {
      cpu_checksum_ = (cpu_checksum_ << 8) | pif_[i];
      pif_[i] = 0;
    }
    std::fill_n(pif_.begin() + 0x7e5, 3, std::uint8_t{0});
    command |= 0x80; // IPL2 checksum received
    phase_ = BootPhase::Compare;
  } else if (phase_ == BootPhase::Compare && (command & 0x40) != 0) {
    if (cpu_checksum_ != cic_checksum_) {
      cpu_.hang();
    }
    phase_ = BootPhase::Running;
    command = 0;
  } else if (phase_ == BootPhase::Running) {
    if ((command & 1) != 0) {
      configure_joybus();
    }
    command &= 2; // Challenge is processed on the next SI read.
  }
}

void Machine::finish_si() {
  if (si_to_ram_ && (pif_.back() & 2) != 0) {
    Cartridge::challenge(std::span(pif_).subspan<0x7f0, 15>(), cic_6105_);
    pif_.back() = 0;
  } else if (si_to_ram_) {
    poll_joybus();
  }
  for (unsigned i = 0; i < 64; i += 4) {
    const auto address = (si_[0] + i) & 0xffffff;
    if (si_to_ram_) {
      store(address, word(kPifRam + i));
    } else {
      store(kPifRam + i, word(address));
    }
  }
  si_[0] = (si_[0] + 64) & 0xffffff;
  si_[6] = 0x1000;
  interrupt(Si, true);
}

} // namespace vitrine::cores::n64
