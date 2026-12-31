// SPDX-License-Identifier: GPL-3.0-or-later AND BSD-3-Clause
// Copyright (c) Wilbert Pol
// Derived from: MAME @ db241df3f0 src/mame/nec/pcfx.cpp
// Modifications: Copyright (C) 2026 Vitrine contributors

// NEC's PC-FX of 1994, the PC Engine's successor: a V810 at 21.5 MHz, two of the PC Engine's HuC6270s for tiles and
// sprites, the HuC6272 with four more layers, packed pictures through the HuC6271, all over each other in the HuC6261,
// the HuC6230 for sound, and a double-speed CD drive.
//
//   00000000h  2M of RAM
//   80000000h  the ports once more, as memory
//   A0000000h  the video chips' data ports for strings of bits to read, B0000000h to write
//   E0000000h  32K of backup RAM, a byte in every second
//   E8000000h  an FX-BMP card's
//   F0000000h  the BIOS, 1M: the processor starts at its end
//
// See docs/pcfx.md.

#include "cores/pcfx/pcfx.h"

#include "common/least.h"
#include "cores/pcfx/ports.h"
#include "cores/shared/cartridge_batteries.h"
#include "cores/shared/disc_slot.h"
#include "cores/shared/kept_memory.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/slot_bay.h"
#include "cores/shared/v810_debug.h"
#include "devices/cpu/v810/v810.h"
#include "devices/sound/huc6230/huc6230.h"
#include "devices/storage/scsi/nec_cd_fx/nec_cd_fx.h"
#include "devices/video/huc6261/huc6261.h"
#include "devices/video/huc6270/huc6270.h"
#include "devices/video/huc6271/huc6271.h"
#include "devices/video/huc6272/huc6272.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace vitrine::cores {
namespace {

using namespace vitrine::emu;
using devices::HuC6230;
using devices::HuC6261;
using devices::HuC6270;
using devices::HuC6271;
using devices::HuC6272;
using devices::NecCdFx;
using devices::V810Access;
using pcfx::InterruptControl;

constexpr int kClockHz = 21'477'272;
constexpr int kLine = HuC6261::kLineClocks;
constexpr std::size_t kRamSize = 0x200000;
constexpr std::size_t kBackupSize = 0x8000;
constexpr std::size_t kCardSize = 0x20000;
constexpr std::size_t kSmallestRom = 0x400; // room for the first instructions, at its end
constexpr std::size_t kLargestRom = 0x100000;
constexpr const char* kBios = "pcfx.bios";

const std::array<FirmwareRequirement, 1> kFirmware{
    {{kBios,
      "PC-FX BIOS",
      true,
      {{"1a77fd83e337f906aecab27a1604db064cf10074", 0x100000, "pcfxbios.bin"},
       {"8b662f7548078be52a871565e19511ccca28c5c8", 0x100000, "pcfxv101.bin"}}}}};

struct Contact {
  const char* name;
  std::uint32_t bit;
  const char* key;
  const char* pad;
};
constexpr std::array<Contact, 14> kContacts{{{"I", 0x0001, "X", "A"},
                                             {"II", 0x0002, "Z", "B"},
                                             {"III", 0x0004, "C", "X"},
                                             {"IV", 0x0008, "A", "Y"},
                                             {"V", 0x0010, "S", "LB"},
                                             {"VI", 0x0020, "D", "RB"},
                                             {"Select", 0x0040, "Backspace", "Back"},
                                             {"Run", 0x0080, "Return", "Start"},
                                             {"Up", 0x0100, "Up", "Up"},
                                             {"Right", 0x0200, "Right", "Right"},
                                             {"Down", 0x0400, "Down", "Down"},
                                             {"Left", 0x0800, "Left", "Left"},
                                             {"Mode 1", 0x1000, "Q", "LT"},
                                             {"Mode 2", 0x4000, "W", "RT"}}};
constexpr std::uint32_t kSwitches = 0x5000; // these two stay where they are put

// What is in each of the two sockets.
enum class Plugged : std::uint8_t { Pad, Mouse, Nothing };

Plugged plugged(const std::string& name) {
  return name == "mouse" ? Plugged::Mouse : name == "none" ? Plugged::Nothing : Plugged::Pad;
}

// A memory for saved games as the BIOS formats one: games don't do it themselves, and only say that there is no room.
// The disk's description, and the table of what is in use after it.
std::vector<std::uint8_t> formatted(std::size_t size, std::string_view name, std::uint8_t entries, std::uint8_t sectors,
                                    std::uint8_t table) {
  constexpr std::size_t kName = 3, kDescription = 11, kTable = 0x80;
  std::vector<std::uint8_t> memory(size);
  memory[0] = 0x24;
  memory[1] = 0x8A;
  memory[2] = 0xDF;
  std::ranges::copy(name, memory.begin() + kName);
  const std::array<std::uint8_t, 17> description{0x80,    0x00, 0x01,  0x01, 0x00, 0x01, entries, 0x00, 0x00,
                                                 sectors, 0xF9, table, 0x00, 0x01, 0x00, 0x01,    0x00};
  std::ranges::copy(description, memory.begin() + kDescription);
  constexpr std::array<std::uint8_t, 3> kFirstEntries{0xF9, 0xFF, 0xFF};
  std::ranges::copy(kFirstEntries, memory.begin() + kTable);
  return memory;
}

// The processor's memory, for the debugger. The chips' ports aren't looked at.
class AddressSpace final : public MemoryDomain {
public:
  using Peek = std::function<std::uint8_t(std::uint32_t)>;
  using Poke = std::function<void(std::uint32_t, std::uint8_t)>;

