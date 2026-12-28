// SPDX-License-Identifier: GPL-3.0-or-later AND BSD-3-Clause
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0 src/mame/philips/cdi.cpp, Copyright (c) Ryan Holtz

// Philips' CD-i players of 1991 with the first of their boards ("Mono-I"): a SCC68070 at 15 MHz, a MCD212 with 512K
// of RAM for each of its two planes, a CDIC for the disc and the sound, and a 68HC05 for the pointing device.
//
//   000000h  the first plane's 512K; the ROM's vectors are put there by a reset
//   200000h  the second plane's
//   300000h  the CDIC: 15K of RAM and its registers
//   310000h  the four channels to the 68HC05, on the odd addresses
//   320000h  8K with a battery and the clock, on the even addresses
//   400000h  the ROM, 512K, with the CD-RTOS
//   4FFFE0h  the MCD212
//   500000h  512K of RAM more
//
// What isn't there ends in a bus error. Time is in cycles of the 68070, which are the dots of the finest picture: 960
// in a line. See docs/cdi.md.

#include "cores/cdi/cdi.h"

#include "Moira.h"
#include "cores/cdi/slave.h"
#include "cores/shared/calendar.h"
#include "cores/shared/cartridge_batteries.h"
#include "cores/shared/disc_slot.h"
#include "cores/shared/m68000_debug.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/slot_bay.h"
#include "devices/rtc/mk48t08/mk48t08.h"
#include "devices/soc/scc68070/scc68070.h"
#include "devices/storage/optical/cdic/cdic.h"
#include "devices/video/mcd212/mcd212.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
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
namespace cdi {

using namespace vitrine::emu;
using devices::Cdic;
using devices::Mcd212;
using devices::Mk48t08;
using devices::Scc68070;

constexpr std::uint32_t kAddressMask = 0xFFFFFF;
constexpr std::size_t kRomSize = 0x80000;
constexpr std::size_t kMoreRam = 0x80000;

struct Model {
  const char* value;
  const char* name;
  const char* rom;
  const char* rom_name;
  const char* sha1;
  bool is_ntsc;
  int clock_hz;
};
constexpr std::array<Model, 2> kModels = {
    {{"cdi220", "Philips CD-i 220 (Europe, 50 Hz)", "cdi.220", "cdi220b.rom",
      "53360a1f21ddac952e95306ced64186a3fc0b93e", false, 15'000'000},
     {"cdi200", "Philips/Magnavox CD-i 200 (America, 60 Hz)", "cdi.200", "cdi200.rom",
      "d961de803c89b3d1902d656ceb9ce7c02dccb40a", true, 15'104'900}}};

const Model& find_model(std::string_view value) {
  const auto found = std::ranges::find(kModels, value, &Model::value);
  return found != kModels.end() ? *found : kModels.front();
}

class Machine;

// The SCC68070's processor: Moira's 68010, with what is different mended and with its own time.
class Processor final : public Moira {
public:
  explicit Processor(Machine& machine) : machine_(machine) { setModel(CPUModel::M68010); }

  // Executes an instruction or takes an exception, and gives its cycles without the memories' waiting.
  int execute_instruction();

  // Interrupts are looked at between two instructions.
  void set_level(int level) {
    setIPL(static_cast<std::uint8_t>(level));
    reg.ipl = static_cast<std::uint8_t>(level);
    flags |= State::CHECK_IRQ;
  }

  void note_exception(unsigned vector) { exception_ = vector; }
  void note_interrupt() { interrupted_ = true; }
  // An access to the addresses of the chip's own registers, which only the supervisor sees. Moira takes the upper
  // address lines away.
  void note_access(std::uint32_t address, int size) {
    constexpr std::uint32_t kOwn = 2; // the two upper bits
    own_bytes_ = address >> 30 == kOwn && reg.sr.s ? size : 0;
  }
  bool take_own(int size) {
    if (own_bytes_ <= 0) {
      return false;
    }
    own_bytes_ -= size;
    return true;
  }

  Machine& machine_;

private:
  void execute_guarded();
  void move_from_status();

