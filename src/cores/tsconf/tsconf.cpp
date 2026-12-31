// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders: Andrei I. Holub
// Derived from: MAME @ db241df3f0
//               src/mame/sinclair/evo/tsconf.cpp, tsconf_m.cpp and tsconf_beta.cpp (the ports, the registers, the
//               resets, the interrupts and the drives that a program plays the part of)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

// The ZX Evolution, NedoPC's Pentagon in an FPGA, with TS-Labs' TS-Configuration in it: a Z80 at 3.5 to 14 MHz with
// 4 MB, 256 colours of 32768, two planes of tiles, 85 sprites and a DMA. Everything of it is behind registers of its
// own: port &nnAF is register nn.
//
// Its ROM starts from an SD card or TR-DOS disks, or as a Spectrum 48K or 128K. A .spg program goes straight into the
// memory. See docs/tsconf.md.
//
// The clock counts 28 MHz, which everything divides.

#include "cores/tsconf/tsconf.h"

#include "common/least.h"
#include "cores/ibmpc/at_keys.h"
#include "cores/ibmpc/keyboard.h"
#include "cores/shared/bus_domain.h"
#include "cores/shared/cassette.h"
#include "cores/shared/flux_station.h"
#include "cores/shared/image_file_slot.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/slot_bay.h"
#include "cores/shared/z80_debug.h"
#include "cores/sprinter/input.h"
#include "cores/tsconf/dma.h"
#include "cores/tsconf/gluk_clock.h"
#include "cores/tsconf/key_map.h"
#include "cores/tsconf/video.h"
#include "devices/cpu/z80/z80.h"
#include "devices/io/i8042/at_keyboard.h"
#include "devices/sound/ay3891x/ay3891x.h"
#include "devices/sound/beeper/one_bit_beeper.h"
#include "devices/sound/dac/dac8.h"
#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/hard_disk/disk_image.h"
#include "devices/storage/sd_card/sd_card.h"
#include "devices/storage/snapshot/spg/spg.h"
#include "devices/storage/tape/formats/tape_formats.h"

#include <algorithm>
#include <array>
#include <bitset>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace vitrine::cores {
namespace {

using namespace vitrine::emu;
using devices::SpgProgram;
using tsconf::Dma;
using tsconf::GlukClock;
using tsconf::Registers;
using tsconf::Video;

constexpr int kClockHz = 28'000'000;
constexpr int kSlowState = 8; // clocks in a cycle of the CPU's at 3.5 MHz
constexpr int kFastest = 2;   // 14 MHz, where memory needs two cycles more
constexpr int kMemoryWait = 2;
constexpr int kAyHz = 1'750'000;
constexpr int kLineMicroseconds = 64;
constexpr int kMotorSeconds = 3; // the controller lets the head go after 15 turns
constexpr int kFrameInterrupt = 32 * kSlowState;
constexpr std::int64_t kNever = std::numeric_limits<std::int64_t>::max();
constexpr std::uint8_t kFloating = 0xFF;

constexpr std::size_t kPage = 0x4000;
constexpr std::size_t kRomSize = 0x10000;
constexpr std::size_t kRamSize = 256 * kPage;

// A program starts when BASIC has set up its variables, at 14 MHz.
constexpr int kStartFrames = 45;

// The registers that aren't the picture's.
enum Reg : std::uint8_t {
  kPage0 = 0x10,
  kPage2 = 0x12,
  kPage3 = 0x13,
  kMemoryMaps = 0x15,
  kDmaFirst = 0x1A, // to &1F
  kDmaLast = 0x1F,
  kSysConfig = 0x20,
  kMemConfig = 0x21,
  kInterruptColumn = 0x22,
  kInterruptLine = 0x23,
  kInterruptLineHigh = 0x24,
  kDmaLength = 0x26,
  kDmaControl = 0x27,
  kDmaCountLow = 0x28,
  kVirtualDrives = 0x29,
  kInterruptMask = 0x2A,
  kCacheConfig = 0x2B,
  kDmaCountHigh = 0x2C,
};

// MemConfig
constexpr int kLowIsRam = 0x08;
constexpr int kPlainPage0 = 0x04; // the page as it is, not one of the four ROMs from it
constexpr int kLowWritable = 0x02;
constexpr int kBasic48 = 0x01;

// The interrupts, in the order they go in. Each has a vector.
constexpr int kFromFrame = 0x01;
constexpr int kFromLine = 0x02;
constexpr int kFromDma = 0x04;

struct RomVersion {
  const char* value;
  const char* name;
  const char* firmware;
  const char* sha1;
};
constexpr RomVersion kVersions[] = {
    {"2024", "28 July 2024", "tsconf.bios2024", "9cee82d4a6212686358a50b0fd5a2981b3323ab6"},
    {"2021", "December 2021", "tsconf.bios", "820d3539de115141daff220a3cb733fc880d1bab"},
};

FluxStationSetup floppy_setup() {
  FluxStationSetup setup;
  setup.clock_hz = kClockHz;
  setup.extensions = {"trd", "scl", "udi", "fdi", "td0", "hfe", "scp", "mfi"};
  setup.load = [](std::span<const std::uint8_t> image, std::string_view /*name*/) {
    return devices::load_disk_image(image);
  };
  setup.written_as = "trd";
  setup.profile = [](const devices::FluxDisk* /*disk*/) { return devices::FloppyDriveProfile::kFloppy35; };
  return setup;
}

class TsConf;

struct Link {
  TsConf* machine_;
  std::uint8_t FetchMemory(std::uint16_t address);
  std::uint8_t ReadMemory(std::uint16_t address);
  void WriteMemory(std::uint16_t address, std::uint8_t value);
  std::uint8_t ReadHardware(std::uint16_t port);
  void WriteHardware(std::uint16_t port, std::uint8_t value);
  std::uint8_t FetchDB();
  void OnExecFetch(std::uint16_t /*address*/) {}
  void IRQCallback() {}
  void NMICallback() {}
  void IRQACKCallback();
};
using Cpu = devices::Z80<Link>;

class TsConf final : public MachineBase, private DriveLight {
  friend struct Link;
  friend class tsconf::Dma;

public:
  explicit TsConf(const CoreCreateParams& params)
      : MachineBase("ZX Evolution", kClockHz, Video::kFrameClocks), rom_(kRomSize), ram_(kRamSize), cpu_(Link{this}),
        video_(registers_, ram_), keys_(controller_, ibmpc::KeyboardKind::kEnhanced101),
        spectrum_keys_(controller_, tsconf::kKeyMap),
        cassette_(
            {"tap", "tzx", "pzx"},
            [](std::span<const std::uint8_t> image, std::string_view /*name*/) { return devices::read_tape(image); },
            clock_, kClockHz),
        floppies_(floppy_setup()),
        card_slot_({"sd", "SD card", {"img"}, false}, [this](std::shared_ptr<devices::DiskImage> image,
                                                             bool /*restored*/) { card_.insert(std::move(image)); }),
        program_slot_(
            {"program", "Program", {"spg"}, false},
            [](std::span<const std::uint8_t> image, const std::string&) {
              static_cast<void>(devices::read_spg(image));
            },
            [this](std::span<const std::uint8_t> image, const std::string&, bool restored) {
              change_program(image, restored);
            }),
        debug_(cpu_, [this](std::uint16_t address) { return peek(address); }),
        bus_([this](std::uint16_t address) { return peek(address); },
             [this](std::uint16_t address, std::uint8_t value) { poke(address, value); }) {
    load_rom(params);
    add_controls();
    ay_.set_variant(devices::Ay3891x::Variant::YM2149);
    ay_.init_variable(kAyHz, kClockHz);
    floppies_.controller().set_1793(true);

    bay_.attach(program_slot_);
    bay_.attach(card_slot_);
    floppies_.attach(bay_);
    cassette_.set_slot_number(bay_.attach(cassette_));

    add_domain(ram_domain_);
    add_domain(rom_domain_);
    add_domain(bus_);
    offer<MediaBay>(bay_);
    offer<OnScreenKeyboard>(keys_);
    offer<TapeDeckStatus>(cassette_);
    offer<DriveLight>(*this);
    offer<DriveActivity>(floppies_);
    offer<DiskInfo>(floppies_);
    offer<SaveRam>(gluk_);
    offer_debugger(debug_);
    put_settings(params.settings);
    power_on();
  }