  AddressSpace(Peek peek, Poke poke) : peek_(std::move(peek)), poke_(std::move(poke)) {}

  [[nodiscard]] std::string_view name() const override { return "System Bus"; }
  [[nodiscard]] std::uint64_t size() const override { return std::uint64_t{1} << 32; }
  [[nodiscard]] std::uint8_t peek(std::uint64_t address) const override {
    return peek_(static_cast<std::uint32_t>(address & 0xFFFFFFFF));
  }
  void poke(std::uint64_t address, std::uint8_t value) override {
    poke_(static_cast<std::uint32_t>(address & 0xFFFFFFFF), value);
  }

private:
  Peek peek_;
  Poke poke_;
};

// A chip's memory of 16-bit words, the low byte first.
class WordDomain final : public MemoryDomain {
public:
  WordDomain(std::string name, std::span<std::uint16_t> words) : name_(std::move(name)), words_(words) {}

  [[nodiscard]] std::string_view name() const override { return name_; }
  [[nodiscard]] std::uint64_t size() const override { return words_.size() * 2; }
  [[nodiscard]] std::uint8_t peek(std::uint64_t address) const override {
    const auto place = static_cast<std::size_t>(address);
    return static_cast<std::uint8_t>(words_[place / 2] >> (place % 2 * 8));
  }
  void poke(std::uint64_t address, std::uint8_t value) override {
    const auto place = static_cast<std::size_t>(address);
    const unsigned shift = place % 2 * 8;
    std::uint16_t& word = words_[place / 2];
    word = static_cast<std::uint16_t>((word & ~(0xFFU << shift)) | unsigned{value} << shift);
  }

private:
  std::string name_;
  std::span<std::uint16_t> words_;
};

// A HuC6270 with 128K, which is twice the PC Engine's.
struct Tiles {
  static constexpr std::size_t kHalf = 0x8000;
  HuC6270 chip;
  std::vector<std::uint16_t> upper = std::vector<std::uint16_t>(kHalf);

  Tiles() { chip.upper_ = upper; }
  void power_on() { std::ranges::fill(upper, std::uint16_t{0}); }
  void reset() {
    const auto kept = std::make_unique<std::array<std::uint16_t, kHalf>>(chip.vram_);
    chip = {};
    chip.vram_ = *kept;
    chip.upper_ = upper;
  }
  void sync_state(StateArchive& archive, const char* name) {
    archive.section(name, 1, [&] {
      archive.sync_array("vram", std::span(chip.vram_));
      archive.sync_array("upper", std::span(upper));
      archive.sync_array("satb", std::span(chip.satb_));
      archive.sync_array("registers", std::span(chip.registers_));
      archive.sync_array("dots", std::span(chip.dots_));
      archive.sync("selected", chip.selected_);
      archive.sync("status", chip.status_);
      archive.sync("buffer", chip.buffer_);
      archive.sync("dot", chip.dot_);
      archive.sync("start", chip.start_);
      archive.sync("width", chip.width_);
      archive.sync("row", chip.row_);
      archive.sync("raster", chip.raster_);
      archive.sync("first", chip.first_);
      archive.sync("end", chip.end_);
      archive.sync("scroll", chip.scroll_);
      archive.sync("mode", chip.mode_);
      archive.sync("collision_dot", chip.collision_dot_);
      archive.sync("sat_index", chip.sat_index_);
      archive.sync("dma_phase", chip.dma_phase_);
      archive.sync("burst", chip.burst_);
      archive.sync("active", chip.active_);
      archive.sync("queued", chip.queued_);
      archive.sync("copying", chip.copying_);
    });
  }
};

class Console final : public MachineBase {
  using Cpu = devices::V810<Console, devices::V810Kind::V810>;

public:
  explicit Console(const CoreCreateParams& params)
      : MachineBase("PC-FX", kClockHz, HuC6261::kMostLines * kLine), cpu_(*this), drive_(kClockHz), king_(drive_),
        disc_slot_("cdrom", "CD-ROM",
                   [this](const devices::optical::CdImage* disc, bool restored) { drive_.set_disc(disc, restored); }),
        debug_(
            cpu_, clock_, [this](std::uint32_t address) { return peek_half(address); }, "V810", false),
        bus_([this](std::uint32_t address) { return peek(address); },
             [this](std::uint32_t address, std::uint8_t value) { poke(address, value); }),
        rom_(load_bios(params)) {
    plugged_ = {plugged(params.sync_settings.get_string("port1")), plugged(params.sync_settings.get_string("port2"))};
    for (std::size_t player = 0; player < pads_.size(); ++player) {
      const std::string name = "P" + std::to_string(player + 1);
      for (std::size_t index = 0; index < kContacts.size(); ++index) {
        contacts_[player][index] = controller_.add_button(name + " " + kContacts[index].name, name);
      }
    }
    mouse_buttons_ = {controller_.add_button("Mouse Left", "Mouse"), controller_.add_button("Mouse Right", "Mouse")};
    constexpr int kFarthest = 127;
    mouse_axes_ = {controller_.add_axis("Mouse X", {-kFarthest, kFarthest, 0}, "Mouse"),
                   controller_.add_axis("Mouse Y", {-kFarthest, kFarthest, 0}, "Mouse")};
    add_power_buttons();

    if (params.sync_settings.get_bool("card")) {
      card_.resize(kCardSize);
    }
    bay_.attach(disc_slot_);
    bay_.attach(memory_.slot());
    if (!card_.empty()) {
      memory_card_.emplace(MediaSlot{"card", "FX-BMP memory card", {"bmp", "sav", "srm", "bin"}, false}, batteries_,
                           "fx-bmp", std::span(card_), formatted(kCardSize, "PCFXCard", 0xFC, 0x04, 0x0C),
                           plain_memory(kCardSize, "bin"));
      bay_.attach(memory_card_->slot());
    }
    add_domain(ram_domain_);
    add_domain(bus_);
    add_domain(king_domain_);
    add_domain(first_domain_);
    add_domain(second_domain_);
    add_domain(palette_domain_);
    add_domain(backup_domain_);
    if (!card_.empty()) {
      card_domain_.rebind(std::span(card_));
      add_domain(card_domain_);
    }
    add_domain(rom_domain_);
    offer<MediaBay>(bay_);
    offer<SaveRam>(batteries_);
    offer_debugger(debug_);
    power_on();
  }