  std::optional<unsigned> exception_;
  bool interrupted_ = false;
  int own_bytes_ = 0;
};

struct CpuArchive {
  StateArchive& archive;

  template <class T>
  CpuArchive& operator<<(T& value) {
    archive.sync("CPU", value);
    return *this;
  }
};

// The pointing device: one with a small stick or a cross, which moves the pointer the faster the longer it is held, or
// a mouse.
constexpr std::array<const char*, 4> kDirections = {"Up", "Down", "Left", "Right"};

// The class is in this file because Moira is built in a private namespace for this core.
class Machine final : public MachineBase {
public:
  Machine(const Model& model, const CoreCreateParams& params)
      : MachineBase(model.name, model.clock_hz,
                    (model.is_ntsc ? Mcd212::kNtscLines : Mcd212::kPalLines) * Mcd212::kLineClocks),
        chip_(model.clock_hz), slave_(model.clock_hz, model.is_ntsc),
        disc_slot_("cdrom", "Disc",
                   [this](const devices::optical::CdImage* disc, bool /*restored*/) { insert(disc); }) {
    load_rom(model, params);
    for (std::size_t index = 0; index < kDirections.size(); ++index) {
      directions_[index] = controller_.add_button(std::string("P1 ") + kDirections[index], "Controls");
    }
    for (std::size_t index = 0; index < buttons_.size(); ++index) {
      buttons_[index] = controller_.add_button("P1 Button " + std::to_string(index + 1), "Controls");
    }
    mouse_x_ = controller_.add_axis("P1 Mouse X", {-kMostMove, kMostMove, 0}, "Mouse");
    mouse_y_ = controller_.add_axis("P1 Mouse Y", {-kMostMove, kMostMove, 0}, "Mouse");
    add_power_buttons();
    bay_.attach(disc_slot_);
    add_domain(first_domain_);
    add_domain(bus_);
    add_domain(second_domain_);
    add_domain(more_domain_);
    add_domain(kept_domain_);
    offer<MediaBay>(bay_);
    offer<SaveRam>(battery_);
    offer_debugger(debug_);
    battery_.insert("nvram", nvram_.kept());
    const auto start = Calendar::from_text(params.sync_settings.get_string("clock_start"));
    if (!start) {
      throw std::runtime_error("The CD-i player's clock setting must be a date and time: YYYY-MM-DD HH:MM:SS.");
    }
    nvram_.set_time(start->year, start->month, start->day, start->weekday + 1, start->hour, start->minute,
                    start->second);
    put_settings(params.settings);
    power_on();
  }

  // ---- emu::Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_frame(input);
    read_controls(input);
    frame_is_over_ = false;
    while (!frame_is_over_) {
      if (wants_reset_) {
        reset_line();
      }
      cpu_.set_level(chip_.level());
      debug_.instruction(cpu_.getPC0(), false);
      waits_ = 0;
      const int cycles = cpu_.execute_instruction();
      advance(cycles + waits_);
    }
    const int length = frame_length_;
    frame_length_ = video_.lines() * Mcd212::kLineClocks;
    return end_frame(flags, length);
  }

  [[nodiscard]] VideoView video() const override {
    // A picture of 4 to 3 has 576 lines of 52 microseconds, or 485 of 52.7.
    const int height = video_.height() * 2;
    const int shown = video_.height() > Mcd212::kNtscLines ? 756 : 624;
    return {video_.picture(), Mcd212::kWidth, height, Mcd212::kWidth, shown, height};
  }