  // ---- emu::Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_frame(input);
    sample(input);
    card_used_ = false;
    video_.begin_frame(flags.render_video);
    line_ = 0;
    if (start_in_ > 0 && --start_in_ == 0) {
      start_program();
    }
    plan_frame_interrupt();
    while (frame_cycle_ < Video::kFrameClocks) {
      if (clock_ >= next_event_) {
        run_events();
      }
      if (stall_ > 0) {
        --stall_;
      } else {
        cpu_.FlagI = pending_ != 0;
        cpu_.ExecuteOne();
      }
      advance_clock(step_);
    }
    video_.end_frame();
    ay_.end_frame(synth_, Video::kFrameClocks);
    run_floppies();
    return end_frame(flags);
  }

  [[nodiscard]] VideoView video() const override { return video_.view(); }

  void put_settings(const SettingsValues& settings) override {
    using Pan = devices::Ay3891x::Pan;
    beeper_.set_volume(static_cast<int>(settings.get_int("beeper_volume")));
    ay_.set_volume(static_cast<int>(settings.get_int("ay_volume")));
    dac_.set_volume(static_cast<int>(settings.get_int("dac_volume")));
    const std::string pan = settings.get_string("ay_pan");
    ay_.set_pan(pan == "abc" ? Pan::ABC : pan == "acb" ? Pan::ACB : Pan::Mono);
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    program_slot_.sync_state(archive);
    card_slot_.sync_state(archive);
    archive.section("tsconf", 1, [&] {
      archive.sync_array("ram", std::span(ram_));
      archive.sync_array("registers", std::span(registers_));
      archive.sync_array("waiting", std::span(waiting_));
      for (std::size_t reg = 0; reg < is_waiting_.size(); ++reg) {
        bool waits = is_waiting_[reg];
        archive.sync("is_waiting", waits);
        is_waiting_[reg] = waits;
      }
      archive.sync_array("cache", std::span(cache_));
      archive.sync("dos", dos_);
      archive.sync("virtual_dos", virtual_dos_);
      archive.sync("virtual_dos_next", virtual_dos_next_);
      archive.sync("paging_locked", paging_locked_);
      archive.sync("beta_control", beta_control_);
      archive.sync("motor_until", motor_until_);
      archive.sync("card_selected", card_selected_);
      archive.sync("card_byte", card_byte_);
      archive.sync("card_used", card_used_);
      archive.sync("pending", pending_);
      archive.sync("vector", vector_);
      archive.sync("interrupt_until", interrupt_until_);
      archive.sync("stall", stall_);
      archive.sync("start_in", start_in_);
      archive.sync("mouse_x", mouse_x_);
      archive.sync("mouse_y", mouse_y_);
      archive.sync("wheel", wheel_);
      cpu_.sync_state(archive);
      dma_.sync_state(archive);
      video_.sync_state(archive);
      ay_.sync_state(archive);
      beeper_.sync_state(archive);
      dac_.sync_state(archive);
      gluk_.sync_state(archive);
      keyboard_.sync_state(archive);
      keys_.sync_state(archive);
      card_.sync_state(archive);
      floppies_.sync_state(archive);
      cassette_.sync_state(archive);
    });
    step_ = kSlowState >> speed();
    map_memory();
  }

private:
  static bool bit(int value, int number) { return ((value >> number) & 1) != 0; }

