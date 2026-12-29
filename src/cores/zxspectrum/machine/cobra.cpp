// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 1999-2011 Philip Kendall
// Copyright (C) 2012 Alex Badea
// Derived from: Fuse @ a624495c5e
//               machines/cobra.c and display.c, by Alex Badea (github.com/vamposdecampos/fuse-emulator-svn): the
//               memory map and the 80-column picture
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#include "cores/zxspectrum/machine/cobra.h"

#include "cores/zxspectrum/hardware/cobra_disk.h"

#include <algorithm>

namespace vitrine::cores::zx {

namespace {

constexpr std::uint8_t kScreenPaged = 0x40; // port &FE
constexpr std::uint8_t kWide = 0x20;
constexpr std::uint8_t kNothingThere = 0xFF;

constexpr int kBootEprom = -1;
constexpr int kBasicEprom = -2;

constexpr int kDotsPerCycle = 2;
constexpr int kScreenWidth = 256;
constexpr int kScreenHeight = 192;
constexpr int kWideBy = 32; // dots, at each side
constexpr std::size_t kSecondHalf = 0x2000;

} // namespace

Cobra::Cobra(const MachineConfig& config) : Clone48(config) {
  hears_opcodes_ = true;
  hears_instructions_ = true;
}

CobraDisk& Cobra::board() { return static_cast<CobraDisk&>(*disk_); }

// ---- memory ----

// The boot EPROM (2K, seen eight times), then BASIC's.
void Cobra::init_rom(std::span<const std::uint8_t> image) {
  constexpr std::size_t kBoot = 0x800;
  for (std::size_t i = 0; i < rom[0].size(); ++i) {
    rom[0][i] = image[i % kBoot];
  }
  rom[1].fill(kNothingThere);
  const auto basic = image.subspan(kBoot);
  std::copy_n(basic.begin(), std::min(basic.size(), rom[1].size()), rom[1].begin());
  rebuild_memory_map();
}

int Cobra::bank_of(int page) const {
  const int screen = (last_fe & kScreenPaged) != 0 || map_ == Map::Basic ? 0 : static_cast<int>(kSpareBank);
  if (map_ == Map::Boot) {
    switch (page) {
    case 0:
      return kBootEprom;
    case 1:
      return kBasicEprom;
    case 2:
      return static_cast<int>(kLowBank);
    default:
      return screen;
    }
  }
  return page == 0 ? static_cast<int>(kLowBank) : page == 1 ? screen : static_cast<int>(bank_at(page));
}

std::uint8_t Cobra::read_bus(std::uint16_t addr) {
  const auto offset = static_cast<std::size_t>(addr & 0x3FFF);
  const int bank = bank_of(addr >> 14);
  return bank < 0 ? rom[static_cast<std::size_t>(kBootEprom - bank)][offset]
                  : ram[static_cast<std::size_t>(bank)][offset];
}

void Cobra::write_bus(std::uint16_t addr, std::uint8_t value) {
  const int page = addr >> 14;
  const int bank = bank_of(page);
  if (bank >= 0 && (page != 0 || map_ != Map::Basic)) {
    ram[static_cast<std::size_t>(bank)][static_cast<std::size_t>(addr & 0x3FFF)] = value;
  }
}

std::uint8_t Cobra::fetch_screen_memory(std::uint16_t addr) { return ram[0][static_cast<std::size_t>(addr & 0x1FFF)]; }

void Cobra::rebuild_memory_map() {
  SpectrumBase::rebuild_memory_map();
  for (int page = 0; page < 4; ++page) {
    const auto at = static_cast<std::size_t>(page);
    const int bank = bank_of(page);
    auto* memory =
        bank < 0 ? rom[static_cast<std::size_t>(kBootEprom - bank)].data() : ram[static_cast<std::size_t>(bank)].data();
    read_map_[at] = memory;
    write_map_[at] = bank < 0 || (page == 0 && map_ == Map::Basic) ? nullptr : memory;
  }
  write_map_valid_ = true;
  // The video's own interrupt reaches the processor in BASIC only.
  if (map_ == Map::Basic) {
    ula_->display_control = static_cast<std::uint8_t>(ula_->display_control & ~Ula::kInterruptOff);
  } else {
    ula_->display_control = static_cast<std::uint8_t>(ula_->display_control | Ula::kInterruptOff);
  }
}

void Cobra::set_map(Map map) {
  if (map == map_) {
    return;
  }
  ula_->catch_up(); // (a wide picture ends with it)
  map_ = map;
  rebuild_memory_map();
}

void Cobra::refresh(bool r7) {
  if (r7 == r7_ || !r7_known_) {
    r7_ = r7;
    r7_known_ = true;
    return;
  }
  r7_ = r7;
  set_map(r7 ? Map::Boot : (last_fe & kScreenPaged) != 0 ? Map::Cpm : Map::Basic);
}

void Cobra::on_opcode(std::uint8_t opcode) {
  refresh((cpu_.Regs[Cpu::R] & 0x80) != 0);
  // the CTC sees RETI (ED 4D) go by
  if (opcode == 0x4D && last_opcode_ == 0xED) {
    board().reti();
  }
  last_opcode_ = opcode;
}

// ---- interrupts ----

void Cobra::on_instruction_end() {
  board().run(ula_->interrupt_raised());
  if (map_ != Map::Basic) {
    cpu_.FlagI = board().interrupt();
  }
}

std::uint8_t Cobra::push_bus() {
  return map_ != Map::Basic && board().interrupt() ? board().acknowledge() : kNothingThere;
}

// ---- resets ----

void Cobra::reset_line() {
  SpectrumBase::reset_line();
  last_fe = kScreenPaged; // (the boot program clears the screen before it writes the port)
  map_ = Map::Boot;
  r7_ = false;
  r7_known_ = true;
  rebuild_memory_map();
}

void Cobra::hard_reset() {
  Clone48::hard_reset();
  ram[kLowBank].fill(0);
  ram[kSpareBank].fill(0);
  reset_line();
}

void Cobra::soft_reset() {
  Clone48::soft_reset();
  reset_line();
}

// A snapshot is a 48K's: BASIC as the boot program leaves it.
void Cobra::prepare_for_snapshot() {
  ram[kLowBank] = rom[1];
  map_ = Map::Basic;
  r7_known_ = false;
  rebuild_memory_map();
}

// ---- ports ----

std::uint8_t Cobra::read_port(std::uint16_t port) {
  if (int result = kNothingThere; disk_->read_port(port, result)) {
    return static_cast<std::uint8_t>(result);
  }
  return Clone48::read_port(port);
}

void Cobra::write_port(std::uint16_t port, std::uint8_t value) {
  if (disk_->write_port(port, value)) {
    return;
  }
  const auto before = last_fe;
  if ((port & 0x0001) == 0 && ((before ^ value) & kWide) != 0) {
    ula_->catch_up();
  }
  Clone48::write_port(port, value);
  if (((before ^ last_fe) & kScreenPaged) != 0 && map_ != Map::Basic) {
    rebuild_memory_map();
  }
}

// ---- the picture ----

// With bit 5 of port &FE the picture is 320 dots wide, for CP/M's 80 characters of four dots: the counters go on to
// columns 28 to 31 before the picture and 0 to 3 after it, and read the screen's second 8K there.
std::uint32_t Cobra::colour_at(int x, int line) const {
  const int beyond = map_ != Map::Basic && (last_fe & kWide) != 0 ? kWideBy : 0;
  if (line < 0 || line >= kScreenHeight || x < -beyond || x >= kScreenWidth + beyond) {
    return Ula::colour(ula_->border_color & 0x07);
  }
  const bool inside = x >= 0 && x < kScreenWidth;
  const auto half = inside ? std::size_t{0} : kSecondHalf;
  const int column = (x & 0xFF) >> 3;
  const auto& screen = ram[0];
  const int bitmap =
      screen[half | static_cast<std::size_t>((line & 0xC0) << 5 | (line & 7) << 8 | (line & 0x38) << 2 | column)];
  const int attribute = screen[half | static_cast<std::size_t>(0x1800 + (line >> 3) * 32 + column)];
  const bool swapped = (attribute & 0x80) != 0 && ula_->flash_on;
  const bool set = ((bitmap >> (7 - (x & 7))) & 1) != 0;
  const int bright = (attribute & 0x40) >> 3;
  return Ula::colour(bright | (set != swapped ? attribute & 7 : (attribute >> 3) & 7));
}

void Cobra::draw_picture(const Ula::Canvas& canvas, int from, int to) {
  const int per_line = ula_->scanline_time;
  const int first = ula_->first_paper_tstate * kDotsPerCycle - canvas.left_border;
  for (int cycle = from; cycle < to;) {
    const int scanned = cycle / per_line;
    const int line_start = scanned * per_line;
    const int line = scanned - ula_->first_paper_line;
    const int row = line + canvas.top_border;
    if (row >= 0 && row < canvas.height) {
      auto* pixels = canvas.pixels + static_cast<std::ptrdiff_t>(row) * canvas.width;
      const int start = std::max((cycle - line_start) * kDotsPerCycle - first, 0);
      const int end = std::min((to - line_start) * kDotsPerCycle - first, canvas.width);
      for (int dot = start; dot < end; ++dot) {
        pixels[dot] = colour_at(dot - canvas.left_border, line);
      }
    }
    cycle = line_start + per_line;
  }
}

void Cobra::sync_model_state(emu::StateArchive& ar) {
  ar.section("cobra", 1, [&] {
    auto map = static_cast<std::uint8_t>(map_);
    ar.sync("map", map);
    map_ = static_cast<Map>(map);
    ar.sync("r7", r7_);
    ar.sync("r7_known", r7_known_);
    ar.sync("last_opcode", last_opcode_);
  });
}

} // namespace vitrine::cores::zx