  void put_settings(const SettingsValues& settings) override { volume_ = static_cast<int>(settings.get_int("volume")); }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("cdi", 1, [&] {
      disc_slot_.sync_state(archive);
      battery_.sync_state(archive);
      CpuArchive adapter{archive};
      cpu_.serialize(adapter);
      chip_.sync_state(archive);
      video_.sync_state(archive);
      cdic_.sync_state(archive);
      slave_.sync_state(archive);
      nvram_.sync_state(archive);
      archive.sync_array("first", std::span(first_));
      archive.sync_array("second", std::span(second_));
      archive.sync_array("more", std::span(more_));
      archive.sync("wants_reset", wants_reset_);
      archive.sync("line", line_);
      archive.sync("line_clock", line_clock_);
      archive.sync("frame_length", frame_length_);
      archive.sync("sector_phase", sector_phase_);
      archive.sync("poll_phase", poll_phase_);
      archive.sync("second_phase", second_phase_);
      archive.sync("sound_phase", sound_phase_);
      archive.sync_array("output", std::span(output_));
      archive.sync_array("held", std::span(held_));
    });
  }

  // ---- the processor's bus ----
  // One bus cycle: `mask` has the bytes that are strobed.
  std::uint16_t bus_read(std::uint32_t address, std::uint16_t mask) {
    address &= kAddressMask & ~1U;
    if (cpu_.take_own(mask == 0xFFFF ? 2 : 1)) {
      std::uint16_t value = 0;
      if ((mask & 0xFF00) != 0) {
        value = static_cast<std::uint16_t>(chip_.read(address) << 8);
      }
      if ((mask & 0x00FF) != 0) {
        value |= chip_.read(address + 1);
      }
      return value;
    }
    if (const std::uint8_t* const at = memory(address); at != nullptr) {
      wait(address);
      return static_cast<std::uint16_t>(at[0] << 8 | at[1]);
    }
    switch (address >> 14) {
    case kCdicPart:
      return cdic_.read(address & 0x3FFF);
    case kSlavePart:
    case kSlavePart + 1:
      return (mask & 0x00FF) != 0 ? slave_.read(address >> 1 & 3) : std::uint8_t{0};
    case kNothingPart:
    case kNothingPart + 1:
      return 0;
    case kNvramPart:
      return static_cast<std::uint16_t>(nvram_.read(address >> 1) << 8);
    default:
      if (is_video(address)) {
        return video_.read(address - kVideo);
      }
      throw BusError(address);
    }
  }

  void bus_write(std::uint32_t address, std::uint16_t value, std::uint16_t mask) {
    address &= kAddressMask & ~1U;
    if (cpu_.take_own(mask == 0xFFFF ? 2 : 1)) {
      if ((mask & 0xFF00) != 0) {
        chip_.write(address, static_cast<std::uint8_t>(value >> 8));
      }
      if ((mask & 0x00FF) != 0) {
        chip_.write(address + 1, static_cast<std::uint8_t>(value & 0xFF));
      }
      return;
    }
    if (std::uint8_t* const at = writable(address); at != nullptr) {
      wait(address);
      debug_.ram_access(address, true);
      if ((mask & 0xFF00) != 0) {
        at[0] = static_cast<std::uint8_t>(value >> 8);
      }
      if ((mask & 0x00FF) != 0) {
        at[1] = static_cast<std::uint8_t>(value & 0xFF);
      }
      return;
    }
    if (memory(address) != nullptr) { // the ROM: OS-9 writes to one of its modules there, and nothing comes of it
      wait(address);
      return;
    }
    switch (address >> 14) {
    case kCdicPart:
      cdic_.write(address & 0x3FFF, value, mask);
      if ((address & 0x3FFE) == Cdic::kTransfer) {
        transfer(value);
      }
      return;
    case kSlavePart:
    case kSlavePart + 1:
      if ((mask & 0x00FF) != 0) {
        obey(slave_.write(address >> 1 & 3, static_cast<std::uint8_t>(value & 0xFF)));
      }
      return;
    case kNothingPart:
    case kNothingPart + 1:
      return;
    case kNvramPart:
      if ((mask & 0xFF00) != 0) {
        nvram_.write(address >> 1, static_cast<std::uint8_t>(value >> 8));
      }
      return;
    default:
      if (is_video(address)) {
        video_.write(address - kVideo, value, mask);
        return;
      }
      throw BusError(address);
    }
  }

  IrqMode acknowledge(int level, std::uint8_t* vector) {
    if (const auto own = chip_.acknowledge(level)) {
      *vector = *own;
      return IrqMode::USER;
    }
    if (level == 4) {
      *vector = cdic_.vector();
      return IrqMode::USER;
    }
    return IrqMode::AUTO;
  }

  // What the RESET instruction does.
  void reset_chip() { chip_.reset(); }

  // Without side effects, for the tools.
  [[nodiscard]] std::uint8_t peek(std::uint32_t address) const {
    address &= kAddressMask;
    if (const std::uint8_t* const at = memory(address); at != nullptr) {
      return *at;
    }
    const bool odd = (address & 1) != 0;
    std::uint16_t word = 0;
    switch (address >> 14) {
    case kCdicPart:
      word = cdic_.peek(address & 0x3FFE);
      break;
    case kSlavePart:
    case kSlavePart + 1:
      word = slave_.peek(address >> 1 & 3);
      break;
    case kNvramPart:
      word = static_cast<std::uint16_t>(nvram_.read(address >> 1) << 8);
      break;
    default:
      if (is_video(address)) {
        word = video_.peek((address - kVideo) & ~1U);
      }
      break;
    }
    return static_cast<std::uint8_t>(odd ? word & 0xFF : word >> 8);
  }
  void poke(std::uint32_t address, std::uint8_t value) {
    if (std::uint8_t* const at = writable(address & kAddressMask); at != nullptr) {
      *at = value;
    }
  }

