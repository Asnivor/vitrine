// SPDX-License-Identifier: MIT AND GPL-3.0-or-later
// Copyright (c) BizHawk team
// Derived from: BizHawk @ b30494f03b src/BizHawk.Emulation.Cores/Computers/SinclairSpectrum/Machine/SpectrumBase*.cs,
//               Machine/CPUMonitor.cs, Hardware/SoundOuput/AY38912.cs (port decoding)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#include "cores/zxspectrum/machine/spectrum_base.h"

#include "cores/zxspectrum/hardware/cobra_disk.h"
#include "cores/zxspectrum/hardware/hc_disk.h"

#include <algorithm>
#include <utility>

namespace vitrine::cores::zx {

SpectrumBase::SpectrumBase(const MachineConfig& config) : config_(config), cpu_(CpuLink{this}) {
  ula_ = std::make_unique<Ula>(*this, config.type, config.border, config.sixty_hertz);
  ula_->ulaplus = config.ulaplus;
  printed_.reserve(kPrintedRoom);
  flash_load_ = config.flash_load;
  cpu_.Cmos = config.cmos;
  synth_.set_rates(ula_->clock_speed, emu::kAudioSampleRate);
  for (int i = 0; i < 3; ++i) {
    joysticks_.emplace_back(config.joysticks[static_cast<std::size_t>(i)], i + 1);
  }
  traps_fetches_ = config.type == MachineType::Pentagon128 || config.type == MachineType::Scorpion256 ||
                   config.type == MachineType::Kay1024 || config.type == MachineType::Profi || config.type == MachineType::Hobbit ||
                   config.type == MachineType::Elwro800 || is_atm(config.type);
  hears_interrupts_ = config.type == MachineType::InvesPlus || config.type == MachineType::Elwro800 || is_atm(config.type);
  const bool own_ay = config.type != MachineType::ZX16 && config.type != MachineType::ZX48 &&
                      config.type != MachineType::TimexTC2048 && !is_clone48(config.type);
  if (own_ay || config.ay_interface != AyInterface::None) {
    // The AY runs at half the CPU clock (1.7734 MHz on the 128s, 1.792 MHz on the Pentagon, the Melodik's on a 48K
    // 1.75 MHz); the Fuller Box's at 1.6375 MHz (Fuse's).
    ay_.emplace();
    if (config.ym) {
      ay_->set_variant(devices::Ay3891x::Variant::YM2149);  // (its DAC, and registers read back as written)
    }
    ay_clock_hz_ = !own_ay && config.ay_interface == AyInterface::Fuller
                       ? 1'637'500
                       : ula_->clock_speed / (is_atm(config.type) ? 4 : 2);
    ay_->init(ay_clock_hz_, ula_->clock_speed, ula_->frame_length());
    if (config.printer && own_ay && !is_atm(config.type) && config.interface1_rom.empty()) {
      // a serial printer on the RS232 port at the ROM's default rate: its DTR (port A bit 6, in) low, ready
      serial_printer_ = std::make_unique<devices::SerialPrinter>(ula_->clock_speed, 9600);
      ay_->port_a_input = [] { return std::uint8_t{0xBF}; };
    }
    if (config.turbosound && own_ay) {
      ay2_.emplace();
      if (config.ym) {
        ay2_->set_variant(devices::Ay3891x::Variant::YM2149);
      }
      ay2_->init(ay_clock_hz_, ula_->clock_speed, ula_->frame_length());
    }
  }
  tape_ = std::make_unique<Datacorder>(*this, config.auto_load_tape);
  tape_->set_accelerate(config.accelerate_loaders);
  auto cycles = [this] { return cpu_.TotalExecutedCycles; };
  if (config.type == MachineType::ZX128Plus3) {
    disk_ = std::make_unique<Plus3Disk>(cycles, ula_->clock_speed, config.plus3_35_drive);
  } else if (config.type == MachineType::Elwro800) {
    disk_ = std::make_unique<ElwroDisk>(cycles, ula_->clock_speed);
  } else if (config.hc_interface) {
    disk_ = std::make_unique<HcDisk>(cycles, ula_->clock_speed);
  } else if (config.type == MachineType::Cobra) {
    disk_ = std::make_unique<CobraDisk>(cycles, ula_->clock_speed);
  } else if (config.type == MachineType::Pentagon128 || config.type == MachineType::Scorpion256 ||
             config.type == MachineType::Kay1024 || config.type == MachineType::Profi || config.type == MachineType::Hobbit || is_atm(config.type)) {
    disk_ = std::make_unique<BetaDisk>(cycles, ula_->clock_speed, config.pentagon_525_drive);
  } else if (!config.beta128_rom.empty()) {
    // the Beta 128 interface: the Pentagon's controller, its ROM paged by the interface's own logic
    disk_ = std::make_unique<BetaDisk>(cycles, ula_->clock_speed, config.pentagon_525_drive);
    beta128_ = true;
    beta128_rom_ = config.beta128_rom;
    beta128_rom_.resize(0x4000, 0xFF);
  }
  if (config.disk_interface != DiskInterface::None) {
    const auto kind = config.disk_interface == DiskInterface::PlusD      ? MgtInterface::Kind::PlusD
                      : config.disk_interface == DiskInterface::Disciple   ? MgtInterface::Kind::Disciple
                      : config.disk_interface == DiskInterface::Didaktik80 ||
                              config.disk_interface == DiskInterface::Didaktik80Mdos2
                          ? MgtInterface::Kind::Didaktik
                          : MgtInterface::Kind::Opus;
    mgt_ = std::make_unique<MgtInterface>(kind, cycles, ula_->clock_speed, config.disk_interface_rom,
                                          config.disk_interface == DiskInterface::Didaktik80Mdos2);
    opus_ = kind == MgtInterface::Kind::Opus;
    fdc_nmi_ = opus_ || kind == MgtInterface::Kind::Didaktik;
  }
  if (!config.interface1_rom.empty()) {
    // (with the Interface 1 the printer hangs off its RS232 port)
    if1_ = std::make_unique<Interface1>(config.interface1_rom, config.printer, config.hc_interface);
  }
  if (!config.multiface_rom.empty()) {
    mf_ = std::make_unique<Multiface>(config.multiface, config.multiface_rom, config.multiface_switch);
  }
  if (!config.currah_rom.empty() && !config.sp0256_rom.empty()) {
    speech_ = std::make_unique<CurrahSpeech>(config.currah_rom, config.sp0256_rom, ula_->clock_speed);
  }
  if (config.zx_printer) {
    zxp_ = std::make_unique<devices::ZxPrinter>(ula_->frame_length());
    // The Spectrum's CHARS system variable at &5C36/&5C37; &3C00 is the ROM's character set if it is unset.
    zxp_->set_character_source(
        [this] {
          const std::uint16_t chars =
              static_cast<std::uint16_t>(peek_memory(0x5C36) | (static_cast<std::uint16_t>(peek_memory(0x5C37)) << 8));
          return chars != 0 ? chars : static_cast<std::uint16_t>(0x3C00);
        },
        [this](std::uint16_t address) { return peek_memory(address); });
  }
  interfaces_ = mgt_ != nullptr || if1_ != nullptr || beta128_ || mf_ != nullptr || speech_ != nullptr;
  fitted_interfaces_ = interfaces_;
}

// The Beta 128's paging (as the Pentagon's): an opcode fetch from &3D00-&3DFF pages TR-DOS in, on a 128 or +2 only
// while the 48 BASIC ROM is selected; one from RAM pages it out.
void SpectrumBase::beta128_fetch(std::uint16_t addr) {
  if (!trdos_paged) {
    const bool basic48 = config_.type == MachineType::ZX16 || config_.type == MachineType::ZX48 || rom_paged == 1;
    if (basic48 && addr >= 0x3D00 && addr <= 0x3DFF) {
      trdos_paged = true;
    }
  } else if (addr >= 0x4000) {
    trdos_paged = false;
  }
}

std::uint8_t SpectrumBase::read_with_interface(std::uint16_t addr) {
  if (zxc_ != nullptr && addr < 0x4000) [[unlikely]] {
    // a ZXC cartridge decodes every access to the ROM area, whoever answers it (its latch changes after the access)
    const auto v = read_interfaces(addr);
    zxc_->access(addr, cpu_.TotalExecutedCycles);
    return v;
  }
  return read_interfaces(addr);
}

std::uint8_t SpectrumBase::read_interfaces(std::uint16_t addr) {
  // (the interfaces page in on opcode fetches: OnExecFetch, before the fetch's read; the Opus after it)
  if (opus_ && mgt_->fetch_pending()) [[unlikely]] {
    const auto v = addr < 0x4000 && mgt_->paged() ? mgt_->read(addr)
                   : read_map_[0] == nullptr     ? read_memory(addr)
                                                 : read_map_[addr >> 14][addr & 0x3FFF];
    mgt_->after_fetch();
    return v;
  }
  if (addr < 0x4000 && mf_ != nullptr && mf_->paged()) [[unlikely]] {
    return mf_->read(addr);  // (over the others: its ROM pages in at their &0066 too)
  }
  if (addr < 0x4000 && speech_ != nullptr && speech_->paged()) [[unlikely]] {
    return speech_->read(addr, speech_cycle(), synth_);
  }
  if (fdc_nmi_ && !opus_ && mgt_->rst0_now()) [[unlikely]] {
    return 0xC7;  // the Didaktik's snapshot button: the NMI's fetch from &0066 reads RST 0
  }
  if (addr < 0x4000 && mgt_ != nullptr && mgt_->paged()) {
    return mgt_->read(addr);
  }
  if (addr < 0x4000 && if1_ != nullptr && if1_->paged()) {
    return if1_->read(addr);
  }
  if (addr < 0x4000 && beta128_ && trdos_paged) {
    return beta128_rom_[addr];
  }
  if (addr < 0x4000 && zxc_ != nullptr && zxc_->paged()) {
    return zxc_->read(addr, cpu_.TotalExecutedCycles);  // (in the machine's ROM's place)
  }
  return read_map_[0] == nullptr ? read_memory(addr) : read_map_[addr >> 14][addr & 0x3FFF];
}

void SpectrumBase::set_volumes(int ear, int tape, int ay) {
  beeper_.set_volume(ear);
  tape_beeper_.set_volume(tape);
  if (ay_) {
    ay_->set_volume(ay);
  }
  if (ay2_) {
    ay2_->set_volume(ay);
  }
}

void SpectrumBase::set_ay_pan(devices::Ay3891x::Pan pan) {
  if (ay_) {
    ay_->set_pan(pan);
  }
  if (ay2_) {
    ay2_->set_pan(pan);
  }
}

// ---- the frame ----

void SpectrumBase::execute_frame(const emu::InputFrame& input, const Controls& controls) {
  chip_log.clear();
  printed_.clear();
  if (if1_ != nullptr) {
    if1_->clear_printed();
  }
  if (serial_printer_) {
    serial_printer_->clear_printed();
  }
  if (mgt_ != nullptr) {
    mgt_->clear_printed();
  }
  if (zxp_ != nullptr) {
    zxp_->clear_printed();
  }
  const auto frame_start = last_frame_start_cpu_tick_;
  ula_->frame_end = false;
  ula_->ula_cycle_counter = current_frame_cycle();
  input_read_ = false;
  if (rzx_mode != RzxMode::Playing) {
    poll_input(input, controls);
  }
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
  if (rzx_forced) {
    // the recording's interrupt ended the frame, as if the ULA had raised it here
    rzx_forced = false;
    last_frame_start_cpu_tick_ = cpu_.TotalExecutedCycles - (ula_->frame_length() + ula_->interrupt_start_time);
  } else if (rzx_mode == RzxMode::Recording && rzx_rec_started) {
    rzx_split_pending = true;
    rzx_late_pending = false;
  } else if (rzx_mode == RzxMode::Off) {
    cpu_.FetchCount = 0;
  }
  overflow_ = static_cast<int>(current_frame_cycle()) - ula_->frame_length();
  last_frame_start_cpu_tick_ = cpu_.TotalExecutedCycles - overflow_;
  chip_log_frame_cycles = static_cast<std::uint32_t>(last_frame_start_cpu_tick_ - frame_start);
  ula_->start_frame();
  if (ay2_) {
    ay2_->end_frame(synth_);
  }
  if (ay_) {
    ay_->end_frame(synth_);
  }
  if (speech_) {
    speech_->end_frame(ula_->frame_length(), synth_);
  }
  end_model_sound();
  audio_ = synth_.end_frame(static_cast<std::uint32_t>(ula_->frame_length()));
  if (serial_printer_) {
    serial_printer_->advance(cpu_.TotalExecutedCycles);
    const auto& p = serial_printer_->printed();
    const auto n = std::min(p.size(), kPrintedRoom - printed_.size());
    printed_.insert(printed_.end(), p.begin(), p.begin() + static_cast<std::ptrdiff_t>(n));
  }
  if (mgt_ != nullptr) {
    const auto p = mgt_->printed();
    const auto n = std::min(p.size(), kPrintedRoom - printed_.size());
    printed_.insert(printed_.end(), p.begin(), p.begin() + static_cast<std::ptrdiff_t>(n));
  }
  if (if1_ != nullptr) {
    const auto p = if1_->printed();
    const auto n = std::min(p.size(), kPrintedRoom - printed_.size());
    printed_.insert(printed_.end(), p.begin(), p.begin() + static_cast<std::ptrdiff_t>(n));
  }
  ++frame_count;
  if (tape_allowed) {
    tape_->end_frame();
  }
  if (disk_) {
    disk_->end_frame();
  }
  if (mgt_) {
    mgt_->catch_up();
  }
}

// CPUMonitor.ExecuteCycle: the ULA's cycle, then contention for the CPU's next cycle, then the CPU.
void SpectrumBase::execute_cycle() {
  ula_->cycle_clock(cpu_.TotalExecutedCycles);
  // +2A/+3 and Didaktik M contention follows MREQ (MEMRQ by the bus pointer); the others the address bus.
  const bool by_mreq = config_.type == MachineType::ZX128Plus2a || config_.type == MachineType::ZX128Plus3 ||
                       is_didaktik_m(config_.type);
  const std::uint16_t busrq = by_mreq ? cpu_.MEMRQ[static_cast<std::size_t>(cpu_.bus_pntr)]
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
  const bool was_halted = cpu_.halted;
  const auto fetches = cpu_.FetchCount;
  cpu_.ExecuteOne();
  cpu_.TotalExecutedCycles += extra_clocks_per_cycle_;
  if (was_halted && cpu_.FetchCount != fetches) [[unlikely]] {
    // a halted CPU's NOP: its M1 ends here, at T4, with R stepped
    fetch_count_seen_ = cpu_.FetchCount;
    const auto r = cpu_.Regs[Cpu::R];
    refresh_at(current_frame_cycle() - 1, static_cast<std::uint8_t>((r - 1) & 0x7F));
  }
}

void SpectrumBase::on_opcode_fetch() {
  const auto r = cpu_.Regs[Cpu::R];
  const auto t3 = current_frame_cycle();
  if (exec_fetch_) {
    exec_fetch_ = false;
    fetch_count_seen_ = cpu_.FetchCount + 1;  // (it steps after this fetch)
    refresh_at(t3 + 1, static_cast<std::uint8_t>(r & 0x7F));
  } else if (cpu_.FetchCount != fetch_count_seen_) {
    fetch_count_seen_ = cpu_.FetchCount;  // a prefixed opcode's M1: R has stepped already
    refresh_at(t3 + 1, static_cast<std::uint8_t>((r - 1) & 0x7F));
  }
}

// The refresh half of an M1 (T3-T4) puts IR on the bus with MREQ. With I in contended memory the ULA
// takes it for a CPU access to its own RAM and drives the DRAM's /RAS for it (on the 6C001,
// /RAS = NOR(RASEXT, RASINT), RASEXT = MREQ.A14./A15): snow. See docs/ferranti-ula.md.
void SpectrumBase::refresh_at(std::int64_t t4, std::uint8_t r) {
  if (!ula_->snow || rzx_mode == RzxMode::Playing) {
    return;
  }
  const std::uint8_t i = static_cast<std::uint8_t>(cpu_.Regs[Cpu::I]);
  int page = -1;  // -1: the screen's own bank
  switch (config_.type) {
  case MachineType::ZX16:
  case MachineType::ZX48:
  case MachineType::DidaktikGama:
    if ((i & 0xC0) != 0x40) {
      return;
    }
    break;
  case MachineType::ZX128:
  case MachineType::ZX128Plus2:
    if ((i & 0xC0) == 0x40) {
      break;
    }
    if ((i & 0xC0) != 0xC0 || !contended_bank_paged()) {
      return;
    }
    // a contended bank at &C000: the RAS lands in that bank's pair of the four (1/3 or 5/7)
    page = static_cast<int>(snow_bank_for_c000());
    break;
  default:
    return;  // the +2A/+3, Pentagon and Scorpion don't snow (nor, as far as is known, do the clones' own ULAs)
  }
  ula_->refresh_cycle(static_cast<int>(t4), r, page);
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

bool SpectrumBase::io_cycle_contended(int t) const { return ((io_contention_mask(last_port_addr) >> t) & 1) != 0; }

// The I/O contention patterns: high byte &40-&7F (or a contended bank at &C000 on the 128) and
// the low bit decide which T-states of the access are contended.
int SpectrumBase::io_contention_mask(std::uint16_t port) const {
  bool low_bit_set = (port & 0x0001) != 0;
  bool high_407f = false;
  switch (config_.type) {
  case MachineType::ZX16:
  case MachineType::ZX48:
  case MachineType::TK90X:
  case MachineType::TK95:
  case MachineType::DidaktikGama:
    high_407f = (port & 0xC000) == 0x4000;
    // The ULA's clock-stopping gate has no A0 term (the 6C001 drawing); on Issue 3 and later boards
    // TR6 holds the ULA's /IORQ high when A0 is high. Without it, an odd port stalls as an even one.
    if (config_.no_spider_mod) {
      low_bit_set = false;
    }
    break;
  case MachineType::ZX128:
  case MachineType::ZX128Plus2:
    high_407f = (port & 0xC000) == 0x4000 || ((port & 0xC000) == 0xC000 && contended_bank_paged());
    break;
  case MachineType::TimexTC2048:
  case MachineType::TimexTC2068:
  case MachineType::TimexTS2068:
    // The SCLD's own ports: &FE, &FF and &F4 (Fuse's tc2048_port_from_ula)
    high_407f = (port & 0xC000) == 0x4000;
    low_bit_set = (port & 0xFF) != 0xFE && (port & 0xFF) != 0xFF && (port & 0xFF) != 0xF4;
    break;
  case MachineType::DidaktikM:
  case MachineType::DidaktikKompakt: return low_bit_set ? 0 : 0b00010;  // its own port waits for the same slot
  case MachineType::PevmByte:
    // its gate looks at the address and /MREQ alone, so each of the four T-states can be held
    return (port & 0xC000) == 0x4000 ? 0b11110 : 0;
  default:
    // +2A/+3: the ULA contends only while MREQ is active, which it isn't during I/O. Pentagon, Scorpion, Inves: none.
    return 0;
  }
  if (high_407f) {
    return low_bit_set ? 0b11110  // C:1, C:1, C:1, C:1
                       : 0b00110; // C:1, C:3
  }
  return low_bit_set ? 0 : 0b00100;  // N:1, C:3 (low bit set: N:4)
}

void SpectrumBase::poll_input(const emu::InputFrame& in, const Controls& c) {
  for (std::size_t i = 0; i < Keyboard::kMatrix.size(); ++i) {
    const bool now = c.matrix[i] >= 0 && in.pressed(static_cast<std::size_t>(c.matrix[i]));
    if (now != keyboard_.key(static_cast<int>(i))) {
      keyboard_.set_key(static_cast<int>(i), now);
    }
  }
  start_extended_keys();
  for (const auto& [index, name] : c.extended) {
    if (in.pressed(static_cast<std::size_t>(index))) {
      press_extended_key(name);
    }
  }
  finish_extended_keys();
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

  if (kempston_mouse && c.mouse_x >= 0) {
    // the Kempston mouse's counters move by the frame's movement (the axis's Y counts down the screen, the
    // mouse's up), and its buttons read 0 while pressed
    mouse_x_ = static_cast<std::uint8_t>(mouse_x_ + in.axis(static_cast<std::size_t>(c.mouse_x)));
    mouse_y_ = static_cast<std::uint8_t>(mouse_y_ - in.axis(static_cast<std::size_t>(c.mouse_y)));
    mouse_buttons_ = 0xFF;
    for (std::size_t b = 0; b < 3; ++b) {
      if (c.mouse_buttons[b] >= 0 && in.pressed(static_cast<std::size_t>(c.mouse_buttons[b]))) {
        mouse_buttons_ &= static_cast<std::uint8_t>(~(b == 0 ? 0x02 : b == 1 ? 0x01 : 0x04));  // left, right, middle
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
  if (edge(c.record, 15)) {
    tape_->record();  // RECORD with PLAY: what the machine SAVEs goes onto the tape (decision 20)
    message("Tape: recording");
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
    reset_line();
    hard_reset();
    rzx_reset();
  }
  if (edge(c.reset, 7)) {
    reset_line();
    soft_reset();
    rzx_reset();
  }
  if (edge(c.disk_status, 8) && disk_ != nullptr) {
    message(disk_->loaded() ? (disk_->motor() ? "Disk: motor on" : "Disk: motor off") : "Disk: no disk");
  }
}

// ---- resets ----

// ZXHawk's resets set the registers and the 128's paging, but not the Z80 itself, the +2A/+3 latches
// or the disk controller. A game leaving the Z80 halted with interrupts on (Robocop on the +3), or a
// +3 ROM or the shadow screen paged in, came back from a reset to a black screen.
void SpectrumBase::reset_line() {
  cpu_.ResetLine();
  ula_->ulaplus_reset(false);  // the mode off; the palette kept
  shadow_paged = false;
  rom_low = false;
  rom_high = false;
  paging_configuration = 0;
  trdos_paged = dos_at_reset();
  last_7ffd = 0;
  last_1ffd = 0;
  printer_port_strobe = false;
  if (disk_ != nullptr) {
    disk_->reset();
  }
  if (mgt_ != nullptr) {
    mgt_->reset();
  }
  if (if1_ != nullptr) {
    if1_->reset();
  }
  if (mf_ != nullptr) {
    mf_->reset();
  }
  if (speech_ != nullptr) {
    speech_->reset();
  }
  if (zxp_ != nullptr) {
    zxp_->reset(cpu_.TotalExecutedCycles);
  }
  if (zxc_ != nullptr) {
    zxc_->reset();
  }
}

void SpectrumBase::zero_ram() {
  for (auto& bank : ram) {
    bank.fill(0);
  }
  for (auto& bank : ram_extended) {
    bank.fill(0);
  }
}

void SpectrumBase::reset_cpu(bool full) {
  // ZXHawk sets the registers but does not reset the Z80 itself (the Reset and Power buttons do, above).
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
  ula_->ulaplus_reset(true);
  rom_paged = 0;
  special_paging_mode = false;
  paging_disabled = false;
  ram_paged = 0;
  reset_cpu(true);
  tape_->reset();
  if (ay_) {
    ay_->reset();
  }
  if (ay2_) {
    ay2_->reset();
  }
  ay_active_ = 0;
  trdos_paged = dos_at_reset();
  zero_ram();
  if (mf_ != nullptr) {
    mf_->clear_ram();
  }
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
  if (ay2_) {
    ay2_->reset();
  }
  ay_active_ = 0;
  trdos_paged = dos_at_reset();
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
    value = active_ay().read();
    return true;
  }
  return false;
}

bool SpectrumBase::ay_write_port(std::uint16_t port, std::uint8_t value) {
  if ((port & 0x0002) != 0) {
    return false;
  }
  if ((port >> 14) == 3) {  // |11-- ---- ---- --0-| register select
    if (ay2_ && value >= 0xFE) {
      ay_active_ = value == 0xFF ? 0 : 1;  // TurboSound: &FF the first chip, &FE the second
      return true;
    }
    active_ay().select_register(value & 0x0F);
    return true;
  }
  if ((port >> 14) == 2) {  // |10-- ---- ---- --0-| write
    ay_data_write(value);
    return true;
  }
  return false;
}

void SpectrumBase::ay_data_write(std::uint8_t value) {
  if (ay_active_ != 0 && ay2_) {
    ay2_->update(synth_, static_cast<int>(current_frame_cycle()));
    ay2_->write(value);  // (the second chip: not in the VGM log, which has the first)
    return;
  }
  ay_->update(synth_, static_cast<int>(current_frame_cycle()));  // (output up to now with the old value first)
  if (serial_printer_ && ay_->selected_register() == 14) {
    serial_printer_->line(cpu_.TotalExecutedCycles, (value & 0x08) != 0);  // TXD
  }
  if (chip_logging && chip_log.size() < chip_log.capacity()) {
    chip_log.push_back({static_cast<std::uint32_t>(std::max<std::int64_t>(current_frame_cycle(), 0)),
                        emu::SoundChipLog::Kind::Ay, static_cast<std::uint8_t>(ay_->selected_register()), value});
  }
  ay_->write(value);
}

bool SpectrumBase::ay_interface_read(std::uint16_t port, std::uint8_t& value) {
  if (!ay_) {
    return false;
  }
  if (config_.ay_interface == AyInterface::Fuller) {
    if ((port & 0xFF) != 0x3F) {
      return false;
    }
    value = static_cast<std::uint8_t>(ay_->read());  // (&3F: the selected register)
    return true;
  }
  int v = 0xFF;
  if (!ay_read_port(port, v)) {
    return false;
  }
  value = static_cast<std::uint8_t>(v);
  return true;
}

bool SpectrumBase::ay_interface_write(std::uint16_t port, std::uint8_t value) {
  if (!ay_) {
    return false;
  }
  if (config_.ay_interface == AyInterface::Fuller) {
    if ((port & 0xFF) == 0x3F) {
      ay_->select_register(value & 0x0F);
      return true;
    }
    if ((port & 0xFF) == 0x5F) {
      ay_data_write(value);
      return true;
    }
    return false;
  }
  return ay_write_port(port, value);
}

const Joystick* SpectrumBase::kempston() const {
  for (const auto& j : joysticks_) {
    if (j.type() == JoystickType::Kempston) {
      return &j;
    }
  }
  return nullptr;
}

// ---- snapshots ----

void SpectrumBase::apply_snapshot(const Snapshot& s) {
  const auto t = config_.type;
  const bool is48 = is_48k_layout(t);
  const bool plus2a = t == MachineType::ZX128Plus2a || t == MachineType::ZX128Plus3;
  if (s.is_128() && is48) {
    throw std::runtime_error("this is a 128K snapshot: choose a 128K model");
  }
  if (t == MachineType::ZX16 && (s.banks[2] || s.banks[0])) {
    throw std::runtime_error("this is a 48K snapshot: choose the 48K model");
  }
  const bool timex_2068 = t == MachineType::TimexTC2068 || t == MachineType::TimexTS2068;
  const bool from_2068 = s.timex == Snapshot::Timex::TC2068 || s.timex == Snapshot::Timex::TS2068;
  // (a cartridge that replaces the HOME ROM makes a 2068 a Spectrum)
  const bool own_rom = timex_2068 && dock()->chunk(TimexDock::Bank::Home, 0) == nullptr;
  if (own_rom != from_2068 && !(timex_2068 && from_2068)) {
    throw std::runtime_error(own_rom ? "this is a Spectrum snapshot: the 2068's ROM is not the Spectrum's"
                                        : "this is a Timex 2068 snapshot: choose the TC2068 or TS2068");
  }
  hard_reset();
  prepare_for_snapshot();
  // memory: on a 48K, banks 5, 2, 0 (the 128's numbering) are its RAM at &4000, &8000, &C000
  for (std::size_t b = 0; b < 8; ++b) {
    if (!s.banks[b]) {
      continue;
    }
    std::size_t target = b;
    if (is48) {
      target = b == 5 ? 0 : b == 2 ? 1 : 2;
    }
    std::copy_n(s.banks[b]->begin(), std::min<std::size_t>(0x4000, s.banks[b]->size()), ram[target].begin());
  }
  // paging
  if (!is48) {
    const std::uint8_t p7ffd = s.is_128() ? s.port_7ffd : std::uint8_t{0x30};  // a 48K snapshot: 48 BASIC, locked
    ram_paged = p7ffd & 0x07;
    shadow_paged = (p7ffd & 0x08) != 0;
    paging_disabled = (p7ffd & 0x20) != 0;
    last_7ffd = p7ffd;
    if (plus2a) {
      rom_low = (p7ffd & 0x10) != 0;
      if (s.port_1ffd) {
        const auto v = *s.port_1ffd;
        special_paging_mode = (v & 0x01) != 0;
        paging_configuration = (v >> 1) & 0x03;
        rom_high = (v & 0x04) != 0;
        last_1ffd = v;
      } else {
        // From a 128 (or a 48K): its two ROMs are the +2A's editor (0) and 48 BASIC (3).
        rom_high = rom_low;
      }
    } else {
      rom_paged = (p7ffd & 0x10) != 0 ? 1 : 0;
    }
  }
  rebuild_memory_map();
  if (s.timex != Snapshot::Timex::None) {
    restore_timex(s.timex_horizontal_select, s.timex_display_control);
  }
  if (ay_ && s.ay_registers) {
    for (int r = 0; r < 16; ++r) {
      ay_->select_register(r);
      ay_->write((*s.ay_registers)[static_cast<std::size_t>(r)]);
    }
    ay_->select_register(s.ay_selected & 0x0F);
  }
  ula_->border_color = s.border;
  last_fe = s.border;
  if (ula_->ulaplus && s.ulaplus) {
    ula_->ulaplus_restore(s.ulaplus->palette, s.ulaplus->reg, s.ulaplus->on ? 1 : 0);
  }
  if (if1_ != nullptr) {
    if1_->set_paged(s.if1_paged.value_or(false));
  }
  if (mf_ != nullptr) {
    // a snapshot without one leaves the Multiface as at a reset, its RAM as it was
    if (s.multiface) {
      mf_->restore(s.multiface->ram, s.multiface->paged, s.multiface->lockout, !s.multiface->red_disabled,
                   s.port_7ffd, s.port_1ffd.value_or(0));
    } else {
      mf_->reset();
    }
  }
  if (mgt_ != nullptr && mgt_->kind() == MgtInterface::Kind::PlusD && s.plus_d) {
    const auto& p = *s.plus_d;
    mgt_->restore_plus_d({p.paged, p.control, p.track, p.sector, p.data}, p.ram);
  }
  // the CPU: a clean fetch at the snapshot's PC. The cycle count runs on: the frame's timing is
  // measured in it (a snapshot applied mid-session, or an RZX file's next segment).
  const auto cycles = cpu_.TotalExecutedCycles;
  cpu_.Reset();
  cpu_.DiscardResetSequence();
  cpu_.TotalExecutedCycles = cycles;
  cpu_.set_reg16(Cpu::F, Cpu::A, s.af);
  cpu_.set_reg16(Cpu::C, Cpu::B, s.bc);
  cpu_.set_reg16(Cpu::E, Cpu::D, s.de);
  cpu_.set_reg16(Cpu::L, Cpu::H, s.hl);
  cpu_.set_reg16(Cpu::F_s, Cpu::A_s, s.af_);
  cpu_.set_reg16(Cpu::C_s, Cpu::B_s, s.bc_);
  cpu_.set_reg16(Cpu::E_s, Cpu::D_s, s.de_);
  cpu_.set_reg16(Cpu::L_s, Cpu::H_s, s.hl_);
  cpu_.set_reg16(Cpu::Ixl, Cpu::Ixh, s.ix);
  cpu_.set_reg16(Cpu::Iyl, Cpu::Iyh, s.iy);
  cpu_.set_reg16(Cpu::SPl, Cpu::SPh, s.sp);
  cpu_.set_reg16(Cpu::PCl, Cpu::PCh, s.pc);
  cpu_.Regs[Cpu::I] = s.i;
  cpu_.Regs[Cpu::R] = s.r;
  cpu_.SetIFF1(s.iff1);
  cpu_.SetIFF2(s.iff2);
  cpu_.SetInterruptMode(s.im > 2 ? 1 : s.im);
}

void SpectrumBase::draw_screen_now() {
  ula_->start_frame();
  ula_->render_screen(ula_->frame_length());
  ula_->produce_output(false);
  ula_->start_frame();
}

void SpectrumBase::request_capture() {
  const auto t = config_.type;
  Snapshot s;
  switch (t) {
  case MachineType::ZX16:
  case MachineType::ZX48:
  case MachineType::TK90X:
  case MachineType::TK95:
  case MachineType::InvesPlus:
  case MachineType::DidaktikM:
  case MachineType::DidaktikKompakt:
  case MachineType::Hobbit:
  case MachineType::Elwro800:
  case MachineType::HC85:
  case MachineType::HC90:
  case MachineType::HC91:
  case MachineType::HC2000:
  case MachineType::Cobra:
  case MachineType::PevmByte:
  case MachineType::Leningrad:
  case MachineType::DidaktikGama: s.machine = Snapshot::Machine::K48; break;  // (a Gama's: the 48K it had paged in)
  case MachineType::TimexTC2048: s.timex = Snapshot::Timex::TC2048; break;  // (over a 48K's memory)
  case MachineType::TimexTC2068: s.timex = Snapshot::Timex::TC2068; break;
  case MachineType::TimexTS2068: s.timex = Snapshot::Timex::TS2068; break;
  case MachineType::ZX128:
  case MachineType::HC128:
  case MachineType::Pentagon128:
  case MachineType::AtmTurbo1:
  case MachineType::AtmTurbo2:
  case MachineType::AtmTurbo2Plus:
  case MachineType::Kay1024:
  case MachineType::Profi:
  case MachineType::Scorpion256: s.machine = Snapshot::Machine::K128; break;  // (the pages above 7 are left out)
  case MachineType::ZX128Plus2: s.machine = Snapshot::Machine::Plus2; break;
  case MachineType::ZX128Plus2a: s.machine = Snapshot::Machine::Plus2a; break;
  case MachineType::ZX128Plus3: s.machine = Snapshot::Machine::Plus3; break;
  }
  for (const int b : s.is_128() ? std::vector<int>{0, 1, 2, 3, 4, 5, 6, 7} : std::vector<int>{5, 2, 0}) {
    s.banks[static_cast<std::size_t>(b)] = std::vector<std::uint8_t>(0x4000, 0);
  }
  if (ay_) {
    s.ay_registers = std::array<std::uint8_t, 16>{};
  }
  if (ula_->ulaplus) {
    s.ulaplus = Snapshot::Ulaplus{};
  }
  if (mf_ != nullptr) {
    s.multiface = Snapshot::Multiface{};
    s.multiface->one = mf_->kind() == Multiface::Kind::One;
  }
  if (mgt_ != nullptr && mgt_->kind() == MgtInterface::Kind::PlusD) {
    s.plus_d = Snapshot::PlusD{};
  }
  capture_ = std::move(s);
  capture_ready_ = false;
  capture_pending_ = true;
}

void SpectrumBase::rearm_capture() {
  if (!capture_) {
    request_capture();  // (the first time only: when arming, outside a frame)
    return;
  }
  capture_ready_ = false;
  capture_pending_ = true;
}

bool SpectrumBase::copy_capture(Snapshot& out) {
  if (!capture_ready_ || !capture_) {
    return false;
  }
  out = *capture_;
  capture_ready_ = false;
  return true;
}

std::optional<Snapshot> SpectrumBase::take_capture() {
  if (!capture_ready_) {
    return std::nullopt;
  }
  capture_ready_ = false;
  return std::exchange(capture_, std::nullopt);
}

void SpectrumBase::start_rzx_recording() {
  rzx_rec.assign(0xFFFF, 0);
  rzx_rec_count = 0;
  rzx_rec_started = false;
  rzx_rec_overflow = false;
  rzx_rec_splits = 0;
  rzx_split_pending = false;
  rzx_late_pending = false;
  rzx_mode = RzxMode::Recording;
  request_capture();
  capture_anywhere_ = true;
}

void SpectrumBase::continue_rzx_recording() {
  end_rzx_playback();
  rzx_rec.assign(0xFFFF, 0);
  rzx_rec_count = 0;
  rzx_rec_overflow = false;
  rzx_rec_splits = 0;
  rzx_split_pending = false;
  rzx_late_pending = false;
  rzx_rec_started = true;
  rzx_mode = RzxMode::Recording;
  cpu_.FetchCount = 0;
}

void SpectrumBase::end_rzx_playback() {
  if (rzx_int_offered || rzx_int_retry) {
    cpu_.FlagI = false;
  }
  rzx_int_offered = false;
  rzx_int_retry = false;
  rzx_carry = false;
  rzx_in = {};
  cpu_.Cmos = config_.cmos;  // the machine goes on as itself (a recording may have had the other kind)
  if (mgt_ != nullptr) {
    mgt_->set_no_irq_paging(false);
  }
  rzx_mode = RzxMode::Off;
}

// A reset while recording: an RZX file can't say so, so a new segment starts from a snapshot taken
// after it.
void SpectrumBase::rzx_reset() {
  if (rzx_mode == RzxMode::Recording && rzx_rec_started) {
    rzx_rec_started = false;
    rzx_restart_segment = true;
    capture_anywhere_ = true;
    capture_pending_ = true;  // (the buffers are the recording's start's)
  }
}

// Fuse's rules, which RZX files in practice follow (Fuse's z80.c and spectrum.c). A player raises
// the interrupt at the first boundary after the frame's fetches and at no other: lost if interrupts
// are off. Just after an EI it is taken all the same, unless the next frame is of four fetches or
// fewer - the recording's own late interrupt - when it waits for one more instruction. A recorder
// ends a frame at the first boundary after the ULA raises the interrupt and, if it is not taken
// there but is while the ULA still holds it, ends another where it is taken.
void SpectrumBase::rzx_boundary() {
  if (rzx_mode == RzxMode::Playing) {
    if (rzx_int_offered) {
      cpu_.FlagI = false;
      rzx_int_offered = false;
    }
    if (rzx_int_retry) {
      rzx_int_retry = false;
      cpu_.FlagI = true;
      rzx_int_offered = true;
    }
    if (!rzx_forced && cpu_.FetchCount >= rzx_fetches) {
      rzx_iff1_at_end = cpu_.IFF1();
      ula_->force_frame_end();
      rzx_forced = true;
      cpu_.FetchCount = 0;
      if (cpu_.IFF1() && cpu_.EIPending() > 0) {
        if (rzx_next_fetches <= 4) {
          cpu_.FlagI = false;
          rzx_int_retry = true;
          return;
        }
        cpu_.ClearEIPending();
      }
      rzx_int_offered = true;
    }
    return;
  }
  const bool taken = cpu_.FlagI && cpu_.IFF1() && cpu_.EIPending() == 0;
  if (rzx_split_pending || (rzx_late_pending && taken)) {
    rzx_late_pending = rzx_split_pending && !taken;
    rzx_split_pending = false;
    if (rzx_rec_splits < rzx_rec_ends.size()) {
      rzx_rec_ends[rzx_rec_splits++] = {static_cast<std::uint16_t>(std::min<std::uint32_t>(cpu_.FetchCount, 0xFFFF)),
                                        rzx_rec_count};
    }
    cpu_.FetchCount = 0;
  } else if (rzx_late_pending && !cpu_.FlagI) {
    rzx_late_pending = false;
  }
}

std::uint8_t SpectrumBase::rzx_read_port(std::uint16_t port) {
  if (rzx_mode == RzxMode::Playing) {
    if (rzx_carry) {
      rzx_carry = false;
      input_read_ = true;
      return rzx_carry_value;
    }
    if (rzx_in_pos < rzx_in.size()) {
      input_read_ = true;
      return rzx_in[rzx_in_pos++];
    }
    rzx_ran_out = true;
    return ula_->ulaplus && (port == Ula::kUlaplusRegister || port == Ula::kUlaplusData) ? ula_->ulaplus_read(port)
                                                                                         : read_port(port);
  }
  const std::uint8_t value = ula_->ulaplus && (port == Ula::kUlaplusRegister || port == Ula::kUlaplusData)
                                ? ula_->ulaplus_read(port)
                                : read_port(port);
  if (rzx_rec_started) {
    if (rzx_rec_count < rzx_rec.size()) {
      rzx_rec[rzx_rec_count++] = value;
    } else {
      rzx_rec_overflow = true;
    }
  }
  return value;
}

void SpectrumBase::capture_now(std::uint16_t pc) {
  capture_pending_ = false;
  if (capture_anywhere_) {
    // an RZX recording starts here: its first frame counts the fetches from this one on
    capture_anywhere_ = false;
    if (rzx_mode == RzxMode::Recording) {
      rzx_rec_started = true;
      rzx_rec_count = 0;
      rzx_split_pending = false;
      rzx_late_pending = false;
      rzx_rec_splits = 0;
      cpu_.FetchCount = 0;
    }
  }
  if (!capture_) {
    return;
  }
  auto& s = *capture_;
  const auto t = config_.type;
  const bool is48 = is_48k_layout(t);
  if (is48) {
    // a 48K's RAM at &4000, &8000, &C000 is banks 5, 2, 0 in the 128's numbering
    std::ranges::copy(ram[0], s.banks[5]->begin());
    if (t != MachineType::ZX16) {
      std::ranges::copy(ram[upper_banks_at], s.banks[2]->begin());
      std::ranges::copy(ram[upper_banks_at + 1], s.banks[0]->begin());
    }
  } else {
    for (std::size_t b = 0; b < 8; ++b) {
      std::ranges::copy(ram[b], s.banks[b]->begin());
    }
    s.port_7ffd = static_cast<std::uint8_t>(ram_paged | (shadow_paged ? 0x08 : 0) | (paging_disabled ? 0x20 : 0) |
                                            ((t == MachineType::ZX128Plus2a || t == MachineType::ZX128Plus3)
                                                 ? (rom_low ? 0x10 : 0)
                                                 : (rom_paged != 0 ? 0x10 : 0)));
    if (t == MachineType::ZX128Plus2a || t == MachineType::ZX128Plus3) {
      s.port_1ffd = static_cast<std::uint8_t>(special_paging_mode ? (0x01 | (paging_configuration << 1))
                                                                  : (rom_high ? 0x04 : 0x00));
    }
  }
  if (ay_ && s.ay_registers) {
    for (std::size_t r = 0; r < 16; ++r) {
      (*s.ay_registers)[r] = static_cast<std::uint8_t>(ay_->registers()[r]);
    }
    s.ay_selected = static_cast<std::uint8_t>(ay_->selected_register());
  }
  s.border = static_cast<std::uint8_t>(ula_->border_color & 0x07);
  s.timex_horizontal_select = horizontal_select();
  s.timex_display_control = ula_->display_control;
  if (if1_ != nullptr) {
    s.if1_paged = if1_->paged();
  }
  if (mf_ != nullptr && s.multiface) {
    s.multiface->paged = mf_->paged();
    s.multiface->lockout = mf_->hidden();
    s.multiface->red_disabled = !mf_->armed();
    std::ranges::copy(mf_->ram(), s.multiface->ram.begin());
  }
  if (mgt_ != nullptr && s.plus_d) {
    const auto registers = mgt_->plus_d_registers();
    s.plus_d->paged = registers.paged;
    s.plus_d->control = registers.control;
    s.plus_d->track = registers.track;
    s.plus_d->sector = registers.sector;
    s.plus_d->data = registers.data;
    std::ranges::copy(mgt_->ram(), s.plus_d->ram.begin());
  }
  if (ula_->ulaplus && s.ulaplus) {
    s.ulaplus->palette = ula_->ulaplus_palette();
    s.ulaplus->reg = ula_->ulaplus_register();
    s.ulaplus->on = ula_->ulaplus_on();
  }
  s.af = cpu_.reg16(Cpu::F, Cpu::A);
  s.bc = cpu_.reg16(Cpu::C, Cpu::B);
  s.de = cpu_.reg16(Cpu::E, Cpu::D);
  s.hl = cpu_.reg16(Cpu::L, Cpu::H);
  s.af_ = cpu_.reg16(Cpu::F_s, Cpu::A_s);
  s.bc_ = cpu_.reg16(Cpu::C_s, Cpu::B_s);
  s.de_ = cpu_.reg16(Cpu::E_s, Cpu::D_s);
  s.hl_ = cpu_.reg16(Cpu::L_s, Cpu::H_s);
  s.ix = cpu_.reg16(Cpu::Ixl, Cpu::Ixh);
  s.iy = cpu_.reg16(Cpu::Iyl, Cpu::Iyh);
  s.sp = cpu_.reg16(Cpu::SPl, Cpu::SPh);
  s.pc = pc;
  s.i = static_cast<std::uint8_t>(cpu_.Regs[Cpu::I]);
  s.r = static_cast<std::uint8_t>(cpu_.Regs[Cpu::R]);
  // an EI just done: interrupts are on from the next instruction, as they will be after the restore
  s.iff1 = cpu_.IFF1();
  s.iff2 = cpu_.IFF2();
  s.im = cpu_.InterruptMode();
  capture_ready_ = true;
}

// ---- state ----

void SpectrumBase::sync_state(emu::StateArchive& ar) {
  ar.section("ZXMachine", 7, [&] {
    ar.sync("overflow", overflow_);
    ar.sync("frame_count", frame_count);
    ar.sync("input_read", input_read_);
    // (version 2) RZX playback is part of the state; recording is not: it is the host's, and goes on
    // across a load
    bool rzx_playing = rzx_mode == RzxMode::Playing;
    if (ar.section_version() >= 2) {
      ar.sync("rzx_playing", rzx_playing);
      ar.sync("rzx_in_pos", rzx_in_pos);
      ar.sync("rzx_ran_out", rzx_ran_out);
      ar.sync("fetch_count", cpu_.FetchCount);
      ar.sync("rzx_int_offered", rzx_int_offered);
      ar.sync("rzx_int_retry", rzx_int_retry);
      ar.sync("rzx_carry", rzx_carry);
      ar.sync("rzx_carry_value", rzx_carry_value);
      ar.sync("cmos", cpu_.Cmos);
    }
    if (ar.section_version() >= 4) {
      specdrum_dac_.sync_state(ar);
    }
    if (ar.section_version() >= 6) {
      covox_dac_[0].sync_state(ar);
      covox_dac_[1].sync_state(ar);
    }
    if (ar.section_version() >= 7) { // a frame can end inside an instruction
      ar.sync("exec_fetch", exec_fetch_);
      ar.sync("fetch_count_seen", fetch_count_seen_);
    }
    if (ar.section_version() >= 3) {
      ar.sync("mouse_x", mouse_x_);
      ar.sync("mouse_y", mouse_y_);
      ar.sync("mouse_buttons", mouse_buttons_);
    }
    if (ar.is_reading() && (rzx_playing || rzx_mode == RzxMode::Playing)) {
      rzx_mode = rzx_playing ? RzxMode::Playing : RzxMode::Off;
    }
    ar.sync("last_frame_start_cpu_tick", last_frame_start_cpu_tick_);
    ar.sync("last_ula_out_byte", last_ula_out_byte);
    for (std::size_t i = 0; i < ram.size(); ++i) {
      ar.sync_array("RAM" + std::to_string(i), std::span(ram[i]));
    }
    if (config_.type == MachineType::Scorpion256 || config_.type == MachineType::Kay1024 || config_.type == MachineType::Profi ||
        is_atm(config_.type)) { // (the machines with an upper 128K)
      for (std::size_t i = 0; i < ram_high.size(); ++i) {
        ar.sync_array("RAM" + std::to_string(i + 8), std::span(ram_high[i]));
      }
    }
    for (std::size_t i = 0; i < ram_extended.size(); ++i) {
      ar.sync_array("RAM" + std::to_string(i + 16), std::span(ram_extended[i]));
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
    if (config_.printer) {
      ar.sync("printer_data", printer_data);
    }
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
    if (ar.section_version() >= 5 && ay2_) {
      ar.section("turbosound", 1, [&] {
        ay2_->sync_state(ar);
        ar.sync("active", ay_active_);
      });
    }
    sync_model_state(ar);
    synth_.sync_state(ar);
    tape_->sync_state(ar);
    if (disk_) {
      disk_->sync_state(ar);
    }
    if (mgt_) {
      mgt_->sync_state(ar);
    }
    if (if1_) {
      if1_->sync_state(ar);
    }
    if (mf_) {
      mf_->sync_state(ar);
    }
    if (speech_) {
      speech_->sync_state(ar);
    }
    if (zxp_) {
      zxp_->sync_state(ar);
    }
    if (zxc_) {
      zxc_->sync_state(ar);  // (the cartridge in the port is the media's, loaded before this)
    }
    if (serial_printer_) {
      serial_printer_->sync_state(ar);
    }
  });
  if (ar.is_reading()) {
    rebuild_memory_map();
  }
}

} // namespace vitrine::cores::zx