  // ---- power and reset ----
  void load_rom(const CoreCreateParams& params) {
    const std::string version = params.sync_settings.get_string("bios");
    for (const RomVersion& candidate : kVersions) {
      if (version == candidate.value) {
        const auto image = params.firmware ? params.firmware(candidate.firmware) : std::nullopt;
        if (!image || image->size() != kRomSize) {
          throw std::runtime_error("The TS-Configuration needs its ROM of " + std::string(candidate.name) +
                                   ": see the firmware manager.");
        }
        std::ranges::copy(*image, rom_.begin());
      }
    }
  }

  void power_on() override {
    std::ranges::fill(ram_, std::uint8_t{0});
    registers_.fill(0);
    gluk_.set_start();
    keyboard_.power_on();
    cpu_.Reset();
    reset_line();
  }

  void reset_line() override {
    is_waiting_.reset();
    registers_[tsconf::kVConfig] = 0;
    registers_[tsconf::kVPage] = 5;
    registers_[tsconf::kGxLow] = 0;
    registers_[tsconf::kGxLow + 1] = 0;
    registers_[tsconf::kGyLow] = 0;
    registers_[tsconf::kGyHigh] = 0;
    registers_[tsconf::kTsConfig] &= 0x03;
    registers_[tsconf::kPalSel] = 0x0F;
    registers_[kPage0] = 0;
    registers_[kPage0 + 1] = 5;
    registers_[kPage2] = 2;
    registers_[kPage3] = 0;
    registers_[kMemoryMaps] &= 0xEF;
    registers_[kSysConfig] = 0;
    registers_[kMemConfig] = kPlainPage0;
    registers_[kInterruptColumn] = 1;
    registers_[kInterruptLine] = 0;
    registers_[kInterruptLineHigh] = 0;
    registers_[kVirtualDrives] &= 0xF0;
    registers_[kInterruptMask] = kFromFrame;
    registers_[kCacheConfig] = 0;
    cache_.fill(0);
    dos_ = false;
    virtual_dos_ = false;
    virtual_dos_next_ = false;
    paging_locked_ = false;
    pending_ = 0;
    stall_ = 0;
    dma_.stop();
    beta_control_ = 0;
    motor_until_ = 0;
    floppies_.controller().reset();
    select_card(0x02);
    card_byte_ = kFloating;
    gluk_.reset();
    video_.reset();
    silence();
    step_ = kSlowState;
    cpu_.ResetLine();
    if (!program_.empty()) { // BASIC, quickly
      registers_[kMemConfig] = kBasic48;
      registers_[kSysConfig] = kFastest;
      step_ = kSlowState >> kFastest;
      start_in_ = kStartFrames;
    }
    map_memory();
    plan_frame_interrupt();
  }

  void silence() {
    ay_.update(synth_, frame_cycle_);
    ay_.reset();
    ay_.select_register(7);
    ay_.write(0xFF); // every tone and noise off
    ay_.select_register(0);
    dac_.set_both(synth_, sound_time(), 0);
    beeper_.set_level(synth_, sound_time(), false);
  }

  // ---- .spg programs ----
  void change_program(std::span<const std::uint8_t> image, bool restored) {
    program_.assign(image.begin(), image.end());
    if (!restored) {
      power_on();
    }
  }

  // The machine as the files' own description has it for a program that starts.
  void start_program() {
    const SpgProgram program = devices::read_spg(program_);
    for (const SpgProgram::Block& block : program.blocks) {
      const std::size_t at = static_cast<std::size_t>(block.page) * kPage + block.offset;
      const std::size_t size = std::min(block.data.size(), ram_.size() - at);
      std::copy_n(block.data.begin(), size, ram_.begin() + static_cast<std::ptrdiff_t>(at));
    }
    write_register(kPage3, program.page);
    write_register(kSysConfig, program.speed);
    cpu_.Reset();
    cpu_.DiscardResetSequence();
    cpu_.set_reg16(Cpu::SPl, Cpu::SPh, program.stack);
    cpu_.set_reg16(Cpu::PCl, Cpu::PCh, program.start);
    cpu_.set_reg16(Cpu::Iyl, Cpu::Iyh, 0x5C3A); // as BASIC has them
    cpu_.set_reg16(Cpu::L_s, Cpu::H_s, 0x2758);
    cpu_.Regs[Cpu::I] = 0x3F;
    cpu_.SetInterruptMode(1);
    cpu_.SetIFF1(program.interrupts);
    cpu_.SetIFF2(program.interrupts);
    stall_ = 0;
    pending_ = 0;
  }