private:
  static constexpr int kMostMove = 127;
  static constexpr std::uint32_t kSecond = 0x200000;
  static constexpr std::uint32_t kRom = 0x400000;
  static constexpr std::uint32_t kVideo = 0x4FFFE0;
  static constexpr std::uint32_t kMore = 0x500000;
  // In parts of 16K.
  static constexpr std::uint32_t kCdicPart = 0x300000 >> 14;
  static constexpr std::uint32_t kSlavePart = 0x310000 >> 14;
  static constexpr std::uint32_t kNothingPart = 0x318000 >> 14;
  static constexpr std::uint32_t kNvramPart = 0x320000 >> 14;

  class SystemBus final : public MemoryDomain {
  public:
    explicit SystemBus(Machine& machine) : machine_(machine) {}
    [[nodiscard]] std::string_view name() const override { return "System Bus"; }
    [[nodiscard]] std::uint64_t size() const override { return kAddressMask + 1ULL; }
    [[nodiscard]] Endian endian() const override { return Endian::Big; }
    [[nodiscard]] std::uint8_t peek(std::uint64_t address) const override {
      return machine_.peek(static_cast<std::uint32_t>(address));
    }
    void poke(std::uint64_t address, std::uint8_t value) override {
      machine_.poke(static_cast<std::uint32_t>(address), value);
    }

  private:
    Machine& machine_;
  };

  // ---- the memories ----
  void load_rom(const Model& model, const CoreCreateParams& params) {
    auto rom = params.firmware ? params.firmware(model.rom) : std::nullopt;
    if (!rom || rom->size() != kRomSize) {
      throw std::runtime_error(std::string("The ") + model.name + " needs its ROM (" + model.rom +
                               "): see the firmware manager.");
    }
    rom_ = std::move(*rom);
  }

  static bool is_video(std::uint32_t address) { return address >= kVideo && address < kVideo + 0x20; }

  // Where the byte at an address is, if one of the large memories has it.
  [[nodiscard]] const std::uint8_t* memory(std::uint32_t address) const {
    const std::size_t at = address & (Mcd212::kPlaneSize - 1);
    switch (address >> 19) {
    case 0:
      return first_.data() + at;
    case kSecond >> 19:
      return second_.data() + at;
    case kRom >> 19:
      return rom_.data() + at;
    case kMore >> 19:
      return more_.data() + at;
    default:
      return nullptr;
    }
  }
  std::uint8_t* writable(std::uint32_t address) {
    return address >> 19 != kRom >> 19 ? const_cast<std::uint8_t*>(memory(address)) : nullptr;
  }

  void wait(std::uint32_t address) {
    if (address >= kMore) {
      return;
    }
    waits_ += address >= kRom ? video_.rom_wait()
                              : video_.ram_wait(address >= kSecond ? 1 : 0, line_, line_clock_, clock_ + waits_);
  }

  // Between the CDIC's memory and another, by the first of the processor's DMA channels.
  void transfer(std::uint16_t where) {
    Scc68070::DmaChannel& channel = chip_.dma(0);
    std::uint32_t inside = where & 0x3FFFU;
    std::uint32_t outside = channel.memory;
    for (unsigned word = 0; word < channel.count; ++word, inside += 2, outside += 2) {
      std::uint8_t* const at = writable(outside & kAddressMask & ~1U);
      if (at == nullptr) {
        continue;
      }
      if (channel.to_memory()) {
        const std::uint16_t value = cdic_.ram_word(inside);
        at[0] = static_cast<std::uint8_t>(value >> 8);
        at[1] = static_cast<std::uint8_t>(value & 0xFF);
      } else {
        cdic_.set_ram_word(inside, static_cast<std::uint16_t>(at[0] << 8 | at[1]));
      }
    }
    channel.memory = outside;
  }

  // ---- power and reset ----
  void power_on() override {
    first_.fill(0);
    second_.fill(0);
    more_.fill(0);
    line_ = 0;
    line_clock_ = 0;
    frame_length_ = frame_cycles_;
    reset_line();
  }
  void reset_line() override {
    constexpr std::size_t kVectors = 8;
    wants_reset_ = false;
    std::copy_n(rom_.begin(), kVectors, first_.begin());
    chip_.reset();
    video_.reset();
    cdic_.reset();
    slave_.reset();
    update_lines();
    cpu_.reset();
  }

  void obey(Slave::Request request) {
    switch (request) {
    case Slave::Request::Mute:
      cdic_.set_muted(true);
      break;
    case Slave::Request::Unmute:
      cdic_.set_muted(false);
      break;
    case Slave::Request::Attenuate:
      cdic_.set_attenuation(slave_.attenuation());
      break;
    case Slave::Request::Reset:
      wants_reset_ = true;
      break;
    case Slave::Request::None:
      break;
    }
  }

  void insert(const devices::optical::CdImage* disc) {
    cdic_.set_disc(disc);
    if (disc == nullptr) {
      slave_.set_disc(Slave::Disc::None);
      return;
    }
    const bool has_data = std::ranges::any_of(disc->tracks(), [](const devices::optical::CdTrack& track) {
      return track.kind != devices::optical::TrackKind::Audio;
    });
    slave_.set_disc(has_data ? Slave::Disc::Data : Slave::Disc::Sound);
  }

  // ---- time ----
  // Whether the next of `rate` events in a second is due.
  bool is_due(std::int64_t& phase, int cycles, int rate) const {
    phase += std::int64_t{cycles} * rate;
    if (phase < clock_hz_) {
      return false;
    }
    phase -= clock_hz_;
    return true;
  }

  void advance(int cycles) {
    advance_clock(cycles);
    play(cycles);
    chip_.run(cycles);
    slave_.run(cycles);
    if (is_due(sector_phase_, cycles, Cdic::kSectorsInSecond)) {
      cdic_.tick();
    }
    if (is_due(poll_phase_, cycles, Slave::kPollsInSecond)) {
      poll();
    }
    if (is_due(second_phase_, cycles, 1)) {
      nvram_.tick();
    }
    draw(cycles);
    update_lines();
  }

  void draw(int cycles) {
    constexpr int kEnd = 784; // the last dot
    const int before = line_clock_;
    line_clock_ += cycles;
    if (before < kEnd && line_clock_ >= kEnd) {
      video_.end_line(line_);
    }
    if (line_clock_ >= Mcd212::kLineClocks) {
      line_clock_ -= Mcd212::kLineClocks;
      if (++line_ >= video_.lines()) {
        line_ = 0;
        frame_is_over_ = true;
      }
      video_.begin_line(line_);
    }
  }

  void update_lines() {
    chip_.set_int1(video_.interrupt());
    chip_.set_line(Scc68070::Line::In2, slave_.interrupt());
    chip_.set_line(Scc68070::Line::In4, cdic_.interrupt());
  }

  void play(int cycles) {
    constexpr int kLoudest = 100;
    const int rate = cdic_.sound_rate();
    sound_phase_ += std::int64_t{cycles} * rate;
    while (sound_phase_ >= clock_hz_) {
      sound_phase_ -= clock_hz_;
      const int late = static_cast<int>(sound_phase_ / rate);
      const auto time = static_cast<std::uint32_t>(std::clamp(frame_cycle_ - late, 0, frame_length_ - 1));
      const Cdic::Sample sample = cdic_.next_sample();
      const std::array<std::int32_t, 2> levels = {sample[0] * volume_ / kLoudest, sample[1] * volume_ / kLoudest};
      synth_.add_delta(time, levels[0] - output_[0], levels[1] - output_[1]);
      output_ = levels;
    }
  }

  // ---- the pointing device ----
  void read_controls(const InputFrame& input) {
    for (std::size_t index = 0; index < directions_.size(); ++index) {
      pressed_[index] = input.pressed(directions_[index]);
    }
    buttons_down_ = 0;
    for (std::size_t index = 0; index < buttons_.size(); ++index) {
      buttons_down_ |= input.pressed(buttons_[index]) ? 1U << index : 0U;
    }
    moved_ = {input.axis(mouse_x_), input.axis(mouse_y_)};
  }

  void poll() {
    constexpr int kFastest = 8;
    constexpr int kSpeedUp = 4; // polls for each step
    polled_ = true;
    std::array<int, 2> move = moved_;
    moved_ = {};
    for (std::size_t axis = 0; axis < held_.size(); ++axis) { // left and right, then up and down
      const std::size_t first = axis == 0 ? 2 : 0;
      const int way = (pressed_[first + 1] ? 1 : 0) - (pressed_[first] ? 1 : 0);
      if (way == 0) {
        held_[axis] = 0;
        continue;
      }
      const int speed = std::min(1 + held_[axis] / kSpeedUp, kFastest);
      held_[axis] = static_cast<std::uint8_t>(std::min(held_[axis] + 1, kFastest * kSpeedUp));
      move[axis] += way * speed;
    }
    slave_.poll(move[0], move[1], buttons_down_);
  }

  std::vector<std::uint8_t> rom_;
  std::array<std::uint8_t, Mcd212::kPlaneSize> first_{};
  std::array<std::uint8_t, Mcd212::kPlaneSize> second_{};
  std::array<std::uint8_t, kMoreRam> more_{};
  Processor cpu_{*this};
  Scc68070 chip_;
  Mcd212 video_{first_, second_};
  Cdic cdic_;
  Slave slave_;
  Mk48t08 nvram_;
  CartridgeBatteries battery_{"CDi-nvram"};

  std::array<std::size_t, kDirections.size()> directions_{};
  std::array<std::size_t, Slave::kButtons> buttons_{};
  std::size_t mouse_x_ = 0;
  std::size_t mouse_y_ = 0;
  std::array<bool, kDirections.size()> pressed_{};
  std::array<int, 2> moved_{};
  unsigned buttons_down_ = 0;
  std::array<std::uint8_t, 2> held_{}; // for how many polls, of each axis

  bool wants_reset_ = false;
  bool frame_is_over_ = false;
  int waits_ = 0; // of this instruction
  std::int32_t line_ = 0;
  std::int32_t line_clock_ = 0;
  std::int32_t frame_length_ = 0;
  std::int64_t sector_phase_ = 0;
  std::int64_t poll_phase_ = 0;
  std::int64_t second_phase_ = 0;
  std::int64_t sound_phase_ = 0;
  std::array<std::int32_t, 2> output_{};
  int volume_ = 0;

  DiscSlot disc_slot_;
  SlotBay bay_;
  M68000Debug<Processor> debug_{cpu_, clock_};
  SystemBus bus_{*this};
  ByteSpanDomain first_domain_{"Plane A RAM", std::span<std::uint8_t>(first_)};
  ByteSpanDomain second_domain_{"Plane B RAM", std::span<std::uint8_t>(second_)};
  ByteSpanDomain more_domain_{"RAM", std::span<std::uint8_t>(more_)};
  ByteSpanDomain kept_domain_{"NVRAM", std::span<std::uint8_t>(nvram_.memory())};
};

