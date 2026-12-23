// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
//
// Technical information from "The Amstrad CPC CRTC Compendium" v1.11 by Longshot / Logon System
// (CC BY-NC-ND): facts only, cited by section (ACCC n.n); none of its text is reproduced.

#include "cores/amstradcpc/machine.h"

#include "cores/amstradcpc/m4_board.h"
#include "emu/types.h"

#include <algorithm>
#include <cstring>
#include <stdexcept>

namespace vitrine::cores::cpc {

namespace {

constexpr int kCpuHz = 4'000'000;
constexpr std::size_t kPage = 0x4000;
// A frame ends on the CRTC's VSYNC or the monitor's roll, but not before a whole frame's CPU time (a
// 50 Hz field at 4 MHz) has run: an unprogrammed CRTC (a Plus at reset, before its cartridge has set
// it up) makes a VSYNC every microsecond or so, which would starve the CPU.
constexpr std::int64_t kMinFrameCpuCycles = 79872;
// The Aleste's high resolution slows its CPU to 13.333 MHz / 4, five sixths of 4 MHz: its frame has as many fewer
// cycles.
constexpr double kAlesteHighCpuHz = 40'000'000.0 / 12;
constexpr std::int64_t kMinHighFrameCpuCycles = kMinFrameCpuCycles * 5 / 6;
// Four fields of Gate Array clocks: a safety net for a CRTC whose VSYNC never falls (and so gives
// neither way out): far outside anything a program does, and the monitor's own hold range.
constexpr int kMaxFrameGaClocks = 4 * 312 * 64 * 16;
// The tape transport runs down for a tenth of a second when its motor stops.
constexpr std::int64_t kCoastCycles = kCpuHz / 10;
// The light pen latch of the CRTC sees the gun a few characters after the beam passes (crtc6845.h).

GateArrayType gate_array_for(Model m) {
  switch (m) {
  case Model::Cpc464:
  case Model::Cpc664: return GateArrayType::Amstrad40008;
  case Model::Cpc6128: return GateArrayType::Amstrad40010;
  case Model::KcCompact: return GateArrayType::KcCompactLogic;
  case Model::Aleste520: return GateArrayType::AlesteLogic;
  default: return GateArrayType::Amstrad40489;
  }
}

Crtc::Type crtc_type_of(int t) { return static_cast<Crtc::Type>(t); }

// The KC compact's CIO, selected by A12 low: its A1 pin is A9, its A0 pin A8 inverted, which puts port A, the printer's,
// at the CPC's &EFxx (then control &EExx, port C &EDxx and port B &ECxx).
devices::Z8536::Address kc_cio_address(std::uint16_t port) {
  return static_cast<devices::Z8536::Address>(((port >> 8) & 2) | ((~port >> 8) & 1));
}

} // namespace

// ---- the CPU link ----

std::uint8_t Link::FetchMemory(std::uint16_t a) { return m->last_bus_read = m->read_memory(a); }
std::uint8_t Link::ReadMemory(std::uint16_t a) {
  if (m->mem_access_hook) [[unlikely]] {
    m->mem_access_hook(a, false);
  }
  return m->last_bus_read = m->read_memory(a);
}
void Link::WriteMemory(std::uint16_t a, std::uint8_t v) {
  if (m->mem_access_hook) [[unlikely]] {
    m->mem_access_hook(a, true);
  }
  m->write_memory(a, v);
}
std::uint8_t Link::ReadHardware(std::uint16_t port) {
  if (m->port_access_observer) {
    m->port_access_observer(port, false);
  }
  return m->read_port(port);
}
void Link::WriteHardware(std::uint16_t port, std::uint8_t v) {
  ++m->bus_writes;
  if (m->port_access_observer) {
    m->port_access_observer(port, true);
  }
  m->write_port(port, v);
}
// Read by the Z80 only when it acknowledges an interrupt in IM 2: a classic CPC leaves the bus floating,
// a Plus drives the ASIC's vector (whether or not the ASIC is unlocked: Chany's Dreamend depends on it).
std::uint8_t Link::FetchDB() { return m->push_bus(); }
void Link::OnExecFetch(std::uint16_t) {
  if (m->loader_accel.watching()) [[unlikely]] {
    m->loader_accel.at_fetch(*m);
  }
}
void Link::IRQACKCallback() { m->ga.iorqa(); }

// ---- the speech synthesiser ----

SpeechUnit::SpeechUnit(Speech type, std::vector<std::uint8_t> rom)
    : type_(type), chip_(std::move(rom), type == Speech::Dktronics ? 4'000'000 : 3'120'000, kCpuHz) {}

bool SpeechUnit::write_port(std::uint16_t port, std::uint8_t value, int cycle, devices::StereoSynth& out) {
  if (!decodes(port)) {
    return false;
  }
  chip_.write(value, cycle, out);
  return true;
}

// The status byte: the SSA-1 has SBY in bit 7 and LRQ (busy) in bit 6; the Dk'tronics LRQ in bit 7.
int SpeechUnit::read_port(std::uint16_t port, int cycle, devices::StereoSynth& out) {
  if (!decodes(port)) {
    return -1;
  }
  const auto& chip = chip_.at(cycle, out);
  const bool busy = !chip.load_request();
  return type_ == Speech::Ssa1 ? 0x3F | (chip.standby() ? 0x80 : 0) | (busy ? 0x40 : 0) : 0x7F | (busy ? 0x80 : 0);
}

void SpeechUnit::end_frame(int frame_cycles, devices::StereoSynth& out) { chip_.end_frame(frame_cycles, out); }

void SpeechUnit::reset() { chip_.reset(); }

void SpeechUnit::sync_state(emu::StateArchive& ar) {
  ar.section("SpeechSynthesiser", 1, [&] { chip_.sync_fields(ar); });
}

// ---- the machine ----

Machine::Machine(Config config)
    : cpu(Link{this}), ga(*this, gate_array_for(config.model)), crtc(crtc_type_of(config.crtc_type), ga), ppi(*this),
      monitor(devices::CrtMonitor::Profile::ctm644(config.visible_border)), synth(8192), config_(std::move(config)) {
  // RAM0-RAM7, then the memory expansion's banks above the 6128's own second 64K
  ram_.assign(static_cast<std::size_t>(4 + 4 * config_.ram_banks) * kPage, 0);
  cpu.IoOnThirdMicrosecond = true;  // OUT (C),r8's I/O on its 3rd microsecond (ACCC 4.4.3)
  ppi.asic_quirks = is_plus(config_.model);
  if (is_plus(config_.model)) {
    asic_ = std::make_unique<Asic>(*this);
  }
  monitor.set_asic_calibrated(crtc.crtc_type() >= 3);  // aligned for an ASIC machine's later HSYNC (ACCC 15.1)
  if (config_.light_gun == LightGun::WestPhaser) {
    monitor.set_sensor_shape(devices::CrtMonitor::SensorShape::Pulse);
  }

  ay.set_variant(devices::Ay3891x::Variant::AY_3_8912);
  ay.init_variable(1'000'000, kCpuHz);  // the Gate Array's 16 MHz / 16; frames of any length
  ay.port_a_input = [this] { return read_keyboard_line(); };
  synth.set_rates(kCpuHz, emu::kAudioSampleRate);

  if (config_.speech != Speech::None && config_.model != Model::Gx4000) {
    speech_ = std::make_unique<SpeechUnit>(config_.speech, config_.sp0256_rom);
  }

  if (config_.kc_compact()) {
    kc_ = std::make_unique<KcCompactInterrupts>();
    ga.set_colour_rom(config_.colour_rom);
    // the floppy unit's drives are 5.25-inch ones, of 80 tracks and two sides
    drive_a_.set_profile(devices::FloppyDriveProfile::kFloppy525);
  }
  if (config_.aleste()) {
    aleste_ = std::make_unique<AlesteBoard>(config_.colour_rom);
    expansion_roms_[3] = config_.boot_rom;
    drive_a_.set_profile(devices::FloppyDriveProfile::kFloppy35);
  }
  if (config_.disk_fitted()) {
    fdc_.drives[0] = &drive_a_;
    fdc_.drives[2] = &drive_a_;  // only US0 is wired: unit 2 is drive A again (Kevin Thacker's fdc_gen)
    if (config_.second_drive) {
      drive_b_ = std::make_unique<devices::FloppyDrive>(config_.kc_compact() ? devices::FloppyDriveProfile::kFloppy525
                                                        : config_.aleste()   ? devices::FloppyDriveProfile::kFloppy35
                                                                             : devices::FloppyDriveProfile::kEme150);
      fdc_.drives[1] = drive_b_.get();
      fdc_.drives[3] = drive_b_.get();
    }
    fdc_.configure_timing(kCpuHz);
    fdc_.fm_reads = false;  // the data separator is MFM only (fdc_gen on a 6128: FM reads find nothing)
    drive_a_.configure_timing(kCpuHz);
    if (drive_b_) {
      drive_b_->configure_timing(kCpuHz);
    }
    fdc_.reset();
  }

  // the ROMs: on the Plus range the cartridge is the ROM (the core inserts one); otherwise the firmware
  if (!is_plus(config_.model)) {
    const auto load = [](std::array<std::uint8_t, kPage>& dst, const std::vector<std::uint8_t>& src) {
      std::fill(dst.begin(), dst.end(), std::uint8_t{0});
      std::copy_n(src.begin(), std::min(src.size(), dst.size()), dst.begin());
    };
    load(lower_rom_, config_.os_rom);
    load(rom0_, config_.basic_rom);
    if (!config_.amsdos_rom.empty()) {
      load(rom7_, config_.amsdos_rom);
      rom7_fitted_ = true;
    }
  }
  select_ram_bank();
  refresh_paged_roms();
  ga.reset();
  hard_reset();
}

Machine::~Machine() = default;

// ---- paging ----

// What an unpopulated ROM slot reads: the bus floats high.
namespace {
const std::array<std::uint8_t, kPage> kUnmappedRom = [] {
  std::array<std::uint8_t, kPage> a{};
  a.fill(0xFF);
  return a;
}();
} // namespace

const std::uint8_t* Machine::bank(int slot) const {
  return slot >= 0 && slot < 32 && !cartridge_[static_cast<std::size_t>(slot)].empty()
             ? cartridge_[static_cast<std::size_t>(slot)].data()
             : kUnmappedRom.data();
}

// Which physical ROM each paging slot shows. Without a cartridge: the OS low, and the selected upper ROM
// (an empty position reads BASIC, position 0, which the firmware's ROM walk relies on). With one, the ASIC
// fills the table from the cartridge (MAME's enumerate_roms): positions 128-159 are banks 0-31, position 7
// is bank 3 (AMSDOS), every other position bank 1 (BASIC); the lower ROM is RMR2's bank, 0 at reset.
void Machine::refresh_paged_roms() {
  if (!cartridge_inserted_) {
    paged_lower_rom_ = lower_rom_.data();
    const int p = upper_rom_position_;
    if (p == 7 && rom7_fitted_) {
      paged_upper_rom_ = rom7_.data();
    } else if (p >= 0 && p < 16 && !expansion_roms_[static_cast<std::size_t>(p)].empty()) {
      paged_upper_rom_ = expansion_roms_[static_cast<std::size_t>(p)].data();
    } else {
      paged_upper_rom_ = rom0_.data();
    }
  } else {
    paged_lower_rom_ = bank(asic_ ? asic_->lower_rom_bank : 0);
    const int p = upper_rom_position_;
    paged_upper_rom_ = p >= 128 && p < 160 ? bank(p - 128) : p == 7 ? bank(3) : bank(1);
  }
  repage();
}

// The four 16K pages of the 64K bank the MMR selects (RAM4-RAM7 unless a memory expansion is fitted and a
// higher bank chosen; banks the expansion does not have mirror the ones it does).
void Machine::select_ram_bank() {
  const int bank_count = config_.model == Model::Cpc6128 ? config_.ram_banks : 1;
  const int b = (pal.mmr() >> 3) & (bank_count - 1);
  for (int i = 0; i < 4; ++i) {
    x_pages_[static_cast<std::size_t>(i)] = b == 0 ? 4 + i : 8 + (b - 1) * 4 + i;
  }
  repage();
}

// The CPU's view: the 6128's eight RAM configurations (CPCWiki, "Gate Array: RAM configuration"), the
// ROMs over the top for reads, and the Plus's register page at &4000.
void Machine::repage() {
  if (aleste_) {
    repage_aleste();
    return;
  }
  const int c = config_.ram_banking() ? pal.ram_config() : 0;
  const auto page = [&](int p) { return ram_.data() + static_cast<std::size_t>(p) * kPage; };
  const auto x = [&](int n) { return page(x_pages_[static_cast<std::size_t>(n - 4)]); };
  const int lower_slot = asic_ ? asic_->lower_rom_slot : 0;

  std::array<std::uint8_t*, 4> ram{};
  ram[0] = c == 2 ? x(4) : page(0);
  switch (c) {
  case 0:
  case 1: ram[1] = page(1); break;
  case 2:
  case 5: ram[1] = x(5); break;
  case 3: ram[1] = page(3); break;
  case 4: ram[1] = x(4); break;
  case 6: ram[1] = x(6); break;
  default: ram[1] = x(7); break;
  }
  ram[2] = c == 2 ? x(6) : page(2);
  ram[3] = c == 1 || c == 2 || c == 3 ? x(7) : page(3);

  for (std::size_t s = 0; s < 4; ++s) {
    write_[s] = ram[s];
    read_[s] = ram[s];
  }
  overlay_roms(lower_slot);
  if (asic_ && asic_->page_mapped) {
    read_[1] = nullptr;
    write_[1] = nullptr;
  }
}

void Machine::overlay_roms(int lower_slot) {
  if (lower_rom_paged_ && paged_lower_rom_ != nullptr && lower_slot <= 2) {
    read_[static_cast<std::size_t>(lower_slot)] = paged_lower_rom_;
  }
  if (upper_rom_paged_ && paged_upper_rom_ != nullptr) {
    read_[3] = paged_upper_rom_;
  }
}

// The Aleste's view: its mapper's pages, or the 6128's configurations of them.
void Machine::repage_aleste() {
  for (int section = 0; section < 4; ++section) {
    const auto s = static_cast<std::size_t>(section);
    write_[s] = aleste_->section_swapped(section)
                    ? nullptr
                    : ram_.data() + static_cast<std::size_t>(aleste_->page(section)) * kPage;
    read_[s] = write_[s];
  }
  overlay_roms(0);
}

// Where in RAM an address lies whose section is read in the high resolution's order.
std::size_t Machine::aleste_address(std::uint16_t addr) const {
  const auto page = static_cast<std::size_t>(aleste_->page(addr >> 14));
  return AlesteBoard::swap_address(page * kPage + (addr & (kPage - 1)));
}

void Machine::write_extend_port(std::uint8_t value) {
  fdc_catch_up();  // the CPU's clock may change
  aleste_->write_extend(value);
  ga.aleste_port_written();
  repage();
}

std::uint8_t Machine::read_memory(std::uint16_t addr) {
  const auto* p = read_[addr >> 14];
  if (p != nullptr) {
    return p[addr & (kPage - 1)];
  }
  return aleste_ ? ram_[aleste_address(addr)] : asic_->read_page(addr);
}

void Machine::write_memory(std::uint16_t addr, std::uint8_t value) {
  ++bus_writes;
  auto* p = write_[addr >> 14];
  if (p != nullptr) {
    p[addr & (kPage - 1)] = value;
  } else if (aleste_) {
    ram_[aleste_address(addr)] = value;
  } else {
    asic_->write_page(addr, value);
  }
}

std::uint8_t Machine::peek(std::uint16_t addr) const {
  const auto* p = read_[addr >> 14];
  if (p == nullptr && aleste_) {
    return ram_[aleste_address(addr)];
  }
  return p != nullptr ? p[addr & (kPage - 1)] : 0xFF;
}

// ---- ports ----

// An IN. The CRTC and the PPI answer; the FDC on a machine with a drive; a speech synthesiser. The Gate
// Array, PAL, ROM select and printer port are write-only and drive nothing, so with nobody answering the
// bus floats high - which is also what a write-only CRTC function receives from the read.
std::uint8_t Machine::read_port(std::uint16_t port) {
  int result = 0;
  bool response = false;
  // the Plus ASIC's Gate Array does not decode RD: an IN from its port writes the data bus, which still
  // holds the last byte fetched (Arnold's asictest, "IN set colour"). The classic Gate Array ignores reads.
  if ((port & 0x8000) == 0 && (port & 0x4000) != 0 && asic_) {
    ga.write_port(port, last_bus_read);
  }
  // &BExx is the status register and &BFxx the readable registers: which answer, and with what, is how
  // the five chips are told apart (ACCC 28.1.8, 28.1.9)
  if ((port & 0x4000) == 0) {
    int r = 0;
    if (crtc.read_port(port, r)) {
      result |= r;
      response = true;
    }
  }
  if ((port & 0x0800) == 0) {
    result |= ppi.read((port >> 8) & 3);
    response = true;
  }
  if (kc_ && (port & 0x1000) == 0) {
    result |= kc_->cio.read(kc_cio_address(port));
    response = true;
  }
  if ((port & 0x0400) == 0 && (port & 0x80) == 0 && config_.disk_fitted()) {
    // the FDC: A8 high with A0 the register (status, data); A8 low is the motor latch, which reads nothing
    if ((port & 0x100) != 0) {
      fdc_catch_up();
      result |= (port & 1) != 0 ? fdc_.read_data() : fdc_.read_status();
    }
    response = true;
  }
  if (aleste_ && (port & 0x8000) == 0) {
    result |= aleste_->read_page(port);
    response = true;
  }
  if (speech_) {
    if (const int s = speech_->read_port(port, frame_cycle(), synth); s >= 0) {
      result = response ? result & s : s;
      response = true;
    }
  }
  if (!response) {
    result = 0xFF;
  }
  read_writes_the_crtc(port, static_cast<std::uint8_t>(result));
  return static_cast<std::uint8_t>(result);
}

// An OUT: the decode is partial, so one write can reach several devices.
void Machine::write_port(std::uint16_t port, std::uint8_t value) {
  if (port_write_hook) {
    port_write_hook(port, value);
  }
  magnum_port_write(port, value);  // the Magnum Light Phaser listens at &FBFE
  if (speech_) {
    speech_->write_port(port, value, frame_cycle(), synth);
  }
  if (amdrum_fitted_ && (port & 0xFF00) == 0xFF00) {
    // Cheetah's Amdrum: a ZN428 8-bit DAC, unsigned with &80 the middle, written at any &FFxx (its software leaves
    // the PPI's port C in the low byte)
    amdrum_.set_both(synth, static_cast<std::uint32_t>(std::max(frame_cycle(), 0)), value);
  }
  if (m4_ && m4_->write_port(port, value, frame_count)) {
    return;  // &FExx and &FCxx decode nothing else on the machine
  }
  if (aleste_ && aleste_->timer_selected()) {
    aleste_->write_timer(port, static_cast<std::uint8_t>(ppi.port_a_bus()));
  }
  if ((port & 0x8000) == 0 && (port & 0x4000) != 0) {
    ga.write_port(port, value);
  }
  if (aleste_ && (port & 0x8000) == 0 && (value & 0xC0) == 0xC0) {
    aleste_->write_page(port, value);
    repage();
  }
  if (aleste_ && AlesteBoard::decodes_extend(port)) {
    write_extend_port(value);
  }
  if ((port & 0x8000) == 0 && config_.ram_banking() && pal.write(value)) {
    select_ram_bank();
  }
  if ((port & 0x4000) == 0 && !defer_crtc_write(port, value)) {
    write_crtc_port(port, value);
  }
  if ((port & 0x2000) == 0) {
    // decoded on every model: the firmware walks the expansion ROMs with it, and on the Plus range and
    // the GX4000 it is how the cartridge's banks are reached
    upper_rom_position_ = value;
    refresh_paged_roms();
  }
  if ((port & 0x1000) == 0) {
    if (kc_) {
      kc_cio_write(port, value);
    } else if (!aleste_) {  // (the Aleste's printer is on its PSG's port B)
      printer_write(value);
    }
  }
  if ((port & 0x0800) == 0) {
    ppi.write((port >> 8) & 3, value);
  }
  if ((port & 0x0400) == 0 && (port & 0x80) == 0 && config_.disk_fitted()) {
    fdc_catch_up();
    if ((port & 0x100) != 0) {
      fdc_.write_data(value);
    } else {
      // one MOTOR ON line for both drives
      fdc_motor_ = value != 0;
      drive_a_.motor_on = fdc_motor_;
      if (drive_b_) {
        drive_b_->motor_on = fdc_motor_;
      }
    }
  }
}

// A byte the CRTC takes. The ASIC's unlock sequence rides on the register-select function (&BC00), which
// the CRTC never notices.
void Machine::write_crtc_port(std::uint16_t port, std::uint8_t value) {
  if (asic_ && ((port >> 8) & 3) == 0) {
    asic_->on_register_select_write(value);
    ga.gate_array_unlocked = asic_->unlocked;
  }
  // OUTI, OUTD, OTIR and OTDR (ED A3, AB, B3, BB), which CRTC 1 times differently
  crtc.set_write_is_block_out((cpu.opcode & 0xE7) == 0xA3);
  crtc.write_port(port, value);
  crtc.set_write_is_block_out(false);
  if (crtc_write_observer) {
    crtc_write_observer(port);
  }
}

// OUT (C),r8 lasts 4 us and does its I/O on the 3rd; the CRTC of CRTC 3 and 4 samples it on the 4th
// (ACCC 4.4.3-4.4.4: the ASICs clock the CRTC differently). Only the CRTC waits: the Gate Array's own
// functions take it on the 3rd on every machine (Shaker A9 B). Only OUT (C),r8 has an ED-prefixed
// opcode 01rrr001.
bool Machine::defer_crtc_write(std::uint16_t port, std::uint8_t value) {
  const int t = crtc.crtc_type();
  if ((t != 3 && t != 4) || (cpu.opcode & 0xC7) != 0x41) {
    return false;
  }
  apply_deferred_crtc_write(true);  // the next OUT is at least 3 us away: none can still be waiting
  crtc_write_pending_ = true;
  crtc_write_port_ = port;
  crtc_write_value_ = value;
  crtc_write_due_ = cpu.TotalExecutedCycles + 4;
  return true;
}

void Machine::apply_deferred_crtc_write(bool force) {
  if (!crtc_write_pending_ || (!force && cpu.TotalExecutedCycles < crtc_write_due_)) {
    return;
  }
  crtc_write_pending_ = false;
  write_crtc_port(crtc_write_port_, crtc_write_value_);
}

// The CRTC is not wired to RD and WR, so an IN to one of its write functions (select &BCxx, write &BDxx)
// sends it whatever is on the data bus - the value the read returns (ACCC 4.4.2).
void Machine::read_writes_the_crtc(std::uint16_t port, std::uint8_t bus) {
  if ((port & 0x4000) != 0 || (port & 0x0200) != 0) {
    return;
  }
  if (asic_ && (port & 0x0100) == 0) {
    asic_->on_register_select_write(bus);
    ga.gate_array_unlocked = asic_->unlocked;
  }
  crtc.write_port(port, bus);
}

// The KC compact's CIO, whose port A is the printer port, bit 7 its /STROBE. Told as a CPC's port, which inverts bit 7
// itself, whatever the program made of the CIO's own polarity. An input's pin is high, with nothing to drive it.
void Machine::kc_cio_write(std::uint16_t port, std::uint8_t value) {
  kc_->cio.write(kc_cio_address(port), value);
  kc_->watch_counter();
  ga.refresh_interrupt();
  const auto printer = static_cast<std::uint8_t>(kc_->cio.pins(devices::Z8536::Port::A) ^ 0x80);
  if (printer != printer_port_) {
    printer_write(printer);
  }
}

// The Magnum Light Phaser: software reads the trigger by writing &7F then &80 to &FBFE. On that rising
// edge of D7 a gun whose trigger is released pulses the light pen input at once; one whose trigger is
// held pulses only on light (muckypaws.com, "Amstrad CPC Magnum Light Gun"; cpcwiki.eu).
void Machine::magnum_port_write(std::uint16_t port, std::uint8_t value) {
  if (config_.light_gun != LightGun::Magnum || port != 0xFBFE) {
    return;
  }
  const bool d7 = (value & 0x80) != 0;
  if (d7 && !magnum_d7_ && !gun_trigger) {
    crtc.light_pen_strobe();
  }
  magnum_d7_ = d7;
}

// The gun's sensor has risen as the beam swept a lit part of where it aims. The Trojan passes every rise
// to the CRTC's light pen input; the Magnum only while its trigger is held.
void Machine::light_sensed() {
  if (config_.light_gun == LightGun::Trojan || (config_.light_gun == LightGun::Magnum && gun_trigger)) {
    crtc.light_pen_strobe();
  }
}

// A Digiblaster-style 8-bit DAC on the printer port (silent unless its volume is above 0).
void Machine::printer_write(std::uint8_t value) {
  // a printer takes bits 0-6 as bit 7 (the strobe, inverted to the port's /STROBE) rises: the firmware's MC PRINT
  // CHAR (6128 OS &0845) writes the byte with bit 7 clear, then set, then clear
  if (config_.printer && (~printer_port_ & value & 0x80) != 0 && printed.size() < kPrintedRoom) {
    // (the KC compact's eighth data line is the cassette output's: handbook, table 2.8)
    const int eighth = kc_ && (ppi.port_c_latch() & 0x20) != 0 ? 0x80 : 0;
    printed.push_back(static_cast<std::uint8_t>((value & 0x7F) | eighth));
  }
  printer_port_ = value;
  const int level = printer_dac_volume_ == 0
                        ? 0
                        : (((value ^ 0x80) - 0x80) * printer_dac_volume_ * (32767 / 3)) / (128 * 100);
  if (level == printer_level_) {
    return;
  }
  synth.add_delta(static_cast<std::uint32_t>(frame_cycle()), level - printer_level_, level - printer_level_);
  printer_level_ = level;
}

// ---- the PSG, on PPI port A, its function lines on port C's top two bits ----

void Machine::psg_port_write(int value) {
  switch (psg_function_) {
  case 3:
    // the whole byte is latched: 16 and above select nothing (reads &FF, writes go nowhere)
    ay.select_register(value & 0xFF);
    break;
  case 2:
    ay.update(synth, frame_cycle());
    log_psg(ay.selected_register(), value);
    ay.write(value);
    break;
  default: break;  // inactive, or read
  }
}

// A register write from the Plus ASIC's DMA, which the CPU must not notice: the CPU's selection survives
// and the function lines are not touched (Arnold's DMA_PHASE_* sequence).
void Machine::dma_write(int reg, int value) {
  const int selected = ay.selected_register();
  ay.select_register(reg & 0x0F);
  ay.update(synth, frame_cycle());
  log_psg(reg & 0x0F, value);
  ay.write(value);
  ay.select_register(selected);
}

void Machine::log_psg(int reg, int value) {
  if (chip_logging && reg < 16 && chip_log.size() < chip_log.capacity()) {
    chip_log.push_back({static_cast<std::uint32_t>(std::max(frame_cycle(), 0)), emu::SoundChipLog::Kind::Ay,
                        static_cast<std::uint8_t>(reg), static_cast<std::uint8_t>(value)});
  }
}

// PPI port B: VSYNC, the distributor ID (7, Amstrad), 50 Hz, /EXP, the printer's BUSY and the cassette.
int Machine::ppi_port_b_input() {
  int v = 0x0E | 0x10 | (config_.printer ? 0 : 0x40);  // (BUSY: high with no printer plugged in)
  if (kc_) {
    // the KC compact's straps (circuit diagram, sheet 1): bits 4 and 3 high, 2 low, 1 /TEST and 5 /EXP, both pulled up
    v = 0x3A | (config_.printer ? 0 : 0x40);
  }
  if (aleste_) {
    // bit 1 is the disk controller's INT; bits 2 to 4 are pulled up and bit 5 grounded (D17)
    fdc_catch_up();
    v = 0x1C | (fdc_.int_pending() ? 0x02 : 0) | (config_.printer ? 0 : 0x40);
  }
  if (crtc.vsync()) {
    v |= 0x01;
  }
  if (config_.model == Model::Gx4000) {
    v |= 0x20;  // the GX4000 reads /EXP high (Kevin Thacker's asicppi expects &FE there)
  }
  // the cassette's data; on the Plus range it idles high (Shaker A4 and AI read #DE/#DF on a Plus), and a
  // running deck is read as on a CPC (unmeasured)
  const bool ear = tape_ear(cpu.TotalExecutedCycles);
  if (config_.accelerate_loaders && tape_motor_ && deck.playing()) {
    loader_accel.on_port_read(cpu.reg16(Cpu::PCl, Cpu::PCh), cpu.TotalExecutedCycles, ear);
  }
  if ((asic_ && !(tape_motor_ && deck.playing())) || ear) {
    v |= 0x80;
  }
  return v;
}

void Machine::ppi_port_c_output(int latch, bool lower_out, bool upper_out) {
  if (lower_out) {
    keyboard_line_ = latch & 0x0F;
    if (aleste_) {
      aleste_->clock_strobes(latch, ppi.port_a_bus());
    }
  }
  if (upper_out) {
    if (aleste_ && config_.printer && (latch & 0x10) != 0 && !tape_motor_ && printed.size() < kPrintedRoom) {
      constexpr std::size_t kPrinterPort = 15;  // the PSG's port B, taken as bit 4 rises
      printed.push_back(static_cast<std::uint8_t>(ay.registers()[kPrinterPort]));
    }
    psg_set_function(latch);
    psg_port_write(ppi.port_a_bus());
    set_tape_motor((latch & 0x10) != 0);
    deck.record_level((latch & 0x20) != 0, cpu.TotalExecutedCycles);  // the cassette write line, while recording
  }
}

// The keyboard line the PPI selects, as the PSG's port A reads it (register 14), with any joystick-port
// light gun: the West Phaser and Gun Stick put their sensor on a joystick direction and their trigger on
// a fire line, all active low, read live from the monitor (cpcwiki.eu West_Phaser; openMSX's Gun Stick).
std::uint8_t Machine::read_keyboard_line() {
  input_read = true;
  std::uint8_t line = 0xFF;
  if (keyboard_line_ < (aleste_ ? kKeyLines : kCpcKeyLines)) {
    for (int b = 0; b < 8; ++b) {
      if (key_status[static_cast<std::size_t>(keyboard_line_ * 8 + b)]) {
        line = static_cast<std::uint8_t>(line & ~(1 << b));
      }
    }
  }
  if (keyboard_line_ != 9) {
    return line;
  }
  switch (config_.light_gun) {
  case LightGun::WestPhaser:
    if (monitor.light_sensor_output()) {
      line &= 0xFE;  // up
    }
    if (gun_trigger) {
      line &= 0xDF;  // fire 1
    }
    break;
  case LightGun::GunStick:
    if (monitor.light_sensor_output()) {
      line &= 0xFD;  // down
    }
    if (gun_trigger) {
      line &= 0xEF;  // fire 2
    }
    break;
  default: break;
  }
  return line;
}

// ---- the tape: the deck's motor on PPI port C bit 4, its signal on port B bit 7 ----

void Machine::set_tape_motor(bool on) {
  if (tape_motor_ == on) {
    return;
  }
  tape_motor_ = on;
  if (on) {
    // back on before the transport had run down: it never stopped
    coast_until_ = -1;
    if (config_.auto_tape && !deck.playing()) {
      tape_play();
    }
  } else if (config_.auto_tape && deck.playing()) {
    coast_until_ = cpu.TotalExecutedCycles + kCoastCycles;  // the transport runs down
  }
}

void Machine::tape_play() {
  skip_leading_silence();
  deck.play();
}

// Turbo loading only: a tape that starts with pauses starts at its first sound. (Most CDTs begin with a
// text block before the pause, which stops this: the firmware needs the leader to settle.)
void Machine::skip_leading_silence() {
  if (!config_.turbo_tape || deck.current_block() != 0) {
    return;
  }
  const auto& blocks = deck.blocks();
  std::size_t next = 0;
  const auto silence = [](const devices::TapeBlock& b) {
    if (b.command == devices::TapeCommand::StopTheTape) {
      return false;
    }
    return b.type == devices::TapeBlockType::Pause || (b.type == devices::TapeBlockType::PauseOrStop && b.pause_ms > 0);
  };
  while (next < blocks.size() && silence(blocks[next])) {
    ++next;
  }
  if (next > 0 && next < blocks.size()) {
    deck.set_current_block(static_cast<int>(next));
  }
}

void Machine::tape_cycle() {
  if (tape_motor_) {
    deck.tape_cycle();
  } else if (coast_until_ >= 0) {
    deck.tape_cycle();
    const auto now = cpu.TotalExecutedCycles;
    if (now >= coast_until_) {
      // bring the head to where the tape came to rest, and stop there, without skipping to the next block
      (void)deck.ear_bit(now);
      coast_until_ = -1;
      deck.stop(false);
    }
  }
}

void Machine::feed_beeper(bool level) {
  tape_beeper_.set_level(synth, static_cast<std::uint32_t>(std::max(0, frame_cycle())), level);
}

// ---- disks ----

void Machine::fdc_catch_up() {
  std::int64_t delta = cpu.TotalExecutedCycles - fdc_last_cycle_;
  fdc_last_cycle_ = cpu.TotalExecutedCycles;
  if (ga.high_resolution()) {
    // the controller keeps its own clock: 6 of its cycles to 5 of the slowed CPU's
    const std::int64_t fifths = delta * 6 + fdc_fraction_;
    delta = fifths / 5;
    fdc_fraction_ = static_cast<int>(fifths % 5);
  }
  while (delta > 0) {
    const int step = static_cast<int>(std::min<std::int64_t>(delta, 100'000));
    fdc_.clock(step);
    delta -= step;
  }
}

// The drive's own mechanism (the 3" EME-150, or a fitted 3.5"); a disc wider than a 3" drive reaches
// goes in a 3.5" one whatever is fitted, as BizHawk's CPCHawk does.
bool Machine::insert_disk(int drive, std::shared_ptr<devices::FluxDisk> disk) {
  devices::FloppyDrive* d = drive == 0 ? &drive_a_ : drive_b_.get();
  if (d == nullptr || !config_.disk_fitted()) {
    return false;
  }
  fdc_catch_up();
  if (config_.kc_compact()) {
    d->disk = std::move(disk);
    return false;  // the one kind of drive takes every disc
  }
  const bool wide = drive_35(drive) || (disk && disk->cylinders() > 42);
  d->set_profile(wide ? devices::FloppyDriveProfile::kFloppy35 : devices::FloppyDriveProfile::kEme150);
  d->configure_timing(kCpuHz);
  d->disk = std::move(disk);
  return wide;
}

// ---- cartridges and ROMs ----

void Machine::insert_cartridge(std::array<std::vector<std::uint8_t>, 32> banks) {
  cartridge_ = std::move(banks);
  cartridge_inserted_ = true;
  refresh_paged_roms();
}

void Machine::remove_cartridge() {
  cartridge_ = {};
  cartridge_inserted_ = false;
  refresh_paged_roms();
}

bool Machine::fit_expansion_rom(std::vector<std::uint8_t> bank, int& slot) {
  for (int s = 6; s >= 1; --s) {
    if (expansion_roms_[static_cast<std::size_t>(s)].empty()) {
      bank.resize(kPage, 0xFF);
      expansion_roms_[static_cast<std::size_t>(s)] = std::move(bank);
      slot = s;
      refresh_paged_roms();
      return true;
    }
  }
  return false;
}

void Machine::attach_m4(std::function<std::vector<std::string>()> names,
                        std::function<std::shared_ptr<devices::FluxDisk>(int)> disk,
                        std::function<std::vector<std::uint8_t>(int)> image_bytes) {
  int slot = -1;
  if (!fit_expansion_rom(config_.m4_rom, slot)) {
    return;
  }
  m4_ = std::make_unique<M4Board>(expansion_roms_[static_cast<std::size_t>(slot)], slot,
                                  M4Board::SdCard{std::move(names), std::move(disk), std::move(image_bytes)});
}

// ---- running ----

void Machine::execute_frame(bool r) {
  render = r;
  if (aleste_) {
    synth.set_rates(ga.high_resolution() ? kAlesteHighCpuHz : static_cast<double>(kCpuHz), emu::kAudioSampleRate);
  }
  ga.ga_clock_counter = 0;
  ga.frame_end = false;
  monitor.rolled = false;
  frame_start_ = cpu.TotalExecutedCycles;
  chip_log.clear();
  printed.clear();
  std::int64_t last_cpu_cycle = -1;
  for (;;) {
    ga.clock();
    // The Gate Array ends the frame on the rising edge of the CRTC's VSYNC; the monitor when its vertical
    // oscillator gave up waiting and retraced by itself (a CRTC programmed to give no VSYNC, ACCC 15.6,
    // 16.3). A CRTC frame that carried too little CPU time is taken with the next.
    if (ga.frame_end || monitor.rolled) {
      const std::int64_t shortest = ga.high_resolution() ? kMinHighFrameCpuCycles : kMinFrameCpuCycles;
      if (cpu.TotalExecutedCycles - frame_start_ >= shortest) {
        break;
      }
      ga.frame_end = false;
      monitor.rolled = false;
      ga.ga_clock_counter = 0;
    }
    if (ga.ga_clock_counter > kMaxFrameGaClocks) {
      monitor.rolled = true;
    }
    // the deck's timebase is the CPU's cycle count: between two of them it has nothing to decide
    if (cpu.TotalExecutedCycles != last_cpu_cycle) {
      last_cpu_cycle = cpu.TotalExecutedCycles;
      tape_cycle();
    }
  }
  ga.frame_end = false;
  ga.interrupts_last_frame = ga.interrupts_per_frame;
  ga.interrupts_per_frame = 0;
  last_frame_cycles_ = static_cast<int>(cpu.TotalExecutedCycles - frame_start_);
  monitor.end_frame();
  if (aleste_) {
    aleste_->advance_clock(ga.high_resolution() ? last_frame_cycles_ * 3 / 10 : last_frame_cycles_ / 4);
  }
  ++frame_count;
  ga.ga_clock_counter = 0;
}

std::span<const std::int16_t> Machine::end_audio_frame() {
  if (speech_) {
    speech_->end_frame(last_frame_cycles_, synth);
  }
  ay.end_frame(synth, last_frame_cycles_);
  return synth.end_frame(static_cast<std::uint32_t>(last_frame_cycles_));
}

// ---- reset ----

// DRAM comes up holding runs of &00 and &FF by address rather than noise (Shaker's AO I on CRTC 2
// photographs it): 128-byte runs alternating, with one byte in sixteen having a bit flipped. A fixed
// pattern, the same every boot.
void Machine::fill_power_on_ram() {
  if (config_.power_on_zeroed) {
    std::fill(ram_.begin(), ram_.end(), std::uint8_t{0});
    return;
  }
  for (std::size_t i = 0; i < ram_.size(); ++i) {
    auto v = static_cast<std::uint8_t>((i & 0x80) == 0 ? 0x00 : 0xFF);
    std::uint32_t h = static_cast<std::uint32_t>(i) * 0x9E3779B1u;
    h ^= h >> 15;
    h *= 0x85EBCA77u;
    h ^= h >> 13;
    if ((h & 0x0F) == 0) {
      v = static_cast<std::uint8_t>(v ^ (1u << ((h >> 4) & 7)));
    }
    ram_[i] = v;
  }
}

// A power cycle: everything a reset does, and the CRTC's registers and RAM lost.
void Machine::hard_reset() {
  soft_reset();
  if (kc_) {
    *kc_ = KcCompactInterrupts{};
  }
  crtc.hard_reset();
  fill_power_on_ram();
}

// The Z80's /RESET and every device's; RAM left alone. The Gate Array first: RMR 0 pages both ROMs in for
// the CPU's first fetch.
void Machine::soft_reset() {
  ga.reset();
  const auto cycles = cpu.TotalExecutedCycles;  // the frame's timing runs on
  cpu.Reset();
  cpu.TotalExecutedCycles = cycles;
  crtc.reset();
  ppi.reset();
  pal.reset();
  if (kc_) {
    kc_->reset();
  }
  if (aleste_) {
    write_extend_port(0);
  }
  select_ram_bank();
  monitor.reset();
  if (asic_) {
    asic_->reset();  // a reset relocks it
    ga.gate_array_unlocked = false;
  }
  ay.reset();
  psg_function_ = 0;
  if (speech_) {
    speech_->reset();
  }
  deck.reset();
  tape_motor_ = false;
  coast_until_ = -1;
  if (config_.disk_fitted()) {
    fdc_catch_up();
    fdc_.reset();
    fdc_motor_ = false;
    drive_a_.motor_on = false;
    if (drive_b_) {
      drive_b_->motor_on = false;
    }
  }
  crtc_write_pending_ = false;
  lower_rom_paged_ = true;
  upper_rom_paged_ = true;
  upper_rom_position_ = 0;
  refresh_paged_roms();
}

// ---- snapshots ----

bool is_sna(std::span<const std::uint8_t> d) {
  return d.size() >= 0x100 && std::memcmp(d.data(), "MV - SNA", 8) == 0;
}

Machine::Snapshot read_sna(std::span<const std::uint8_t> d) {
  if (!is_sna(d)) {
    throw std::runtime_error("not a CPC snapshot (no \"MV - SNA\" signature)");
  }
  Machine::Snapshot s;
  const auto word = [&](std::size_t at) { return static_cast<std::uint16_t>(d[at] | (d[at + 1] << 8)); };
  s.version = d[0x10];
  s.f = d[0x11];
  s.a = d[0x12];
  s.c = d[0x13];
  s.b = d[0x14];
  s.e = d[0x15];
  s.d = d[0x16];
  s.l = d[0x17];
  s.h = d[0x18];
  s.r = d[0x19];
  s.i = d[0x1A];
  s.iff1 = d[0x1B] != 0;
  s.iff2 = d[0x1C] != 0;
  s.ix = word(0x1D);
  s.iy = word(0x1F);
  s.sp = word(0x21);
  s.pc = word(0x23);
  s.interrupt_mode = d[0x25] & 3;
  s.af2 = word(0x26);
  s.bc2 = word(0x28);
  s.de2 = word(0x2A);
  s.hl2 = word(0x2C);
  s.selected_pen = d[0x2E];
  for (std::size_t i = 0; i < 17; ++i) {
    s.inks[i] = static_cast<std::uint8_t>(d[0x2F + i] & 0x1F);
  }
  s.rmr = d[0x40];
  s.ram_config = d[0x41];
  s.crtc_selected = d[0x42];
  for (std::size_t i = 0; i < 18; ++i) {
    s.crtc_registers[i] = d[0x43 + i];
  }
  s.rom_select = d[0x55];
  s.ppi_a = d[0x56];
  s.ppi_b = d[0x57];
  s.ppi_c = d[0x58];
  s.ppi_control = d[0x59];
  s.psg_selected = d[0x5A];
  for (std::size_t i = 0; i < 16; ++i) {
    s.psg_registers[i] = d[0x5B + i];
  }
  const int dump_kb = word(0x6B);
  if (dump_kb > 0) {
    for (int page = 0; page * 64 < dump_kb; ++page) {
      std::vector<std::uint8_t> bytes(0x10000, 0);
      const std::size_t from = 0x100 + static_cast<std::size_t>(page) * 0x10000;
      if (from < d.size()) {
        std::copy_n(d.begin() + static_cast<std::ptrdiff_t>(from), std::min<std::size_t>(0x10000, d.size() - from), bytes.begin());
      }
      s.pages.push_back(std::move(bytes));
    }
    return s;
  }
  // version 3 with no plain dump: MEMn chunks after the header, packed with &E5 runs
  std::size_t pos = 0x100;
  while (pos + 8 <= d.size()) {
    const std::string id(reinterpret_cast<const char*>(d.data() + pos), 4);
    const std::size_t length = d[pos + 4] | (d[pos + 5] << 8) | (d[pos + 6] << 16) | (static_cast<std::size_t>(d[pos + 7]) << 24);
    const std::size_t body = pos + 8;
    if (body + length > d.size()) {
      break;
    }
    if (id.starts_with("MEM") && id[3] >= '0' && id[3] <= '8') {
      const auto page = static_cast<std::size_t>(id[3] - '0');
      while (s.pages.size() <= page) {
        s.pages.emplace_back(0x10000, std::uint8_t{0});
      }
      auto& b = s.pages[page];
      if (length == 0x10000) {
        std::copy_n(d.begin() + static_cast<std::ptrdiff_t>(body), length, b.begin());
      } else {
        std::size_t o = 0;
        const std::size_t end = body + length;
        for (std::size_t i = body; i < end && o < b.size();) {
          const std::uint8_t v = d[i++];
          if (v != 0xE5 || i >= end) {
            b[o++] = v;
            continue;
          }
          const int n = d[i++];
          if (n == 0) {
            b[o++] = 0xE5;
            continue;
          }
          const std::uint8_t fill = i < end ? d[i++] : 0;
          for (int k = 0; k < n && o < b.size(); ++k) {
            b[o++] = fill;
          }
        }
      }
    }
    pos = body + length;
  }
  return s;
}

// The snapshot's state, through the machine's own ports where it has them, after a reset.
void Machine::apply_snapshot(const Snapshot& s) {
  for (std::size_t page = 0; page < s.pages.size() && page < 2; ++page) {
    std::copy_n(s.pages[page].begin(), 0x10000, ram_.begin() + static_cast<std::ptrdiff_t>(page * 0x10000));
  }
  for (int pen = 0; pen < 17; ++pen) {
    write_port(0x7F00, static_cast<std::uint8_t>(pen));
    write_port(0x7F00, static_cast<std::uint8_t>(0x40 | s.inks[static_cast<std::size_t>(pen)]));
  }
  write_port(0x7F00, static_cast<std::uint8_t>(s.selected_pen & 0x1F));
  write_port(0x7F00, static_cast<std::uint8_t>(0x80 | (s.rmr & 0x0F)));
  write_port(0x7F00, static_cast<std::uint8_t>(0xC0 | (s.ram_config & 0x3F)));
  write_port(0xDF00, s.rom_select);
  for (int r = 0; r < 16; ++r) {
    write_port(0xBC00, static_cast<std::uint8_t>(r));
    write_port(0xBD00, s.crtc_registers[static_cast<std::size_t>(r)]);
  }
  write_port(0xBC00, s.crtc_selected);
  for (int r = 0; r < 16; ++r) {
    ay.select_register(r);
    ay.write(s.psg_registers[static_cast<std::size_t>(r)]);
  }
  ay.select_register(s.psg_selected);
  psg_function_ = 0;
  write_port(0xF700, s.ppi_control);
  write_port(0xF400, s.ppi_a);
  write_port(0xF600, s.ppi_c);

  using R = Cpu;
  cpu.Regs[R::A] = s.a;
  cpu.Regs[R::F] = s.f;
  cpu.Regs[R::B] = s.b;
  cpu.Regs[R::C] = s.c;
  cpu.Regs[R::D] = s.d;
  cpu.Regs[R::E] = s.e;
  cpu.Regs[R::H] = s.h;
  cpu.Regs[R::L] = s.l;
  cpu.Regs[R::I] = s.i;
  cpu.Regs[R::R] = s.r;
  cpu.set_reg16(R::Ixl, R::Ixh, s.ix);
  cpu.set_reg16(R::Iyl, R::Iyh, s.iy);
  cpu.set_reg16(R::SPl, R::SPh, s.sp);
  cpu.set_reg16(R::PCl, R::PCh, s.pc);
  cpu.set_reg16(R::F_s, R::A_s, s.af2);
  cpu.set_reg16(R::C_s, R::B_s, s.bc2);
  cpu.set_reg16(R::E_s, R::D_s, s.de2);
  cpu.set_reg16(R::L_s, R::H_s, s.hl2);
  // the reset left AF and SP to be decremented to &FFFF: they are the snapshot's now
  cpu.DiscardResetSequence();
  cpu.SetIFF1(s.iff1);
  cpu.SetIFF2(s.iff2);
  cpu.SetInterruptMode(s.interrupt_mode);
}

// ---- state ----

void Machine::sync_state(emu::StateArchive& ar) {
  ar.section("CPCMachine", 4, [&] {
    ar.sync("last_bus_read", last_bus_read);
    ar.sync("crtc_write_pending", crtc_write_pending_);
    ar.sync("crtc_write_port", crtc_write_port_);
    ar.sync("crtc_write_value", crtc_write_value_);
    ar.sync("crtc_write_due", crtc_write_due_);
    ar.sync("frame_count", frame_count);
    ar.sync("gun_trigger", gun_trigger);
    ar.sync("magnum_d7", magnum_d7_);
    ar.sync("frame_start", frame_start_);
    ar.sync("last_frame_cycles", last_frame_cycles_);
    ar.sync_vector("ram", ram_);
    ar.sync("upper_rom_position", upper_rom_position_);
    ar.sync("upper_rom_paged", upper_rom_paged_);
    ar.sync("lower_rom_paged", lower_rom_paged_);
    ar.sync("psg_function", psg_function_);
    ar.sync("keyboard_line", keyboard_line_);
    ar.sync_array("key_status", std::span(key_status).first<kCpcKeyLines * 8>());
    ar.sync("printer_level", printer_level_);
    if (ar.section_version() >= 3) {
      amdrum_.sync_state(ar);
    }
    if (ar.section_version() >= 4) {
      ar.sync("printer_port", printer_port_);
    }
    ar.sync("tape_motor", tape_motor_);
    ar.sync("coast_until", coast_until_);
    ar.sync("fdc_motor", fdc_motor_);
    ar.sync("fdc_last_cycle", fdc_last_cycle_);
    cpu.sync_state(ar);
    if (asic_) {
      asic_->sync_state(ar);
    }
    crtc.sync_state(ar);
    ga.sync_state(ar);
    ppi.sync_state(ar);
    pal.sync_state(ar);
    if (kc_) {
      kc_->sync_state(ar);
    }
    if (aleste_) {
      ar.sync_array("aleste_keys", std::span(key_status).subspan<kCpcKeyLines * 8>());
      ar.sync("fdc_fraction", fdc_fraction_);
      aleste_->sync_state(ar);
    }
    // the sideways ROMs fitted (the M4's ROM is RAM on the card): before repaging, so the pointers land
    // on what was loaded
    for (std::size_t r = 0; r < expansion_roms_.size(); ++r) {
      ar.sync_vector("expansion_rom", expansion_roms_[r]);
    }
    if (m4_) {
      m4_->sync_state(ar);
    }
    if (ar.is_reading()) {
      select_ram_bank();
      refresh_paged_roms();
    }
    monitor.sync_state(ar);
    ay.sync_state(ar);
    tape_beeper_.sync_state(ar);
    synth.sync_state(ar);
    if (speech_) {
      speech_->sync_state(ar);
    }
    deck.sync_state(ar);
    if (ar.section_version() >= 2) {
      ar.sync("bus_writes", bus_writes);
      loader_accel.sync_state(ar);
    } else if (ar.is_reading()) {
      bus_writes = 0;
      loader_accel.reset();
    }
    if (config_.disk_fitted()) {
      fdc_.sync_state(ar);
      drive_a_.sync_state(ar);
      if (drive_b_) {
        drive_b_->sync_state(ar);
      }
    }
  });
}

} // namespace vitrine::cores::cpc