  // ---- the frame's events ----
  void run_events() {
    while (clock_ >= next_line_at()) {
      begin_line();
    }
    if (clock_ >= interrupt_at_) {
      interrupt_at_ = kNever;
      raise(kFromFrame);
      interrupt_until_ = clock_ + kFrameInterrupt;
      if (const int further = registers_[kInterruptLineHigh] >> 4; further != 0) {
        const int line = (interrupt_line() + further) % Video::kLines;
        registers_[kInterruptLine] = static_cast<std::uint8_t>(line);
        registers_[kInterruptLineHigh] = static_cast<std::uint8_t>((further << 4) | (line >> 8));
        plan_frame_interrupt();
      }
    }
    if (clock_ >= interrupt_until_) {
      interrupt_until_ = kNever;
      pending_ &= ~kFromFrame;
    }
    while (dma_.busy() && dma_.next() <= clock_) {
      if (dma_.step(*this)) {
        raise(kFromDma);
      }
    }
    plan();
  }
  void plan() {
    next_event_ = least(next_line_at(), interrupt_at_, interrupt_until_, dma_.busy() ? dma_.next() : kNever);
  }
  [[nodiscard]] std::int64_t frame_start() const { return clock_ - frame_cycle_; }
  [[nodiscard]] std::int64_t next_line_at() const {
    return line_ < Video::kLines ? frame_start() + std::int64_t{line_} * Video::kLineClocks : kNever;
  }

  // The registers of the picture that were written take effect.
  void begin_line() {
    const int now = line_ * Video::kLineClocks;
    video_.run_until(now);
    const bool new_y = is_waiting_[tsconf::kGyLow] || is_waiting_[tsconf::kGyHigh];
    if (is_waiting_.any()) {
      for (std::size_t reg = 0; reg < waiting_.size(); ++reg) {
        if (is_waiting_[reg]) {
          registers_[reg] = waiting_[reg];
        }
      }
      is_waiting_.reset();
    }
    video_.begin_line(line_, new_y);
    raise(kFromLine);
    gluk_.advance(kLineMicroseconds);
    keyboard_.advance(kLineMicroseconds);
    gluk_.take_codes(keyboard_);
    ++line_;
  }

  // ---- interrupts ----
  [[nodiscard]] int interrupt_line() const {
    return registers_[kInterruptLine] | ((registers_[kInterruptLineHigh] & 1) << 8);
  }
  void plan_frame_interrupt() {
    constexpr int kStates = 224; // in a line
    const int column = registers_[kInterruptColumn];
    const std::int64_t at = frame_start() + std::int64_t{interrupt_line()} * Video::kLineClocks + column * kSlowState;
    interrupt_at_ = interrupt_line() < Video::kLines && column < kStates && at >= clock_ ? at : kNever;
    plan();
  }
  // None comes while a program plays the part of a drive.
  void raise(int source) {
    if ((registers_[kInterruptMask] & source) != 0 && !virtual_dos_ && !virtual_dos_next_) {
      pending_ = static_cast<std::uint8_t>(pending_ | source);
    }
  }
  void acknowledge() {
    vector_ = 0xFF;
    if ((pending_ & kFromFrame) != 0) {
      pending_ &= ~kFromFrame;
    } else if ((pending_ & kFromLine) != 0) {
      pending_ &= ~kFromLine;
      vector_ = 0xFD;
    } else if ((pending_ & kFromDma) != 0) {
      pending_ &= ~kFromDma;
      vector_ = 0xFB;
    }
  }

  // ---- memory ----
  // The four ROMs from page 0 on: the starting one, TR-DOS, 128 BASIC and 48 BASIC.
  void map_memory() {
    const int config = registers_[kMemConfig];
    low_is_ram_ = (config & kLowIsRam) != 0 || virtual_dos_;
    int page = registers_[kPage0];
    if ((config & kPlainPage0) == 0) {
      page = (page & 0xFC) | (dos_ ? 0 : 2) | (config & kBasic48);
    }
    constexpr int kVirtualPage = 0xFF;
    low_page_ = virtual_dos_ ? kVirtualPage : low_is_ram_ ? page : page & 0x1F;
    low_writable_ = virtual_dos_ || (low_is_ram_ && (config & kLowWritable) != 0);
  }
  [[nodiscard]] int page_of(std::uint16_t address) const {
    return address < kPage ? low_page_ : registers_[kPage0 + (address >> 14)];
  }
  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const {
    const std::size_t at = static_cast<std::size_t>(page_of(address)) * kPage + (address & (kPage - 1));
    if (address < kPage && !low_is_ram_) {
      return at < rom_.size() ? rom_[at] : kFloating;
    }
    return ram_[at];
  }
  void poke(std::uint16_t address, std::uint8_t value) {
    if (address >= kPage || low_writable_) {
      store(page_of(address), address & (kPage - 1), value);
    }
  }
  void store(int page, std::size_t offset, std::uint8_t value) {
    video_.before_write(page, frame_cycle_);
    ram_[static_cast<std::size_t>(page) * kPage + offset] = value;
  }