// ---- the processor ----

void Processor::execute_guarded() {
  try {
    execute();
  } catch (const BusError&) {
    // A second fault while the first is taken stops it.
    flags |= State::HALTED;
    setPC(getPC0());
  }
}

// A 68010 allows it to the supervisor only, this one to everyone: done as the move of a data register that isn't in the
// address, and that holds the status for as long.
void Processor::move_from_status() {
  constexpr unsigned kMoveWord = 0x3000;
  const std::uint16_t opcode = queue.ird;
  const unsigned mode = opcode >> 3 & 7U;
  const unsigned number = opcode & 7U;
  const unsigned index = queue.irc >> 12U; // in the word after the opcode, of the modes that have one
  unsigned spare = 0;
  while ((mode == 0 && spare == number) || (mode >= 6 && spare == index)) {
    ++spare;
  }
  const std::uint16_t status = getSR();
  const std::uint32_t kept = reg.d[spare];
  reg.d[spare] = status;
  queue.ird = static_cast<std::uint16_t>(kMoveWord | number << 9 | mode << 6 | spare);
  execute_guarded();
  reg.d[spare] = kept;
  if (!exception_) {
    setSR(status);
  }
}

int Processor::execute_instruction() {
  constexpr int kIdle = 8; // while it is stopped
  constexpr int kInterrupt = 46;
  const std::uint16_t opcode = queue.ird;
  const std::uint16_t next = queue.irc;
  std::array<std::uint32_t, 8> data{};
  std::copy_n(reg.d, data.size(), data.begin());
  exception_.reset();
  interrupted_ = false;
  own_bytes_ = 0;
  const bool comes_first = reg.ipl > reg.sr.ipl || (flags & (State::TRACE_EXC | State::STOPPED)) != 0;
  if ((opcode & 0xFFC0) == 0x40C0 && !reg.sr.s && !comes_first) {
    move_from_status();
  } else {
    execute_guarded();
  }
  if ((flags & State::LOOPING) != 0) { // a 68010's, which this one doesn't have
    flags &= ~State::LOOPING;
    jump(getPC0());
  }
  if (interrupted_) {
    return kInterrupt;
  }
  if ((flags & (State::STOPPED | State::HALTED)) != 0) {
    return kIdle;
  }
  const int cycles = devices::scc68070_cycles(opcode, next, data);
  constexpr std::uint16_t kReset = 0x4E70;
  if (opcode == kReset && !exception_) {
    machine_.reset_chip();
  }
  if (exception_) {
    const int taken = devices::scc68070_exception_cycles(*exception_);
    constexpr std::array<unsigned, 6> kAlone = {4, 8, 9, 10, 11, 14}; // the instruction isn't executed
    return std::ranges::find(kAlone, *exception_) != kAlone.end() ? taken : taken + cycles;
  }
  const bool counted = (opcode & 0xF0F8) == 0x50C8 && reg.d[opcode & 7U] != data[opcode & 7U];
  return counted ? cycles + devices::kScc68070LoopCycles : cycles;
}

