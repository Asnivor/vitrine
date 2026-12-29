// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: b2 by Tom Seddon (github.com/tom-seddon/b2) @ 2cd8e53a8a, src/beeb/src/BBCMicro_Update.inl,
//               BBCMicro.cpp and type.cpp, GPL-3.0
// Derived from: beebjit by Chris Evans (github.com/scarybeasts/beebjit) @ 0470fbca06, serial_ula.c (the Serial ULA's
//               tape decoding), GPL-3.0

#include "cores/bbcmicro/machine.h"

#include <algorithm>
#include <cmath>

namespace vitrine::cores::bbc {

namespace {

// Each 2 MHz cycle the Video ULA (or the SAA5050) puts out half a microsecond: eight pixels at 16 MHz.
constexpr int kPixelsPerCycle = 8;
// The nominal field: 312 lines of 64 us at 2 MHz.
constexpr int kNominalFrameCycles = 312 * 128;

// The screen's wrap (the addressable latch's C0/C1): what the 6845's MA12 subtracts, in 8-byte units.
constexpr std::array<std::uint16_t, 4> kScreenWrap = {0x4000 >> 3, 0x2000 >> 3, 0x5000 >> 3, 0x2800 >> 3};

// A teletext dot blended a third at a time, in linear light (12 MHz dots onto the 16 MHz pixels)
constexpr std::array<std::uint8_t, 4> kThirds = {0, 156, 213, 255};

std::uint32_t blend3(int a, int b, int b_thirds) {
  // a and b are physical colours 0-7; the result has b's weight in thirds
  std::uint32_t out = 0xFF000000u;
  for (int c = 0; c < 3; ++c) {
    const int level = ((a >> c) & 1) * (3 - b_thirds) + ((b >> c) & 1) * b_thirds;
    const std::uint32_t v = kThirds[static_cast<std::size_t>(level)];
    out |= v << (c == 0 ? 16 : c == 1 ? 8 : 0);
  }
  return out;
}

} // namespace

std::uint8_t Link::read(std::uint16_t a) {
  if (m->mem_access_hook && !m->cpu.sync()) [[unlikely]] {
    m->mem_access_hook(a, false);
  }
  return m->read(a);
}
void Link::write(std::uint16_t a, std::uint8_t v) {
  if (m->mem_access_hook) [[unlikely]] {
    m->mem_access_hook(a, true);
  }
  m->write(a, v);
}

Machine::Machine(Config config)
    : link{this},
      cpu(link, is_master(config.model) ? devices::M6502Variant::Cmos65C12 : devices::M6502Variant::Nmos6502),
      crtc(Crtc::Type::Type0, crtc_listener),
      monitor(devices::CrtMonitor::Profile::cub()),
      config_(std::move(config)) {
  ram.assign(0x10000, 0);
  ram_mask_ = config_.model == Model::A ? 0x3FFF : 0x7FFF;
  for (std::size_t i = 0; i < 16; ++i) {
    if (config_.sideways_ram[i]) {
      roms_[i].assign(0x4000, 0);
    } else if (!config_.roms[i].empty()) {
      roms_[i] = config_.roms[i];
      if (roms_[i].size() == 0x2000) {
        const auto half = roms_[i];
        roms_[i].insert(roms_[i].end(), half.begin(), half.end());  // an 8K 2764 ignores A13: it mirrors
      }
      roms_[i].resize(0x4000, 0xFF);
    }
  }
  config_.mos.resize(0x4000, 0xFF);
  if (config_.model == Model::BPlus) {
    andy_.assign(0x3000, 0);
  } else if (is_master(config_.model)) {
    andy_.assign(0x1000, 0);
    hazel_.assign(0x2000, 0);
  }
  synth.set_rates(2'000'000.0, 48'000.0);
  if (config_.music5000) {
    music.emplace();
  }
  if (!config_.phrom.empty()) {
    // the PHROM is chip select 15 of the TMS6100's address space (MAME's "vsm" region, &3C000)
    std::vector<std::uint8_t> vsm(0x40000, 0);
    std::copy(config_.phrom.begin(), config_.phrom.begin() + std::min<std::size_t>(config_.phrom.size(), 0x4000),
              vsm.begin() + 0x3C000);
    speech.emplace(std::move(vsm), 640'000, 2'000'000);
  }
  if (is_compact(config_.model)) {
    for (auto& d : drives_) {
      d.set_profile(devices::FloppyDriveProfile::kFloppy35);  // the Compact's 3.5" drive
    }
  }
  fdc.drives = {&drives_[0], &drives_[1]};
  fdc.set_1770(!is_compact(config_.model)); // the Compact's is a 1772
  fdc.configure_timing(2'000'000);
  i8271.drives = {&drives_[0], &drives_[1]};
  i8271.configure_timing(2'000'000);
  if (!config_.tube_rom.empty()) {
    parasite = std::make_unique<SecondProcessor>(config_.tube_rom, tube);
  }
  if (!config_.torch_rom.empty()) {
    torch = std::make_unique<TorchCard>(config_.torch_rom);
  }
  // the battery's RAM (the Compact's EEPROM), from the defaults the first time only: a power cycle keeps
  // it (and the clock)
  if (is_compact(config_.model)) {
    eeprom.set_contents(config_.cmos);
  } else if (!config_.cmos.empty()) {
    rtc.set_ram(config_.cmos);
  }
  power_on();
}

// ---- power and reset ----

void Machine::fill_power_on_ram() {
  // a fixed pattern (deterministic): zero, as b2 has it
  std::fill(ram.begin(), ram.end(), std::uint8_t{0});
  std::fill(andy_.begin(), andy_.end(), std::uint8_t{0});
  std::fill(hazel_.begin(), hazel_.end(), std::uint8_t{0});
  for (std::size_t i = 0; i < 16; ++i) {
    if (config_.sideways_ram[i]) {
      std::fill(roms_[i].begin(), roms_[i].end(), std::uint8_t{0});
    }
  }
}

void Machine::power_on() {
  fill_power_on_ram();
  cpu.power_on();
  if (parasite) {
    tube.reset();
    parasite->power_on();
  }
  if (torch) {
    torch->power_on();
  }
  system_via.reset();
  user_via.set_shift_register(true); // the user port's CB1 and CB2, which the Music 4000 keyboard uses
  user_via.reset();
  printer_busy_ = config_.printer ? 2 : 0;  // a first ACK, so the MOS sees a printer there (b2)
  adc.reset();
  acia.power_on();
  serial_control_ = 0;
  if (motor_) {
    deck.stop(false);
  }
  motor_ = rs423_ = tape_dcd_ = false;
  carrier_count_ = 0;
  tape_silent_ = true;
  short_halves_ = long_halves_ = 0;
  serial_ula_lines();
  fdc.reset();
  i8271.power_on();
  disc_control_write(0);
  crtc.hard_reset();
  ula.reset();
  saa = devices::Saa5050();
  sn.reset(true);  // the power-on beep, until the MOS silences it
  if (music) {
    music->reset();
    music_page_ = 0;
  }
  if (speech) {
    speech->reset();
    speech_data_ = 0;
    speech_ws_ = false;
  }
  romsel_ = acccon_ = 0;
  latch_ = old_latch_ = 0;
  old_pb_ = 0xFF;
  stretch_ = false;
  cpu_held_ = false;
  scan_column_ = 0;
  system_irq_ = user_irq_ = false;
  last_out_ = {};
  ic15_byte_ = 0;
  update_paging();
  apply_links();
}

void Machine::set_break(bool down) {
  if (down == cpu_held_) {
    return;
  }
  cpu_held_ = down;
  if (!down && parasite) {
    // BREAK resets the Tube too, and the second processor with it: back to its boot ROM
    tube.reset();
    parasite->hold_reset();
  }
  if (!down && torch) {
    torch->reset();
  }
  if (!down) {
    cpu.reset_now();  // BREAK resets the 6502 alone: the VIAs keep their state, which is how the MOS tells
  }
}

// ---- the keyboard ----

void Machine::set_key(int code, bool down) {
  if (code < 0 || code >= 0x80) {
    return;
  }
  const auto mask = static_cast<std::uint8_t>(1 << (code >> 4));
  auto& column = key_columns_[static_cast<std::size_t>(code & 0x0F)];
  column = down ? static_cast<std::uint8_t>(column | mask) : static_cast<std::uint8_t>(column & ~mask);
}

// The startup links are read through row 0, columns 2-9 (a closed link reads as a pressed key).
void Machine::apply_links() {
  for (int i = 0; i < 8; ++i) {
    set_key(2 + i, (config_.startup_links & (1 << (7 - i))) != 0);
  }
}

std::vector<std::uint8_t> Machine::cmos() const {
  if (config_.cmos.empty()) {
    return {};
  }
  if (is_compact(config_.model)) {
    const auto& e = eeprom.contents();
    return {e.begin(), e.end()};
  }
  const auto r = rtc.ram();
  return {r.begin(), r.end()};
}

void Machine::set_cmos(std::span<const std::uint8_t> data) {
  if (config_.cmos.empty()) {
    return;
  }
  const bool fits = data.size() == config_.cmos.size();
  const std::span<const std::uint8_t> use = fits ? data : std::span<const std::uint8_t>(config_.cmos);
  if (is_compact(config_.model)) {
    eeprom.set_contents(use);
  } else {
    rtc.set_ram(use);
  }
}

// ---- paging ----

void Machine::update_paging() {
  const auto& mos = config_.mos;
  for (int p = 0; p < 8; ++p) {
    read_page_[static_cast<std::size_t>(p)] = ram.data() + p * 0x1000;
    write_page_[static_cast<std::size_t>(p)] = ram.data() + p * 0x1000;
  }
  const int bank = romsel_ & 0x0F;
  auto& rom = roms_[static_cast<std::size_t>(bank)];
  for (int p = 8; p < 12; ++p) {
    const auto i = static_cast<std::size_t>(p);
    read_page_[i] = rom.empty() ? nullptr : rom.data() + (p - 8) * 0x1000;
    write_page_[i] = config_.sideways_ram[static_cast<std::size_t>(bank)] ? rom.data() + (p - 8) * 0x1000 : nullptr;
  }
  for (int p = 12; p < 16; ++p) {
    read_page_[static_cast<std::size_t>(p)] = mos.data() + (p - 12) * 0x1000;
    write_page_[static_cast<std::size_t>(p)] = nullptr;
  }
  shadow_user_ = shadow_vdu_ = display_shadow_ = false;

  if (config_.model == Model::BPlus) {
    // ROMSEL bit 7: the 12K of private RAM at &8000-&AFFF; ACCCON bit 7: the shadow screen, seen by the
    // VDU code (and the display)
    if ((romsel_ & 0x80) != 0) {
      for (int p = 8; p < 11; ++p) {
        read_page_[static_cast<std::size_t>(p)] = andy_.data() + (p - 8) * 0x1000;
        write_page_[static_cast<std::size_t>(p)] = andy_.data() + (p - 8) * 0x1000;
      }
    }
    shadow_vdu_ = display_shadow_ = (acccon_ & 0x80) != 0;
  } else if (is_master(config_.model)) {
    // ACCCON: D (bit 0) the display's shadow, E (1) the VDU code's, X (2) everyone's, Y (3) HAZEL at
    // &C000-&DFFF; ROMSEL bit 7: ANDY at &8000-&8FFF
    if ((romsel_ & 0x80) != 0) {
      read_page_[8] = andy_.data();
      write_page_[8] = andy_.data();
    }
    if ((acccon_ & 0x08) != 0) {
      read_page_[12] = write_page_[12] = hazel_.data();
      read_page_[13] = write_page_[13] = hazel_.data() + 0x1000;
    }
    const bool x = (acccon_ & 0x04) != 0, y = (acccon_ & 0x08) != 0, e = (acccon_ & 0x02) != 0;
    shadow_user_ = x;
    shadow_vdu_ = (y && x) || (!y && e);
    display_shadow_ = (acccon_ & 0x01) != 0;
  }
}

bool Machine::vdu_pc() const {
  const int page = cpu.instruction_pc() >> 12;
  if (config_.model == Model::BPlus) {
    return page == 0xC || page == 0xD || (page == 0xA && (romsel_ & 0x80) != 0);
  }
  if (is_master(config_.model)) {
    return (acccon_ & 0x08) == 0 && (page == 0xC || page == 0xD);
  }
  return false;
}

std::uint8_t* Machine::ram_page(std::uint16_t a, bool vdu) {
  const bool shadow = a >= 0x3000 && a < 0x8000 && (vdu ? shadow_vdu_ : shadow_user_);
  return ram.data() + (shadow ? 0x8000 + a : a);
}

// ---- the bus ----

std::uint8_t Machine::read(std::uint16_t a) {
  if (a < 0x8000) {
    if (a >= 0x3000 && (shadow_user_ || shadow_vdu_)) {
      return *ram_page(a, vdu_pc());
    }
    return ram[a & ram_mask_];
  }
  if (a >= 0xFC00 && a < 0xFF00 && !(is_master(config_.model) && (acccon_ & 0x40) != 0)) {
    return read_io(a);
  }
  const auto* page = read_page_[a >> 12];
  return page != nullptr ? page[a & 0x0FFF] : (is_master(config_.model) ? last_out_byte_ : 0);
}

void Machine::write(std::uint16_t a, std::uint8_t v) {
  if (a < 0x8000) {
    if (a >= 0x3000 && (shadow_user_ || shadow_vdu_)) {
      *ram_page(a, vdu_pc()) = v;
    } else {
      ram[a & ram_mask_] = v;
    }
    return;
  }
  if (a >= 0xFC00 && a < 0xFF00) {
    if (io_write_hook) {
      io_write_hook(a, v);
    }
    write_io(a, v);
    return;
  }
  if (auto* page = write_page_[a >> 12]; page != nullptr) {
    page[a & 0x0FFF] = v;
  }
}

std::uint8_t Machine::peek(std::uint16_t a) const {
  if (a < 0x8000) {
    const bool shadow = a >= 0x3000 && (shadow_user_ || shadow_vdu_) && (vdu_pc() ? shadow_vdu_ : shadow_user_);
    return ram[shadow ? 0x8000u + a : (a & ram_mask_)];
  }
  if (a >= 0xFC00 && a < 0xFF00) {
    const int r = a & 0xFF;
    if (r >= 0x40 && r < 0x60) {
      return system_via.peek(r);
    }
    if (r >= 0x60 && r < 0x80) {
      return user_via.peek(r);
    }
    if (r >= 0x80 && r < 0xA0 && is_8271()) {
      return i8271.peek(a & 7);
    }
    if (const int f = fdc_address(); f >= 0 && a >= f && a < f + 4) {
      return fdc.peek(a - f);
    }
    if (const int c = control_address(); c >= 0 && a == c) {
      return disc_control_read();
    }
    return 0xFF;
  }
  const auto* page = read_page_[a >> 12];
  return page != nullptr ? page[a & 0x0FFF] : 0;
}

// The 1 MHz devices: an access to one stretches the 6502's cycle to the 1 MHz clock (b2's regions).
bool Machine::stretches(std::uint16_t a) const {
  if (a < 0xFE00) {
    return true;  // FRED and JIM: the 1 MHz bus
  }
  const int r = a & 0xFF;
  if (is_master(config_.model)) {
    return r < 0x20 || (r >= 0x28 && r < 0x2C) || (r >= 0x40 && r < 0xA0);
  }
  return r < 0x20 || (r >= 0x40 && r < 0x80) || (r >= 0xC0 && r < 0xE0);
}

std::uint8_t Machine::read_io(std::uint16_t a) {
  if (a < 0xFE00) {
    return 0xFF;  // FRED and JIM: nothing fitted
  }
  const int r = a & 0xFF;
  if (r < 0x08) {  // the 6845
    if ((r & 1) == 0) {
      return 0;
    }
    int v = 0;
    return crtc.read_port(0xBF00, v) ? static_cast<std::uint8_t>(v) : 0;
  }
  if (r >= 0x08 && r < 0x10) {
    return acia.read(r & 1);
  }
  if (r >= 0x10 && r < 0x18) {
    // the Serial ULA has no read line: a read writes the bus's value (&FE, the address's high byte)
    serial_ula_write(0xFE);
    return 0;
  }
  if (r >= 0x30 && r < 0x34 && is_master(config_.model)) {
    return romsel_;
  }
  if (r >= 0x34 && r < 0x38 && is_master(config_.model)) {
    return acccon_;
  }
  if (r >= 0x80 && r < 0xA0 && is_8271()) {
    return i8271.read(a & 7);  // A0-A2, mirrored through &FE80-&FE9F
  }
  if (const int f = fdc_address(); f >= 0 && a >= f && a < f + 4) {
    return fdc.read(a - f);
  }
  if (const int c = control_address(); c >= 0 && a == c) {
    return disc_control_read();
  }
  if (r >= 0x40 && r < 0x60) {
    if ((r & 0x0F) == 0 || (r & 0x0F) == 1 || (r & 0x0F) == 15) {
      input_read = true;  // the keyboard (port A) or the fire buttons (port B)
    }
    return system_via.read(r & 0x0F);
  }
  if (r >= 0x60 && r < 0x80) {
    return user_via.read(r & 0x0F);
  }
  if (has_adc() && ((is_master(config_.model) && r >= 0x18 && r < 0x20) || (!is_master(config_.model) && r >= 0xC0 && r < 0xE0))) {
    input_read = true;
    return adc.read(r & 3);
  }
  if (r >= 0xE0 && tube_accessible()) {
    return tube.host_read(r & 7);
  }
  if (r >= 0xE0 && torch_accessible()) {
    return torch->host_read(r & 0x1F);
  }
  return 0;  // nothing answers (the ACIA and Serial ULA come with the tape)
}

void Machine::write_io(std::uint16_t a, std::uint8_t v) {
  if (a < 0xFE00) {
    if (music) {
      // the Music 500/5000 (MAME's m5000.cpp): FRED's &FCFF is the page; JIM writes the wave RAM's page
      // (page >> 1) & 7 when the page's top nibble is 3
      run_music_to(static_cast<int>(frame_cycle_));
      if (a == 0xFCFF) {
        music_page_ = v;
      } else if (a >= 0xFD00 && (music_page_ & 0xF0) == 0x30) {
        music->ram_write(((music_page_ >> 1) & 7) << 8 | (a & 0xFF), v);
      }
    }
    return;
  }
  const int r = a & 0xFF;
  if (r < 0x08) {
    crtc.write_port((r & 1) == 0 ? 0xBC00 : 0xBD00, v);
    return;
  }
  if (r >= 0x08 && r < 0x10) {
    acia.write(r & 1, v);
    if (!rs423_ && acia.transmit_ready() && !deck.recording()) {
      acia.transmit();  // the tape takes it at once: nothing records (recording, the bit clock takes it)
    }
    return;
  }
  if (r >= 0x10 && r < 0x18) {
    serial_ula_write(v);
    return;
  }
  if (r >= 0x80 && r < 0xA0 && is_8271()) {
    i8271.write(a & 7, v);
    return;
  }
  if (const int f = fdc_address(); f >= 0 && a >= f && a < f + 4) {
    fdc.write(a - f, v);
    return;
  }
  if (const int c = control_address(); c >= 0 && a == c) {
    disc_control_write(v);
    return;
  }
  const int ula_size = is_master(config_.model) ? 4 : 16;
  if (r >= 0x20 && r < 0x20 + ula_size) {
    if ((r & 1) == 0) {
      ula.write_control(v);
    } else {
      ula.write_palette(v);
    }
    return;
  }
  if (r >= 0x30 && r < 0x34 + (config_.model == Model::B || config_.model == Model::A ? 12 : 0)) {
    const std::uint8_t mask = config_.model == Model::B || config_.model == Model::A ? 0x0F : 0x8F;
    if (((romsel_ ^ v) & mask) != 0) {
      romsel_ = static_cast<std::uint8_t>(v & mask);
      update_paging();
    }
    return;
  }
  if (r >= 0x34 && r < 0x38 && (config_.model == Model::BPlus || is_master(config_.model))) {
    const std::uint8_t mask = config_.model == Model::BPlus ? 0x80 : 0xFF;
    if (((acccon_ ^ v) & mask) != 0) {
      acccon_ = static_cast<std::uint8_t>(v & mask);
      update_paging();
    }
    return;
  }
  if (r >= 0x40 && r < 0x60) {
    system_via.write(r & 0x0F, v);
    return;
  }
  if (r >= 0x60 && r < 0x80) {
    user_via.write(r & 0x0F, v);
    return;
  }
  if (has_adc() && ((is_master(config_.model) && r >= 0x18 && r < 0x20) || (!is_master(config_.model) && r >= 0xC0 && r < 0xE0))) {
    adc.write(r & 3, v);
    return;
  }
  if (r >= 0xE0 && tube_accessible()) {
    tube.host_write(r & 7, v);
    return;
  }
  if (r >= 0xE0 && torch_accessible()) {
    torch->host_write(r & 0x1F, v);
    return;
  }
}

// ---- the cycle ----

void Machine::execute_frame(bool render) {
  frame_cycle_ = 0;
  chip_log.clear();  // this frame's writes only (the log's capacity is kept: no allocation while it fits)
  printed.clear();
  // a field: to the 6845's next VSYNC, once enough of the field has run that it isn't this one's
  for (;;) {
    const bool vsync_before = last_out_.vsync;
    cycle(render);
    ++frame_cycle_;
    if (!vsync_before && last_out_.vsync && frame_cycle_ > kNominalFrameCycles / 4) {
      break;
    }
    if (frame_cycle_ >= kNominalFrameCycles * 2) {
      break;  // no VSYNC at all (the 6845 stopped): the monitor free-runs, and so does the frame
    }
  }
  last_frame_cycles_ = static_cast<int>(frame_cycle_);
  if (speech) {
    speech->end_frame(static_cast<int>(frame_cycle_), synth);
  }
  if (music) {
    run_music_to(static_cast<int>(frame_cycle_));
    music_cycle_ = 0;
  }
  monitor.end_frame();
  ++frame_count;
}

std::span<const std::int16_t> Machine::end_audio_frame() { return synth.end_frame(frame_cycle_); }

void Machine::cycle(bool render) {
  const bool odd = (cycles_ & 1) != 0;  // the 1 MHz clock's trailing edge falls in this cycle

  // the 6502, held by BREAK, or stretched to the 1 MHz bus
  if (stretch_) {
    if (odd) {
      stretch_ = false;
      cpu.access();
    }
  } else if (!cpu_held_) {
    const bool starting = cpu.sync();
    cpu.decode();
    if (starting && step_hook) {
      if (cpu.interrupting()) {
        interrupt_pending_ = true;
      } else {
        step_hook(cpu.instruction_pc(), interrupt_pending_);
        interrupt_pending_ = false;
      }
    }
    const std::uint16_t a = cpu.address();
    if (a >= 0xFC00 && a < 0xFF00 && !(is_master(config_.model) && (acccon_ & 0x40) != 0 && !cpu.writing()) &&
        stretches(a)) {
      stretch_ = true;  // the access waits for a cycle on the 1 MHz edge: one or two more
    } else {
      cpu.access();
    }
  }

  // the second processor at 3 MHz: three of its cycles to two of the host's
  if (parasite) {
    parasite_phase_ += 3;
    while (parasite_phase_ >= 2) {
      parasite_phase_ -= 2;
      if (tube.clearing()) {
        tube.reset();  // the control register's T: the ULA's registers cleared while it is set
      }
      if (tube.parasite_reset()) {
        parasite->hold_reset();  // P: the second processor held in reset
      }
      parasite->tick();
    }
  }
  if (torch) {
    torch->tick();
  }

  video_cycle(odd, render);

  if (odd) {
    // CA1: the 6845's VSYNC
    if (!last_out_.vsync) {
      system_via.a.c1 = 0;
    }
    system_irq_ = system_via.phi2_trailing() || system_irq_;
    user_irq_ = user_via.phi2_trailing() || user_irq_;
    after_via_trailing();
    serial_ula_tick();
    if (has_disc()) {
      // the FDC a microsecond at a time; INTRQ and DRQ together make the NMI
      if (is_8271()) {
        i8271.clock(2);
        cpu.set_nmi(i8271.nmi());
      } else {
        fdc.clock(2);
        cpu.set_nmi(fdc.intrq() || fdc.drq());
      }
    }
    cpu.set_irq(system_irq_ || user_irq_ || acia.irq() || (tube_accessible() && tube.host_irq()) || (torch && torch->irq()));
  } else {
    system_irq_ = system_via.phi2_leading();
    user_irq_ = user_via.phi2_leading();
  }

  // the SN76489 at 4 MHz / 16: every eighth 2 MHz cycle, the write enable and the data bus as they are
  if ((cycles_ & 7) == 0) {
    const bool enabled = (latch_ & 0x01) == 0;
    const std::uint8_t data = system_via.a.p;
    if (chip_logging && enabled && (!last_sn_enabled_ || data != last_sn_write_)) {
      chip_log.push_back({frame_cycle_, emu::SoundChipLog::Kind::Sn76489, 0, data});
    }
    last_sn_enabled_ = enabled;
    last_sn_write_ = data;
    sn.tick(enabled, data, synth, frame_cycle_);
  }
  ++cycles_;
}

void Machine::after_via_trailing() {
  // the keyboard: auto-scan (latch bit 3 high) counts through the columns, raising CA2 for a column with a
  // key down in rows 1-7; otherwise port A selects a key and PA7 reads it
  if ((latch_ & 0x08) != 0) {
    if ((key_columns_[scan_column_] & 0xFE) != 0) {
      // (the line stays high: a key is down)
    } else {
      system_via.a.c2 = 0;
    }
    scan_column_ = static_cast<std::uint8_t>((scan_column_ + 1) & 0x0F);
  } else {
    const int key = system_via.a.p & 0x7F;
    const std::uint8_t column = key_columns_[static_cast<std::size_t>(key & 0x0F)];
    if ((column & 0xFE) == 0) {
      system_via.a.c2 = 0;
    }
    if ((column & (1 << (key >> 4))) == 0) {
      system_via.a.p &= 0x7F;
    }
  }
  // the joystick fire buttons on PB4 and PB5 (active low); on the Compact those are the EEPROM's lines
  const bool compact = is_compact(config_.model);
  if (!compact) {
    system_via.b.p = static_cast<std::uint8_t>((system_via.b.p & ~0x30) | (~(joystick_fire << 4) & 0x30));
  }
  update_latch();
  if (speech) {
    speech_lines();
  }
  if (compact) {
    // the EEPROM's data line as the VIA reads it
    system_via.b.p = static_cast<std::uint8_t>((system_via.b.p & ~0x10) | (eeprom.data_output() ? 0x10 : 0));
  }
  // the Compact's joystick on the user VIA's PB0-PB4 (active low: fire, left, down, up, right)
  if (is_compact(config_.model)) {
    const int j = compact_joystick;
    const int bits = ((j >> 3) & 1) << 4 | (j & 1) << 3 | ((j >> 1) & 1) << 2 | ((j >> 2) & 1) << 1 | ((j >> 4) & 1);
    user_via.b.p = static_cast<std::uint8_t>((user_via.b.p & ~0x1F) | (0x1F ^ bits));
  }
  // the ADC's end of conversion on CB1 (none on the Compact)
  if (!is_compact(config_.model)) {
    system_via.b.c1 = adc.tick() ? 1 : 0;
  }
  if (config_.amx_mouse) {
    amx_mouse_tick();
  }
  if (config_.printer) {
    printer_tick();
  }
}

// A parallel printer on the printer port, as b2 has it: CA2 (the VIA's strobe, pulse output) low takes the byte on
// port A; ten microseconds later the printer's ACK pulls CA1 low for one, which interrupts the MOS for the next.
void Machine::printer_tick() {
  if (printer_busy_ == 1) {
    user_via.a.c1 = 0;
  }
  if (printer_busy_ > 0) {
    --printer_busy_;
  } else if (user_via.a.c2 == 0) {
    if (printed.size() < kPrintedRoom) {
      printed.push_back(user_via.a.p);
    }
    printer_busy_ = 10;
  }
}

// The AMX mouse on the user port, as b2 has it: each step of movement toggles CB1 (X) or CB2 (Y), the VIA's
// interrupt for it, with the direction on PB0 (X) and PB2 (Y); the buttons on PB5-PB7, low while pressed. A step
// every 2,048 2 MHz cycles at most (about 976 a second: b2's, from a real Quest mouse's fastest).
void Machine::amx_mouse_tick() {
  if (((cycles_ >> 1) & 1023) == 0) {
    if (mouse_dx_ != 0) {
      mouse_signal_x_ ^= 1;
      const bool right = mouse_dx_ > 0;
      mouse_bits_ = static_cast<std::uint8_t>((mouse_bits_ & ~0x01) | ((right ? !mouse_signal_x_ : mouse_signal_x_) ? 0x01 : 0));
      mouse_dx_ += right ? -1 : 1;
    }
    if (mouse_dy_ != 0) {
      mouse_signal_y_ ^= 1;
      const bool down = mouse_dy_ > 0;
      mouse_bits_ = static_cast<std::uint8_t>((mouse_bits_ & ~0x04) | ((down ? mouse_signal_y_ : !mouse_signal_y_) ? 0x04 : 0));
      mouse_dy_ += down ? -1 : 1;
    }
  }
  mouse_bits_ = static_cast<std::uint8_t>((mouse_bits_ & 0x1F) | (~(mouse_buttons_ << 5) & 0xE0));
  user_via.b.p = mouse_bits_;
  user_via.b.c1 = mouse_signal_x_;
  user_via.b.c2 = mouse_signal_y_;
}

// Acorn's speech system on the slow data bus, as MAME's bbcb.cpp wires it: the addressable latch's bit 1 is the
// TMS5220's /RS and bit 2 its /WS; while /RS is low the chip drives port A with its status, and while /WS is low it
// is given port A; PB6 reads /INT and PB7 /READY.
void Machine::speech_lines() {
  auto& chip = speech->at(static_cast<int>(frame_cycle_), synth);
  const bool rs = (latch_ & 0x02) == 0;
  const bool ws = (latch_ & 0x04) == 0;
  chip.set_lines(static_cast<std::uint8_t>(((latch_ >> 1) & 1) << 1 | ((latch_ >> 2) & 1)));
  if (ws && !rs) {
    const std::uint8_t data = system_via.a.p;
    if (!speech_ws_ || data != speech_data_) {
      chip.data_w(data);
      speech_data_ = data;
    }
  } else if (rs && !ws) {
    system_via.a.p &= chip.status_r();
  }
  speech_ws_ = ws && !rs;
  system_via.b.p = static_cast<std::uint8_t>((system_via.b.p & 0x3F) | (chip.int_low() ? 0 : 0x40) |
                                              (chip.ready_low() ? 0x80 : 0));
}

// The Music 5000's DSP against the CPU: 6 MHz, three clocks a 2 MHz cycle, a channel every eight; a sample (all
// sixteen channels) every 128 clocks, stepped into the synth at the cycle it ends. A quarter of the DSP's range:
// all sixteen channels at full scale come to about the synth's own full scale.
void Machine::run_music_to(int cycle) {
  for (int c = music_cycle_; c < cycle; ++c) {
    music_phase_ += 3;
    while (music_phase_ >= devices::HtMusic::kClocksPerChannel) {
      music_phase_ -= devices::HtMusic::kClocksPerChannel;
      if (music->step_channel()) {
        const int l = music->left() / 4;
        const int r = music->right() / 4;
        if (l != music_left_ || r != music_right_) {
          synth.add_delta(static_cast<std::uint32_t>(c), l - music_left_, r - music_right_);
          music_left_ = l;
          music_right_ = r;
        }
      }
    }
  }
  music_cycle_ = std::max(music_cycle_, cycle);
}

void Machine::update_latch() {
  const std::uint8_t pb = system_via.b.p;
  const bool master = config_.model == Model::Master128;
  if (pb != old_pb_) {
    const auto mask = static_cast<std::uint8_t>(1 << (pb & 7));
    latch_ = (pb & 0x08) != 0 ? static_cast<std::uint8_t>(latch_ | mask) : static_cast<std::uint8_t>(latch_ & ~mask);
    // the Master's CMOS clock: PB6 its chip select, PB7 its address strobe (port A's value taken on
    // the strobe's falling edge)
    if (master && (pb & 0x40) != 0 && (old_pb_ & 0x80) != 0 && (pb & 0x80) == 0) {
      rtc.set_address(system_via.a.p);
    }
    // the Compact's EEPROM: PB5 its I2C clock, PB4 its data
    if (is_compact(config_.model)) {
      eeprom.update((pb & 0x20) != 0, (pb & 0x10) != 0);
    }
    old_pb_ = pb;
  }
  if (master) {
    // selected with the address strobe low: latch bit 1 reads it onto port A, bit 2's falling edge
    // writes port A to it
    if ((pb & 0x40) != 0 && (pb & 0x80) == 0) {
      if ((latch_ & 0x02) != 0) {
        system_via.a.p &= rtc.read();
      } else if ((old_latch_ & 0x04) != 0 && (latch_ & 0x04) == 0) {
        rtc.write(system_via.a.p);
      }
    }
    rtc.tick();
  }
  old_latch_ = latch_;
}

void Machine::video_cycle(bool odd, bool render) {
  if (ula.fast_6845() || odd) {
    crtc.clock();
    CrtcOut out;
    out.hsync = crtc.hsync();
    out.vsync = crtc.vsync();
    out.display = crtc.disptmg();
    out.cudisp = crtc.cudisp();
    out.raster = crtc.ra();
    const int ma = crtc.vma();
    std::uint16_t addr;
    if ((ma & 0x2000) != 0) {
      // teletext: 1K at &3C00 or &7C00 (MA11) on the B; at &7C00 on the others
      const std::uint16_t base = (config_.model == Model::B || config_.model == Model::A) && (ma & 0x0800) == 0 ? 0x3C00 : 0x7C00;
      addr = static_cast<std::uint16_t>((ma & 0x3FF) | base);
    } else {
      int a = ma;
      if ((a & 0x1000) != 0) {
        a -= kScreenWrap[static_cast<std::size_t>((latch_ >> 4) & 3)];
        a &= ~0x1000;
      }
      addr = static_cast<std::uint16_t>(((a << 3) | (out.raster & 7)) & 0x7FFF);
    }
    addr &= ram_mask_;
    if (display_shadow_) {
      addr = static_cast<std::uint16_t>(addr | 0x8000);
    }
    if (odd) {
      if (out.vsync && !last_out_.vsync) {
        saa.vsync();
      }
      if (ula.teletext()) {
        if (out.display) {
          if (!last_out_.display) {
            saa.start_of_line();
          }
        } else {
          ic15_byte_ |= 0x40;
          if (last_out_.display) {
            saa.end_of_line();
          }
        }
      }
      saa.byte(ic15_byte_, out.display);
      ic15_byte_ = (ma & 0x2000) != 0 ? ram[addr] : 0;
    }
    const std::uint8_t value = ram[addr];
    last_out_byte_ = value;
    ula.byte(value, out.cudisp);
    last_out_ = out;
  }

  if (ula.teletext()) {
    // CRS: the field's row of the rounded font in interlace sync and video mode
    const bool odd_row = (crtc.reg(8) & 3) == 3 && (last_out_.raster & 1) != 0;
    const auto d = saa.emit(odd_row);
    std::array<int, 6> dot{};
    for (int i = 0; i < 6; ++i) {
      dot[static_cast<std::size_t>(i)] = ((d.bits >> i) & 1) != 0 ? d.fg : d.bg;
    }
    pixels_[0] = VideoUla::argb(dot[0]);
    pixels_[1] = blend3(dot[0], dot[1], 2);
    pixels_[2] = blend3(dot[2], dot[1], 2);
    pixels_[3] = VideoUla::argb(dot[2]);
    pixels_[4] = VideoUla::argb(dot[3]);
    pixels_[5] = blend3(dot[3], dot[4], 2);
    pixels_[6] = blend3(dot[5], dot[4], 2);
    pixels_[7] = VideoUla::argb(dot[5]);
    ula.teletext_cursor(pixels_.data());
  } else {
    ula.emit(pixels_.data(), last_out_.display && last_out_.raster < 8);
  }
  for (int i = 0; i < kPixelsPerCycle; ++i) {
    monitor.video_clock(pixels_[static_cast<std::size_t>(i)], last_out_.hsync, last_out_.vsync, render);
  }
}

// ---- the Serial ULA (the cassette's half) ----

void Machine::serial_ula_write(std::uint8_t value) {
  serial_control_ = value;
  const bool motor = (value & 0x80) != 0;
  rs423_ = (value & 0x40) != 0;
  if (motor != motor_) {
    motor_ = motor;
    if (motor && deck.recording()) {
      rec_origin_ = cycles_;  // the tape moves again: the bit clock starts afresh
      rec_cell_ = 0;
      rec_half_ = 0;
    }
    // the relay: the deck follows it
    if (config_.auto_tape) {
      if (motor) {
        deck.play();
      } else {
        deck.stop(false);
      }
    }
    last_edge_ = cycles_;
  }
  serial_ula_lines();
}

// CTS: always low (clear) with the tape selected; high with RS423 and nothing connected. DCD: the tape's
// carrier, never with RS423 (AUG).
void Machine::serial_ula_lines() {
  acia.set_dcd(!rs423_ && tape_dcd_);
  acia.set_cts(rs423_);
}

// Each microsecond: the tape's edges timed into 1200 baud bit cells. A half-cycle of 2400 Hz is about
// 208 us, of 1200 Hz 417: four short halves make a 1, two long ones a 0 (a 300 baud bit is four cells,
// of which the ACIA's /64 divider takes one). No edge for 1.25 ms is silence.
void Machine::serial_ula_tick() {
  if (deck.recording()) {
    serial_ula_record();
    return;
  }
  rec_active_ = false;
  if (!motor_ || !deck.playing()) {
    return;
  }
  const bool level = deck.ear_bit(static_cast<std::int64_t>(cycles_));
  if (level != tape_level_) {
    const auto half = cycles_ - last_edge_;
    tape_level_ = level;
    last_edge_ = cycles_;
    tape_silent_ = false;
    if (half < 625) {
      long_halves_ = 0;
      if (++short_halves_ == 4) {
        short_halves_ = 0;
        tape_bit(1);
      }
    } else if (half < 2500) {
      short_halves_ = 0;
      if (++long_halves_ == 2) {
        long_halves_ = 0;
        tape_bit(0);
      }
    } else {
      short_halves_ = long_halves_ = 0;
    }
  } else if (!tape_silent_ && cycles_ - last_edge_ > 2500) {
    tape_silent_ = true;
    short_halves_ = long_halves_ = 0;
    tape_bit(-1);
  }
}

// ---- recording ----

void Machine::record_next_bit() {
  if (rec_frame_bits_ == 0 && !rs423_ && acia.transmit_ready()) {
    // a byte, framed as the ACIA's word select says: a start bit, 7 or 8 data bits (low first), a parity
    // bit, 1 or 2 stop bits
    const std::uint8_t byte = acia.transmit();
    const int word = (acia.control() >> 2) & 7;
    static constexpr int kData[8] = {7, 7, 7, 7, 8, 8, 8, 8};
    static constexpr int kParity[8] = {2, 1, 2, 1, 0, 0, 2, 1};  // 0 none, 1 odd, 2 even
    static constexpr int kStop[8] = {2, 2, 1, 1, 2, 1, 1, 1};
    const int data = kData[word];
    std::uint32_t frame = 0;  // the start bit, 0
    int n = 1;
    int ones = 0;
    for (int i = 0; i < data; ++i, ++n) {
      const int b = (byte >> i) & 1;
      ones += b;
      frame |= static_cast<std::uint32_t>(b) << n;
    }
    if (kParity[word] != 0) {
      const int p = kParity[word] == 2 ? (ones & 1) : ((ones & 1) ^ 1);
      frame |= static_cast<std::uint32_t>(p) << n++;
    }
    for (int i = 0; i < kStop[word]; ++i, ++n) {
      frame |= 1u << n;
    }
    rec_frame_ = frame;
    rec_frame_bits_ = n;
  }
  if (rec_frame_bits_ > 0) {
    rec_bit_ = static_cast<int>(rec_frame_ & 1);
    rec_frame_ >>= 1;
    --rec_frame_bits_;
  } else {
    rec_bit_ = 1;  // idle: the carrier
  }
}

void Machine::serial_ula_record() {
  if (!rec_active_) {
    rec_active_ = true;
    rec_origin_ = cycles_;
    rec_cell_ = 0;
    rec_half_ = 0;
    rec_frame_bits_ = 0;
    rec_out_ = false;
    record_next_bit();
  }
  if (!motor_) {
    return;  // the relay is open: the tape doesn't move
  }
  // 1200 baud with the ACIA dividing by 16, 300 with 64: a bit cell of 2 MHz / baud cycles
  const bool slow = (acia.control() & 3) == 2;
  const double cell = 2'000'000.0 / (slow ? 300.0 : 1200.0);
  const int halves = (rec_bit_ != 0 ? 4 : 2) * (slow ? 4 : 1);
  const auto edge = rec_origin_ + static_cast<std::uint64_t>(std::llround(
                                      (static_cast<double>(rec_cell_) + static_cast<double>(rec_half_ + 1) / halves) * cell));
  if (cycles_ < edge) {
    return;
  }
  rec_out_ = !rec_out_;
  deck.record_level(rec_out_, static_cast<std::int64_t>(edge));
  if (++rec_half_ == halves) {
    rec_half_ = 0;
    ++rec_cell_;
    record_next_bit();
  }
}

// beebjit's serial_ula_receive_tape_bit: DCD rises after 240 bits of carrier (about 0.2 s, measured on
// Ferranti ULAs; Star Drifter needs it) and drops again at the next bit
void Machine::tape_bit(int bit) {
  tape_dcd_ = false;
  if (bit == 1) {
    ++carrier_count_;
  } else {
    carrier_count_ = 0;
  }
  if (carrier_count_ == 240) {
    tape_dcd_ = true;
  }
  serial_ula_lines();
  if (!rs423_ && bit >= 0) {
    acia.receive_bit(bit == 1);
  }
}

// ---- the disc interface (b2's DiscInterface.cpp) ----

int Machine::fdc_address() const {
  switch (config_.disc) {
  case DiscInterface::Acorn1770:
  case DiscInterface::Watford1770: return 0xFE84;
  case DiscInterface::Opus1770: return 0xFE80;
  case DiscInterface::Master: return 0xFE28;
  default: return -1;
  }
}

int Machine::control_address() const {
  switch (config_.disc) {
  case DiscInterface::Acorn1770:
  case DiscInterface::Watford1770: return 0xFE80;
  case DiscInterface::Opus1770: return 0xFE84;
  case DiscInterface::Master: return 0xFE24;
  default: return -1;
  }
}

void Machine::disc_control_write(std::uint8_t value) {
  disc_control_ = value;
  int drive = -1;
  int side = 0;
  bool dden = true;
  bool reset = false;
  switch (config_.disc) {
  case DiscInterface::Acorn1770:
    // bit 0 drive 0, bit 1 drive 1, bit 2 side, bit 3 single density, bit 5 low: reset
    drive = (value & 1) != 0 ? 0 : (value & 2) != 0 ? 1 : -1;
    side = (value >> 2) & 1;
    dden = (value & 8) == 0;
    reset = (value & 32) == 0;
    break;
  case DiscInterface::Watford1770:
    // the DDB2 board: bit 0 single density, bit 1 side, bit 2 drive 1
    dden = (value & 1) == 0;
    side = (value >> 1) & 1;
    drive = (value & 4) != 0 ? 1 : 0;
    break;
  case DiscInterface::Opus1770:
    drive = value & 1;
    side = (value >> 1) & 1;
    dden = (value & 64) != 0;
    break;
  case DiscInterface::Master:
    // bit 0 drive 0, bit 1 drive 1, bit 2 low: reset, bit 4 side, bit 5 single density
    drive = (value & 1) != 0 ? 0 : (value & 2) != 0 ? 1 : -1;
    reset = (value & 4) == 0;
    side = (value >> 4) & 1;
    dden = (value & 32) == 0;
    break;
  default: return;
  }
  if (reset) {
    fdc.reset();
  }
  fdc.select(drive, side, dden);
}

// The latch read back, as b2 gives it (GetByteFromControl): the selection rebuilt, a drive always
// shown (the DFS 2.26's hardware check needs one in bits 0-1)
std::uint8_t Machine::disc_control_read() const {
  const int drive = fdc.selected_drive();
  const int side = fdc.selected_side();
  const std::uint8_t v = disc_control_;
  switch (config_.disc) {
  case DiscInterface::Acorn1770:
    return static_cast<std::uint8_t>(((v & 8) == 0 ? 8 : 0) | (side != 0 ? 4 : 0) | (drive == 0 ? 1 : 2));
  case DiscInterface::Watford1770:
    return static_cast<std::uint8_t>((v & 1) | (side != 0 ? 2 : 0) | (drive != 0 ? 4 : 0));
  case DiscInterface::Opus1770:
    return static_cast<std::uint8_t>((v & 64) | (side != 0 ? 2 : 0) | (drive != 0 ? 1 : 0));
  case DiscInterface::Master:
    return static_cast<std::uint8_t>((v & 32) | (side != 0 ? 16 : 0) | (drive == 0 ? 1 : drive == 1 ? 2 : 0));
  default: return 0xFF;
  }
}

void Machine::insert_disk(int drive, std::shared_ptr<devices::FluxDisk> disk) {
  auto& d = drives_[static_cast<std::size_t>(drive & 1)];
  d.disk = std::move(disk);
}

// ---- state ----

void Machine::sync_state(emu::StateArchive& ar) {
  ar.section("bbcmicro_machine", 1, [&] {
    cpu.sync_state(ar);
    system_via.sync_state(ar);
    user_via.sync_state(ar);
    crtc.sync_state(ar);
    ula.sync_state(ar);
    saa.sync_state(ar);
    sn.sync_state(ar);
    adc.sync_state(ar);
    acia.sync_state(ar);
    if (has_disc()) {
      if (is_8271()) {
        i8271.sync_state(ar);
      } else {
        fdc.sync_state(ar);
      }
      drives_[0].sync_state(ar);
      drives_[1].sync_state(ar);
      ar.sync("disc_control", disc_control_);
    }
    if (parasite) {
      tube.sync_state(ar);
      parasite->sync_state(ar);
      ar.sync("parasite_phase", parasite_phase_);
    }
    if (torch) {
      torch->sync_state(ar);
    }
    deck.sync_state(ar);
    ar.sync("serial_control", serial_control_);
    ar.sync("motor", motor_);
    ar.sync("rs423", rs423_);
    ar.sync("tape_dcd", tape_dcd_);
    ar.sync("carrier_count", carrier_count_);
    ar.sync("tape_level", tape_level_);
    ar.sync("tape_silent", tape_silent_);
    ar.sync("last_edge", last_edge_);
    ar.sync("short_halves", short_halves_);
    ar.sync("long_halves", long_halves_);
    ar.section("recording", 1, [&] {
      ar.sync("origin", rec_origin_);
      ar.sync("cell", rec_cell_);
      ar.sync("frame", rec_frame_);
      ar.sync("frame_bits", rec_frame_bits_);
      ar.sync("bit", rec_bit_);
      ar.sync("half", rec_half_);
      ar.sync("out", rec_out_);
      ar.sync("active", rec_active_);
    });
    if (config_.printer) {
      ar.section("printer", 1, [&] { ar.sync("busy", printer_busy_); });
    }
    if (music) {
      ar.section("music5000", 1, [&] {
        ar.sync("page", music_page_);
        ar.sync("cycle", music_cycle_);
        ar.sync("phase", music_phase_);
        ar.sync("left", music_left_);
        ar.sync("right", music_right_);
        music->sync_state(ar);
      });
    }
    if (speech) {
      ar.section("speech", 1, [&] {
        ar.sync("data", speech_data_);
        ar.sync("ws", speech_ws_);
        speech->sync_fields(ar);
      });
    }
    if (config_.amx_mouse) {
      ar.section("amx_mouse", 1, [&] {
        ar.sync("dx", mouse_dx_);
        ar.sync("dy", mouse_dy_);
        ar.sync("buttons", mouse_buttons_);
        ar.sync("bits", mouse_bits_);
        ar.sync("signal_x", mouse_signal_x_);
        ar.sync("signal_y", mouse_signal_y_);
      });
    }
    if (config_.model == Model::Master128) {
      rtc.sync_state(ar);
    } else if (is_compact(config_.model)) {
      eeprom.sync_state(ar);
    }
    monitor.sync_state(ar);
    synth.sync_state(ar);
    ar.sync_vector("ram", ram);
    ar.sync_vector("andy", andy_);
    ar.sync_vector("hazel", hazel_);
    for (std::size_t i = 0; i < 16; ++i) {
      if (config_.sideways_ram[i]) {
        ar.sync_vector("swram", roms_[i]);
      }
    }
    ar.sync("romsel", romsel_);
    ar.sync("acccon", acccon_);
    ar.sync("stretch", stretch_);
    ar.sync("cpu_held", cpu_held_);
    ar.sync("latch", latch_);
    ar.sync("old_pb", old_pb_);
    ar.sync("old_latch", old_latch_);
    ar.sync_array("key_columns", std::span(key_columns_));
    ar.sync("scan_column", scan_column_);
    ar.sync("system_irq", system_irq_);
    ar.sync("user_irq", user_irq_);
    ar.sync("out_hsync", last_out_.hsync);
    ar.sync("out_vsync", last_out_.vsync);
    ar.sync("out_display", last_out_.display);
    ar.sync("out_cudisp", last_out_.cudisp);
    ar.sync("out_raster", last_out_.raster);
    ar.sync("ic15", ic15_byte_);
    ar.sync("last_video_byte", last_out_byte_);
    ar.sync("last_sn_write", last_sn_write_);
    ar.sync("last_sn_enabled", last_sn_enabled_);
    ar.sync("cycles", cycles_);
    ar.sync("frame_count", frame_count);
    if (ar.is_reading()) {
      update_paging();
    }
  });
}

// The Tube on the host's bus: on the Master only while ACCCON's ITU bit picks the external one (clear)
bool Machine::external_tube_selected() const { return !is_master(config_.model) || (acccon_ & 0x10) == 0; }
bool Machine::tube_accessible() const { return parasite != nullptr && external_tube_selected(); }
bool Machine::torch_accessible() const { return torch != nullptr && external_tube_selected(); }

} // namespace vitrine::cores::bbc
