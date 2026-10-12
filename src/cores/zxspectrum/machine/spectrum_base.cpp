// SPDX-License-Identifier: MIT AND GPL-3.0-or-later
// Copyright (c) BizHawk team
// Derived from: BizHawk src/BizHawk.Emulation.Cores/Computers/SinclairSpectrum/Machine/SpectrumBase*.cs,
//               Machine/CPUMonitor.cs, Hardware/SoundOuput/AY38912.cs (port decoding)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#include "cores/zxspectrum/machine/spectrum_base.h"

#include <algorithm>

namespace vitrine::cores::zx {

SpectrumBase::SpectrumBase(const MachineConfig& config) : config_(config), cpu_(CpuLink{this}) {
  ula_ = std::make_unique<Ula>(*this, config.type, config.border);
  synth_.set_rates(ula_->clock_speed, emu::kAudioSampleRate);
  for (int i = 0; i < 3; ++i) {
    joysticks_.emplace_back(config.joysticks[static_cast<std::size_t>(i)], i + 1);
  }
  if (config.type != MachineType::ZX16 && config.type != MachineType::ZX48) {
    // The AY runs at half the CPU clock (1.7734 MHz on the 128s, 1.792 MHz on the Pentagon).
    ay_.emplace();
    ay_->init(ula_->clock_speed / 2, ula_->clock_speed, ula_->frame_length());
  }
  tape_ = std::make_unique<Datacorder>(*this, config.auto_load_tape);
  auto cycles = [this] { return cpu_.TotalExecutedCycles; };
  if (config.type == MachineType::ZX128Plus3) {
    disk_ = std::make_unique<Plus3Disk>(cycles, ula_->clock_speed);
  } else if (config.type == MachineType::Pentagon128) {
    disk_ = std::make_unique<BetaDisk>(cycles, ula_->clock_speed, config.pentagon_525_drive);
  }
}

void SpectrumBase::set_volumes(int ear, int tape, int ay) {
  beeper_.set_volume(ear);
  tape_beeper_.set_volume(tape);
  if (ay_) {
    ay_->set_volume(ay);
  }
}

void SpectrumBase::set_ay_pan(devices::Ay3891x::Pan pan) {
  if (ay_) {
    ay_->set_pan(pan);
  }
}

// ---- the frame ----

void SpectrumBase::execute_frame(const emu::InputFrame& input, const Controls& controls) {
  ula_->frame_end = false;
  ula_->ula_cycle_counter = current_frame_cycle();
  input_read_ = false;
  poll_input(input, controls);
  const bool tape_allowed = disk_ == nullptr || !disk_->loaded();
  for (;;) {
    execute_cycle();
    if (tape_->playing() && tape_allowed) {
      tape_->tape_cycle();
    }
    if (ula_->frame_end) {
      break;
    }
  }
  overflow_ = static_cast<int>(current_frame_cycle()) - ula_->frame_length();
  last_frame_start_cpu_tick_ = cpu_.TotalExecutedCycles - overflow_;
  ula_->last_tstate = 0;
  if (ay_) {
    ay_->end_frame(synth_);
  }
  audio_ = synth_.end_frame(static_cast<std::uint32_t>(ula_->frame_length()));
  ++frame_count;
  if (tape_allowed) {
    tape_->end_frame();
  }
}

// CPUMonitor.ExecuteCycle: the ULA's cycle, then contention for the CPU's next cycle, then the CPU.
void SpectrumBase::execute_cycle() {
  ula_->cycle_clock(cpu_.TotalExecutedCycles);
  // +2A/+3 contention follows MREQ (MEMRQ by the bus pointer); the others the address bus.
  const bool plus3 = config_.type == MachineType::ZX128Plus2a || config_.type == MachineType::ZX128Plus3;
  const std::uint16_t busrq = plus3 ? cpu_.MEMRQ[static_cast<std::size_t>(cpu_.bus_pntr)]
                                    : cpu_.BUSRQ[static_cast<std::size_t>(cpu_.mem_pntr)];
  if (busrq > 0) {
    // Only I/O codes are >= BIO1 (100); memory codes are register numbers.
    if (!(busrq >= Cpu::BIO1 && check_io(busrq))) {
      const std::uint16_t addr = busrq_address(busrq);
      if (page_contended[addr >> 14]) {
        const int cont = ula_->contention_value(static_cast<int>(current_frame_cycle()));
        if (cont > 0) {
          cpu_.TotalExecutedCycles += cont;
          next_mem_read_contended = true;
        }
      }
    }
  }
  cpu_.ExecuteOne();
}

std::uint16_t SpectrumBase::busrq_address(std::uint16_t busrq) const {
  const auto& r = cpu_.Regs;
  auto pair = [&](std::uint16_t lo, std::uint16_t hi) { return static_cast<std::uint16_t>(r[lo] | (r[hi] << 8)); };
  switch (busrq) {
  case Cpu::PCh: return pair(Cpu::PCl, Cpu::PCh);
  case Cpu::SPh: return pair(Cpu::SPl, Cpu::SPh);
  case Cpu::A: return pair(Cpu::F, Cpu::A);
  case Cpu::B: return pair(Cpu::C, Cpu::B);
  case Cpu::D: return pair(Cpu::E, Cpu::D);
  case Cpu::H: return pair(Cpu::L, Cpu::H);
  case Cpu::W: return pair(Cpu::Z, Cpu::W);
  case Cpu::Ixh: return pair(Cpu::Ixl, Cpu::Ixh);
  case Cpu::Iyh: return pair(Cpu::Iyl, Cpu::Iyh);
  case Cpu::I: return pair(Cpu::R, Cpu::I);
  case Cpu::BIO1:
  case Cpu::BIO2:
  case Cpu::BIO3:
  case Cpu::BIO4: return pair(Cpu::C, Cpu::B);
  case Cpu::WIO1:
  case Cpu::WIO2:
  case Cpu::WIO3:
  case Cpu::WIO4: return pair(Cpu::Z, Cpu::W);
  default: return 0;
  }
}

bool SpectrumBase::check_io(std::uint16_t busrq) {
  int t = 0;
  switch (busrq) {
  case Cpu::BIO1:
  case Cpu::WIO1: t = 1; break;
  case Cpu::BIO2:
  case Cpu::WIO2: t = 2; break;
  case Cpu::BIO3:
  case Cpu::WIO3: t = 3; break;
  case Cpu::BIO4:
  case Cpu::WIO4: t = 4; break;
  default: return false;
  }
  last_port_addr = busrq_address(busrq);
  if (io_cycle_contended(t)) {
    cpu_.TotalExecutedCycles += ula_->contention_value(static_cast<int>(current_frame_cycle()));
  }
  return true;
}

// The I/O contention patterns: high byte &40-&7F (or a contended bank at &C000 on the 128) and
// the low bit decide which T-states of the access are contended.
bool SpectrumBase::io_cycle_contended(int t) const {
  const bool low_bit_set = (last_port_addr & 0x0001) != 0;
  bool high_407f = false;
  switch (config_.type) {
  case MachineType::ZX16:
  case MachineType::ZX48: high_407f = (last_port_addr & 0xC000) == 0x4000; break;
  case MachineType::ZX128:
  case MachineType::ZX128Plus2:
    high_407f = (last_port_addr & 0xC000) == 0x4000 || ((last_port_addr & 0xC000) == 0xC000 && contended_bank_paged());
    break;
  default:
    // +2A/+3: the ULA contends only while MREQ is active, which it isn't during I/O. Pentagon: none.
    return false;
  }
  if (high_407f) {
    return low_bit_set ? (t >= 1 && t <= 4)  // C:1, C:1, C:1, C:1
                       : (t == 1 || t == 2); // C:1, C:3
  }
  return !low_bit_set && t == 2;  // N:1, C:3 (low bit set: N:4)
}

void SpectrumBase::poll_input(const emu::InputFrame& in, const Controls& c) {
  for (std::size_t i = 0; i < Keyboard::kMatrix.size(); ++i) {
    const bool now = c.matrix[i] >= 0 && in.pressed(static_cast<std::size_t>(c.matrix[i]));
    if (now != keyboard_.key(static_cast<int>(i))) {
      keyboard_.set_key(static_cast<int>(i), now);
    }
  }
  for (const auto& [index, name] : c.extended) {
    if (in.pressed(static_cast<std::size_t>(index))) {
      keyboard_.press_extended(name);
    }
  }
  for (std::size_t j = 0; j < joysticks_.size(); ++j) {
    auto& joy = joysticks_[j];
    for (std::size_t b = 0; b < joy.buttons().size(); ++b) {
      const int index = c.joystick[j][b];
      const bool now = index >= 0 && in.pressed(static_cast<std::size_t>(index));
      if (now != joy.get(b, keyboard_)) {
        joy.set(b, now, keyboard_);
      }
    }
  }

  // One-shot controls act on the press.
  auto edge = [&](int index, std::size_t slot) {
    const bool now = index >= 0 && in.pressed(static_cast<std::size_t>(index));
    const bool fire = now && !pressed_[slot];
    pressed_[slot] = now;
    return fire;
  };
  if (edge(c.play, 0)) {
    tape_->play();
  }
  if (edge(c.stop, 1)) {
    tape_->stop();
  }
  if (edge(c.rtz, 2)) {
    tape_->rewind();
  }
  if (edge(c.next_block, 3)) {
    tape_->skip_block(true);
  }
  if (edge(c.prev_block, 4)) {
    tape_->skip_block(false);
  }
  if (edge(c.tape_status, 5) && tape_->loaded()) {
    const auto& d = tape_->deck();
    message("Tape: block " + std::to_string(d.current_block() + 1) + " of " + std::to_string(d.blocks().size()) +
            (d.playing() ? ", playing" : ", stopped"));
  }
  if (edge(c.power, 6)) {
    hard_reset();
  }
  if (edge(c.reset, 7)) {
    soft_reset();
  }
  if (edge(c.disk_status, 8) && disk_ != nullptr) {
    message(disk_->loaded() ? (disk_->motor() ? "Disk: motor on" : "Disk: motor off") : "Disk: no disk");
  }
}

// ---- resets ----

void SpectrumBase::zero_ram() {
  for (auto& bank : ram) {
    bank.fill(0);
  }
}

void SpectrumBase::reset_cpu(bool full) {
  // ZXHawk sets the registers but does not reset the Z80 itself.
  cpu_.RegPC = 0;
  cpu_.set_reg16(Cpu::SPl, Cpu::SPh, 0xFFFF);
  cpu_.set_reg16(Cpu::F, Cpu::A, 0xFFFF);
  cpu_.set_reg16(Cpu::F_s, Cpu::A_s, 0xFFFF);
  if (full) {
    cpu_.set_reg16(Cpu::Iyl, Cpu::Iyh, 0);
    cpu_.set_reg16(Cpu::Ixl, Cpu::Ixh, 0);
    cpu_.set_reg16(Cpu::C, Cpu::B, 0);
    cpu_.set_reg16(Cpu::E, Cpu::D, 0);
    cpu_.set_reg16(Cpu::L, Cpu::H, 0);
    cpu_.set_reg16(Cpu::C_s, Cpu::B_s, 0);
    cpu_.set_reg16(Cpu::E_s, Cpu::D_s, 0);
    cpu_.set_reg16(Cpu::L_s, Cpu::H_s, 0);
  }
  cpu_.Regs[Cpu::I] = 0;
  cpu_.Regs[Cpu::R] = 0;
}

void SpectrumBase::hard_reset() {
  rom_paged = 0;
  special_paging_mode = false;
  paging_disabled = false;
  ram_paged = 0;
  reset_cpu(true);
  tape_->reset();
  if (ay_) {
    ay_->reset();
  }
  zero_ram();
  rebuild_memory_map();
}

void SpectrumBase::soft_reset() {
  rom_paged = 0;
  special_paging_mode = false;
  paging_disabled = false;
  ram_paged = 0;
  reset_cpu(false);
  tape_->reset();
  if (ay_) {
    ay_->reset();
  }
  zero_ram();
  rebuild_memory_map();
}

// ---- memory map ----

void SpectrumBase::rebuild_memory_map() {
  read_map_.fill(nullptr);
  write_map_.fill(nullptr);
  write_map_valid_ = false;
  rebuild_page_contention();
}

void SpectrumBase::rebuild_page_contention() {
  page_contended[0] = is_contended(0x0000);
  page_contended[1] = is_contended(0x4000);
  page_contended[2] = is_contended(0x8000);
  page_contended[3] = is_contended(0xC000);
}

// ---- ports ----

void SpectrumBase::ula_out(std::uint16_t port, std::uint8_t value) {
  // Bit 4 EAR (the beeper), bit 3 MIC, bits 0-2 the border.
  if (ula_->border_color != (value & BORDER_BIT)) {
    ula_->border_color = value & BORDER_BIT;
  }
  beeper_.set_level(synth_, static_cast<std::uint32_t>(current_frame_cycle()), (value & EAR_BIT) != 0);
  tape_->write_port(port, value);
}

bool SpectrumBase::ay_read_port(std::uint16_t port, int& value) {
  // |11-- ---- ---- --0-| IN: the selected register
  if ((port & 0x0002) == 0 && (port >> 14) == 3) {
    value = ay_->read();
    return true;
  }
  return false;
}

bool SpectrumBase::ay_write_port(std::uint16_t port, std::uint8_t value) {
  if ((port & 0x0002) != 0) {
    return false;
  }
  if ((port >> 14) == 3) {  // |11-- ---- ---- --0-| register select
    ay_->select_register(value & 0x0F);
    return true;
  }
  if ((port >> 14) == 2) {  // |10-- ---- ---- --0-| write (output up to now with the old value first)
    ay_->update(synth_, static_cast<int>(current_frame_cycle()));
    ay_->write(value);
    return true;
  }
  return false;
}

const Joystick* SpectrumBase::kempston() const {
  for (const auto& j : joysticks_) {
    if (j.type() == JoystickType::Kempston) {
      return &j;
    }
  }
  return nullptr;
}

// ---- state ----

void SpectrumBase::sync_state(emu::StateArchive& ar) {
  ar.section("ZXMachine", 1, [&] {
    ar.sync("overflow", overflow_);
    ar.sync("frame_count", frame_count);
    ar.sync("input_read", input_read_);
    ar.sync("last_frame_start_cpu_tick", last_frame_start_cpu_tick_);
    ar.sync("last_ula_out_byte", last_ula_out_byte);
    for (std::size_t i = 0; i < ram.size(); ++i) {
      ar.sync_array("RAM" + std::to_string(i), std::span(ram[i]));
    }
    ar.sync("rom_paged", rom_paged);
    ar.sync("trdos_paged", trdos_paged);
    ar.sync("shadow_paged", shadow_paged);
    ar.sync("ram_paged", ram_paged);
    ar.sync("paging_disabled", paging_disabled);
    ar.sync("special_paging_mode", special_paging_mode);
    ar.sync("paging_configuration", paging_configuration);
    ar.sync("rom_high", rom_high);
    ar.sync("rom_low", rom_low);
    ar.sync("last_contended_read_byte", last_contended_read_byte);
    ar.sync("last_7ffd", last_7ffd);
    ar.sync("last_fe", last_fe);
    ar.sync("last_1ffd", last_1ffd);
    ar.sync("printer_port_strobe", printer_port_strobe);
    ar.sync_array("pressed", std::span(pressed_));
    keyboard_.sync_state(ar);
    for (std::size_t j = 0; j < joysticks_.size(); ++j) {
      joysticks_[j].sync_state(ar, static_cast<int>(j));
    }
    beeper_.sync_state(ar);
    tape_beeper_.sync_state(ar);
    ula_->sync_state(ar);
    ar.sync("last_port_addr", last_port_addr);
    ar.sync("next_mem_read_contended", next_mem_read_contended);
    if (ay_) {
      ay_->sync_state(ar);
    }
    synth_.sync_state(ar);
    tape_->sync_state(ar);
    if (disk_) {
      disk_->sync_state(ar);
    }
  });
  if (ar.is_reading()) {
    rebuild_memory_map();
  }
}

} // namespace vitrine::cores::zx