Machine& board(const Moira& cpu) { return static_cast<const Processor&>(cpu).machine_; }
Processor& processor(Moira& cpu) { return static_cast<Processor&>(cpu); }

std::uint8_t Moira::read8(std::uint32_t address) const {
  const bool odd = (address & 1) != 0;
  const std::uint16_t word = board(*this).bus_read(address, odd ? 0x00FF : 0xFF00);
  return static_cast<std::uint8_t>(odd ? word & 0xFF : word >> 8);
}
std::uint16_t Moira::read16(std::uint32_t address) const { return board(*this).bus_read(address, 0xFFFF); }
std::uint32_t Moira::read32(std::uint32_t address) const {
  const std::uint32_t high = read16(address);
  return (high << 16) | read16(address + 2);
}
void Moira::write8(std::uint32_t address, std::uint8_t value) const {
  // a byte goes out on both halves of the bus
  board(*this).bus_write(address, static_cast<std::uint16_t>((value << 8) | value),
                         (address & 1) != 0 ? 0x00FF : 0xFF00);
}
void Moira::write16(std::uint32_t address, std::uint16_t value) const {
  board(*this).bus_write(address, value, 0xFFFF);
}
void Moira::write32(std::uint32_t address, std::uint32_t value) const {
  write16(address, static_cast<std::uint16_t>(value >> 16));
  write16(address + 2, static_cast<std::uint16_t>(value & 0xFFFF));
}
std::uint16_t Moira::read16Dasm(std::uint32_t address) const {
  return static_cast<std::uint16_t>((board(*this).peek(address) << 8) | board(*this).peek(address + 1));
}
IrqMode Moira::readIrqVector(std::uint8_t level, std::uint8_t* vector) const {
  return board(*this).acknowledge(level, vector);
}
void Moira::willAccessBus(std::uint32_t address, Size size, bool /*write*/) {
  processor(*this).note_access(address, static_cast<int>(size));
}
void Moira::didExecute(M68kException /*exception*/, std::uint16_t vector) { processor(*this).note_exception(vector); }
void Moira::willInterrupt(std::uint8_t /*level*/) { processor(*this).note_interrupt(); }

