// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/n64/machine.h"

#include <algorithm>
#include <utility>

namespace vitrine::cores::n64 {
namespace {
constexpr auto kNever = std::numeric_limits<std::uint64_t>::max();
constexpr std::uint64_t kDmem = 0xffffffffa4000000;
} // namespace

Machine::Machine() : cpu_(*this), messages_(1024 * 1024) {
  use_recompiler(true);
}

void Machine::use_recompiler(bool enabled) {
  cpu_.use_recompiler(enabled);
  recompile_ = enabled && rsp_recompiler_.available();
}

void Machine::power(const Cartridge& cartridge, bool expansion, std::span<const std::uint8_t> firmware) {
  power(cartridge, expansion, firmware, cartridge.region());
}

void Machine::power(const Cartridge& cartridge, bool expansion, std::span<const std::uint8_t> firmware, Region region) {
  renderer_.power(); // before the memory goes that it draws in
  cpu_.power_on();
  deadlines_.fill(kNever);
  sync_at_ = kNever;
  field_open_ = false;
  ram_.assign(kChipSize * (expansion ? 4 : 2), 0);
  hidden_.assign(ram_.size() / 8, 0);
  configuring_ = false;
  chips_ = {};
  map_ram();
  rom_ = cartridge.bytes();
  has_vru_ = rom_.size() >= 64 && rom_[0x3b] == 'N' && rom_[0x3c] == 'P' && rom_[0x3d] == 'G';
  vru_.reset(rom_.size() >= 64 && rom_[0x3e] == 'J');
  has_rtc_ = rom_.size() >= 64 &&
             ((rom_[0x3b] == 'N' && rom_[0x3c] == 'A' && rom_[0x3d] == 'F') ||
              (rom_[0x3c] == 'E' && rom_[0x3d] == 'D' && (rom_[0x3f] & 1)));
  if (has_rtc_) {
    deadlines_[RtcTick] = 93750000;
  }
  eeprom_size_ = cartridge.backup() == Backup::Eeprom4 ? 512 : cartridge.backup() == Backup::Eeprom16 ? 2048 : 0;
  eeprom_latch_ = {};
  eeprom_block_ = 0;
  const bool was_flash = has_flash_;
  has_flash_ = cartridge.backup() == Backup::Flash;
  word_flash_ = has_flash_ && mx29l1100(rom_);
  pi_burst_ = 0;
  if (has_flash_ && !was_flash) {
    save_data_.fill(0xff);
  }
  flash_first_mode_ = flash_mode_ = 0xf0;
  flash_status_ = word_flash_ ? 0x8c : 0x80;
  flash_page_ = 0;
  flash_chip_erase_ = false;
  flash_buffer_.fill(0xff);
  switch (cartridge.backup()) {
  case Backup::Sram32:
    sram_size_ = 32 * 1024;
    break;
  case Backup::Sram96:
    sram_size_ = 96 * 1024;
    break;
  case Backup::Sram128:
    sram_size_ = 128 * 1024;
    break;
  default:
    sram_size_ = 0;
  }
  pi_ = {};
  pi_[2] = pi_[3] = 0x7f; // Idle PI length registers.
  pi_address_ = pi_latch_ = 0;
  pi_remaining_ = pi_count_ = 0;
  pi_first_ = pi_to_ram_ = si_to_ram_ = sp_to_ram_ = false;
  mi_ = {0, 0x02020102, 0, 0}; // RCP 2.0
  ri_ = {};
  vi_ = {};
  video_hz_ = region == Region::Pal ? kPalHz : region == Region::Mpal ? 48628322 : 48681818;
  video_remainder_ = 0;
  ai_ = {};
  si_ = {};
  dp_ = {};
  renderer_.bind(ram_, hidden_);
  sp_ = {};
  sp_pending_ = {};
  pending_to_ram_ = false;
  sp_row_length_ = 0;
  sp_[4] = 1; // HALT
  rsp_.power();
  viewer_ = {};
  message_size_ = 0;
  pif_ = {};
  joybus_offsets_.fill(0xff);
  pads_ = {};
  connected_ = {};
  mouse_ = {};
  transfers_ = {};
  motors_ = {};
  unlocked_ = {};
  pak_error_ = {};
  locked_ = firmware.size() != 0x7c0 && firmware.size() != 0x800;
  phase_ = locked_ ? BootPhase::Running : BootPhase::LockRom;
  cic_checksum_ = cartridge.checksum();
  cpu_checksum_ = 0;
  cic_6105_ = cartridge.cic() == 6105 || cartridge.cic() == 7105;
  if (!locked_) {
    std::copy_n(firmware.begin(), 0x7c0, pif_.begin());
    pif_[0x7e6] = cartridge.seed();
    pif_[0x7e7] = cartridge.seed();
    return;
  }

  // IPL1/2 handover (N64brew Initial Program Load). No copy of the
  // firmware is needed. IPL3 itself initialises RAM and loads the game.
  cpu_.set_system(12, 0x34000000); // Status: CU0, CU1, FR
  cpu_.set_system(16, 0x6e463);    // Config: cached KSEG0
  vi_[3] = 0x3ff;
  if (rom_.empty()) {
    cpu_.hang();
    return;
  }
  pi_[5] = rom_[3];        // DOM1 latency
  pi_[6] = rom_[2];        // pulse width
  pi_[7] = rom_[1] & 15;   // page size
  pi_[8] = rom_[1] >> 4;   // release
  for (unsigned i = 0; i < 4096; ++i) {
    rsp_.write_byte(i, rom_[i]);
  }
  if (cic_6105_) {
    // IPL3 on these boards starts the RSP using a loader left in IMEM
    // by IPL2. Our replacement lives past the words IPL3 patches. Fetch
    // the cartridge's own program through SP DMA and enter it at 0x1b8.
    constexpr std::uint32_t loader[] = {
        0x34011120, // ori     r1,zero,0x1120
        0x340201e8, // ori     r2,zero,0x1e8
        0x340301ef, // ori     r3,zero,495
        0x40810000, // mtc0    r1,SP_MEM_ADDR
        0x40820800, // mtc0    r2,SP_DRAM_ADDR
        0x40831000, // mtc0    r3,SP_RD_LEN
        0x40013000, // mfc0    r1,SP_DMA_BUSY
        0x1420fffe, // bnez    r1,-2
        0x00001021, // addu    r2,zero,zero
        0x0800006e, // j       0x1b8
        0x00001821, // addu    r3,zero,zero
    };
    unsigned address = 0x1040;
    for (const auto instruction : loader) {
      for (int shift = 24; shift >= 0; shift -= 8) {
        rsp_.write_byte(address++, static_cast<std::uint8_t>(instruction >> shift));
      }
    }
    rsp_.set_pc(0x40);
  }
  // IPL2 jumps through t3. The 6105 bootstrap uses that pointer to
  // read its own data before initialising the memory interface.
  cpu_.set_gpr(11, kDmem + 64);
  cpu_.set_gpr(20, static_cast<std::uint64_t>(region));
  cpu_.set_gpr(22, cartridge.seed());
  cpu_.set_gpr(29, kDmem + 0x1ff0);
  cpu_.set_gpr(31, kDmem + 0x1550);
  cpu_.set_pc(kDmem + 64);
}

void Machine::schedule(Event event, std::uint64_t deadline) {
  deadlines_[event] = deadline;
  if (event >= EventCount) {
    deadline = sync_at_ = std::min(sync_at_, deadline + kAhead);
  }
  cpu_.end_run(deadline);
}

// The RCP is brought up to the CPU at an event or at sync_at_, never because `until` is there. So it makes no
// difference to the machine in what slices the host runs it.
void Machine::run(std::uint64_t until) { run(until, false); }

void Machine::run(std::uint64_t until, bool to_field) {
  for (;;) {
    if (to_field && field_end_ != 0) {
      return;
    }
    const auto next = std::min(sync_at_, *std::min_element(deadlines_.begin(), deadlines_.begin() + EventCount));
    if (cpu_.clocks() >= next) {
      advance(cpu_.clocks());
      sync_at_ = rcp_runs() ? cpu_.clocks() + kAhead : kNever;
    } else if (cpu_.clocks() >= until) {
      return;
    } else {
      cpu_.run(std::min(until, next));
    }
  }
}

std::uint64_t Machine::run_field(std::uint64_t since, std::uint64_t until) {
  if (!field_open_) {
    field_open_ = true;
    field_end_ = 0;
    field_from_ = since + usual_field() / 2;
    field_last_ = since + ((vi_[7] & 0xfff) != 0 ? 2 : 1) * usual_field();
  }
  run(std::min(until, field_last_), true);
  if (field_end_ == 0 && cpu_.clocks() < field_last_) {
    return 0;
  }
  field_open_ = false;
  return field_end_ != 0 ? field_end_ : field_last_;
}

Rational Machine::field_rate() const {
  // The fields of an interlaced picture have a half-line more and less than this by turns.
  const std::uint64_t clocks = std::uint64_t{(vi_[7] & 0xfff) + 1} * ((vi_[6] & 0x3ff) + 1);
  const std::uint64_t twice = 2 * video_hz_;
  if (clocks > twice / 40 || clocks < twice / 75) { // off, or nothing that a television shows
    return {93750000, usual_field()};
  }
  return {twice, clocks};
}

void Machine::catch_up() {
  if (rcp_runs() || deadlines_[SpDone] <= cpu_.clocks()) {
    advance(cpu_.clocks());
  }
  now_ = cpu_.clocks();
}

void Machine::advance(std::uint64_t until) {
  for (;;) {
    // Equal deadlines run in Event order.
    const auto slot = std::min_element(deadlines_.begin(), deadlines_.begin() + EventCount);
    const auto time = *slot;
    // The RCP's processors first, as far as nothing else happens. Either can make an event before that one.
    const auto limit = std::min(until, time - 1);
    if (deadlines_[RspIssue] <= limit) {
      run_rsp(limit);
      continue;
    }
    if (deadlines_[DpFetch] <= limit) {
      run_dp(limit);
      continue;
    }
    if (time > until) {
      now_ = until;
      return;
    }
    now_ = time;
    *slot = kNever;
    switch (slot - deadlines_.begin()) {
    case PiDone:
      finish_pi_block(time);
      break;
    case PiWrite:
      finish_pi_write();
      break;
    case SiDone:
      finish_si();
      break;
    case EepromDone:
      std::copy(eeprom_latch_.begin(), eeprom_latch_.end(), eeprom_.begin() + eeprom_block_ * 8);
      break;
    case RtcTick:
      tick_rtc();
      deadlines_[RtcTick] = time + 93750000;
      break;
    case FlashDone:
      finish_flash();
      break;
    case SpDone:
      transfer_sp(time);
      break;
    case AiSample:
      sample(time);
      break;
    case ViLine:
      for (unsigned port = 0; port < game_boy_.size(); ++port) {
        if (game_boy_[port].present()) {
          clock_transfer(port);
        }
      }
      next_line(time);
      break;
    default:
      break;
    }
  }
}

namespace {
// Two clocks of the RCP are three of the CPU: a clock of the RCP begins at every third and at the second after it.
constexpr std::uint64_t rcp_clock(std::uint64_t time) { return (2 * time + 1) / 3; }
constexpr std::uint64_t cpu_time(std::uint64_t clock) { return (3 * clock + 1) / 2; }
} // namespace

// Up to and with `until`, or as far as the first control register that it writes.
void Machine::run_rsp(std::uint64_t until) {
  const auto first = rcp_clock(deadlines_[RspIssue]);
  const auto last = 2 * until / 3;
  if (last < first) {
    deadlines_[RspIssue] = cpu_time(first);
    return;
  }
  bool stepped = false;
  const bool single = (sp_[4] & 0x20) != 0;
  const auto budget = single ? 1 : static_cast<unsigned>(std::min<std::uint64_t>(last - first + 1, 4096));
  rsp_start_ = first;
  const auto ran = recompile_ && !single ? rsp_recompiler_.run(budget)
                                         : rsp_.run(*this, budget, single ? &stepped : nullptr);
  deadlines_[RspIssue] = cpu_time(first + ran);
  now_ = cpu_time(first + ran - 1);
  if (rsp_target_ != kNoTarget) {
    const auto index = std::exchange(rsp_target_, kNoTarget);
    store((index < 8 ? kSp : kDp) + (index & 7) * 4, rsp_control_);
  }
  if (stepped) {
    sp_[4] |= 1;
  }
  if ((sp_[4] & 1) != 0) {
    deadlines_[RspIssue] = kNever;
  }
}

void Machine::run_dp(std::uint64_t until) {
  auto& next = deadlines_[DpFetch];
  while (next <= until) {
    const auto time = next;
    const auto address = dp_.address() | (dp_.xbus() ? kSpMemory : 0);
    const auto data = (std::uint64_t{word(address)} << 32) | word(address + 4);
    const bool synced = dp_.accept(data, renderer_);
    next = dp_.active() ? time + 3 : kNever;
    if (synced) {
      now_ = time;
      interrupt(Dp, true);
    }
  }
}

void Machine::interrupt(Interrupt source, bool high) {
  const auto bit = static_cast<std::uint32_t>(source);
  mi_[2] = high ? mi_[2] | bit : mi_[2] & ~bit;
  cpu_.set_interrupt(0, (mi_[2] & mi_[3]) != 0);
}

void Machine::sync_state(emu::StateArchive& archive) {
  renderer_.settle();
  archive.section("N64", 17, [&] {
    if (has_vru_) {
      vru_.sync_state(archive);
    }
    cpu_.sync_state(archive);
    archive.sync_array("deadlines", std::span(deadlines_));
    archive.sync("rcp_sync", sync_at_);
    archive.sync("field_open", field_open_);
    archive.sync("field_from", field_from_);
    archive.sync("field_last", field_last_);
    archive.sync("field_end", field_end_);
    archive.sync_array("ram", std::span(ram_));
    archive.sync_array("hidden", std::span(hidden_));
    archive.sync("configuring", configuring_);
    for (auto& chip : chips_) {
      archive.sync_array("rdram", std::span(chip));
    }
    rsp_.sync_state(archive);
    archive.sync_array("pif", std::span(pif_));
    archive.sync_array("joybus_offsets", std::span(joybus_offsets_));
    archive.sync_array("pad_reports", std::span(pads_));
    for (auto& mouse : mouse_) {
      archive.sync("mouse", mouse);
    }
    for (unsigned port = 0; port < transfers_.size(); ++port) {
      auto& pak = transfers_[port];
      archive.sync("transfer_enabled", pak.enabled);
      archive.sync("transfer_powered", pak.powered);
      archive.sync("transfer_bank", pak.bank);
      archive.sync("transfer_reset", pak.reset);
      archive.sync("transfer_last", pak.last);
      archive.sync("transfer_fraction", pak.fraction);
      if (game_boy_[port].present()) {
        game_boy_[port].sync_state(archive);
      }
    }
    archive.sync_array("motors", std::span(motors_));
    archive.sync_array("unlocked", std::span(unlocked_));
    archive.sync_array("pak_error", std::span(pak_error_));
    for (auto& memory : pak_memory_) {
      if (!memory.empty()) {
        archive.sync_array("controller_pak", std::span(memory));
      }
    }
    if (has_rtc_) {
      archive.sync_array("rtc", rtc());
    }
    if (sram_size_) {
      archive.sync_array("sram", sram());
    }
    if (has_flash_) {
      archive.sync_array("flash", flash());
      archive.sync_array("flash_buffer", std::span(flash_buffer_));
      archive.sync("flash_mode", flash_mode_);
      archive.sync("flash_first_mode", flash_first_mode_);
      archive.sync("flash_status", flash_status_);
      archive.sync("flash_page", flash_page_);
      archive.sync("flash_chip_erase", flash_chip_erase_);
    }
    if (eeprom_size_) {
      archive.sync_array("eeprom", eeprom());
      archive.sync_array("eeprom_latch", std::span(eeprom_latch_));
      archive.sync("eeprom_block", eeprom_block_);
    }
    for (auto& port : connected_) {
      archive.sync("pad_connected", port);
    }
    archive.sync("locked", locked_);
    archive.sync("phase", phase_);
    archive.sync("cpu_checksum", cpu_checksum_);
    archive.sync_array("sp", std::span(sp_));
    archive.sync_array("sp_pending", std::span(sp_pending_));
    archive.sync("pending_to_ram", pending_to_ram_);
    archive.sync("sp_row_length", sp_row_length_);
    dp_.sync_state(archive);
    renderer_.sync_state(archive);
    archive.sync_array("mi", std::span(mi_));
    archive.sync_array("vi", std::span(vi_));
    archive.sync("video_remainder", video_remainder_);
    archive.sync("ai_address", ai_.address);
    archive.sync("ai_length", ai_.length);
    archive.sync("ai_next_address", ai_.next_address);
    archive.sync("ai_next_length", ai_.next_length);
    archive.sync("ai_rate", ai_.rate);
    archive.sync("ai_bits", ai_.bits);
    archive.sync("ai_remainder", ai_.remainder);
    archive.sync("ai_left", ai_.left);
    archive.sync("ai_right", ai_.right);
    archive.sync("ai_enabled", ai_.enabled);
    archive.sync("ai_carry", ai_.carry);
    archive.sync_array("pi", std::span(pi_));
    archive.sync("pi_address", pi_address_);
    archive.sync("pi_latch", pi_latch_);
    archive.sync_array("ri", std::span(ri_));
    archive.sync_array("si", std::span(si_));
    archive.sync("remaining", pi_remaining_);
    archive.sync("block", pi_count_);
    archive.sync("first", pi_first_);
    archive.sync("burst", pi_burst_);
    archive.sync("pi_to_ram", pi_to_ram_);
    archive.sync("si_to_ram", si_to_ram_);
    archive.sync("sp_to_ram", sp_to_ram_);
    archive.sync_array("viewer", std::span(viewer_));
    if (archive.is_reading()) {
      message_size_ = 0;
      renderer_.bind(ram_, hidden_);
      map_ram();
    }
  });
}

} // namespace vitrine::cores::n64