  // ---- emu::Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_frame(input);
    read_input(input);
    while (complete_ == 0) {
      if (cpu_.halted()) { // nothing to do until something asks
        advance_clock(static_cast<int>(std::max<std::int64_t>(due_ - clock_ - 1, 0)));
      } else if (cpu_.at_instruction()) {
        debug_.instruction(cpu_.pc(), std::exchange(entered_, false));
      }
      advance_clock(cpu_.step());
      entered_ = entered_ || cpu_.interrupted();
      if (clock_ >= due_) {
        catch_up(clock_);
        plan();
      }
    }
    const int cycles = std::exchange(complete_, 0);
    sound_.end_frame(cycles, synth_);
    return end_frame(flags, cycles);
  }

  [[nodiscard]] Rational refresh_rate() const override {
    return {kClockHz, static_cast<std::uint64_t>(encoder_.lines()) * kLine};
  }

  [[nodiscard]] VideoView video() const override {
    constexpr int kAcross = 302, kDown = 240; // as a television shows this part of the line
    const int width = shown_fast_ ? HuC6261::kClocks : HuC6261::kClocks / HuC6261::kSlowDot;
    const int height = shown_interlaced_ ? 2 * HuC6261::kLines : HuC6261::kLines;
    return {pixels_.data(), width, height, HuC6261::kClocks, kAcross, kDown};
  }

