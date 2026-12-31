// SPDX-License-Identifier: GPL-2.0-or-later
// copyright-holders:Raphael Nabet,Robbbert
// Derived from: MAME @ db241df3f0 src/mame/ti/exelv.cpp (the EXL 100 and Exeltel memory maps, the two CPUs'
//               port wiring and mailbox latches, the TMS3556/TMS5220 connections, the infrared
//               keyboard transmitter, and the model/firmware set)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/exl100/machine.h"

#include "common/least.h"
#include "cores/exl100/tms7042.h"

#include <algorithm>
#include <bit>
#include <stdexcept>
#include <string>

namespace vitrine::cores::exl100 {
namespace {
constexpr std::int64_t kKeyboardScanPeriodUs = 25'000;
constexpr std::int64_t kKeyboardStartDelayUs = 2'000'000;

std::vector<std::uint8_t> load_rom(const emu::CoreCreateParams& params, const char* id, std::size_t size,
                                   const char* description) {
  auto data = params.firmware ? params.firmware(id) : std::nullopt;
  if (!data || data->size() != size) {
    throw std::runtime_error(std::string("Missing or incorrect Exelvision firmware: ") + description);
  }
  return std::move(*data);
}
} // namespace

Machine::Machine(const emu::CoreCreateParams& params)
    : exeltel_(params.sync_settings.get_string("model") == "Exeltel"),
      divider_(exeltel_ ? 4 : 2),
      main_variant_(exeltel_ ? devices::Tms7000Variant::Tms7040 : devices::Tms7000Variant::Tms7020Exl),
      sub_variant_(exeltel_ ? devices::Tms7000Variant::Tms7042 : devices::Tms7000Variant::Tms7041),
      speech_clock_hz_(exeltel_ ? 9'830'400 / 15 : 640'000),
      main_(main_link_, main_variant_, divider_),
      // The TMS7042 I/O CPU's timer counts at the TMS7041's fosc/16 rate (a tick every 8
      // instruction cycles): MiSTer EXL100_MiSTer rtl/tms7000.v times timer 1 with `t1_div == 7`
      // for the whole 70x2 family. With the TMS7040's divider (4) the timer ran twice as fast
      // and the 7041 keyboard infrared decoder rejected every frame (no key reached the menu).
      sub_(sub_link_, sub_variant_, 2) {
  load_firmware(params);
  const std::string disk_rom = params.sync_settings.get_string("disk_unit");
  if (disk_rom != "none") {
    disk_unit_.emplace(
        load_rom(params, ("exl100.exeldisk." + disk_rom).c_str(), DiskUnit::kRomSize, "the Exeldisk's ROM"), kCpuHz);
  }
  if (const std::string memory = params.sync_settings.get_string("exelmemoire"); memory != "none") {
    // Without CROS its programs still start.
    auto rom = params.firmware ? params.firmware("exl100.exelmemoire." + memory) : std::nullopt;
    if (!rom || rom->size() != Exelmemoire::kRomSize) {
      rom.emplace();
    }
    exelmemoire_.emplace(std::move(*rom), memory == "64k" ? 2 : 1, [this] { reset(true); });
  }
  synth_.set_rates(kCpuHz, emu::kAudioSampleRate);
  speech_.emplace(speech_rom_, speech_clock_hz_, kCpuHz);
  reset(true);
}

void Machine::load_firmware(const emu::CoreCreateParams& params) {
  if (!exeltel_) {
    main_rom_ = load_rom(params, "exl100.main", 2048, "EXL 100 TMS7020 internal ROM (exl100in.bin)");
    sub_rom_ = load_rom(params, "exl100.sub", 4096, "EXL 100 TMS7041 I/O processor ROM (exl100_7041.bin)");
    return;
  }
  main_rom_ = load_rom(params, "exl100.exeltel.main", 4096, "Exeltel TMS7040 internal ROM (exeltel_7040.bin)");
  sub_rom_ = load_rom(params, "exl100.exeltel.sub", 4096, "Exeltel TMS7042 I/O processor ROM (exeltel_7042.bin)");
  sub_rom_ = build_tms7042(std::move(sub_rom_));
  const std::string bios = params.sync_settings.get_string("bios");
  if (bios == "ES") {
    system_rom_ =
        load_rom(params, "exl100.exeltel.es", 65536, "Exeltel Spanish system ROM (amper.bin)");
  } else {
    system_rom_ =
        load_rom(params, "exl100.exeltel.fr", 65536, "Exeltel French system ROM v1.4 (exeltel14.bin)");
  }
  speech_rom_ = load_rom(params, "exl100.speech", 16384, "Exeltel system speech ROM (cm62312.bin)");
}

void Machine::reset(bool power) {
  main_time_ = 0;
  sub_time_ = 0;
  frame_base_ = 0;
  frame_end_ = kCyclesPerFrame;
  current_cycle_ = 0;
  lines_drawn_ = 0;
  speaker_level_ = false;
  audio_ = {};
  main_port_b_ = 0;
  sub_port_b_ = 0;
  sub_port_c_ = 0;
  mailbox_wx318_ = 0;
  mailbox_wx319_ = 0;
  page_latch1_ = false;
  page_latch2_ = false;
  page_latches_count_ = false;
  key_rows_.fill(0);
  stick_channels_ = {-1, -1};
  for (auto& t : transmitters_) {
    t = {};
    t.next_cycle = microseconds_to_cycles(kKeyboardStartDelayUs);
  }
  synth_.clear();
  cassette_.reset();
  if (speech_) {
    speech_->reset();
  }
  if (disk_unit_) {
    disk_unit_->reset();
  }
  if (exelmemoire_) {
    exelmemoire_->reset();
  }
  if (power) {
    ram_.fill(0);
    if (disk_unit_) {
      disk_unit_->power_on();
    }
    video_.power_on();
  } else {
    video_.reset();
  }
  const int main_reset = main_.power_on();
  const int sub_reset = sub_.power_on();
  main_time_ = main_reset;
  sub_time_ = sub_reset;
  current_cycle_ = 0;
}

std::int64_t Machine::microseconds_to_cycles(std::uint32_t microseconds) {
  // 2.4576 cycles per microsecond = 24576 / 10000.
  return (static_cast<std::int64_t>(microseconds) * 24576 + 5000) / 10000;
}

void Machine::tick_video_to(std::int64_t absolute_cycle) {
  while (lines_drawn_ < kLinesPerFrame) {
    const std::int64_t line_at =
        frame_base_ + (static_cast<std::int64_t>(lines_drawn_) * kCyclesPerFrame) / kLinesPerFrame;
    if (line_at > absolute_cycle) {
      break;
    }
    video_.tick_line();
    ++lines_drawn_;
  }
}

void Machine::run_frame(const std::array<std::uint8_t, 8>& key_rows, const std::array<int, 2>& stick_channels,
                        emu::RunFlags flags) {
  key_rows_ = key_rows;
  stick_channels_ = stick_channels;
  while (main_time_ < frame_end_ || sub_time_ < frame_end_) {
    const std::int64_t next = std::min(main_time_, sub_time_);
    advance_transmitters(next);
    if (main_time_ <= sub_time_) {
      current_cycle_ = main_time_;
      const int cost = main_.step();
      main_time_ += cost;
    } else {
      current_cycle_ = sub_time_;
      const int cost = sub_.step();
      sub_time_ += cost;
    }
    tick_video_to(least(main_time_, sub_time_, frame_end_));
  }
  tick_video_to(frame_end_);
  if (disk_unit_) {
    disk_unit_->catch_up(frame_end_);
  }
  advance_transmitters(frame_end_);
  speech_->end_frame(kCyclesPerFrame, synth_);
  cassette_.advance(frame_end_);
  audio_ = synth_.end_frame(kCyclesPerFrame);
  if (!flags.render_audio) {
    audio_ = {};
  }
  frame_base_ = frame_end_;
  frame_end_ += kCyclesPerFrame;
  lines_drawn_ = 0;
}

// ---- the infrared transmitters (from MAME's exelv_state::timer_k; the joysticks are Vitrine's) ----

void Machine::advance_transmitters(std::int64_t target_cycle) {
  static constexpr devices::Tms7000Line kLines[] = {devices::Tms7000Line::Int1, devices::Tms7000Line::Int3};
  for (std::size_t i = 0; i < transmitters_.size(); ++i) {
    auto& t = transmitters_[i];
    while (t.next_cycle <= target_cycle) {
      const int channel = i == 0 && stick_channels_[0] < 0 ? key_channel() : stick_channels_[i];
      std::int64_t delay_us = transmit(t, kLines[i], channel, stick_channels_[i] >= 0);
      if (i == 1) {
        // The two are told apart by their carriers, a sixteenth of the chip's clock: 28,437 Hz of a 455 kHz resonator
        // and 20,000 Hz of a 320 kHz one, by which all else is slower too. The I/O CPU's routines take it so.
        delay_us = delay_us * 455 / 320;
      }
      t.next_cycle += microseconds_to_cycles(static_cast<std::uint32_t>(delay_us));
    }
  }
}

// The channel of the key that is down, the last if there are several; -1 for none.
int Machine::key_channel() const {
  for (int row = 7; row >= 0; --row) {
    const unsigned keys = key_rows_[static_cast<std::size_t>(row)];
    if (keys != 0) {
      return row * 8 + std::bit_width(keys) - 1;
    }
  }
  return -1;
}

// One edge of a word: the time to the next is returned, in microseconds. `channel` is what is pressed now (-1:
// nothing). A keyboard sends the key that began it until all are up; a joystick is read again for each word, so that it
// can go from one direction to the next.
std::int64_t Machine::transmit(Transmitter& t, devices::Tms7000Line line, int channel, bool stick) {
  constexpr std::uint8_t kAllUp = 62;
  if (t.state == Transmitter::State::Idle) {
    if (channel < 0) {
      return kKeyboardScanPeriodUs;
    }
    t.channel = static_cast<std::uint8_t>(channel);
    t.bit = 0;
    t.second_half = false;
    t.state = Transmitter::State::Key;
  }
  if (t.bit == 0) {
    // AGC: one 540 us pulse, then a long gap.
    if (!t.second_half && stick && channel >= 0 && t.state == Transmitter::State::Key) {
      t.channel = static_cast<std::uint8_t>(channel);
    }
    sub_.set_input_line(line, !t.second_half);
    t.second_half = !t.second_half;
    if (t.second_half) {
      return 540;
    }
    t.bit = 1;
    return 2840;
  }
  if (t.bit == 1) {
    // Start bit: a hard-coded 1, a 540 us pulse then 590 us of silence.
    sub_.set_input_line(line, !t.second_half);
    t.second_half = !t.second_half;
    if (t.second_half) {
      return 540;
    }
    t.bit = 2;
    return 590;
  }
  if (t.bit == 8) {
    // The end of the word: silence until the key's repeat, or the word that says that all are up.
    sub_.set_input_line(line, false);
    t.bit = 0;
    if (t.state == Transmitter::State::AllUp) {
      t.state = Transmitter::State::Idle;
      return 20'000;
    }
    if (channel >= 0) {
      return 90'000;
    }
    t.state = Transmitter::State::AllUp;
    return 3'000;
  }
  // Data bits, least significant first.
  const auto word = t.state == Transmitter::State::AllUp ? kAllUp : t.channel;
  const bool one = ((word >> (t.bit - 2)) & 1) != 0;
  sub_.set_input_line(line, one != t.second_half);
  t.second_half = !t.second_half;
  if (t.second_half) {
    return 590;
  }
  ++t.bit;
  return 540;
}

// ---- speech and the cassette/speaker bit ----

void Machine::speech_at(std::int64_t absolute_cycle) {
  if (!speech_) {
    return;
  }
  std::int64_t relative = absolute_cycle - frame_base_;
  if (relative < 0) {
    relative = 0;
  }
  if (relative > kCyclesPerFrame) {
    relative = kCyclesPerFrame;
  }
  speech_->at(static_cast<int>(relative), synth_);
}

void Machine::set_speaker(bool high, std::int64_t absolute_cycle) {
  if (high == speaker_level_) {
    return;
  }
  speaker_level_ = high;
  std::int64_t relative = absolute_cycle - frame_base_;
  if (relative < 0) {
    relative = 0;
  }
  if (relative > kCyclesPerFrame) {
    relative = kCyclesPerFrame;
  }
  const int delta = high ? kSpeakerAmplitude : -kSpeakerAmplitude;
  synth_.add_delta(static_cast<std::uint32_t>(relative), delta, delta);
}

// ---- the cartridge and the memory map ----

std::uint8_t Machine::cart_byte(std::uint16_t address) const {
  if (cart_.empty()) {
    return 0;
  }
  if (cart_.size() == 0x7e00) {
    const std::uint16_t offset = static_cast<std::uint16_t>(address - 0x0200);
    return offset < cart_.size() ? cart_[offset] : 0;
  }
  return address < cart_.size() ? cart_[address] : 0;
}

// The Exeltel's 0200-7FFF, by its page: bit 0 of its number is bit 2 of port B turned over, bit 1 is set by a read of
// 0138 and cleared by a write there, and bit 2 by 0139 likewise. Bits 1 and 2 count only while bit 6 of 0140 is high,
// which the ROM's page routine sets for pages 2 to 7. Its internal ROM looks for something to start on pages 1 (the
// Exeldisk's memory), 6, 4 and 2. The French system ROM says itself that its upper half is page 2 and its lower page 3;
// the cartridge is page 6. The system ROM has to be on pages 0 and 1 as well: the write that brings in the 64K
// Exelmemoire's volume B clears bit 1 too, and CROS goes back to the system ROM from there. With bit 6 low, page 0 is
// the 64K Exelmemoire's other half: CROS 1.1 chooses it, then reads 0138 for volume A and expects to be on it still.
std::uint8_t Machine::exeltel_window_read(std::uint16_t address) const {
  if (!page_latch2_ || !page_latches_count_) {
    const std::size_t offset = (page_line() ? 0x8000u : 0u) | (address & 0x7fffu);
    return offset < system_rom_.size() ? system_rom_[offset] : 0xff;
  }
  return page_latch1_ && !cart_.empty() ? cart_byte(address) : 0xff;
}

void Machine::set_cartridge(std::vector<std::uint8_t> image, bool reset_machine) {
  cart_ = std::move(image);
  if (reset_machine) {
    reset(true);
  }
}

void Machine::eject_cartridge(bool reset_machine) {
  cart_.clear();
  if (reset_machine) {
    reset(true);
  }
}

std::uint8_t Machine::peek_bus(std::uint16_t address) const {
  if (address < 0x0100) {
    return main_.ram_at(address);
  }
  if (disk_unit_) {
    if (const auto value = disk_unit_->read(address, page_line())) {
      return *value;
    }
  }
  if (exelmemoire_) {
    if (const auto value = exelmemoire_->read(address)) {
      return *value;
    }
    if (const auto value = low_memory_in() ? exelmemoire_->read_low(address) : std::nullopt) {
      return *value;
    }
  }
  if (address >= 0x0200 && address <= 0x7fff) {
    if (exeltel_) {
      return exeltel_window_read(address);
    }
    return cart_byte(address);
  }
  if (address >= 0xc000 && address <= 0xc7ff) {
    return ram_[address - 0xc000];
  }
  if (!exeltel_ && address >= 0xf800 && main_rom_.size() == 2048) {
    return main_rom_[address - 0xf800];
  }
  if (exeltel_ && address >= 0xf000 && main_rom_.size() == 4096) {
    return main_rom_[address - 0xf000];
  }
  if (address == 0x0130) {
    return mailbox_wx319_;
  }
  return address >= 0x8000 ? 0xff : 0;
}

void Machine::poke_bus(std::uint16_t address, std::uint8_t value) {
  if (address < 0x0100) {
    if (address < main_.ram_size()) {
      main_.set_ram(address, value);
    }
    return;
  }
  if (disk_unit_ && disk_unit_->write(address, value, page_line())) {
    return;
  }
  if (exelmemoire_) {
    exelmemoire_->write(address, value);
    if (low_memory_in()) {
      exelmemoire_->write_low(address, value);
    }
  }
  if (address >= 0xc000 && address <= 0xc7ff) {
    ram_[address - 0xc000] = value;
  }
}

// ---- the two CPUs' buses and ports ----

std::uint8_t Machine::main_read(std::uint16_t address) {
  if (disk_unit_) {
    if (DiskUnit::decodes_port(address)) {
      return disk_unit_->read_port(address, current_cycle_);
    }
    if (address >= 0x0200) {
      if (const auto value = disk_unit_->read(address, page_line())) {
        return *value;
      }
    }
  }
  if (exelmemoire_) {
    if (const auto value = exelmemoire_->read(address)) {
      return *value;
    }
    if (const auto value = low_memory_in() ? exelmemoire_->read_low(address) : std::nullopt) {
      return *value;
    }
  }
  if (address >= 0x0200 && address <= 0x7fff) {
    if (exeltel_) {
      return exeltel_window_read(address);
    }
    return cart_byte(address);
  }
  if (address >= 0xc000 && address <= 0xc7ff) {
    return ram_[address - 0xc000];
  }
  if (!exeltel_ && address >= 0xf800 && main_rom_.size() == 2048) {
    return main_rom_[address - 0xf800];
  }
  if (exeltel_ && address >= 0xf000 && main_rom_.size() == 4096) {
    return main_rom_[address - 0xf000];
  }
  switch (address) {
  case 0x0124:
    return video_.vram_r();
  case 0x0125:
    return video_.reg_r();
  case 0x0128:
    return video_.initptr_r();
  case 0x0130:
    return mailbox_wx319_;
  case 0x0138:
    page_latch1_ = true;
    if (exelmemoire_) {
      exelmemoire_->select_volume(0);
    }
    return 0xff;
  case 0x0139:
    page_latch2_ = true;
    return 0xff;
  default:
    // Nothing there: the bus floats high (ExelDOS tells an EXL 100 by the FF at F006).
    return exeltel_ || address >= 0x8000 ? 0xff : 0;
  }
}

void Machine::main_write(std::uint16_t address, std::uint8_t value) {
  if (disk_unit_) {
    if (DiskUnit::decodes_port(address)) {
      disk_unit_->write_port(address, value, current_cycle_);
    } else if (address >= 0x0200 && disk_unit_->write(address, value, page_line())) {
      return;
    }
  }
  if (exelmemoire_) {
    exelmemoire_->write(address, value);
    if (low_memory_in()) {
      exelmemoire_->write_low(address, value);
    }
  }
  if (address >= 0xc000 && address <= 0xc7ff) {
    ram_[address - 0xc000] = value;
    return;
  }
  if (address >= 0x0100 && address <= 0x01ff && port_hook_) {
    port_hook_(address, value);
  }
  switch (address) {
  case 0x012d:
    video_.reg_w(value);
    break;
  case 0x012e:
    video_.vram_w(value);
    break;
  case 0x0130:
    mailbox_wx318_ = value;
    break;
  case 0x0138:
    page_latch1_ = false;
    if (exelmemoire_) {
      exelmemoire_->select_volume(1);
    }
    break;
  case 0x0139:
    page_latch2_ = false;
    break;
  case 0x0140:
    page_latches_count_ = (value & 0x40) != 0;
    break;
  default:
    break;
  }
}

std::uint8_t Machine::main_port_in(int port) {
  if (port == 0) {
    std::uint8_t data = 0;
    if ((sub_port_b_ & 0x80) != 0) {
      data |= 0x01; // REV3: the I/O CPU's port B bit 7
    }
    if (!cassette_.input(current_cycle_)) {
      data |= 0x10; // the cassette input is low
    }
    if (disk_unit_ && disk_unit_->data_request(current_cycle_)) {
      data |= 0x02;
    }
    return data;
  }
  return 0xff;
}

void Machine::main_port_out(int port, std::uint8_t value) {
  if (port != 1) {
    return;
  }
  main_port_b_ = value;
  if (port_hook_) {
    port_hook_(0x0106, value);
  }
  // Port B bit 3 goes to the cassette output and, through the audio circuit, the speaker.
  const bool high = (value & 0x08) == 0;
  cassette_.output(high, current_cycle_);
  set_speaker(high, current_cycle_);
}

std::uint8_t Machine::sub_read(std::uint16_t address) {
  if (address >= 0xf000 && address <= 0xffff && sub_rom_.size() == 4096) {
    return sub_rom_[address - 0xf000];
  }
  return 0;
}

void Machine::sub_write(std::uint16_t, std::uint8_t) {}

std::uint8_t Machine::sub_port_in(int port) {
  switch (port) {
  case 0: { // port A
    speech_at(current_cycle_);
    const auto& chip = speech_->chip();
    std::uint8_t data = 0;
    if (!chip.int_low()) {
      data |= 0x08; // A3: TMS5220 /INT (inverted at the CPU's input)
    }
    if (chip.ready_low()) {
      data |= 0x80; // A7: TMS5220 /READY (low while busy)
    }
    if ((main_port_b_ & 0x01) != 0) {
      data |= 0x04; // A2: main CPU port B bit 0 (REV2)
    }
    if ((main_port_b_ & 0x02) != 0) {
      data |= 0x10; // A4: main CPU port B bit 1 (REV4)
    }
    return data;
  }
  case 2: // port C: the mailbox latch WX318 when its output is enabled (port B bit 5 low)
    return (sub_port_b_ & 0x20) == 0 ? mailbox_wx318_ : 0xff;
  case 3: // port D: the TMS5220's data bus
    speech_at(current_cycle_);
    return speech_->chip().status_r();
  default:
    return 0xff;
  }
}

void Machine::sub_port_out(int port, std::uint8_t value) {
  switch (port) {
  case 1: { // port B
    const std::uint8_t old = sub_port_b_;
    sub_port_b_ = value;
    speech_at(current_cycle_);
    speech_->chip().set_lines(static_cast<std::uint8_t>(value & 0x03));
    // B2 falling pulses the main CPU's INT1 (MAME's HOLD_LINE).
    if ((old & 0x04) != 0 && (value & 0x04) == 0) {
      main_.pulse_input_line(devices::Tms7000Line::Int1);
    }
    // B6 rising latches port C into the mailbox latch WX319 for the main CPU.
    if ((old & 0x40) == 0 && (value & 0x40) != 0) {
      mailbox_wx319_ = sub_port_c_;
    }
    break;
  }
  case 2:
    sub_port_c_ = value;
    break;
  case 3:
    speech_at(current_cycle_);
    speech_->chip().data_w(value);
    break;
  default:
    break;
  }
}

void Machine::main_data_access(std::uint16_t address, bool write) {
  if (!ram_access_hook_) {
    return;
  }
  if ((address < 0x0100 && address < main_.ram_size()) || (address >= 0xc000 && address <= 0xc7ff)) {
    ram_access_hook_(address, write);
  }
}

// ---- the links ----

std::uint8_t MainLink::read(std::uint16_t address) { return machine_->main_read(address); }
void MainLink::write(std::uint16_t address, std::uint8_t value) { machine_->main_write(address, value); }
std::uint8_t MainLink::port_in(int port) { return machine_->main_port_in(port); }
void MainLink::port_out(int port, std::uint8_t value) { machine_->main_port_out(port, value); }
void MainLink::instruction_start(std::uint16_t pc, std::uint8_t sp, bool interrupt) {
  if (machine_->instruction_hook_) {
    machine_->instruction_hook_(pc, sp, interrupt);
  }
}
void MainLink::data_access(std::uint16_t address, bool write) { machine_->main_data_access(address, write); }

std::uint8_t SubLink::read(std::uint16_t address) { return machine_->sub_read(address); }
void SubLink::write(std::uint16_t address, std::uint8_t value) { machine_->sub_write(address, value); }
std::uint8_t SubLink::port_in(int port) { return machine_->sub_port_in(port); }
void SubLink::instruction_start(std::uint16_t, std::uint8_t, bool) {}
void SubLink::port_out(int port, std::uint8_t value) { machine_->sub_port_out(port, value); }

void Machine::sync_state(emu::StateArchive& archive) {
  archive.section("machine", 5, [&] {
    archive.sync("main_time", main_time_);
    archive.sync("sub_time", sub_time_);
    archive.sync("frame_base", frame_base_);
    archive.sync("frame_end", frame_end_);
    archive.sync("current_cycle", current_cycle_);
    archive.sync("lines_drawn", lines_drawn_);
    archive.sync("speaker_level", speaker_level_);
    archive.sync("main_port_b", main_port_b_);
    archive.sync("sub_port_b", sub_port_b_);
    archive.sync("sub_port_c", sub_port_c_);
    archive.sync("mailbox_wx318", mailbox_wx318_);
    archive.sync("mailbox_wx319", mailbox_wx319_);
    if (archive.section_version() >= 2) {
      archive.sync("page_latch1", page_latch1_);
      archive.sync("page_latch2", page_latch2_);
      if (archive.section_version() != 4) {
        archive.sync("page_enable", page_latches_count_);
      } else { // version 4 went without it
        page_latches_count_ = page_latch1_ || page_latch2_;
      }
    }
    archive.sync_array("ram", std::span(ram_));
    archive.sync_array("key_rows", std::span(key_rows_));
    if (archive.section_version() >= 3) {
      archive.sync("stick0", stick_channels_[0]);
      archive.sync("stick1", stick_channels_[1]);
      for (std::size_t i = 0; i < transmitters_.size(); ++i) {
        archive.section(i == 0 ? "transmitter0" : "transmitter1", 1, [&, i] {
          auto& t = transmitters_[i];
          archive.sync("state", t.state);
          archive.sync("channel", t.channel);
          archive.sync("bit", t.bit);
          archive.sync("second_half", t.second_half);
          archive.sync("next_cycle", t.next_cycle);
        });
      }
    } else {
      // (the keyboard alone, as MAME keeps it)
      auto& t = transmitters_[0];
      std::array<std::uint8_t, 3> channels{};
      std::uint8_t state = 0;
      bool level = false;
      archive.sync_array("k_channels", std::span(channels));
      archive.sync("k_ch_byte", state);
      archive.sync("k_ch_bit", t.bit);
      archive.sync("k_bit_bit", level);
      archive.sync("k_bit_num", t.second_half);
      archive.sync("kbd_next_cycle", t.next_cycle);
      t.state = static_cast<Transmitter::State>(std::min<std::uint8_t>(state, 2));
      t.channel = channels[1];
      transmitters_[1] = {};
      transmitters_[1].next_cycle = t.next_cycle;
      stick_channels_ = {-1, -1};
    }
    archive.section("main_cpu", 1, [&] { main_.sync_state(archive); });
    archive.section("sub_cpu", 1, [&] { sub_.sync_state(archive); });
    video_.sync_state(archive);
    cassette_.sync_state(archive);
    archive.section("speech", 1, [&] { speech_->sync_fields(archive); });
    synth_.sync_state(archive);
    if (disk_unit_) {
      disk_unit_->sync_state(archive);
    }
    if (exelmemoire_) {
      exelmemoire_->sync_state(archive);
    }
  });
}

} // namespace vitrine::cores::exl100