  std::uint8_t read_memory(std::uint16_t address) {
    if (step_ == kSlowState >> kFastest && (address >= kPage || low_is_ram_)) {
      wait_for_memory(address);
    }
    return peek(address);
  }
  // At 14 MHz the memory makes the CPU wait, except for what is in the cache: 256 words, each in its own place, for the
  // windows that have it on.
  void wait_for_memory(std::uint16_t address) {
    std::uint16_t& kept = cache_[(address >> 1) & 0xFF];
    const auto tag = static_cast<std::uint16_t>(0x8000 | (page_of(address) << 5) | ((address >> 9) & 31));
    if ((registers_[kCacheConfig] >> (address >> 14) & 1) == 0 || kept != tag) {
      stall_ += kMemoryWait;
      kept = tag;
    }
  }
  void write_memory(std::uint16_t address, std::uint8_t value) {
    const int maps = registers_[kMemoryMaps];
    if ((maps & 0x10) != 0 && (address >> 12) == (maps & 0x0F)) {
      write_mapped(address & 0x0FFF, value);
    }
    cache_[(address >> 1) & 0xFF] = 0;
    poke(address, value);
  }
  // The palette, the sprites and the registers can all be written like memory.
  void write_mapped(int offset, std::uint8_t value) {
    if (offset < 0x200) {
      video_.write_palette(static_cast<std::size_t>(offset), value, frame_cycle_);
    } else if (offset < 0x400) {
      video_.write_sprites(static_cast<std::size_t>(offset - 0x200), value);
    } else if (offset < 0x500) {
      write_register(static_cast<std::uint8_t>(offset), value);
    }
  }

  // An instruction from &3Dxx of 48 BASIC brings TR-DOS in, one from the RAM puts it away.
  std::uint8_t fetch(std::uint16_t address) {
    if (virtual_dos_next_) {
      virtual_dos_next_ = false;
      set_virtual_dos(true);
    }
    if (address >= kPage) {
      if (dos_ && !virtual_dos_) {
        set_dos(false);
      }
    } else if ((address >> 8) == 0x3D && !dos_ && (registers_[kMemConfig] & (kPlainPage0 | kBasic48)) == kBasic48) {
      set_dos(true);
    }
    return read_memory(address);
  }
  void set_dos(bool on) {
    dos_ = on;
    map_memory();
  }
  void set_virtual_dos(bool on) {
    virtual_dos_ = on;
    map_memory();
  }

  // ---- the DMA's side ----
  std::uint8_t dma_read(int address) const { return ram_[static_cast<std::size_t>(address) & (kRamSize - 1)]; }
  void dma_write(int address, std::uint8_t value) {
    address &= static_cast<int>(kRamSize - 1);
    store(address >> 14, static_cast<std::size_t>(address) & (kPage - 1), value);
  }
  void dma_palette(int address, std::uint8_t value) {
    video_.write_palette(static_cast<std::size_t>(address & 0x1FF), value, frame_cycle_);
  }
  void dma_sprites(int address, std::uint8_t value) {
    video_.write_sprites(static_cast<std::size_t>(address & 0x1FF), value);
  }
  std::uint8_t dma_card(std::uint8_t sent) { return exchange(sent); }

  // ---- the registers ----
  [[nodiscard]] int speed() const { return std::min(registers_[kSysConfig] & 3, kFastest); }

  static bool waits_for_line(std::uint8_t reg) {
    return reg <= tsconf::kGyHigh || reg == tsconf::kPalSel || reg == tsconf::kTiles0Page ||
           reg == tsconf::kTiles0Page + 1 || (reg >= tsconf::kTiles0X && reg <= 0x47 && (reg & 2) == 0);
  }

  void write_register(std::uint8_t reg, std::uint8_t value) {
    if (waits_for_line(reg)) {
      waiting_[reg] = value;
      is_waiting_[reg] = true;
      return;
    }
    if (reg == tsconf::kBorder) {
      video_.run_until(frame_cycle_);
    }
    registers_[reg] = value;
    if (reg >= kDmaFirst && reg <= kDmaLast) {
      dma_.write_address(reg - kDmaFirst, value);
      return;
    }
    switch (reg) {
    case kPage0:
    case kMemConfig:
      map_memory();
      break;
    case kSysConfig:
      registers_[kCacheConfig] = (value & 4) != 0 ? 0x0F : 0x00;
      step_ = kSlowState >> speed();
      break;
    case kInterruptColumn:
    case kInterruptLine:
    case kInterruptLineHigh:
      plan_frame_interrupt();
      break;
    case kInterruptMask:
      pending_ &= value;
      break;
    case kDmaLength:
      dma_.write_length(value);
      break;
    case kDmaCountLow:
      dma_.write_count_low(value);
      break;
    case kDmaCountHigh:
      dma_.write_count_high(value);
      break;
    case kDmaControl:
      dma_.start(value, clock_);
      plan();
      break;
    default:
      break;
    }
  }
  [[nodiscard]] std::uint8_t read_register(std::uint8_t reg) const {
    switch (reg) {
    case tsconf::kVConfig:
      return 0x03; // the converter of colours has five bits
    case kPage2:
    case kPage3:
      return registers_[reg];
    case kDmaControl:
      return dma_.busy() ? 0x80 : 0x00;
    default:
      return kFloating;
    }
  }

  // Port &7FFD, a Pentagon's, whose upper bits MemConfig gives one of three uses.
  void write_7ffd(std::uint16_t port, std::uint8_t value) {
    if (paging_locked_) {
      return;
    }
    const int config = registers_[kMemConfig];
    const int uses = config >> 6;
    const bool long_address = (port & 0x2000) != 0; // OUT (C),A rather than OUT (&FD),A
    int page = value & 7;
    if (uses == 0 || uses == 3 || (uses == 2 && long_address)) {
      page |= (value >> 6) << 3;
    }
    if (uses == 3) {
      page |= value & 0x20;
    } else {
      paging_locked_ = bit(value, 5);
    }
    registers_[kPage3] = static_cast<std::uint8_t>(page);
    registers_[kMemConfig] = static_cast<std::uint8_t>((config & ~kBasic48) | (bit(value, 4) ? kBasic48 : 0));
    map_memory();
    video_.run_until(frame_cycle_);
    registers_[tsconf::kVPage] = bit(value, 3) ? 7 : 5;
    is_waiting_[tsconf::kVPage] = false;
    video_.latch();
  }