  void put_settings(const SettingsValues& /*settings*/) override {}

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("pcfx", 2, [&] {
      disc_slot_.sync_state(archive);
      if (archive.section_version() >= 2) {
        memory_.slot().sync_state(archive);
        if (memory_card_) {
          memory_card_->slot().sync_state(archive);
        }
      }
      batteries_.sync_state(archive);
      cpu_.sync_state(archive);
      interrupts_.sync_state(archive);
      timer_.sync_state(archive);
      for (std::size_t port = 0; port < pads_.size(); ++port) {
        archive.section(port == 0 ? "port1" : "port2", 1, [&] { pads_[port].sync_state(archive); });
      }
      drive_.sync_state(archive);
      king_.sync_state(archive);
      rainbow_.sync_state(archive);
      encoder_.sync_state(archive);
      first_.sync_state(archive, "tiles1");
      second_.sync_state(archive, "tiles2");
      sound_.sync_state(archive);
      archive.sync_array("ram", std::span(ram_));
      archive.sync_array("backup", std::span(backup_));
      if (!card_.empty()) {
        archive.sync_array("card", std::span(card_));
      }
      archive.sync("backup_control", backup_control_);
      archive.sync("page", page_);
      archive.sync("line", line_);
      archive.sync("line_start", line_start_);
      archive.sync("part", part_);
      archive.sync("synced", synced_);
      archive.sync("due", due_);
      archive.sync("next_sample", next_sample_);
      archive.sync("sample_rest", sample_rest_);
      archive.sync("entered", entered_);
      archive.sync_array("switches", std::span(switches_));
      archive.sync_array("switches_held", std::span(switches_held_));
      archive.sync_array("motion", std::span(motion_));
      archive.sync_array("king_line", std::span(king_line_));
      archive.sync_array("rainbow_line", std::span(rainbow_line_));
      archive.sync("shown_fast", shown_fast_);
      archive.sync("shown_interlaced", shown_interlaced_);
      if (shown_interlaced_ || encoder_.interlaced()) { // half of the next picture is the field before
        archive.sync_array("pixels", std::span(pixels_));
      }
      line_ = std::clamp(line_, 0, HuC6261::kMostLines - 1);
    });
  }

  // ---- the processor's side (devices::V810) ----
  std::uint32_t v810_read(std::uint32_t address, int bytes) {
    switch (address >> 28) {
    case 0:
      if (address < kRamSize) {
        debug_.ram_access(address, false);
        return load(ram_, address, bytes);
      }
      return kOpen;
    case 0x8:
      return address < 0x80800000 ? v810_read_port(address & 0x7FFFFF, bytes) : kOpen;
    case 0xA:
      return v810_read_port(string_port(address), bytes);
    case 0xB:
      return 0;
    case 0xE: {
      std::uint32_t value = kOpen;
      for (unsigned index = address & 1; index < static_cast<unsigned>(bytes); index += 2) { // the even bytes
        const unsigned shift = index * 8;
        value = (value & ~(0xFFU << shift)) | std::uint32_t{read_backup(address + index)} << shift;
      }
      return value;
    }
    case 0xF:
      return load(rom_, address & rom_mask_, bytes);
    default:
      return kOpen;
    }
  }
  void v810_write(std::uint32_t address, std::uint32_t value, int bytes) {
    switch (address >> 28) {
    case 0:
      if (address < kRamSize) {
        debug_.ram_access(address, true);
        for (int index = 0; index < bytes; ++index) {
          ram_[address + static_cast<unsigned>(index)] = static_cast<std::uint8_t>(value >> (index * 8));
        }
      }
      break;
    case 0x8:
      if (address < 0x80800000) {
        v810_write_port(address & 0x7FFFFF, value, bytes);
      }
      break;
    case 0xB:
      v810_write_port(string_port(address), value, bytes);
      break;
    case 0xE:
      for (unsigned index = address & 1; index < static_cast<unsigned>(bytes); index += 2) {
        if (std::uint8_t* const place = backup_at(address + index)) {
          *place = static_cast<std::uint8_t>(value >> (index * 8));
        }
      }
      break;
    default:
      break;
    }
  }
  std::uint32_t v810_fetch(std::uint32_t address) {
    if (address < kRamSize) {
      return load(ram_, address, 2);
    }
    return address >> 28 == 0xF ? load(rom_, address & rom_mask_, 2) : v810_read(address, 2) & 0xFFFF;
  }

  // The chips are on 16 bits: a word comes in two halves, the low one first.
  std::uint32_t v810_read_port(std::uint32_t address, int bytes) {
    catch_up(now());
    std::uint32_t value = 0;
    if (bytes == 4) {
      value = read_half(address);
      value |= std::uint32_t{read_half(address + 2)} << 16;
    } else {
      value = std::uint32_t{read_half(address & ~1U)} >> ((address & 1) * 8);
      value &= bytes == 1 ? 0xFFU : 0xFFFFU;
    }
    plan();
    return value;
  }
  void v810_write_port(std::uint32_t address, std::uint32_t value, int bytes) {
    catch_up(now());
    if (bytes == 4) {
      write_half(address, value & 0xFFFF, 0xFFFF);
      write_half(address + 2, value >> 16, 0xFFFF);
    } else if (bytes == 2) {
      write_half(address, value & 0xFFFF, 0xFFFF);
    } else {
      const unsigned shift = (address & 1) * 8;
      write_half(address & ~1U, (value & 0xFF) << shift, 0xFFU << shift);
    }
    plan();
  }

  // What the bus adds, in clocks. All but the RAM has 16 bits; the RAM is slower where it changes its page.
  int v810_wait(std::uint32_t address, int bytes, V810Access access) {
    constexpr std::uint32_t kPage = ~0x7FFU;
    constexpr int kNewPage = 3, kRom = 2, kChipRead = 4, kChipWrite = 2, kOwnWrite = 4;
    const bool port = access == V810Access::ReadPort || access == V810Access::WritePort;
    const bool write = access == V810Access::Write || access == V810Access::WritePort;
    if (!port && address < 0x01000000) {
      return std::exchange(page_, address & kPage) != (address & kPage) ? kNewPage : 0;
    }
    int wait = 0;
    if (port || (address >= 0x80000000 && address < 0x80800000)) {
      const std::uint32_t place = address & 0x7FFFFF;
      if (place >= 0x100 && place < 0x700) {
        wait = write ? kChipWrite : kChipRead;
      } else {
        wait = write ? kOwnWrite : 0;
      }
    } else if (address >> 28 == 0xF) {
      wait = write ? 0 : kRom;
    } else if (address >> 28 == 0xA) {
      wait = write ? 0 : kChipRead;
    } else if (address >> 28 == 0xB) {
      wait = write ? kChipWrite : 0;
    }
    return bytes == 4 ? wait * 2 + (access == V810Access::Fetch ? 1 : 2) : wait;
  }

