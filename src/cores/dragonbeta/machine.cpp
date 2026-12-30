// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright (C) Nathan Woods (MAME's driver)
// Derived from: MAME @ db241df3f0
//               src/mame/trs/dgn_beta.cpp, dgn_beta_m.cpp and dgn_beta_v.cpp (BSD-3-Clause): the memory map,
// the page registers, the PIAs' wiring, the keyboard's shift registers and the text attributes.
// Modifications and the rest: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later. The clocks, the graphics'
// order of bits, the serial port, the single-density first track and the horizontal sync's interrupt are from the boot ROM,
// OS-9's modules and Dragon Data's own graphics source on its disks (docs/dragonbeta.md).

#include "cores/dragonbeta/machine.h"

#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/media/mfm_format.h"

#include <algorithm>
#include <utility>

namespace vitrine::cores::dragonbeta {

namespace {

constexpr int kMain = 0;
constexpr int kDma = 1;

constexpr std::size_t kPageSize = 0x1000;
constexpr std::size_t kRomSize = 0x4000;
constexpr std::uint8_t kFirstRomPage = 0xFC;
constexpr std::uint16_t kIoStart = 0xFC00;
constexpr std::uint16_t kVectorPage = 0xFF00;  // always the ROM's last 256 bytes
constexpr std::size_t kVideoMask = 0x1FFFF;    // the 6845 reaches the first 128K

// PIA1's port A: the drive (its number inverted), the density, and the second processor's HALT.
constexpr std::uint8_t kDriveBits = 0x03;
constexpr std::uint8_t kSingleDensity = 0x40;
constexpr std::uint8_t kHaltDma = 0x80;
// PIA1's port B: the beeper, and the first processor's HALT (low).
constexpr std::uint8_t kBeeper = 0x01;
constexpr std::uint8_t kRunMain = 0x02;
// PIA2's port A: the task, the page registers (low: in use), and the second processor's NMI (low).
constexpr std::uint8_t kMapOff = 0x40;
constexpr std::uint8_t kNoDmaNmi = 0x80;
// PIA2's port B: the video's mode.
constexpr std::uint8_t kSecondCharacterSet = 0x02;
constexpr std::uint8_t kTwoColours = 0x04;
constexpr std::uint8_t kText = 0x08;
constexpr std::uint8_t kColourMap = 0x10;
constexpr std::uint8_t kFastCharacters = 0x20;
constexpr std::uint8_t kTextBank = 0xC0;
// PIA0's port B: a key is down, the row shifter's data and the key shifter's clock, and the key shifter's data.
constexpr std::uint8_t kAnyKey = 0x04;
constexpr std::uint8_t kKeyClock = 0x10;
constexpr std::uint8_t kKeyData = 0x20;

constexpr std::uint8_t kNoKeys = 0x7F;
constexpr unsigned kRowShifterMask = 0x3FF;

constexpr int kFlashFields = 10;

// Eight colours at half brightness and at full, as OS-9's headers number them; how bright each really was isn't known.
constexpr std::array<std::uint32_t, 16> kPalette = {
    0xFF000000u, 0xFF800000u, 0xFF008000u, 0xFF808000u, 0xFF000080u, 0xFF800080u, 0xFF008080u, 0xFF808080u,
    0xFF000000u, 0xFFFF0000u, 0xFF00FF00u, 0xFFFFFF00u, 0xFF0000FFu, 0xFFFF00FFu, 0xFF00FFFFu, 0xFFFFFFFFu};

// The boot ROM reads the first track in single density, with 10 sectors. The dumps that exist have it in double density
// with 16, of which OS-9 counts only 10 (its total is 6 less than the disk's), and with that no Beta starts. Such a
// disk gets its first track back as it was.
void restore_first_track(devices::FluxDisk& disk) {
  constexpr int kTrackSectors = 16;
  constexpr int kFirstTrackSectors = 10;
  constexpr std::size_t kSectorSize = 256;
  const auto track = disk.track(0, 0);
  if (!track) {
    return;
  }
  devices::WeakBitRng rng(0);
  auto sectors = devices::mfm_format::to_track_sectors(*track, rng);
  std::ranges::sort(sectors, {}, &devices::TrackSector::r);
  if (sectors.size() != static_cast<std::size_t>(kTrackSectors) || sectors.front().r != 0 ||
      std::ranges::any_of(sectors, [](const auto& s) { return s.data.size() < kSectorSize; })) {
    return;
  }
  const auto& head = sectors.front().data;
  const int counted = head[0] << 16 | head[1] << 8 | head[2];
  const int whole = disk.cylinders() * disk.sides() * kTrackSectors;
  if (whole - counted != kTrackSectors - kFirstTrackSectors) {
    return;
  }
  sectors.resize(static_cast<std::size_t>(kFirstTrackSectors));
  disk.set_track(0, 0, devices::build_fitting_track(sectors, true));
}

} // namespace

// ---- the links ----

std::uint8_t CpuLink::read(std::uint16_t address) { return machine->cpu_read(which, address); }
void CpuLink::write(std::uint16_t address, std::uint8_t value) { machine->cpu_write(which, address, value); }
void CpuLink::instruction_start(std::uint16_t pc) { machine->instruction_start(which, pc); }
void CpuLink::interrupt_taken(std::uint16_t) { machine->interrupt_taken(which); }

void CrtcListener::crtc_hsync_on() { machine->on_hsync(); }
void CrtcListener::crtc_vsync_on() { machine->on_vsync(true); }
void CrtcListener::crtc_vsync_off() { machine->on_vsync(false); }

// ---- the machine ----

Machine::Machine(Config config)
    : main_link{this, kMain}, dma_link{this, kDma}, cpu(main_link), dma_cpu(dma_link), crtc_listener{this},
      crtc(Crtc::Type::Type0, crtc_listener), config_(std::move(config)),
      drives_{devices::FloppyDrive(devices::FloppyDriveProfile::kFloppy35),
              devices::FloppyDrive(devices::FloppyDriveProfile::kFloppy35)} {
  config_.boot_rom.resize(kRomSize, 0xFF);
  config_.character_rom.resize(0x2000, 0xFF);
  ram.assign(static_cast<std::size_t>(config_.ram_kb) * 1024, 0);

  // the strobes' delays, given for a cycle of 16 ticks, in one of 7
  for (auto* pia : {&pia0, &pia1, &pia2}) {
    pia->read_strobe_delay = 4;
    pia->read_restore_delay = 11;
    pia->write_strobe_delay = 7;
    pia->write_restore_delay = 21;
  }

  fdc.drives = {&drives_[0], &drives_[1]};
  fdc.set_2797(true);
  fdc.host = this;
  fdc.configure_timing(kTickHz);
  for (auto& drive : drives_) {
    drive.configure_timing(kTickHz);
  }

  synth.set_rates(static_cast<double>(kTickHz), 48000.0);
  colours_.assign(static_cast<std::size_t>(kPictureWidth) * kPictureHeight, 0);
  picture_.assign(colours_.size(), kPalette[0]);
  printed.reserve(kPrintedRoom);
  clear_keys();
  power_on();
}

void Machine::power_on() {
  std::ranges::fill(ram, std::uint8_t{0});
  pages_.fill(0);
  colour_map_.fill(0);
  crtc.hard_reset();
  reset_chips();
  cpu.power_on();
  dma_cpu.power_on();
  dma_cpu.halt = true;
}

void Machine::reset_button() {
  crtc.reset();
  reset_chips();
  cpu.reset();
  dma_cpu.reset();
  dma_cpu.halt = true;
}

void Machine::reset_chips() {
  fdc_catch_up();
  for (auto* pia : {&pia0, &pia1, &pia2}) {
    pia->reset();
    pia->a.in_sink = 0xFF;  // port A is pulled up
    pia->b.in_sink = 0xFF;
    pia->b.in_source = 0;
  }
  pia0.set_cx1(pia0.a, true, now_);  // the printer's ACK, idle
  strobe_ = true;
  printer_ready_at_ = devices::Pia6821::kNever;
  pia1.b.in_source = kRunMain;  // pulled up, or the first processor would never start
  pia2.b.cx2_in_source = pia2.b.cx2_in_sink = true;  // the vertical sync, idle
  for (auto* pia : {&pia0, &pia1, &pia2}) {
    pia->update_a();
    pia->update_b();
  }
  pia2.update_cb2(now_);
  acia.reset();
  fdc.reset();
  for (auto& drive : drives_) {
    drive.motor_on = true;  // (what turns them isn't known, and OS-9 waits for no motor)
  }
  disk_lines_ = 0;
  data_request_ = false;
  row_shifter_ = 0;
  key_shifter_ = 0;
  key_bit_ = false;
  row_clock_ = pia0.cb2();
  key_clock_ = false;
  dma_nmi_line_ = true;
  pia0_changed();
  pia1_changed();
  pia2_changed();
}

void Machine::set_volume(int volume) { volume_ = volume; }

void Machine::insert_disk(int number, std::shared_ptr<devices::FluxDisk> disk) {
  if (disk != nullptr && !disk->has_writes()) {
    restore_first_track(*disk);
  }
  drives_[static_cast<std::size_t>(number)].disk = std::move(disk);
}

// ---- time ----

void Machine::execute_frame(bool render) {
  render_ = render;
  field_done_ = false;
  printed.clear();
  frame_start_ = now_;
  if (!interlaced_) {
    std::ranges::fill(colours_, std::uint8_t{0});
  }
  // the first processor sets the 6845 going; until it has, a frame is two fields' time
  while (!field_done_ && now_ - frame_start_ < 2 * kFrameTicks) {
    if (cpu_time_[kMain] <= cpu_time_[kDma]) {
      cpu.step();
    } else {
      dma_cpu.step();
    }
  }
  last_frame_ticks_ = static_cast<int>(now_ - frame_start_);
  acia.sent.clear();
  if (render_) {
    colour_picture();
  }
}

std::span<const std::int16_t> Machine::end_audio_frame() {
  frame_start_ = now_;  // (a reset before the next frame starts is at its beginning)
  return synth.end_frame(static_cast<std::uint32_t>(last_frame_ticks_));
}

// Both processors run at full speed, each on the half of the cycle the other leaves free. They take turns an
// instruction at a time, whichever is behind first; the rest of the machine goes on with the one that is ahead.
void Machine::begin_cycle(int which) {
  auto& time = cpu_time_[static_cast<std::size_t>(which)];
  time += kCpuTicks;
  if (time > now_) {
    advance_to(time);
  }
}

void Machine::advance_to(std::int64_t time) {
  const int passed = static_cast<int>(time - now_);
  now_ = time;
  tick_crtc();
  if (printer_ready_at_ <= now_) {
    printer_ready_at_ = devices::Pia6821::kNever;
    pia0.set_cx1(pia0.a, true, now_);
  }
  if (pia0.next_event() <= now_ || pia1.next_event() <= now_ || pia2.next_event() <= now_) {
    run_pia_events();
  }
  clock_fdc(passed);
}

void Machine::run_pia_events() {
  pia0.run_events(now_);
  pia1.run_events(now_);
  pia2.run_events(now_);
  pia0_changed();
  update_interrupts();
}

// While a command runs it is clocked every cycle, for its requests to come on time; idle, now and then.
void Machine::clock_fdc(int ticks) {
  constexpr int kIdleTicks = 4096;
  fdc_pending_ += ticks;
  if (fdc.busy() || fdc.drq() || fdc.intrq() || fdc_pending_ >= kIdleTicks) {
    fdc_catch_up();
  }
}

void Machine::fdc_catch_up() {
  if (fdc_pending_ > 0) {
    const int ticks = std::exchange(fdc_pending_, 0);
    fdc.clock(ticks);
  }
}

// ---- memory ----

const std::uint8_t* Machine::page_for_reading(std::uint8_t page) const {
  const std::size_t at = page * kPageSize;
  if (at < ram.size()) {
    return ram.data() + at;
  }
  // What answers where there is no RAM isn't known; the ROM's first page, as MAME has it, lets the boot ROM find the
  // RAM's end.
  const std::size_t rom_page = page >= kFirstRomPage ? static_cast<std::size_t>(page - kFirstRomPage) : 0;
  return config_.boot_rom.data() + rom_page * kPageSize;
}

void Machine::update_map() {
  // With the page registers off: the ROM, but for RAM at &0000 and at &6000 (the last page of the first 128K).
  static constexpr std::array<std::uint8_t, kPages> kStartPages = {0x00, 0xC0, 0xC0, 0xC0, 0xC0, 0xC0, 0x1F, 0xC0,
                                                                   0xC0, 0xC0, 0xC0, 0xC0, 0xC0, 0xC0, 0xFE, 0xFF};
  const bool off = (pia2.value_a() & kMapOff) != 0;
  const auto task = static_cast<std::size_t>(selected_task());
  for (std::size_t i = 0; i < kPages; ++i) {
    const std::uint8_t page = off ? kStartPages[i] : pages_[task * kPages + i];
    read_page_[i] = page_for_reading(page);
    const std::size_t at = page * kPageSize;
    write_page_[i] = at < ram.size() ? ram.data() + at : nullptr;
  }
}

std::uint8_t Machine::cpu_read(int which, std::uint16_t address) {
  begin_cycle(which);
  if (which == kMain && mem_access_hook && cpu.data_cycle()) {
    mem_access_hook(address, false);
  }
  if (address < kIoStart) {
    return read_page_[address >> 12][address & 0xFFF];
  }
  if (address >= kVectorPage) {
    return config_.boot_rom[address & (kRomSize - 1)];
  }
  return read_io(address);
}

void Machine::cpu_write(int which, std::uint16_t address, std::uint8_t value) {
  begin_cycle(which);
  if (which == kMain && mem_access_hook && cpu.data_cycle()) {
    mem_access_hook(address, true);
  }
  if (address < kIoStart) {
    if (auto* page = write_page_[address >> 12]) {
      page[address & 0xFFF] = value;
    }
  } else if (address < kVectorPage) {
    write_io(address, value);
    if (io_write_hook) {
      io_write_hook(address, value);
    }
  }
}

void Machine::instruction_start(int which, std::uint16_t pc) {
  if (which == kMain && step_hook) {
    step_hook(pc, std::exchange(interrupt_pending_, false));
  }
}

void Machine::interrupt_taken(int which) { interrupt_pending_ = interrupt_pending_ || which == kMain; }

std::uint8_t Machine::peek(std::uint16_t address) const {
  if (address < kIoStart) {
    return read_page_[address >> 12][address & 0xFFF];
  }
  return address >= kVectorPage ? config_.boot_rom[address & (kRomSize - 1)] : peek_io(address);
}

void Machine::poke_ram(std::uint16_t address, std::uint8_t value) {
  if (address < kIoStart) {
    if (auto* page = write_page_[address >> 12]) {
      page[address & 0xFFF] = value;
    }
  }
}

// ---- the registers ----

std::uint8_t Machine::read_io(std::uint16_t address) {
  const int reg = address & 3;
  std::uint8_t value = 0xFF;
  switch (address & 0xFFFC) {
  case 0xFC20:
    if (reg == 2) {
      input_read = true;
      update_keyboard_inputs();
    }
    value = pia0.read(reg, now_);
    break;
  case 0xFC24: value = pia1.read(reg, now_); break;
  case 0xFC40: return acia.read(reg);
  case 0xFC80: return reg == 1 ? static_cast<std::uint8_t>(crtc.read_data()) : 0xFF;
  case 0xFCC0: value = pia2.read(reg, now_); break;
  case 0xFCE0:
    fdc_catch_up();
    return fdc.read(reg);
  case 0xFE00:
  case 0xFE04:
  case 0xFE08:
  case 0xFE0C: return pages_[static_cast<std::size_t>(selected_task() * kPages + (address & 0x0F))];
  default: return value;
  }
  update_interrupts();
  return value;
}

void Machine::write_io(std::uint16_t address, std::uint8_t value) {
  const int reg = address & 3;
  switch (address & 0xFFFC) {
  case 0xFC20:
    pia0.write(reg, value, now_);
    pia0_changed();
    update_interrupts();
    break;
  case 0xFC24:
    pia1.write(reg, value, now_);
    pia1_changed();
    update_interrupts();
    break;
  case 0xFC40: acia.write(reg, value); break;
  case 0xFC80:
    if (reg == 0) {
      crtc.write_index(value);
    } else if (reg == 1) {
      crtc.write_data(value);
    }
    break;
  case 0xFCA0: colour_map_[static_cast<std::size_t>(reg)] = static_cast<std::uint8_t>(value & 0x0F); break;
  case 0xFCC0:
    pia2.write(reg, value, now_);
    pia2_changed();
    update_interrupts();
    break;
  case 0xFCE0:
    fdc_catch_up();
    fdc.write(reg, value);
    break;
  case 0xFE00:
  case 0xFE04:
  case 0xFE08:
  case 0xFE0C:
    pages_[static_cast<std::size_t>(selected_task() * kPages + (address & 0x0F))] = value;
    update_map();
    break;
  default: break;
  }
}

std::uint8_t Machine::peek_io(std::uint16_t address) const {
  const int reg = address & 3;
  switch (address & 0xFFFC) {
  case 0xFC20: return pia0.peek(reg);
  case 0xFC24: return pia1.peek(reg);
  case 0xFC40: return acia.peek(reg);
  case 0xFCC0: return pia2.peek(reg);
  case 0xFCE0: return fdc.peek(reg);
  case 0xFE00:
  case 0xFE04:
  case 0xFE08:
  case 0xFE0C: return pages_[static_cast<std::size_t>(selected_task() * kPages + (address & 0x0F))];
  default: return 0xFF;
  }
}

// ---- the PIAs' wiring ----

void Machine::update_interrupts() {
  cpu.irq = pia0.irqa() || pia1.irqa() || pia1.irqb() || pia2.irqa() || pia2.irqb();
  cpu.firq = pia0.irqb();
  dma_cpu.firq = data_request_;
}

void Machine::pia0_changed() {
  const bool key_clock = (pia0.value_b() & kKeyClock) != 0;
  if (key_clock && !key_clock_) {
    clock_key_shifter();
  }
  key_clock_ = key_clock;
  const bool row_clock = pia0.cb2();
  if (row_clock && !row_clock_) {
    clock_row_shifter();
  }
  row_clock_ = row_clock;
  printer_strobe(pia0.ca2());
}

// A Centronics printer: port A is the byte, CA2 the strobe, and CA1's rising edge the end of the acknowledgement, which
// OS-9's driver waits for before it sends the next.
void Machine::printer_strobe(bool level) {
  constexpr int kAcknowledge = static_cast<int>(kTickHz / 100'000);  // 10 us
  if (level != strobe_ && !level && config_.printer) {
    if (printed.size() < kPrintedRoom) {
      printed.push_back(pia0.value_a());
    }
    pia0.set_cx1(pia0.a, false, now_);
    printer_ready_at_ = now_ + kAcknowledge;
  }
  strobe_ = level;
}

void Machine::pia1_changed() {
  const auto a = pia1.value_a();
  const auto b = pia1.value_b();
  dma_cpu.halt = (a & kHaltDma) != 0;
  cpu.halt = (b & kRunMain) == 0;
  const auto disk_lines = static_cast<std::uint8_t>(a & (kDriveBits | kSingleDensity));
  if (disk_lines != disk_lines_) {
    disk_lines_ = disk_lines;
    fdc_catch_up();
    const int number = ~a & kDriveBits;
    fdc.select(number < kDrives ? number : -1, fdc.selected_side(), (a & kSingleDensity) == 0);
  }
  const bool beeper = (b & kBeeper) != 0;
  if (beeper != beeper_) {
    beeper_ = beeper;
    const int level = beeper ? volume_ * (32767 / 4) / 100 : 0;
    const auto time = static_cast<std::uint32_t>(std::max<std::int64_t>(now_ - frame_start_, 0));
    synth.add_delta(time, level - sound_level_, level - sound_level_);
    sound_level_ = level;
  }
}

void Machine::pia2_changed() {
  const bool nmi_line = (pia2.value_a() & kNoDmaNmi) != 0;
  if (nmi_line != dma_nmi_line_) {
    dma_nmi_line_ = nmi_line;
    dma_cpu.nmi = !nmi_line;
  }
  update_map();
}

void Machine::on_fdc_interrupt(bool on) {
  pia2.set_cx1(pia2.a, on, now_);
  update_interrupts();
}

void Machine::on_fdc_data_request(bool on) {
  data_request_ = on;
  dma_cpu.firq = on;
}

// ---- the keyboard ----

// The row the keyboard gives is that of the highest zero in the row shifter.
std::uint8_t Machine::selected_row() const {
  for (int row = kKeyRows - 1; row >= 0; --row) {
    if ((row_shifter_ & (1u << row)) == 0) {
      return keys_[static_cast<std::size_t>(row)];
    }
  }
  return kNoKeys;
}

// CB2's rising edge: the row that was chosen goes to the key shifter as the row shifter takes its next bit.
void Machine::clock_row_shifter() {
  key_shifter_ = selected_row();
  row_shifter_ = (row_shifter_ << 1 | (key_clock_ ? 1u : 0u)) & kRowShifterMask;
}

void Machine::clock_key_shifter() {
  key_bit_ = (key_shifter_ & 0x40) == 0;
  key_shifter_ = static_cast<std::uint8_t>((key_shifter_ << 1 | 1) & kNoKeys);
}

void Machine::update_keyboard_inputs() {
  const bool any = row_shifter_ == 0 ? std::ranges::any_of(keys_, [](std::uint8_t keys) { return keys != kNoKeys; })
                                     : selected_row() != kNoKeys;
  const auto inputs = static_cast<std::uint8_t>((any ? kAnyKey : 0) | (key_bit_ ? kKeyData : 0));
  pia0.b.in_source = inputs;
  pia0.b.in_sink = static_cast<std::uint8_t>(inputs | ~(kAnyKey | kKeyData));
}

// ---- the picture ----

void Machine::on_hsync() {
  line_start_ = character_at_;
  ++line_;
  pia0.set_cx1(pia0.b, true, now_);
  pia0.set_cx1(pia0.b, false, now_);
}

void Machine::on_vsync(bool on) {
  pia2.b.cx2_in_source = pia2.b.cx2_in_sink = !on;
  pia2.update_cb2(now_);
  if (!on) {
    return;
  }
  line_ = 0;
  // an interlaced screen's second field begins in the middle of a line, and its rows lie between the first's
  half_line_ = 2 * (now_ - line_start_) >= kLineTicks;
  field_done_ = true;
  interlaced_ = (crtc.reg(8) & 3) == 3;
  if (++flash_count_ == kFlashFields) {
    flash_count_ = 0;
    flash_ = !flash_;
  }
}

void Machine::tick_crtc() {
  for (;;) {
    const int period = (pia2.value_b() & kFastCharacters) != 0 ? 8 : 16;
    if (character_at_ + period > now_) {
      return;
    }
    if (crtc.disptmg() && (render_ || interlaced_)) {
      draw_character();
    }
    character_at_ += period;
    fetched_vma_ = crtc.vma();
    crtc.clock();
  }
}

void Machine::draw_character() {
  const int count = (pia2.value_b() & kFastCharacters) != 0 ? 8 : 16;
  const int x = static_cast<int>(character_at_ - line_start_) - kPictureLeft;
  const int line = line_ - kPictureTop;
  if (x < 0 || x + count > kPictureWidth || line < 0 || line >= kPictureHeight / 2) {
    return;
  }
  std::array<std::uint8_t, 16> dots{};
  if ((pia2.value_b() & kText) != 0) {
    draw_text(dots.data(), count);
  } else {
    draw_graphics(dots.data(), count);
  }
  const auto row = [&](int y) {
    std::copy_n(dots.begin(), count, colours_.begin() + static_cast<std::ptrdiff_t>(y) * kPictureWidth + x);
  };
  if (interlaced_) {
    if (const int y = 2 * line - (half_line_ ? 1 : 0); y >= 0) {
      row(y);
    }
  } else {
    row(2 * line);
    row(2 * line + 1);
  }
}

// A character and its attributes: flash, underline, and three bits each for the ink and the paper. It goes through the
// character ROM, so it is on the screen a character's time after its address: the machine's tables for the 6845 delay
// the display and the cursor by as much, and don't for graphics.
void Machine::draw_text(std::uint8_t* dots, int count) const {
  constexpr int kUnderline = 9;  // the line of it
  const unsigned mode = pia2.value_b();
  const std::size_t at = (static_cast<std::size_t>(fetched_vma_ & 0x3FFF) | (mode & kTextBank) << 8) << 1 & kVideoMask;
  const std::uint8_t character = ram[at];
  const std::uint8_t attributes = ram[at + 1];
  const bool second_set = (mode & kSecondCharacterSet) != 0;
  const auto line = static_cast<std::size_t>(crtc.ra() & 0x0F);
  const std::size_t glyph = (second_set ? 0x1000u : 0u) + character * std::size_t{16} + line;
  const std::uint8_t bits = config_.character_rom[glyph];

  bool inverse = (attributes & 0x80) != 0 && flash_;
  if ((attributes & 0x40) != 0 && !second_set && line == kUnderline) {
    inverse = !inverse;
  }
  if (crtc.cudisp()) {
    inverse = !inverse;
  }
  auto ink = static_cast<std::uint8_t>(attributes >> 3 & 7);
  auto paper = static_cast<std::uint8_t>(attributes & 7);
  if (inverse) {
    std::swap(ink, paper);
  }
  const int width = count / 8;
  for (int i = 0; i < count; ++i) {
    dots[i] = (bits & (0x80 >> (i / width))) != 0 ? ink : paper;
  }
}

// Two bytes: 16 dots of two colours, 8 of four, or 4 of sixteen, in what a character's time has room for.
void Machine::draw_graphics(std::uint8_t* dots, int count) const {
  const unsigned mode = pia2.value_b();
  const std::size_t at =
      (static_cast<std::size_t>(crtc.vma() & 0x1FFF) << 3 | static_cast<std::size_t>(crtc.ra() & 7)) << 1 & kVideoMask;
  const unsigned first = ram[at];
  const unsigned second = ram[at + 1];
  if ((mode & kColourMap) == 0) {
    // a half of a byte for each bit of the colour, straight to the screen
    for (int i = 0; i < count; ++i) {
      const int bit = 3 - i * 4 / count;
      const unsigned low = (first >> bit & 1) | (first >> (bit + 4) & 1) << 1;
      const unsigned high = (second >> bit & 1) | (second >> (bit + 4) & 1) << 1;
      dots[i] = static_cast<std::uint8_t>(low | high << 2);
    }
  } else if ((mode & kTwoColours) != 0) {
    const unsigned both = first << 8 | second;
    for (int i = 0; i < count; ++i) {
      dots[i] = colour_map_[both >> (15 - i * 16 / count) & 1];
    }
  } else {
    for (int i = 0; i < count; ++i) {
      const int bit = 7 - i * 8 / count;
      dots[i] = colour_map_[(first >> bit & 1) | (second >> bit & 1) << 1];
    }
  }
}

void Machine::colour_picture() {
  std::ranges::transform(colours_, picture_.begin(), [](std::uint8_t colour) { return kPalette[colour & 0x0F]; });
}

// ---- state ----

void Machine::sync_state(emu::StateArchive& ar) {
  ar.section("DragonBeta", 1, [&] {
    ar.sync("now", now_);
    ar.sync_array("cpu_time", std::span(cpu_time_));
    ar.sync("frame_start", frame_start_);
    ar.sync("character_at", character_at_);
    ar.sync("fetched_vma", fetched_vma_);
    ar.sync("half_line", half_line_);
    ar.sync("last_frame_ticks", last_frame_ticks_);
    ar.sync("fdc_pending", fdc_pending_);
    ar.sync_vector("ram", ram);
    ar.sync_array("pages", std::span(pages_));
    cpu.sync_state(ar);
    dma_cpu.sync_state(ar);
    pia0.sync_state(ar);
    pia1.sync_state(ar);
    pia2.sync_state(ar);
    acia.sync_state(ar);
    crtc.sync_state(ar);
    fdc.sync_state(ar);
    for (auto& drive : drives_) {
      drive.sync_state(ar);
    }
    ar.sync_array("keys", std::span(keys_));
    ar.sync("row_shifter", row_shifter_);
    ar.sync("key_shifter", key_shifter_);
    ar.sync("key_bit", key_bit_);
    ar.sync("row_clock", row_clock_);
    ar.sync("key_clock", key_clock_);
    ar.sync("strobe", strobe_);
    ar.sync("printer_ready_at", printer_ready_at_);
    ar.sync("dma_nmi_line", dma_nmi_line_);
    ar.sync("data_request", data_request_);
    ar.sync("disk_lines", disk_lines_);
    ar.sync_array("colour_map", std::span(colour_map_));
    ar.sync("line_start", line_start_);
    ar.sync("line", line_);
    ar.sync("flash_count", flash_count_);
    ar.sync("flash", flash_);
    ar.sync("beeper", beeper_);
    ar.sync("sound_level", sound_level_);
    synth.sync_state(ar);
    // an interlaced picture is half the field before's
    ar.sync("interlaced", interlaced_);
    if (interlaced_) {
      ar.sync_vector("colours", colours_);
    }
    if (ar.is_reading()) {
      update_map();
    }
  });
}

} // namespace vitrine::cores::dragonbeta