  // ---- ports ----
  std::uint8_t read_port(std::uint16_t port) {
    const int low = port & 0xFF;
    const int high = port >> 8;
    if (beta_ports_on() && is_beta(low)) {
      return read_beta(low);
    }
    switch (low) {
    case 0x1F:
      polled_ = true;
      return joystick_;
    case 0x57:
      return exchange(0xFF);
    case 0x77:
      return card_.inserted() ? 0x00 : 0x01;
    case 0xAF:
      return read_register(static_cast<std::uint8_t>(high));
    case 0xDF:
      return read_mouse(high);
    case 0xF7:
      return high == 0xBF ? read_gluk() : kFloating;
    case 0xFD:
      return high >= 0xC0 ? static_cast<std::uint8_t>(ay_.read()) : kFloating;
    case 0xFE:
      polled_ = true;
      return static_cast<std::uint8_t>(0xA0 | spectrum_keys_.read(static_cast<std::uint8_t>(high)) |
                                       (cassette_.ear() ? 0x40 : 0));
    default:
      return kFloating;
    }
  }
  std::uint8_t read_gluk() {
    polled_ = true; // the keyboard's codes come this way
    return gluk_.read();
  }

  void write_port(std::uint16_t port, std::uint8_t value) {
    const int low = port & 0xFF;
    const int high = port >> 8;
    if (beta_ports_on() && is_beta(low)) {
      write_beta(low, value);
      return;
    }
    if ((port & 0x8002) == 0) {
      write_7ffd(port, value);
      return;
    }
    switch (low) {
    case 0x57:
      card_byte_ = send(value);
      break;
    case 0x77:
      select_card(value);
      break;
    case 0xAF:
      write_register(static_cast<std::uint8_t>(high), value);
      break;
    case 0xF7:
      if (high == 0xEF) {
        gluk_.open(bit(value, 7));
      } else if (high == 0xDF) {
        gluk_.select(value);
      } else if (high == 0xBF) {
        gluk_.write(value);
      }
      break;
    case 0xFB:
      dac_.set_both(synth_, sound_time(), value);
      break;
    case 0xFD:
      if (high >= 0xC0) {
        ay_.select_register(value);
      } else if (high >= 0x80) {
        ay_.update(synth_, frame_cycle_);
        ay_.write(value);
      }
      break;
    case 0xFE:
      write_register(tsconf::kBorder, static_cast<std::uint8_t>(0xF0 | (value & 7)));
      cassette_.output(bit(value, 3));
      beeper_.set_level(synth_, sound_time(), bit(value, 4));
      break;
    default:
      break;
    }
  }

  // ---- the SD card ----
  void select_card(std::uint8_t value) {
    card_selected_ = !bit(value, 1);
    card_.select(card_selected_);
  }
  std::uint8_t send(std::uint8_t value) {
    card_used_ = card_used_ || card_selected_;
    return card_selected_ ? card_.exchange(value) : kFloating;
  }
  // A read gives the byte that came with the last one sent, and sends FF for the next.
  std::uint8_t exchange(std::uint8_t value) { return std::exchange(card_byte_, send(value)); }

  // ---- the disk drives ----
  // A drive may be a program's: it plays the part from page &FF, which comes in at &0000 when TR-DOS reaches for the
  // controller and goes again when it does so itself.
  static bool is_beta(int low) { return (low & 0x9F) == 0x1F || (low & 0x9F) == 0x9F; }
  [[nodiscard]] bool beta_ports_on() const { return dos_ || bit(registers_[kVirtualDrives], 7); }
  [[nodiscard]] bool drive_is_virtual() const { return bit(registers_[kVirtualDrives], beta_control_ & 3); }

  void run_floppies() {
    for (int index = 0; index < FluxStation::kDrives; ++index) {
      floppies_.drive(index).motor_on = clock_ < motor_until_ && (beta_control_ & 3) == index;
    }
    floppies_.catch_up(clock_);
  }
  std::uint8_t read_beta(int low) {
    if (dos_ && virtual_dos_) {
      set_virtual_dos(false);
      return kFloating;
    }
    if (dos_ && drive_is_virtual()) {
      virtual_dos_next_ = true;
      return kFloating;
    }
    run_floppies();
    devices::Wd1772& controller = floppies_.controller();
    if (low >= 0x80) {
      return static_cast<std::uint8_t>(0x3F | (controller.drq() ? 0x40 : 0) | (controller.intrq() ? 0x80 : 0));
    }
    return controller.read(low >> 5);
  }
  void write_beta(int low, std::uint8_t value) {
    const bool control = low == 0xFF;
    if (dos_ && virtual_dos_ && !control) {
      set_virtual_dos(false);
      return;
    }
    if (dos_ && !virtual_dos_ && drive_is_virtual()) {
      if (control) {
        beta_control_ = static_cast<std::uint8_t>((beta_control_ & ~3) | (value & 3));
      }
      if (!control || drive_is_virtual()) {
        virtual_dos_next_ = true;
        return;
      }
    }
    if (low >= 0x80) {
      write_beta_control(value);
      return;
    }
    if (low == 0x1F) {
      motor_until_ = clock_ + std::int64_t{kClockHz} * kMotorSeconds;
    }
    run_floppies();
    floppies_.controller().write(low >> 5, value);
  }
  void write_beta_control(std::uint8_t value) {
    run_floppies();
    beta_control_ = value;
    if (virtual_dos_) {
      return;
    }
    devices::Wd1772& controller = floppies_.controller();
    const int drive = value & 3;
    controller.select(drive < FluxStation::kDrives ? drive : -1, bit(value, 4) ? 0 : 1, !bit(value, 6));
    if (!bit(value, 2)) {
      controller.reset();
    }
    run_floppies();
  }