private:
  static constexpr std::uint32_t kOpen = 0xFFFFFFFF;

  // ---- power and reset ----
  static std::vector<std::uint8_t> load_bios(const CoreCreateParams& params) {
    auto rom = params.firmware ? params.firmware(kBios) : std::nullopt;
    if (!rom || rom->size() < kSmallestRom || rom->size() > kLargestRom || !std::has_single_bit(rom->size())) {
      throw std::runtime_error("The PC-FX needs its BIOS, pcfxbios.bin of 1M: see the firmware manager.");
    }
    return std::move(*rom);
  }
  void power_on() override {
    std::ranges::fill(ram_, std::uint8_t{0});
    std::ranges::fill(king_.memory(), std::uint16_t{0});
    first_.power_on();
    second_.power_on();
    first_.chip.vram_.fill(0);
    second_.chip.vram_.fill(0);
    drive_.power_on();
    cpu_.power_on();
    switches_.fill(0);
    motion_.fill(0);
    std::ranges::fill(pixels_, kBlack);
    shown_fast_ = shown_interlaced_ = false;
    reset_line();
  }
  void reset_line() override {
    first_.reset();
    second_.reset();
    drive_.reset();
    king_.reset();
    rainbow_.reset();
    encoder_.reset();
    sound_.reset(sound_at(clock_), synth_);
    interrupts_.reset();
    timer_.reset();
    for (pcfx::PadPort& pad : pads_) {
      pad.reset();
    }
    cpu_.reset();
    backup_control_ = 0;
    page_ = 0;
    entered_ = false;
    synced_ = next_sample_ = clock_;
    sample_rest_ = 0;
    line_ = 0;
    line_start_ = clock_ - frame_cycle_; // the picture begins with the frame
    begin_line();
    plan();
  }

  // ---- time: the chips are brought up to the processor when it looks at them, or when they have news ----
  enum Part : std::uint8_t { kFirstHalf, kSecondHalf, kSync }; // of a line
  [[nodiscard]] std::int64_t now() const { return clock_ + cpu_.elapsed(); }
  // A moment as the synthesiser counts it.
  [[nodiscard]] int sound_at(std::int64_t time) const {
    if (complete_ != 0) {
      return complete_;
    }
    return static_cast<int>(
        std::clamp<std::int64_t>(frame_cycle_ + (time - clock_), 0, std::int64_t{frame_cycles_} - 1));
  }
  [[nodiscard]] std::int64_t next_part() const {
    constexpr int kHalf = kLine / HuC6230::kStepsALine;
    return line_start_ + (part_ == kFirstHalf ? kHalf : part_ == kSecondHalf ? HuC6261::kSyncStart : kLine);
  }
  [[nodiscard]] std::int64_t next_event() const {
    return least(next_part(), next_sample_, timer_.next_event(), pads_[0].next_event(), pads_[1].next_event(),
                 drive_.next_event());
  }
  void catch_up(std::int64_t time) {
    while (synced_ < time) {
      const std::int64_t next = next_event(); // the tiles' own news isn't among them
      synced_ = std::max(synced_, std::min(time, next));
      run_tiles();
      if (synced_ < next) {
        continue;
      }
      timer_.run_to(synced_);
      for (std::size_t port = 0; port < pads_.size(); ++port) {
        if (synced_ >= pads_[port].next_event()) {
          pads_[port].finish(read_pad(port));
        }
      }
      if (synced_ >= drive_.next_event()) {
        drive_.run_to(synced_);
        king_.serve_bus(synced_);
      }
      if (synced_ >= next_sample_) {
        play_disc();
      }
      if (synced_ >= next_part()) {
        change_part();
      }
    }
  }
  void run_tiles() {
    const int dot = static_cast<int>(synced_ - line_start_) / encoder_.dot_clocks();
    for (HuC6270* const chip : {&first_.chip, &second_.chip}) {
      if (dot > chip->dot_) {
        chip->advance(dot - chip->dot_);
      }
    }
  }
  // Who asks now, and when that may change next.
  void plan() {
    due_ = next_event();
    for (const HuC6270* const chip : {&first_.chip, &second_.chip}) {
      const int dot = chip->dot_ + chip->dots_to_event();
      due_ = std::min(due_, line_start_ + std::int64_t{dot} * encoder_.dot_clocks());
    }
    cpu_.set_interrupt(interrupts_.level(asking()));
  }
  [[nodiscard]] unsigned asking() const {
    return (timer_.interrupt() ? InterruptControl::kTimer : 0U) |
           (pads_[0].interrupt() || pads_[1].interrupt() ? InterruptControl::kPads : 0U) |
           (first_.chip.irq() ? InterruptControl::kFirstTiles : 0U) |
           (king_.interrupt() ? InterruptControl::kKing : 0U) |
           (second_.chip.irq() ? InterruptControl::kSecondTiles : 0U);
  }

  void change_part() {
    if (part_ == kFirstHalf) {
      play_samples();
      part_ = kSecondHalf;
    } else if (part_ == kSecondHalf) {
      rainbow_.hsync();
      part_ = kSync;
    } else {
      draw(kLine);
      line_start_ += kLine;
      if (++line_ >= encoder_.lines()) {
        line_ = 0;
        complete_ = sound_at(line_start_);
        shown_fast_ = encoder_.fast();
        shown_interlaced_ = encoder_.interlaced();
      }
      begin_line();
    }
  }
  void begin_line() {
    part_ = kFirstHalf;
    encoder_.begin_line(line_);
    first_.chip.begin_line(line_);
    second_.chip.begin_line(line_);
    const auto format = king_.begin_line(line_, rainbow_, rainbow_line_);
    if (visible()) {
      king_.draw(line_ - HuC6261::kFirstLine, king_line_);
      if (format == HuC6271::Format::Yuv) {
        encoder_.key(rainbow_line_);
      }
    }
    play_samples();
  }

  // ---- the picture ----
  [[nodiscard]] bool visible() const {
    return line_ >= HuC6261::kFirstLine && line_ < HuC6261::kFirstLine + HuC6261::kLines;
  }
  void draw(int to) {
    if (!visible()) {
      return;
    }
    const int row = line_ - HuC6261::kFirstLine;
    const int place = encoder_.interlaced() ? row * 2 + (encoder_.odd_field() ? 1 : 0) : row;
    const auto out = std::span(pixels_).subspan(static_cast<std::size_t>(place) * HuC6261::kClocks, HuC6261::kClocks);
    encoder_.draw(to, {first_.chip.dots_, second_.chip.dots_, king_line_, rainbow_line_}, out);
  }

  // ---- sound ----
  void play_samples() {
    const auto codes = king_.sample();
    sound_.step(codes, king_.sample_rate(), sound_at(synced_), synth_);
  }
  void play_disc() {
    constexpr int kWhole = kClockHz / NecCdFx::kSampleRate, kRest = kClockHz % NecCdFx::kSampleRate;
    int clocks = kWhole;
    sample_rest_ += kRest;
    if (sample_rest_ >= NecCdFx::kSampleRate) {
      sample_rest_ -= NecCdFx::kSampleRate;
      ++clocks;
    }
    next_sample_ += clocks;
    const NecCdFx::Sound sample = drive_.sample();
    if (sample.symbol) {
      king_.take_subcode(sample.subcode);
    }
    sound_.line_in(sample.left, sample.right, clocks, sound_at(synced_), synth_);
  }

  // ---- the ports ----
  [[nodiscard]] static std::uint32_t string_port(std::uint32_t address) {
    return 0x304 + (address >> 26 & 3) * 0x100 + (address & 3);
  }
  [[nodiscard]] std::uint16_t read_half(std::uint32_t address) {
    switch (address >> 8) {
    case 0x0: {
      pcfx::PadPort& pad = pads_[address >> 7 & 1];
      if ((address & 0x40) == 0) {
        return pad.status();
      }
      const bool upper = (address & 2) != 0;
      const std::uint16_t value = pad.data(upper);
      if (!upper) {
        pad.taken();
      }
      return value;
    }
    case 0x3:
      encoder_.set_clock(static_cast<int>(synced_ - line_start_));
      return encoder_.read(static_cast<int>(address >> 2 & 1));
    case 0x4:
    case 0x5: {
      HuC6270& chip = (address & 0x100) == 0 ? first_.chip : second_.chip;
      const int port = (address & 4) != 0 ? 2 : 0;
      const std::uint8_t low = chip.read(port);
      return static_cast<std::uint16_t>(low | chip.read(port + 1) << 8);
    }
    case 0x6:
      return king_.read(static_cast<int>(address & 7), synced_);
    case 0xC: // which register each HuC6270 is at, and the backup RAM's switches
      switch (address & 0xFE) {
      case 0x00:
        return register_of(first_.chip);
      case 0x40:
        return register_of(second_.chip);
      case 0x80:
        return backup_control_;
      default:
        return 0;
      }
    case 0xE:
      return (address & 2) != 0 ? std::uint16_t{0} : interrupts_.read(address >> 6 & 3, asking());
    case 0xF:
      if ((address & 2) != 0) {
        return 0;
      }
      switch (address >> 6 & 3) {
      case 0:
        return timer_.control();
      case 2:
        return timer_.period();
      case 3:
        return timer_.counter(synced_);
      default:
        return 0;
      }
    default:
      return 0;
    }
  }
  [[nodiscard]] static std::uint16_t register_of(const HuC6270& chip) {
    return chip.selected_ == HuC6270::Dvssr ? std::uint16_t{3} : std::uint16_t{chip.selected_};
  }
  void write_half(std::uint32_t address, std::uint32_t data, std::uint32_t bits) {
    const auto value = static_cast<std::uint16_t>(data);
    const auto mask = static_cast<std::uint16_t>(bits);
    debug_.port_write(address, static_cast<std::uint8_t>(value));
    switch (address >> 8) {
    case 0x0:
      if ((address & 0x40) == 0 && pads_[address >> 7 & 1].write_control(value, synced_)) {
        polled_ = true;
      }
      break;
    case 0x1:
      if ((mask & 0xFF) != 0) {
        sound_.write(static_cast<int>(address >> 1 & 0x7F), static_cast<std::uint8_t>(value), sound_at(synced_),
                     synth_);
      }
      break;
    case 0x2:
      rainbow_.write(static_cast<int>(address & 0xFF), value, mask);
      break;
    case 0x3:
      draw(static_cast<int>(synced_ - line_start_)); // what is behind the beam has the colours as they were
      encoder_.write(static_cast<int>(address >> 2 & 1), value);
      break;
    case 0x4:
    case 0x5: {
      HuC6270& chip = (address & 0x100) == 0 ? first_.chip : second_.chip;
      const int port = (address & 4) != 0 ? 2 : 0;
      chip.write(port, static_cast<std::uint8_t>(value));
      chip.write(port + 1, static_cast<std::uint8_t>(value >> 8));
      break;
    }
    case 0x6:
      king_.write(static_cast<int>(address & 7), value, mask, synced_);
      break;
    case 0xC:
      if ((address & 0xFE) == 0x80 && (mask & 0xFF) != 0) {
        backup_control_ = value & 3;
      }
      break;
    case 0xE:
      if ((address & 2) == 0) {
        interrupts_.write(address >> 6 & 3, value);
      }
      break;
    case 0xF:
      if ((address & 2) != 0) {
        break;
      }
      if ((address & 0xC0) == 0) {
        timer_.write_control(value, synced_);
      } else if ((address & 0xC0) == 0x80) {
        timer_.write_period(value);
      }
      break;
    default:
      break;
    }
  }

  // ---- memory ----
  [[nodiscard]] static std::uint32_t load(std::span<const std::uint8_t> memory, std::uint32_t address, int bytes) {
    std::uint32_t value = memory[address];
    if (bytes >= 2) {
      value |= std::uint32_t{memory[address + 1]} << 8;
    }
    if (bytes == 4) {
      value |= std::uint32_t{memory[address + 2]} << 16 | std::uint32_t{memory[address + 3]} << 24;
    }
    return value;
  }
  // The backup RAM and the card's, each behind a switch of its own.
  [[nodiscard]] std::uint8_t* backup_at(std::uint32_t address) {
    const std::uint32_t place = address >> 1;
    if (address < 0xE8000000) {
      return (backup_control_ & 1) != 0 ? &backup_[place & (kBackupSize - 1)] : nullptr;
    }
    return address < 0xEA000000 && !card_.empty() && (backup_control_ & 2) != 0 ? &card_[place & (kCardSize - 1)]
                                                                                : nullptr;
  }
  [[nodiscard]] std::uint8_t read_backup(std::uint32_t address) { // the card's battery is always good
    const std::uint8_t* const place = backup_at(address);
    return place != nullptr ? *place : std::uint8_t{0xFF};
  }

  // ---- the host's look at it, which changes nothing ----
  [[nodiscard]] std::uint8_t peek(std::uint32_t address) const {
    if (address < kRamSize) {
      return ram_[address];
    }
    if (address >> 28 == 0xF) {
      return rom_[address & rom_mask_];
    }
    if (address >> 27 == 0xE0000000 >> 27 && (address & 1) == 0) {
      return backup_[address >> 1 & (kBackupSize - 1)];
    }
    return 0xFF;
  }
  [[nodiscard]] std::uint32_t peek_half(std::uint32_t address) const {
    return peek(address & ~1U) | std::uint32_t{peek(address | 1)} << 8;
  }
  void poke(std::uint32_t address, std::uint8_t value) {
    if (address < kRamSize) {
      ram_[address] = value;
    } else if (address >> 27 == 0xE0000000 >> 27 && (address & 1) == 0) {
      backup_[address >> 1 & (kBackupSize - 1)] = value;
    }
  }

  // ---- pads and mouse ----
  void read_input(const InputFrame& input) {
    for (std::size_t player = 0; player < pads_.size(); ++player) {
      std::uint32_t held = 0;
      for (std::size_t index = 0; index < kContacts.size(); ++index) {
        if (input.pressed(contacts_[player][index])) {
          held |= kContacts[index].bit;
        }
      }
      switches_[player] ^= held & ~switches_held_[player] & kSwitches; // a press moves one to its other side
      switches_held_[player] = held & kSwitches;
      held_[player] = held & ~kSwitches;
    }
    constexpr int kEnough = 4096;
    for (std::size_t axis = 0; axis < motion_.size(); ++axis) {
      motion_[axis] = std::clamp(motion_[axis] + input.axis(mouse_axes_[axis]), -kEnough, kEnough);
    }
    mouse_held_ = (input.pressed(mouse_buttons_[0]) ? 1U : 0U) | (input.pressed(mouse_buttons_[1]) ? 2U : 0U);
  }
  [[nodiscard]] std::uint32_t read_pad(std::size_t port) {
    constexpr std::uint32_t kPad = 0xF0000000, kMouse = 0xD0000000;
    if (plugged_[port] == Plugged::Nothing) {
      return 0;
    }
    if (plugged_[port] == Plugged::Pad) {
      return kPad | held_[port] | switches_[port];
    }
    std::uint32_t data = kMouse | mouse_held_ << 16;
    for (std::size_t axis = 0; axis < motion_.size(); ++axis) {
      constexpr int kMost = 127;
      const int moved = std::clamp(motion_[axis], -kMost, kMost);
      motion_[axis] -= moved;
      data |= (static_cast<std::uint32_t>(moved) & 0xFF) << (axis == 0 ? 8 : 0);
    }
    return data;
  }

  static constexpr std::uint32_t kBlack = 0xFF000000;

  Cpu cpu_;
  NecCdFx drive_;
  HuC6272 king_;
  HuC6271 rainbow_;
  HuC6261 encoder_;
  Tiles first_, second_;
  HuC6230 sound_;
  InterruptControl interrupts_;
  pcfx::Timer timer_;
  std::array<pcfx::PadPort, 2> pads_{};

  std::vector<std::uint8_t> ram_ = std::vector<std::uint8_t>(kRamSize);
  std::vector<std::uint8_t> backup_ = std::vector<std::uint8_t>(kBackupSize);
  std::vector<std::uint8_t> card_;
  std::uint16_t backup_control_ = 0;
  std::uint32_t page_ = 0; // of the RAM, that was used last

  int line_ = 0;
  std::int64_t line_start_ = 0;
  Part part_ = kFirstHalf;
  std::int64_t synced_ = 0; // what the chips have been brought up to
  std::int64_t due_ = 0;    // when the next of them has news
  std::int64_t next_sample_ = 0;
  int sample_rest_ = 0;
  int complete_ = 0;     // the frame is, after so many clocks
  bool entered_ = false; // an interrupt, for the debugger

  HuC6272::Line king_line_{};
  HuC6271::Line rainbow_line_{};
  bool shown_fast_ = false, shown_interlaced_ = false;
  std::vector<std::uint32_t> pixels_ =
      std::vector<std::uint32_t>(std::size_t{HuC6261::kClocks} * HuC6261::kLines * 2, kBlack);

  std::array<Plugged, 2> plugged_{};
  std::array<std::array<std::size_t, kContacts.size()>, 2> contacts_{};
  std::array<std::size_t, 2> mouse_buttons_{}, mouse_axes_{};
  std::array<std::uint32_t, 2> held_{}, switches_{}, switches_held_{};
  std::array<int, 2> motion_{};
  std::uint32_t mouse_held_ = 0;

  CartridgeBatteries batteries_{"PC-FX-backup"};
  DiscSlot disc_slot_;
  KeptMemory memory_{{"memory", "The console's memory", {"sav", "srm", "bin"}, false},
                     batteries_,
                     "internal",
                     std::span(backup_),
                     formatted(kBackupSize, "PCFXSram", 0x40, 0x01, 0x03),
                     plain_memory(kBackupSize, "sav")};
  std::optional<KeptMemory> memory_card_;
  SlotBay bay_;
  V810Debug<Cpu> debug_;
  AddressSpace bus_;
  std::vector<std::uint8_t> rom_;
  std::uint32_t rom_mask_ = static_cast<std::uint32_t>(rom_.size() - 1);
  ByteSpanDomain ram_domain_{"RAM", std::span(ram_)};
  WordDomain king_domain_{"KRAM", king_.memory()};
  WordDomain first_domain_{"VRAM A", std::span(first_.chip.vram_)};
  WordDomain second_domain_{"VRAM B", std::span(second_.chip.vram_)};
  WordDomain palette_domain_{"Palette", encoder_.palette()};
  ByteSpanDomain backup_domain_{"Backup RAM", std::span(backup_)};
  ByteSpanDomain card_domain_{"FX-BMP", std::span<std::uint8_t>{}};
  ByteSpanDomain rom_domain_{"BIOS", std::span(rom_), false};
};

