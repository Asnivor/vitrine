// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// Acorn's Eurocard machines. The sources: Acorn's System 1 manuals and circuit diagrams (1979), the monitor, COS and
// DOS ROMs themselves, and MAME's acrnsys1.cpp, acrnsys.cpp and bus/acorn/system (BSD-3-Clause, Nigel Barnes) for the
// cards' addresses. No MAME code is here.

#include "cores/acornsys/machine.h"

#include <algorithm>
#include <array>
#include <utility>

namespace vitrine::cores::acornsys {

namespace {

constexpr int kKilobyte = 0x400;

// The 80-column card's character ROM hasn't been found, so the SAA5050's character table, drawn by hand from its data
// sheet, stands in for it: six dots by ten rows, as the card's cells are.
#define _ 0
#define X 1
#define ROW(A, B, C, D, E, F) ((A) << 7 | (B) << 6 | (C) << 5 | (D) << 4 | (E) << 3 | (F) << 2)
constexpr std::uint8_t kCharacters[96][10] = {
#include "devices/video/saa5050/saa5050_font.inl"
};

// The characters where teletext's set isn't ASCII.
struct Replacement {
  std::uint8_t code;
  std::uint8_t rows[10];
};
constexpr Replacement kAscii[] = {
    {'#',
     {0, ROW(_, _, X, _, X, _), ROW(_, _, X, _, X, _), ROW(_, X, X, X, X, X), ROW(_, _, X, _, X, _),
      ROW(_, X, X, X, X, X), ROW(_, _, X, _, X, _), ROW(_, _, X, _, X, _), 0, 0}},
    {'[',
     {0, ROW(_, _, X, X, X, _), ROW(_, _, X, _, _, _), ROW(_, _, X, _, _, _), ROW(_, _, X, _, _, _),
      ROW(_, _, X, _, _, _), ROW(_, _, X, _, _, _), ROW(_, _, X, X, X, _), 0, 0}},
    {'\\',
     {0, 0, ROW(_, X, _, _, _, _), ROW(_, _, X, _, _, _), ROW(_, _, _, X, _, _), ROW(_, _, _, _, X, _),
      ROW(_, _, _, _, _, X), 0, 0, 0}},
    {']',
     {0, ROW(_, _, X, X, X, _), ROW(_, _, _, _, X, _), ROW(_, _, _, _, X, _), ROW(_, _, _, _, X, _),
      ROW(_, _, _, _, X, _), ROW(_, _, _, _, X, _), ROW(_, _, X, X, X, _), 0, 0}},
    {'^', {0, ROW(_, _, _, X, _, _), ROW(_, _, X, _, X, _), ROW(_, X, _, _, _, X), 0, 0, 0, 0, 0, 0}},
    {'_', {0, 0, 0, 0, 0, 0, 0, 0, ROW(_, X, X, X, X, X), 0}},
    {'`', {0, ROW(_, _, X, _, _, _), ROW(_, _, _, X, _, _), ROW(_, _, _, _, X, _), 0, 0, 0, 0, 0, 0}},
    {'{',
     {0, ROW(_, _, _, _, X, _), ROW(_, _, _, X, _, _), ROW(_, _, _, X, _, _), ROW(_, _, X, _, _, _),
      ROW(_, _, _, X, _, _), ROW(_, _, _, X, _, _), ROW(_, _, _, _, X, _), 0, 0}},
    {'}',
     {0, ROW(_, _, X, _, _, _), ROW(_, _, _, X, _, _), ROW(_, _, _, X, _, _), ROW(_, _, _, _, X, _),
      ROW(_, _, _, X, _, _), ROW(_, _, _, X, _, _), ROW(_, _, X, _, _, _), 0, 0}},
    {'~', {0, 0, 0, ROW(_, _, X, _, _, _), ROW(_, X, _, X, _, X), ROW(_, _, _, _, X, _), 0, 0, 0, 0}},
};
#undef _
#undef X
#undef ROW

// ---- the memory maps ----

constexpr Machine::Region kSystem1[] = {
    {"Main RAM", 0x0000, 0x0400, false},
    {"Monitor ROM", 0xFE00, 0x0200, true},
};
constexpr Machine::Region kSystem2[] = {
    {"RAM card", 0x2000, 0x2000, false},
    {"Main RAM", 0x0000, 0x0400, false},
    {"Video RAM", 0x0400, 0x0400, false},
    {"COS ROM", 0xF800, 0x0800, true},
};
constexpr Machine::Region kSystem2Full[] = {
    {"RAM cards", 0x2000, 0xC000, false},
    {"Main RAM", 0x0000, 0x0400, false},
    {"Video RAM", 0x0400, 0x0400, false},
    {"COS ROM", 0xF800, 0x0800, true},
};
constexpr Machine::Region kSystem3Full[] = {
    {"RAM cards", 0x2000, 0xC000, false},
    {"Main RAM", 0x0000, 0x0400, false},
    {"Video RAM", 0x0400, 0x0400, false},
    {"DOS ROM", 0xF000, 0x1000, true},
};
constexpr Machine::Region kSystem3[] = {
    {"RAM card", 0x2000, 0x2000, false},
    {"Main RAM", 0x0000, 0x0400, false},
    {"Video RAM", 0x0400, 0x0400, false},
    {"Second RAM card", 0xC000, 0x2000, false},
    {"DOS ROM", 0xF000, 0x1000, true},
};
constexpr Machine::Region kSystem5[] = {
    {"RAM card", 0x2000, 0x6000, false},
    {"Main RAM", 0x0000, 0x0400, false},
    {"Video RAM", 0x1000, 0x0800, false},
    {"Upper RAM card", 0x8000, 0x6000, false},
    {"DOS ROM", 0xE000, 0x2000, true},
};

// The port's registers in their 512 bytes: the INS8154's 128 of I/O and then its 128 of RAM (the RAM only on the
// System 1's own address decoding), or the VIA's sixteen, over and over.
bool in_port(std::uint16_t address) { return (address & 0xFE00) == 0x0E00; }

// The disk card: the 8271 at &0A00, its data register at &0A04.
bool in_disk(std::uint16_t address) { return (address & 0xFE00) == 0x0A00; }

} // namespace

// ---- the link ----

std::uint8_t CpuLink::read(std::uint16_t address) {
  if (m->mem_access_hook && !m->cpu.sync()) [[unlikely]] {
    m->mem_access_hook(address, false);
  }
  return m->read(address);
}

void CpuLink::write(std::uint16_t address, std::uint8_t value) {
  if (m->mem_access_hook) [[unlikely]] {
    m->mem_access_hook(address, true);
  }
  m->write(address, value);
}

// ---- construction ----

devices::CrtMonitor::Profile Machine::monitor_profile(Model model) {
  // Both cards' ROMs set the 6845 alike in time: the sync 51 us into the line and 13 before the next, 250 lines of
  // text that begin 42 lines after the field sync. The SAA5050's dots come two characters later.
  const bool vdu80 = model == Model::System5;
  devices::CrtMonitor::Profile::Signal signal;
  signal.pixel_hz = kDotsPerMicrosecond * 1'000'000;
  signal.line_pixels = 64 * kDotsPerMicrosecond;
  signal.field_lines = 312;
  signal.sync_pixels = (vdu80 ? 1 : 4) * kDotsPerMicrosecond;
  signal.pal = true;
  signal.active_start = (vdu80 ? 13 : 15) * kDotsPerMicrosecond;
  signal.active_width = 40 * kDotsPerMicrosecond;
  signal.active_first_line = 42;
  signal.active_lines = 250;
  auto profile = devices::CrtMonitor::Profile::c1702(signal);
  profile.interlace_rows = true;
  return profile;
}

Machine::Machine(Config config)
    : keyboard(config.model == Model::System5 ? 2'000'000 : 1'000'000),
      // tape periods are in 3.5 MHz T-states; only the 1 MHz machines have a recorder
      deck(*this, 1.0 / 3.5),
      monitor(monitor_profile(config.model)),
      cpu(cpu_link, devices::M6502Variant::Nmos6502),
      config_(std::move(config)),
      crtc_(Crtc::Type::Type0, crtc_listener_) {
  cpu_link.m = this;
  ram_.assign(0x10000, 0);
  std::size_t rom_size = 0;
  for (const Region& region : regions()) {
    if (region.rom) {
      rom_size = region.size;
      continue;
    }
    for (std::uint32_t offset = 0; offset < region.size; offset += kKilobyte) {
      ram_pages_[(region.base + offset) / kKilobyte] = true;
    }
  }
  config_.monitor.resize(rom_size, 0xFF);
  if (has_disk()) {
    i8271.drives = {&drives_[0], &drives_[1]};
    i8271.configure_timing(cpu_hz());
    for (auto& drive : drives_) {
      drive.configure_timing(cpu_hz());
    }
  }
  if (has_vdu80()) {
    build_character_rom();
  }
  if (has_panel()) {
    panel_.emplace();
  }
  synth_.set_rates(static_cast<double>(cpu_hz()), 48000.0);
  power_on();
}

void Machine::build_character_rom() {
  if (config_.character.size() == character_rom_.size()) {
    std::copy(config_.character.begin(), config_.character.end(), character_rom_.begin());
    return;
  }
  // sixteen bytes a character, the leftmost dot in bit 7
  const auto put = [&](std::size_t code, const std::uint8_t (&rows)[10]) {
    std::copy(std::begin(rows), std::end(rows), character_rom_.begin() + static_cast<std::ptrdiff_t>(code * 16));
  };
  for (std::size_t i = 0; i < std::size(kCharacters); ++i) {
    put(i + 0x20, kCharacters[i]);
  }
  for (const Replacement& replacement : kAscii) {
    put(replacement.code, replacement.rows);
  }
}

std::span<const Machine::Region> Machine::regions() const {
  switch (config_.model) {
  case Model::System1: return kSystem1;
  case Model::System2:
    if (config_.full_memory) {
      return kSystem2Full;
    }
    return kSystem2;
  case Model::System3:
  case Model::System4:
    if (config_.full_memory) {
      return kSystem3Full;
    }
    return kSystem3;
  default: return kSystem5;
  }
}

void Machine::power_on() {
  std::fill(ram_.begin(), ram_.end(), static_cast<std::uint8_t>(0));
  ins8154_.fill_ram(0);
  cpu.power_on();
  break_held_ = false;
  crtc_.hard_reset();
  saa_ = devices::Saa5050();
  if (has_disk()) {
    i8271.power_on();
  }
  monitor.reset();
  synth_.clear();
  light_ = {};
  cassette_in_ = true;
  tape_level_ = false;
  tape_rise_ = cycles_;
  cassette_divider_ = 0;
  cassette_count_ = 0;
  cassette_bit_ = false;
  display_before_ = false;
  vsync_before_ = false;
  cursor_history_ = 0;
  interrupt_pending_ = false;
  reset_cards();
}

void Machine::reset_cards() {
  light_display();
  ins8154_.reset();
  via_.reset();
  if (has_disk()) {
    i8271.break_reset();
  }
}

void Machine::set_break(bool down) {
  if (down == break_held_) {
    return;
  }
  break_held_ = down;
  cpu.reset_now();
  reset_cards();
}

void Machine::insert_disk(int drive, std::shared_ptr<devices::FluxDisk> disk) {
  drives_[static_cast<std::size_t>(drive & 1)].disk = std::move(disk);
}

// ---- the keys ----

void Machine::set_pad(std::span<const bool> held) {
  pad_columns_.fill(0);
  for (std::size_t i = 0; i < pad_keys().size(); ++i) {
    pad_held_[i] = held[i];
    const PadKey& key = pad_keys()[i];
    if (held[i] && key.column != PadKey::kReset) {
      auto& column = pad_columns_[static_cast<std::size_t>(key.column)];
      column = static_cast<std::uint8_t>(column | (1u << key.row));
    }
  }
}

// ---- the parallel port ----

// What the machine puts on the port's pins, as they are about to be read.
void Machine::update_ports() {
  if (has_panel()) {
    // A0-A2 choose the digit, and with it a column of keys, whose rows are A3-A5, low for a key that is down. The
    // tape's bit comes in on A7.
    const std::uint8_t rows = pad_columns_[ins8154_.port_a() & 7];
    ins8154_.port_a_in = static_cast<std::uint8_t>(0x47 | (~(rows << 3) & 0x38) | (cassette_in_ ? 0x80 : 0));
    return;
  }
  // COS waits for A5 to stay low for a second or so, and then for a start bit on A7. That is how the top bit of the
  // counter behaves (cassette_cycle): the leader's short waves never set it, and in silence it goes round. Worked out
  // from the ROM, not from a circuit diagram.
  ins8154_.port_a_in = static_cast<std::uint8_t>(0x5F | ((wave_count() & 0x40) >> 1) | (cassette_in_ ? 0x80 : 0));
  ins8154_.port_b_in = keyboard.read(cycles_);
}

// ---- the System 1's display ----

// Counts how long each segment has been lit, up to now: before anything that changes the port, and at a frame's end.
void Machine::light_display() {
  const auto elapsed = static_cast<std::uint32_t>(cycles_ - lit_from_);
  lit_from_ = cycles_;
  if (!has_panel() || elapsed == 0) {
    return;
  }
  auto& digit = light_[ins8154_.port_a() & 7];
  const std::uint8_t segments = ins8154_.port_b();
  for (std::size_t i = 0; i < digit.size(); ++i) {
    if (((segments >> i) & 1) != 0) {
      digit[i] += elapsed;
    }
  }
}

void Machine::draw_panel() {
  // The monitor lights each digit an eighth of the time, at about the frame rate, so the eye's memory (three quarters
  // of each frame carries over, in execute_frame) hides the beat between them. An eighth is full brightness.
  FrontPanel::Levels levels{};
  const std::uint32_t full = static_cast<std::uint32_t>(cpu_hz()) / 50 / 8 * 4 * 7 / 10;
  for (std::size_t digit = 0; digit < levels.size(); ++digit) {
    for (std::size_t segment = 0; segment < levels[digit].size(); ++segment) {
      levels[digit][segment] = static_cast<std::uint8_t>(std::min(255u, light_[digit][segment] * 255 / full));
    }
  }
  panel_->draw(levels, std::span<const bool>(pad_held_).first(pad_keys().size()));
}

// ---- the cassette interface ----

// Acorn's version of the CUTS tones at 300 baud: a 1 is eight waves of 2404 Hz, and a 0 is four of 1202.
void Machine::cassette_cycle() {
  if (deck.recording()) {
    // A counter clocked every 26 cycles makes both tones, and starts again as the bit on A6 changes.
    if (++cassette_divider_ < 26) {
      return;
    }
    cassette_divider_ = 0;
    const bool bit = (ins8154_.port_a() & 0x40) != 0;
    cassette_count_ = bit != cassette_bit_ ? 0 : (cassette_count_ + 1) & 0x7F;
    cassette_bit_ = bit;
    deck.record_level((cassette_count_ & (bit ? 0x08 : 0x10)) != 0, cycles_);
    return;
  }
  if (!deck.playing()) {
    return;
  }
  const bool level = deck.ear_bit(cycles_);
  if (level && !tape_level_) {
    // Another counter, of seven bits, runs at three pulses every 26 cycles from one rise of the wave to the next: at
    // 64 or over the wave was a long one.
    cassette_in_ = (wave_count() & 0x40) == 0;
    tape_rise_ = cycles_;
  }
  tape_level_ = level;
}

// ---- the video cards ----

void Machine::character_cycle(bool render) {
  crtc_.clock();
  if (crtc_.vsync() && !vsync_before_) {
    saa_.vsync();
  }
  vsync_before_ = crtc_.vsync();
  if (has_vdu80()) {
    vdu80_cycle(render);
  } else {
    teletext_cycle(render);
  }
}

// The 40-column card: a character a microsecond through an SAA5050, twelve dots wide.
void Machine::teletext_cycle(bool render) {
  const bool display = crtc_.disptmg();
  if (display && !display_before_) {
    saa_.start_of_line();
  } else if (!display && display_before_) {
    saa_.end_of_line();
  }
  display_before_ = display;
  const std::uint8_t code = ram_[static_cast<std::size_t>(0x0400 + (crtc_.vma() & 0x3FF))];
  saa_.byte(display ? code : static_cast<std::uint8_t>(code | 0x40), display);
  // the cursor turns the colours round; the dots of a character come out two characters after it goes in
  cursor_history_ = static_cast<std::uint8_t>((cursor_history_ << 1) | (crtc_.cudisp() ? 1 : 0));
  const int inverse = (cursor_history_ & 0x04) != 0 ? 7 : 0;
  // in interlace sync and video mode each field has every other row of the rounded characters
  const bool odd_row = (crtc_.reg(8) & 3) == 3 && (crtc_.ra() & 1) != 0;
  const auto colour = [&](int c) {
    c ^= inverse;
    return ((c & 1) != 0 ? 0xFF0000u : 0u) | ((c & 2) != 0 ? 0x00FF00u : 0u) | ((c & 4) != 0 ? 0x0000FFu : 0u);
  };
  for (int half = 0; half < 2; ++half) {
    const auto dots = saa_.emit(odd_row);
    const std::array<std::uint32_t, 2> colours = {colour(dots.bg), colour(dots.fg)};
    std::array<std::uint32_t, 6> pixels;
    for (std::size_t i = 0; i < pixels.size(); ++i) {
      pixels[i] = colours[dots.bits >> i & 1];
    }
    monitor.video_dots(pixels.data(), 6, crtc_.hsync(), crtc_.vsync(), render);
  }
}

// The 80-column card: a character every half microsecond, six dots wide, from its character ROM.
void Machine::vdu80_cycle(bool render) {
  std::uint8_t dots = 0;
  if (crtc_.disptmg()) {
    const std::uint8_t code = ram_[static_cast<std::size_t>(0x1000 + (crtc_.vma() & 0x7FF))];
    dots = character_rom_[static_cast<std::size_t>(((code << 4) | (crtc_.ra() & 0x0F)) & 0x7FF)];
  }
  if (crtc_.cudisp()) {
    dots = 0xFF;
  }
  std::array<std::uint32_t, 6> pixels;
  for (std::uint32_t& pixel : pixels) {
    pixel = (dots & 0x80) != 0 ? 0xFFFFFFu : 0u;
    dots = static_cast<std::uint8_t>(dots << 1);
  }
  monitor.video_dots(pixels.data(), 6, crtc_.hsync(), crtc_.vsync(), render);
}

// ---- time ----

void Machine::cycle(bool render) {
  if (has_disk()) {
    i8271.clock(1);
    cpu.set_nmi(i8271.nmi());
  }
  if (has_vdu80()) {
    // the keyboard is on the VIA's port A, and its BLANK key on CA1
    via_.phi2_leading();
    via_.a.c1 = keyboard.blank() ? 0 : 1;
    via_.phi2_trailing(); // which lets the pins go
    via_.a.p = static_cast<std::uint8_t>(via_.a.p & keyboard.read(cycles_));
    cpu.set_irq(via_.irq());
  } else if (has_tape()) {
    cassette_cycle();
  }

  if (!break_held_) {
    const bool starting = cpu.sync();
    cpu.decode();
    if (starting && step_hook) [[unlikely]] {
      if (cpu.interrupting()) {
        interrupt_pending_ = true;
      } else {
        step_hook(cpu.instruction_pc(), interrupt_pending_);
        interrupt_pending_ = false;
      }
    }
    cpu.access();
  }
  if (!has_panel()) {
    character_cycle(render);
  }
  ++cycles_;
}

void Machine::execute_frame(bool render) {
  frame_cycle_ = 0;
  const int nominal = cpu_hz() / 50;
  if (has_panel()) {
    for (auto& digit : light_) {
      for (auto& segment : digit) {
        segment -= segment / 4;
      }
    }
    for (; frame_cycle_ < nominal; ++frame_cycle_) {
      cycle(render);
    }
    light_display();
    if (render) {
      draw_panel();
    }
    return;
  }
  // a field: to the 6845's next field sync, once enough has gone by that it isn't this one's
  for (;;) {
    const bool before = crtc_.vsync();
    cycle(render);
    ++frame_cycle_;
    if (!before && crtc_.vsync() && frame_cycle_ > nominal / 4) {
      break;
    }
    if (frame_cycle_ >= nominal * 2) {
      break;  // there is no field sync, as before the ROM has set the 6845 up
    }
  }
  monitor.end_frame();
}

std::span<const std::int16_t> Machine::end_audio_frame() {
  return synth_.end_frame(static_cast<std::uint32_t>(frame_cycle_));
}

// ---- the bus ----

std::uint8_t Machine::read(std::uint16_t address) {
  if (in_port(address)) {
    if (has_vdu80()) {
      const int reg = address & 0x0F;
      input_read = input_read || reg == 1 || reg == 15;
      return via_.read(reg);
    }
    if (has_panel() && (address & 0x80) != 0) {
      return ins8154_.read_ram(address);
    }
    if ((address & 0x80) == 0) {
      update_ports();
      // the keypad is on port A, and the ASCII keyboard on port B
      const int reg = address & 0x7F;
      const bool port_a = reg == 0x20 || (reg < 0x20 && (reg & 8) == 0);
      const bool port_b = reg == 0x21 || (reg < 0x20 && (reg & 8) != 0);
      input_read = input_read || (has_panel() ? port_a : port_b);
      return ins8154_.read(reg);
    }
    return peek(address);
  }
  if (has_disk() && in_disk(address)) {
    return i8271.read(address & 7);
  }
  if (!has_panel()) {
    if (has_vdu80() && (address & 0xFFC0) == 0x1840) {
      return (address & 1) != 0 ? static_cast<std::uint8_t>(crtc_.read_data()) : crtc_.status_read();
    }
    if (!has_vdu80() && (address & 0xFFFE) == 0x0800) {
      return (address & 1) != 0 ? static_cast<std::uint8_t>(crtc_.read_data()) : crtc_.status_read();
    }
  }
  return peek(address);
}

std::uint8_t Machine::peek(std::uint16_t address) const {
  if (in_port(address)) {
    if (has_vdu80()) {
      return via_.peek(address & 0x0F);
    }
    if ((address & 0x80) == 0) {
      return ins8154_.read(address & 0x7F);
    }
    return has_panel() ? ins8154_.read_ram(address) : std::uint8_t{0};
  }
  if (has_disk() && in_disk(address)) {
    return i8271.peek(address & 7);
  }
  if (has_panel()) {
    if (address >= 0xF800) {
      return config_.monitor[address & 0x1FF];  // the monitor's 512 bytes fill the top 2K
    }
  } else if (!socket_rom_.empty() && address >= config_.socket &&
             address - config_.socket < static_cast<int>(socket_rom_.size())) {
    return socket_rom_[static_cast<std::size_t>(address - config_.socket)];
  }
  if (ram_pages_[address / kKilobyte]) {
    return ram_[address];
  }
  const std::size_t rom_base = 0x10000 - config_.monitor.size();
  if (address >= rom_base) {
    return config_.monitor[address - rom_base];
  }
  return 0;  // nothing there: the bus reads low
}

void Machine::write(std::uint16_t address, std::uint8_t value) {
  bool chip = true;
  if (in_port(address)) {
    if (has_vdu80()) {
      via_.write(address & 0x0F, value);
    } else if ((address & 0x80) == 0) {
      light_display();
      ins8154_.write(address & 0x7F, value);
    } else if (has_panel()) {
      ins8154_.write_ram(address, value);
    }
  } else if (has_disk() && in_disk(address)) {
    i8271.write(address & 7, value);
  } else if (!has_panel() &&
             (has_vdu80() ? (address & 0xFFC0) == 0x1840 : (address & 0xFFFE) == 0x0800)) {
    if ((address & 1) != 0) {
      crtc_.write_data(value);
    } else {
      crtc_.write_index(value);
    }
  } else {
    chip = false;
    poke_ram(address, value);
  }
  if (chip && io_write_hook) [[unlikely]] {
    io_write_hook(address, value);
  }
}

void Machine::poke_ram(std::uint16_t address, std::uint8_t value) {
  const bool under_rom = !socket_rom_.empty() && address >= config_.socket &&
                         address - config_.socket < static_cast<int>(socket_rom_.size());
  if (ram_pages_[address / kKilobyte] && !under_rom) {
    ram_[address] = value;
  }
}

// ---- the state ----

void Machine::sync_state(emu::StateArchive& ar) {
  ar.section("AcornSystem", 1, [&] {
    ar.sync("cycles", cycles_);
    ar.sync("frame_cycle", frame_cycle_);
    ar.sync("break_held", break_held_);
    for (const Region& region : regions()) {
      if (!region.rom) {
        ar.sync_array(region.name, std::span(ram_).subspan(region.base, region.size));
      }
    }
    cpu.sync_state(ar);
    ins8154_.sync_state(ar);
    keyboard.sync_state(ar);
    if (has_tape()) {
      deck.sync_state(ar);
      ar.sync("cassette_in", cassette_in_);
      ar.sync("tape_level", tape_level_);
      ar.sync("tape_rise", tape_rise_);
      ar.sync("cassette_divider", cassette_divider_);
      ar.sync("cassette_count", cassette_count_);
      ar.sync("cassette_bit", cassette_bit_);
    }
    if (has_panel()) {
      ar.sync_array("pad_columns", std::span(pad_columns_));
      ar.sync_array("pad_held", std::span(pad_held_));
      for (auto& digit : light_) {
        ar.sync_array("light", std::span(digit));
      }
      ar.sync("lit_from", lit_from_);
    } else {
      crtc_.sync_state(ar);
      saa_.sync_state(ar);
      ar.sync("display_before", display_before_);
      ar.sync("vsync_before", vsync_before_);
      ar.sync("cursor_history", cursor_history_);
      monitor.sync_state(ar);
    }
    if (has_vdu80()) {
      via_.sync_state(ar);
    }
    if (has_disk()) {
      i8271.sync_state(ar);
      for (auto& drive : drives_) {
        drive.sync_state(ar);
      }
    }
    synth_.sync_state(ar);
  });
  if (ar.is_reading() && has_panel()) {
    draw_panel();
  }
}

} // namespace vitrine::cores::acornsys