  // ---- the controls ----
  void add_controls() {
    static constexpr std::array<const char*, 6> kContacts{"P1 Right", "P1 Left",   "P1 Down",
                                                          "P1 Up",    "P1 Button", "P1 Button 2"};
    for (std::size_t contact = 0; contact < kContacts.size(); ++contact) {
      stick_[contact] = controller_.add_button(kContacts[contact], "Joystick 1");
    }
    mouse_axes_[0] = controller_.add_axis("Mouse X", {-127, 127, 0}, "Mouse");
    mouse_axes_[1] = controller_.add_axis("Mouse Y", {-127, 127, 0}, "Mouse");
    mouse_buttons_[0] = controller_.add_button("Mouse Left", "Mouse");
    mouse_buttons_[1] = controller_.add_button("Mouse Right", "Mouse");
    mouse_buttons_[2] = controller_.add_button("Mouse Middle", "Mouse");
    mouse_axes_[2] = controller_.add_axis("Mouse Wheel", {-127, 127, 0}, "Mouse");
    static constexpr std::array<const char*, 9> kShiftKeys{
        "Left Ctrl", "Right Ctrl", "Alt", "Right Alt", "Left Shift", "Right Shift", "F12", "Left Win", "Right Win"};
    for (std::size_t key = 0; key < kShiftKeys.size(); ++key) {
      shift_keys_[key] = controller_.find_button(std::string("Key ") + kShiftKeys[key]);
    }
    cassette_.add_buttons(controller_);
    add_power_buttons();
  }

  void sample(const InputFrame& input) {
    keys_.update(input, keyboard_);
    spectrum_keys_.sample(input);
    cassette_.sample(input);
    joystick_ = 0;
    for (std::size_t contact = 0; contact < stick_.size(); ++contact) {
      joystick_ = static_cast<std::uint8_t>(joystick_ | (input.pressed(stick_[contact]) ? 1 << contact : 0));
    }
    int shifts = 0;
    for (std::size_t key = 0; key < shift_keys_.size(); ++key) {
      shifts |= shift_keys_[key] && input.pressed(*shift_keys_[key]) ? 1 << key : 0;
    }
    gluk_.set_shifts(static_cast<std::uint8_t>(shifts & 0x7F), static_cast<std::uint8_t>(shifts >> 7));
    mouse_x_ = static_cast<std::uint8_t>(mouse_x_ + input.axis(mouse_axes_[0]));
    mouse_y_ = static_cast<std::uint8_t>(mouse_y_ - input.axis(mouse_axes_[1])); // it counts upwards
    wheel_ = static_cast<std::uint8_t>((wheel_ + input.axis(mouse_axes_[2])) & 0x0F);
    mouse_down_ = 0;
    for (std::size_t button = 0; button < mouse_buttons_.size(); ++button) {
      mouse_down_ = static_cast<std::uint8_t>(mouse_down_ | (input.pressed(mouse_buttons_[button]) ? 1 << button : 0));
    }
  }

  // A Kempston mouse, with a wheel in the buttons port's high nibble.
  std::uint8_t read_mouse(int high) {
    polled_ = true;
    switch (high) {
    case 0xFA:
      return static_cast<std::uint8_t>((wheel_ << 4) | 0x08 | (~mouse_down_ & 7));
    case 0xFB:
      return mouse_x_;
    case 0xFF:
      return mouse_y_;
    default:
      return kFloating;
    }
  }

  // ---- emu::DriveLight ----
  [[nodiscard]] bool light_on() const override { return card_used_ || floppies_.light_on() || cassette_.light_on(); }
  [[nodiscard]] std::string light_label() const override {
    return card_used_ ? "SD card" : floppies_.light_on() ? "Disk" : cassette_.light_label();
  }

  // ---- the parts ----
  Registers registers_{};
  std::vector<std::uint8_t> rom_;
  std::vector<std::uint8_t> ram_;
  Cpu cpu_;
  Video video_;
  Dma dma_;
  devices::Ay3891x ay_;
  devices::OneBitBeeper beeper_{"speaker"};
  devices::Dac8 dac_{"dac"};
  GlukClock gluk_;
  devices::AtKeyboard keyboard_;
  ibmpc::AtKeys keys_;
  sprinter::SpectrumKeys spectrum_keys_;
  Cassette cassette_;
  FluxStation floppies_;
  devices::SdCard card_;
  SlotBay bay_;
  ImageFileSlot card_slot_;
  ImageSlot program_slot_;
  std::vector<std::uint8_t> program_; // the .spg that is in

  // ---- time ----
  int step_ = kSlowState; // clocks in one of the CPU's cycles
  int stall_ = 0;         // cycles that the CPU still waits
  int line_ = 0;          // the next to begin
  std::int64_t next_event_ = 0;
  std::int64_t interrupt_at_ = kNever;
  std::int64_t interrupt_until_ = kNever;