#define VITRINE_MOIRA_HOST_READ16_DASM
#define VITRINE_MOIRA_HOST_READ_IRQ_VECTOR
#define VITRINE_MOIRA_HOST_WILL_ACCESS_BUS
#define VITRINE_MOIRA_HOST_DID_EXECUTE_EXCEPTION
#define VITRINE_MOIRA_HOST_WILL_INTERRUPT
#include "moira_hooks.h"

class CdiFactory final : public CoreFactory {
public:
  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"cdi",
                                "",
                                "CD-i",
                                "Philips CD-i",
                                "Ryan Holtz, Vincent Halver, Vitrine contributors",
                                "Philips' player of 1991 for discs with pictures, sound and programs, made to stand "
                                "beside the television.",
                                "Philips",
                                1991};
    return kInfo;
  }

  [[nodiscard]] std::span<const ModelParts> parts() const override {
    static const std::vector<ModelParts> kParts = [] {
      std::vector<ModelParts> parts;
      for (const Model& model : kModels) {
        parts.push_back({model.value,
                         model.is_ntsc ? "Philips SCC68070 (68000), 15.1 MHz" : "Philips SCC68070 (68000), 15 MHz",
                         "Motorola MCD212, two planes of 384 or 768 dots", "CD audio, ADPCM",
                         "1024K for pictures and programs, 512K more, 8K kept by a battery", "compact disc"});
      }
      return parts;
    }();
    return kParts;
  }

  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    return model_presets(sync_schema(), "model", "");
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      std::vector<SettingOption> models;
      for (const Model& model : kModels) {
        models.push_back({model.value, model.name});
      }
      schema.add_enum("model", "Model", "Discs run in both. The American one shows fewer lines, more often.",
                      kModels.front().value, std::move(models));
      schema.add_string("clock_start", "Clock start",
                        "The date and time the player's clock starts at, as YYYY-MM-DD HH:MM:SS.",
                        "1992-01-01 12:00:00");
      return schema;
    }();
    return kSync;
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      schema.add_int("volume", "Volume", "", 75, 0, 100);
      return schema;
    }();
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = [] {
      std::vector<FirmwareRequirement> list;
      for (const Model& model : kModels) {
        list.push_back({model.rom,
                        std::string(model.name) + ": the player's ROM",
                        list.empty(),
                        {{model.sha1, kRomSize, model.rom_name}}});
      }
      return list;
    }();
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override {
    return {{"P1 Up", "Up, Pad1 Up, Pad1 LStickUp"},         {"P1 Down", "Down, Pad1 Down, Pad1 LStickDown"},
            {"P1 Left", "Left, Pad1 Left, Pad1 LStickLeft"}, {"P1 Right", "Right, Pad1 Right, Pad1 LStickRight"},
            {"P1 Button 1", "Z, Mouse Left, Pad1 A"},        {"P1 Button 2", "X, Mouse Right, Pad1 B"}};
  }

  std::unique_ptr<emu::Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Machine>(find_model(params.sync_settings.get_string("model")), params);
  }
};

} // namespace cdi

const emu::CoreFactory& cdi_factory() {
  static const cdi::CdiFactory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