class PcFxFactory final : public CoreFactory {
public:
  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"pcfx",
                                "",
                                "PC-FX",
                                "NEC PC-FX",
                                "Vitrine contributors",
                                "NEC's console of 1994 in a tower's shape, after the PC Engine: CDs, most of them with "
                                "animated films.",
                                "NEC",
                                1994};
    return kInfo;
  }
  [[nodiscard]] std::span<const FirmwareRequirement> firmware() const override { return kFirmware; }
  [[nodiscard]] std::span<const ModelParts> parts() const override {
    static constexpr ModelParts kParts[] = {{"", "NEC V810, 21.5 MHz",
                                             "HuC6261, two HuC6270, HuC6272 and HuC6271, up to 7 layers",
                                             "HuC6230, 6 wave voices, 2 ADPCM voices, CD audio",
                                             "2M, 256K and 1M for the picture, 32K backup RAM", "CD-ROM"}};
    return kParts;
  }
  [[nodiscard]] const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      const std::vector<SettingOption> kinds{{"pad", "Pad"}, {"mouse", "Mouse"}, {"none", "Nothing"}};
      schema.add_enum("port1", "Port 1", "What is plugged in on the left.", "pad", kinds);
      schema.add_enum("port2", "Port 2", "What is plugged in on the right.", "pad", kinds);
      schema.add_bool("card", "FX-BMP card", "128K more for saved games, in the slot at the front.", false);
      return schema;
    }();
    return kSync;
  }
  [[nodiscard]] const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings;
    return kSettings;
  }
  [[nodiscard]] std::map<std::string, std::string> default_bindings() const override {
    std::map<std::string, std::string> keys{{"Mouse Left", "Mouse Left"}, {"Mouse Right", "Mouse Right"}};
    for (const Contact& contact : kContacts) {
      const std::string name = contact.name;
      keys["P1 " + name] = std::string(contact.key) + ", Pad1 " + contact.pad;
      keys["P2 " + name] = std::string("Pad2 ") + contact.pad;
    }
    return keys;
  }
  [[nodiscard]] std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Console>(params);
  }
};

} // namespace

const emu::CoreFactory& pcfx_factory() {
  static const PcFxFactory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