  // ---- state ----
  std::array<std::uint8_t, 0x48> waiting_{}; // registers written, for the next line
  std::bitset<0x48> is_waiting_;
  std::array<std::uint16_t, 256> cache_{}; // where each word is from, 0 for nowhere
  std::uint8_t pending_ = 0;               // interrupts
  std::uint8_t vector_ = kFloating;
  bool dos_ = false; // TR-DOS and its ports are in
  bool virtual_dos_ = false;
  bool virtual_dos_next_ = false; // from the next instruction on
  bool paging_locked_ = false;
  std::uint8_t beta_control_ = 0;
  std::int64_t motor_until_ = 0;
  bool card_selected_ = false;
  std::uint8_t card_byte_ = kFloating; // the last that the card sent
  bool card_used_ = false;             // in this frame
  int start_in_ = 0;                   // frames until the program starts
  // worked out from the registers
  int low_page_ = 0;
  bool low_is_ram_ = false;
  bool low_writable_ = false;

  // ---- the controls ----
  std::array<std::size_t, 6> stick_{};
  std::array<std::size_t, 3> mouse_axes_{};
  std::array<std::size_t, 3> mouse_buttons_{};
  std::array<std::optional<std::size_t>, 9> shift_keys_{};
  std::uint8_t joystick_ = 0;
  std::uint8_t mouse_x_ = 0;
  std::uint8_t mouse_y_ = 0;
  std::uint8_t wheel_ = 0;
  std::uint8_t mouse_down_ = 0;

  Z80Debug<Cpu> debug_;
  BusDomain bus_;
  ByteSpanDomain ram_domain_{"RAM", ram_};
  ByteSpanDomain rom_domain_{"ROM", rom_};
};

std::uint8_t Link::FetchMemory(std::uint16_t address) { return machine_->fetch(address); }
std::uint8_t Link::ReadMemory(std::uint16_t address) {
  machine_->debug_.ram_access(address, false);
  return machine_->read_memory(address);
}
void Link::WriteMemory(std::uint16_t address, std::uint8_t value) {
  machine_->debug_.ram_access(address, true);
  machine_->write_memory(address, value);
}
std::uint8_t Link::ReadHardware(std::uint16_t port) { return machine_->read_port(port); }
void Link::WriteHardware(std::uint16_t port, std::uint8_t value) { machine_->write_port(port, value); }
std::uint8_t Link::FetchDB() { return machine_->vector_; }
void Link::IRQACKCallback() { machine_->acknowledge(); }

class TsConfFactory final : public CoreFactory {
public:
  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    return model_presets(sync_schema(), "model", "");
  }

  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"tsconf",
                                "",
                                "ZX Evolution (TS-Conf)",
                                "NedoPC ZX Evolution, TS-Configuration",
                                "MAME and Vitrine contributors",
                                "A Russian Spectrum in an FPGA, with TS-Labs' configuration of it: 14 MHz, 4 MB, 256 "
                                "colours, tiles, 85 sprites and a DMA. It runs .spg programs, TR-DOS disks and "
                                "Spectrum tapes.",
                                "NedoPC",
                                2011};
    return kInfo;
  }

  [[nodiscard]] std::span<const emu::ModelParts> parts() const override {
    static constexpr emu::ModelParts kParts[] = {
        {"", "Zilog Z84C0020 (Z80), 3.5 to 14 MHz",
         "Altera FPGA, up to 360x288 in 256 of 32768 colours, two planes of tiles, 85 sprites, DMA",
         "YM2149F, 8-bit DAC, beeper", "4 MB", "SD card, .spg programs, TR-DOS disks, cassette"},
    };
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      schema.add_enum("model", "Model", "The board and what is in its FPGA.", "evo",
                      {{"evo", "ZX Evolution with the TS-Configuration"}});
      std::vector<SettingOption> versions;
      for (const RomVersion& version : kVersions) {
        versions.push_back({version.value, version.name});
      }
      schema.add_enum("bios", "ROM", "The version of the ROM that starts it.", kVersions[0].value, std::move(versions));
      return schema;
    }();
    return kSync;
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      schema.add_int("ay_volume", "Sound chip", "The YM2149's volume.", 60, 0, 100);
      schema.add_int("dac_volume", "DAC", "The 8-bit DAC, which plays samples.", 60, 0, 100);
      schema.add_int("beeper_volume", "Beeper", "The speaker.", 40, 0, 100);
      schema.add_enum("ay_pan", "Stereo", "Where the sound chip's three voices are.", "abc",
                      {{"abc", "ABC"}, {"acb", "ACB"}, {"mono", "Mono"}});
      return schema;
    }();
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = [] {
      std::vector<FirmwareRequirement> firmware;
      for (const RomVersion& version : kVersions) {
        firmware.push_back({version.firmware,
                            "TS-Configuration ROM, " + std::string(version.name),
                            &version == &kVersions[0],
                            {{version.sha1, kRomSize, version.name}}});
      }
      return firmware;
    }();
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override {
    auto bindings = ibmpc::Keyboard::bindings();
    const std::map<std::string, std::string> others{{"P1 Up", "Pad1 Up, Pad1 LStickUp"},
                                                    {"P1 Down", "Pad1 Down, Pad1 LStickDown"},
                                                    {"P1 Left", "Pad1 Left, Pad1 LStickLeft"},
                                                    {"P1 Right", "Pad1 Right, Pad1 LStickRight"},
                                                    {"P1 Button", "Pad1 A"},
                                                    {"P1 Button 2", "Pad1 B"},
                                                    {"Mouse Left", "Mouse Left"},
                                                    {"Mouse Right", "Mouse Right"},
                                                    {"Mouse Middle", "Mouse Middle"}};
    bindings.insert(others.begin(), others.end());
    return bindings;
  }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<TsConf>(params);
  }
};

} // namespace

const emu::CoreFactory& tsconf_factory() {
  static const TsConfFactory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
