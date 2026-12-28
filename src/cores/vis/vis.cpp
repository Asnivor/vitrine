// SPDX-License-Identifier: GPL-3.0-or-later AND BSD-3-Clause
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0 src/mame/trs/vis.cpp, copyright-holders Carl

// Tandy's Video Information System of 1992, sold as the Memorex VIS: a PC AT without its keyboard and disks, for the
// television, with Microsoft's Modular Windows in its ROM. The parts are those of Tandy's block diagram (B000492).
//
//   000000h  640K of RAM; A0000h the video memory; D8000h the ROM's end
//   100000h  384K of RAM
//   300000h  the whole ROM, 1M
//
// The processor has 22 address lines, so all of it repeats every 4M. See docs/vis.md.
//
// Time is in ticks that the clocks of the processor, the television and the disc divide.

#include "cores/vis/vis.h"

#include "cores/shared/disc_slot.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/slot_bay.h"
#include "cores/shared/x86_debug.h"
#include "cores/vis/pcm.h"
#include "devices/cpu/i80286/i80286.h"
#include "devices/io/i8042/i8042.h"
#include "devices/io/i8237/i8237.h"
#include "devices/io/i8253/i8253.h"
#include "devices/io/i8259/i8259.h"
#include "devices/sound/ymopl/ymopl.h"
#include "devices/storage/memory_card/ds6417/ds6417.h"
#include "devices/storage/optical/mitsumi_cd/mitsumi_cd.h"
#include "devices/video/ega_vga/ega_vga.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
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
namespace vis {
namespace {

using namespace vitrine::emu;

constexpr std::int64_t kTicksPerSecond = 11'025'000'000;
constexpr int kCpuHz = 12'500'000;
constexpr std::int64_t kCpuTicks = kTicksPerSecond / kCpuHz;
constexpr std::int64_t kMicrosecond = kTicksPerSecond / 1'000'000;
constexpr std::int64_t kSampleTicks = kTicksPerSecond / 44'100;
constexpr std::int64_t kDotTicks = 385;     // 28.636 MHz
constexpr std::int64_t kSlowDotTicks = 440; // 25.057 MHz
constexpr std::int64_t kTimerTicks = 9240;  // 1.193 MHz
constexpr std::int64_t kSoundTicks = 3080;  // 3.580 MHz
constexpr int kSoundHz = 3'579'545;
constexpr int kOplMultiplier = 4;
constexpr std::int64_t kSlowStep = 50 * kMicrosecond;
constexpr std::int64_t kShortestFrame = kTicksPerSecond / 125;
constexpr std::int64_t kLongestFrame = kTicksPerSecond / 25; // the synthesizer has room for 2048 samples

constexpr std::uint32_t kAddressMask = 0x3FFFFF;
constexpr std::uint32_t kPageMask = 0xFFF;
constexpr std::uint32_t kLowEnd = 0xA0000;
constexpr std::uint32_t kVideoEnd = 0xC0000;
constexpr std::uint32_t kRomStart = 0xD8000;
constexpr std::uint32_t kExtended = 0x100000;
constexpr std::uint32_t kExtendedEnd = 0x160000;
constexpr std::uint32_t kWholeRom = 0x300000;
constexpr std::uint32_t kA20 = 0x100000;
constexpr std::size_t kBankSize = 0x80000;
constexpr std::uint8_t kOpenBus = 0xFF;

// Not measured: the ordinary cycles of cards on such a board.
constexpr int kVideoWaits = 3;
constexpr int kPortWaits = 4;

// Interrupts.
constexpr int kTimerLine = 0;
constexpr int kKeyboardLine = 1;
constexpr int kSecondLine = 2;
constexpr int kPadLine = 3;
constexpr int kDiscLine = 5;
constexpr int kSoundLine = 7;
constexpr int kVerticalLine = 1; // of the second controller, as is the mouse's
// The second DMA controller's channels.
constexpr int kDiscChannel = 1;
constexpr int kSoundChannel = 3;

class Machine;
using Processor = devices::I80286<Machine>;

class Machine final : public MachineBase {
public:
  explicit Machine(const CoreCreateParams& params)
      : MachineBase("VIS", kSoundHz, kSoundHz / 60), rom_(load_rom(params)),
        disc_slot_("cdrom", "Disc",
                   [this](const devices::optical::CdImage* disc, bool restored) { drive_.insert(disc, restored); }) {
    constexpr std::array<const char*, 10> kNames = {"P1 Down", "P1 1", "P1 A",    "P1 2",  "P1 4",
                                                    "P1 B",    "P1 3", "P1 Left", "P1 Up", "P1 Right"};
    for (std::size_t bit = 0; bit < kNames.size(); ++bit) {
      buttons_[bit] = controller_.add_button(kNames[bit], "Player 1");
    }
    add_power_buttons();
    bay_.attach(disc_slot_);
    add_domain(ram_domain_);
    add_domain(bus_);
    add_domain(video_domain_);
    add_domain(card_domain_);
    offer<MediaBay>(bay_);
    offer<SaveRam>(kept_);
    offer_debugger(debug_);
    put_settings(params.settings);
    power_on();
  }

  // ---- emu::Core ----
  [[nodiscard]] Rational refresh_rate() const override {
    // The television's: 60 000/1001 fields.
    return {60'000, 1001};
  }

  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_frame(input);
    sample(input);
    frame_start_ = now();
    const std::uint32_t field = video_.fields();
    while (true) {
      const std::int64_t elapsed = now() - frame_start_;
      if ((video_.fields() != field && elapsed >= kShortestFrame) || elapsed >= kLongestFrame) {
        break;
      }
      run_to_event();
    }
    run_sound();
    // Whole clocks of the sound: the rest is the next frame's.
    const auto length = static_cast<int>((now() - sound_start_) / kSoundTicks);
    opl_.run_to(length, synth_);
    opl_.end_frame(length);
    sound_start_ += length * kSoundTicks;
    advance_clock(length);
    return end_frame(flags, length);
  }

  [[nodiscard]] VideoView video() const override { return video_.video(); }

  void put_settings(const SettingsValues& settings) override {
    constexpr int kFull = 75;
    const auto volume = static_cast<int>(settings.get_int("volume"));
    constexpr int kOplGain = 128;
    opl_.set_gain(kOplGain * volume / kFull, kOplGain * volume / kFull);
    volume_ = volume * 256 / kFull;
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("vis", 1, [&] {
      disc_slot_.sync_state(archive);
      archive.sync_array("ram", std::span(ram_));
      video_.sync_state(archive);
      dma_.sync_state(archive);
      wide_dma_.sync_state(archive);
      timer_.sync_state(archive);
      pic_.sync_state(archive);
      slave_pic_.sync_state(archive);
      keyboard_.sync_state(archive);
      drive_.sync_state(archive);
      card_.sync_state(archive);
      pcm_.sync_state(archive);
      opl_.sync_state(archive);
      archive.sync_array("pages", std::span(pages_));
      archive.sync("port_b", port_b_);
      archive.sync("system_port", system_port_);
      archive.sync("refresh", refresh_);
      archive.sync("a20", a20_);
      archive.sync("board_index", board_index_);
      archive.sync_array("board", std::span(board_));
      archive.sync("mouse_line", mouse_line_);
      archive.sync("pad", pad_);
      archive.sync("pad_status", pad_status_);
      archive.sync("second_pad", second_pad_);
      archive.sync("pad_line", pad_line_);
      archive.sync("card_control", card_control_);
      archive.sync("card_value", card_value_);
      archive.sync("card_bits", card_bits_);
      archive.sync("reset_due", reset_due_);
      archive.sync("timer_time", timer_time_);
      archive.sync("timer_event", timer_event_);
      archive.sync("slow_time", slow_time_);
      archive.sync("video_event", video_event_);
      archive.sync("next_event", next_event_);
      archive.sync("sound_start", sound_start_);
      archive.sync("frame_start", frame_start_);
      archive.sync("disc_frame", disc_frame_);
      archive.sync("disc_sample", disc_sample_);
      archive.sync("left", left_);
      archive.sync("right", right_);
      archive.sync("disc_left", disc_left_);
      archive.sync("disc_right", disc_right_);
      cpu_.sync_state(archive); // after the A20 gate, for its pages
    });
    if (archive.is_reading()) {
      cpu_.flush_pages();
    }
  }

  // ---- the processor's bus ----
  devices::X86Page page(std::uint32_t address) {
    address = gated(address) & ~kPageMask;
    if (std::uint8_t* memory = ram_at(address)) {
      return {memory, memory, 0};
    }
    return {rom_at(address), nullptr, 0};
  }
  std::uint8_t read8(std::uint32_t address) {
    address = gated(address);
    if (is_video(address)) {
      cpu_.stall(kVideoWaits);
      video_.run_to(now());
      return video_.answers(address) ? video_.read_memory(address) : kOpenBus;
    }
    return peek(address);
  }
  std::uint16_t read16(std::uint32_t address) {
    const std::uint8_t low = read8(address);
    return static_cast<std::uint16_t>(low | read8(address + 1) << 8);
  }
  std::uint32_t read32(std::uint32_t address) {
    const std::uint32_t low = read16(address);
    return low | static_cast<std::uint32_t>(read16(address + 2)) << 16;
  }
  void write8(std::uint32_t address, std::uint8_t value) {
    address = gated(address);
    if (is_video(address)) {
      cpu_.stall(kVideoWaits);
      video_.run_to(now());
      if (video_.answers(address)) {
        video_.write_memory(address, value);
      }
    } else if (std::uint8_t* memory = ram_at(address)) {
      *memory = value;
    }
  }
  void write16(std::uint32_t address, std::uint16_t value) {
    write8(address, static_cast<std::uint8_t>(value));
    write8(address + 1, static_cast<std::uint8_t>(value >> 8));
  }
  void write32(std::uint32_t address, std::uint32_t value) {
    write16(address, static_cast<std::uint16_t>(value));
    write16(address + 2, static_cast<std::uint16_t>(value >> 16));
  }
  std::uint8_t in8(std::uint16_t port) {
    cpu_.stall(kPortWaits);
    const std::uint8_t value = read_port(port);
    after_access();
    return value;
  }
  std::uint16_t in16(std::uint16_t port) {
    if ((port & 0x3FE) == kPadPort) {
      cpu_.stall(kPortWaits);
      const std::uint16_t value = read_pad();
      after_access();
      return value;
    }
    const std::uint8_t low = in8(port);
    return static_cast<std::uint16_t>(low | in8(static_cast<std::uint16_t>(port + 1)) << 8);
  }
  std::uint32_t in32(std::uint16_t port) {
    const std::uint32_t low = in16(port);
    return low | static_cast<std::uint32_t>(in16(static_cast<std::uint16_t>(port + 2))) << 16;
  }
  void out8(std::uint16_t port, std::uint8_t value) {
    debug_.port_write(port, value);
    cpu_.stall(kPortWaits);
    write_port(port, value);
    after_access();
  }
  void out16(std::uint16_t port, std::uint16_t value) {
    out8(port, static_cast<std::uint8_t>(value));
    out8(static_cast<std::uint16_t>(port + 1), static_cast<std::uint8_t>(value >> 8));
  }
  void out32(std::uint16_t port, std::uint32_t value) {
    out16(port, static_cast<std::uint16_t>(value));
    out16(static_cast<std::uint16_t>(port + 2), static_cast<std::uint16_t>(value >> 16));
  }
  std::uint8_t interrupt_acknowledge() {
    std::uint8_t vector = 0;
    for (int pulse = 0; pulse < 2; ++pulse) {
      vector = pic_.inta();
      if (pic_.cascade() == kSecondLine) {
        vector = slave_pic_.inta();
      }
    }
    update_requests();
    cpu_.set_intr(pic_.interrupt());
    return vector;
  }
  void shutdown() { reset_due_ = true; }

  // ---- DMA ----
  std::uint8_t dma_memory_read(int channel, std::uint16_t address) {
    return peek(gated(byte_address(channel, address)));
  }
  void dma_memory_write(int channel, std::uint16_t address, std::uint8_t value) {
    if (std::uint8_t* memory = ram_at(gated(byte_address(channel, address)))) {
      *memory = value;
    }
  }
  std::uint8_t dma_device_read(int /*channel*/) { return kOpenBus; } // nothing is on the first controller
  void dma_device_write(int /*channel*/, std::uint8_t /*value*/) {}
  void dma_end(int /*channel*/) {}

  // Without side effects, for the tools. The address has gone through the gate.
  [[nodiscard]] std::uint8_t peek(std::uint32_t address) const {
    address &= kAddressMask;
    if (address < kLowEnd) {
      return ram_[address];
    }
    if (address >= kExtended && address < kExtendedEnd) {
      return ram_[address - kExtended + kLowEnd];
    }
    if (is_video(address)) {
      return video_.answers(address) ? video_.peek_memory(address) : kOpenBus;
    }
    const std::uint8_t* rom = rom_at(address);
    return rom != nullptr ? *rom : kOpenBus;
  }
  void poke(std::uint32_t address, std::uint8_t value) {
    if (std::uint8_t* memory = ram_at(address & kAddressMask)) {
      *memory = value;
    }
  }

private:
  static constexpr int kPadPort = 0x268;

  class SystemBus final : public MemoryDomain {
  public:
    explicit SystemBus(Machine& machine) : machine_(machine) {}
    [[nodiscard]] std::string_view name() const override { return "System Bus"; }
    [[nodiscard]] std::uint64_t size() const override { return kAddressMask + 1ULL; }
    [[nodiscard]] std::uint8_t peek(std::uint64_t address) const override {
      return machine_.peek(static_cast<std::uint32_t>(address));
    }
    void poke(std::uint64_t address, std::uint8_t value) override {
      machine_.poke(static_cast<std::uint32_t>(address), value);
    }

  private:
    Machine& machine_;
  };

  // What the memory card's battery keeps.
  class CardMemory final : public SaveRam {
  public:
    explicit CardMemory(devices::Ds6417& card) : card_(card) {}
    [[nodiscard]] std::string save_ram_name() const override { return "VIS-card"; }
    [[nodiscard]] std::vector<std::uint8_t> save_ram() const override {
      const auto memory = std::as_const(card_).memory();
      return {memory.begin(), memory.end()};
    }
    void load_save_ram(std::span<const std::uint8_t> data) override {
      if (data.size() == devices::Ds6417::kBytes) {
        std::ranges::copy(data, card_.memory().begin());
      }
    }

  private:
    devices::Ds6417& card_;
  };

  struct WideBus {
    Machine& machine;
    [[nodiscard]] std::uint32_t place(int channel, std::uint16_t address) const {
      constexpr std::array<std::size_t, 4> kPages = {15, 11, 9, 10};
      const std::uint32_t page = machine.pages_[kPages[static_cast<std::size_t>(channel)]];
      return machine.gated((page & 0xFE) << 16 | static_cast<std::uint32_t>(address) << 1);
    }
    std::uint16_t dma_memory_read(int channel, std::uint16_t address) {
      const std::uint32_t at = place(channel, address);
      return static_cast<std::uint16_t>(machine.peek(at) | machine.peek(at + 1) << 8);
    }
    void dma_memory_write(int channel, std::uint16_t address, std::uint16_t value) {
      const std::uint32_t at = place(channel, address);
      machine.dma_store(at, static_cast<std::uint8_t>(value));
      machine.dma_store(at + 1, static_cast<std::uint8_t>(value >> 8));
    }
    std::uint16_t dma_device_read(int channel) {
      if (channel != kDiscChannel) {
        return 0xFFFF;
      }
      const std::uint16_t value = machine.drive_.dma_read(machine.now() / kMicrosecond);
      machine.update_dma_requests();
      return value;
    }
    void dma_device_write(int channel, std::uint16_t value) {
      if (channel == kSoundChannel) {
        machine.pcm_.dma_write(value);
        machine.update_dma_requests();
      }
    }
    void dma_end(int /*channel*/) {}
  };

  static std::vector<std::uint8_t> load_rom(const CoreCreateParams& params) {
    std::vector<std::uint8_t> rom;
    for (const char* id : {"vis.rom0", "vis.rom1"}) {
      auto bank = params.firmware ? params.firmware(id) : std::nullopt;
      if (!bank || bank->size() != kBankSize) {
        throw std::runtime_error("The VIS needs both halves of its ROM: see the firmware manager.");
      }
      rom.insert(rom.end(), bank->begin(), bank->end());
    }
    return rom;
  }

  [[nodiscard]] std::int64_t now() const { return static_cast<std::int64_t>(cpu_.cycles()) * kCpuTicks; }

  // ---- memory ----
  [[nodiscard]] std::uint32_t gated(std::uint32_t address) const {
    return (a20_ ? address : address & ~kA20) & kAddressMask;
  }
  [[nodiscard]] static bool is_video(std::uint32_t address) { return address >= kLowEnd && address < kVideoEnd; }
  [[nodiscard]] std::uint8_t* ram_at(std::uint32_t address) {
    if (address < kLowEnd) {
      return &ram_[address];
    }
    return address >= kExtended && address < kExtendedEnd ? &ram_[address - kExtended + kLowEnd] : nullptr;
  }
  [[nodiscard]] const std::uint8_t* rom_at(std::uint32_t address) const {
    if (address >= kWholeRom) {
      return &rom_[address - kWholeRom];
    }
    return address >= kRomStart && address < kExtended ? &rom_[address] : nullptr;
  }
  [[nodiscard]] std::uint32_t byte_address(int channel, std::uint16_t address) const {
    constexpr std::array<std::size_t, 4> kPages = {7, 3, 1, 2};
    return static_cast<std::uint32_t>(pages_[kPages[static_cast<std::size_t>(channel)]]) << 16 | address;
  }
  void dma_store(std::uint32_t address, std::uint8_t value) {
    address &= kAddressMask;
    if (is_video(address)) {
      if (video_.answers(address)) {
        video_.write_memory(address, value);
      }
    } else if (std::uint8_t* memory = ram_at(address)) {
      *memory = value;
    }
  }
  void update_a20() {
    const bool open = keyboard_.a20() || (system_port_ & 0x02) != 0;
    if (open != a20_) {
      a20_ = open;
      cpu_.flush_pages();
    }
  }

  // ---- power and reset ----
  void power_on() override {
    ram_.fill(0);
    video_.clear_memory();
    keyboard_.reset();
    reset_line();
  }
  void reset_line() override {
    dma_.reset();
    wide_dma_.reset();
    pic_.reset();
    slave_pic_.reset();
    timer_.reset();
    timer_.gate(0, true);
    timer_.gate(1, true);
    video_.reset(now());
    drive_.reset(now() / kMicrosecond);
    card_.set_reset(false);
    pcm_.reset();
    opl_.reset();
    pages_.fill(0);
    board_.fill(0);
    board_index_ = 0;
    port_b_ = system_port_ = 0;
    pad_status_ = 0;
    second_pad_ = pad_line_ = mouse_line_ = false;
    card_control_ = card_value_ = 0;
    card_bits_ = 0;
    timer_time_ = timer_event_ = slow_time_ = video_event_ = next_event_ = now();
    restart_processor();
  }
  void restart_processor() {
    reset_due_ = false;
    cpu_.reset();
    a20_ = keyboard_.a20() || (system_port_ & 0x02) != 0;
    cpu_.flush_pages();
    cpu_.set_intr(false);
  }

  // ---- the hand control ----
  void sample(const InputFrame& input) {
    unsigned held = 0;
    for (std::size_t bit = 0; bit < buttons_.size(); ++bit) {
      held |= input.pressed(buttons_[bit]) ? 1U << bit : 0U;
    }
    if (held != pad_) {
      constexpr std::uint8_t kMoved = 0x80;
      pad_ = static_cast<std::uint16_t>(held);
      pad_status_ = kMoved;
      second_pad_ = false;
      pad_line_ = true;
      update_requests();
      cpu_.set_intr(pic_.interrupt());
    }
  }
  // The first control's word, then the second's, which says that there is none.
  std::uint16_t read_pad() {
    constexpr std::uint16_t kNoPad = 0x0400;
    polled_ = true;
    const std::uint16_t value = second_pad_ ? kNoPad : pad_;
    if (!second_pad_) {
      pad_status_ = 0;
    }
    second_pad_ = !second_pad_;
    pad_line_ = false;
    update_requests();
    return value;
  }

  // ---- the memory card ----
  // The controller moves a byte's bits at each look at its busy bit, or the program moves the lines itself.
  static constexpr int kCardShift = 0x10;
  static constexpr int kCardReads = 0x08;
  std::uint8_t read_card_control() {
    constexpr std::uint8_t kBusy = 0x80;
    if ((card_control_ & kCardShift) == 0) {
      return card_control_;
    }
    if (card_bits_ == 8) {
      return card_control_;
    }
    if ((card_control_ & kCardReads) != 0) {
      card_.set_clock(true);
      card_.set_clock(false);
      card_value_ = static_cast<std::uint8_t>(card_value_ >> 1 | (card_.data() ? 0x80 : 0));
    } else {
      card_.set_clock(false);
      card_.set_data((card_value_ & 1) != 0);
      card_.set_clock(true);
      card_value_ >>= 1;
    }
    ++card_bits_;
    return card_control_ | kBusy;
  }
  void write_card_control(std::uint8_t value) {
    if ((value & kCardShift) == 0 && (card_control_ & kCardShift) == 0) {
      card_.set_data((value & 2) != 0);
      card_.set_clock((value & 1) != 0);
      card_.set_reset((value & 4) == 0);
    }
    card_control_ = value & 0x7F; // the top bit is the busy one
    card_bits_ = (value & kCardReads) != 0 ? 0 : 8;
  }

  // ---- ports ----
  std::uint8_t read_port(int port) {
    port &= 0x3FF;
    if (port >= 0x3B0 && port < 0x3E0) {
      video_.run_to(now());
      const std::uint8_t value = video_.read_port(port);
      update_requests();
      return value;
    }
    if (port >= 0x220 && port < 0x230) {
      run_sound();
      const std::uint8_t value = pcm_.read(port & 15);
      update_requests();
      return value;
    }
    if (port >= 0x388 && port < 0x38C) {
      opl_.run_to(sound_time(), synth_);
      return opl_.read(port & 3);
    }
    switch (port) {
    case 0x23E:
      return 0xDE; // Microsoft's InPort mouse says so
    case 0x23C:
    case 0x23D:
    case 0x23F:
      return 0;
    case kPadPort:
      return static_cast<std::uint8_t>(read_pad());
    case 0x26A:
      return pad_status_;
    case 0x269:
    case 0x26B:
      return 0;
    case 0x310:
    case 0x311: {
      const std::uint8_t value = drive_.read(port & 1, now() / kMicrosecond);
      update_dma_requests();
      update_requests();
      return value;
    }
    case 0x318:
      card_bits_ = 0;
      return card_value_;
    case 0x31A:
      return read_card_control();
    default:
      return port < 0x100 ? read_board_port(port) : kOpenBus;
    }
  }

  void write_port(int port, std::uint8_t value) {
    port &= 0x3FF;
    if (port >= 0x3B0 && port < 0x3E0) {
      video_.run_to(now());
      video_.write_port(port, value);
      video_event_ = std::max(video_.next_event(), now() + 1);
      schedule();
    } else if (port >= 0x220 && port < 0x230) {
      run_sound();
      pcm_.write(port & 15, value, now());
      put_sound(now());
      update_dma_requests();
    } else if (port >= 0x388 && port < 0x38C) {
      opl_.run_to(sound_time(), synth_);
      opl_.write(port & 3, value);
    } else if (port == 0x23D) {
      constexpr std::uint8_t kLineOff = 0x10;
      constexpr std::uint8_t kLineOn = 0x16;
      mouse_line_ = value == kLineOn || (mouse_line_ && value != kLineOff);
    } else if (port == 0x310 || port == 0x311) {
      drive_.write(port & 1, value, now() / kMicrosecond);
      update_dma_requests();
    } else if (port == 0x318) {
      card_bits_ = 0;
      card_value_ = value;
    } else if (port == 0x31A) {
      write_card_control(value);
    } else if (port < 0x100) {
      write_board_port(port, value);
    }
    update_requests();
    schedule();
  }

  std::uint8_t read_board_port(int port) {
    if (port < 0x20) {
      return dma_.read(port & 15);
    }
    if (port == 0x26 || port == 0x27) {
      return port == 0x27 ? board_[board_index_] : std::uint8_t{0};
    }
    if (port < 0x40) {
      return pic_.read(port & 1);
    }
    if (port < 0x60) {
      run_timer();
      return timer_.read(port & 3);
    }
    switch (port) {
    case 0x61:
      run_timer();
      return static_cast<std::uint8_t>((port_b_ & 0x0F) | (refresh_ ? 0x10 : 0) | (timer_.output(2) ? 0x20 : 0));
    case 0x60:
    case 0x64: {
      run_slow_chips();
      const std::uint8_t value = port == 0x60 ? keyboard_.read_data() : keyboard_.read_status();
      update_requests();
      return value;
    }
    case 0x6A:
      return 0x40; // not known what for
    case 0x92:
      return system_port_;
    default:
      break;
    }
    if (port >= 0x80 && port < 0xA0) {
      return pages_[static_cast<std::size_t>(port & 15)];
    }
    if (port >= 0xA0 && port < 0xC0) {
      return slave_pic_.read(port & 1);
    }
    return port >= 0xC0 && port < 0xE0 ? wide_dma_.read(port >> 1 & 15) : kOpenBus;
  }

  void write_board_port(int port, std::uint8_t value) {
    if (port < 0x20) {
      dma_.write(port & 15, value);
    } else if (port == 0x26) {
      board_index_ = value & 15;
    } else if (port == 0x27) {
      board_[board_index_] = value;
    } else if (port < 0x40) {
      pic_.write(port & 1, value);
    } else if (port < 0x60) {
      run_timer();
      timer_.write(port & 3, value, true);
      timer_event_ = timer_time_;
      pic_.set_request(kTimerLine, timer_.output(0));
    } else if (port == 0x61) {
      run_timer();
      port_b_ = value;
      timer_.gate(2, (value & 1) != 0);
      timer_event_ = timer_time_;
    } else if (port == 0x60 || port == 0x64) {
      run_slow_chips();
      if (port == 0x60) {
        keyboard_.write_data(value);
      } else {
        keyboard_.write_command(value);
      }
      run_slow_chips();
    } else if (port == 0x92) {
      reset_due_ = reset_due_ || (value & ~system_port_ & 1) != 0;
      system_port_ = value;
      update_a20();
    } else if (port >= 0x80 && port < 0xA0) {
      pages_[static_cast<std::size_t>(port & 15)] = value;
    } else if (port >= 0xA0 && port < 0xC0) {
      slave_pic_.write(port & 1, value);
    } else if (port >= 0xC0 && port < 0xE0) {
      wide_dma_.write(port >> 1 & 15, value);
    }
  }

  // ---- time ----
  void after_access() { cpu_.set_intr(pic_.interrupt()); }

  void schedule() {
    next_event_ = std::min({timer_event_, slow_time_ + kSlowStep, video_event_, pcm_.next_event()});
    if (drive_.next_event() != devices::MitsumiCd::kNever) {
      next_event_ = std::min(next_event_, (drive_.next_event() + 1) * kMicrosecond);
    }
    if (dma_.active() || wide_dma_.active()) {
      next_event_ = std::min(next_event_, now() + 1);
    }
  }

  void run_to_event() {
    while (now() < next_event_) {
      if (cpu_.halted() && !pic_.interrupt()) {
        cpu_.skip_to(static_cast<std::uint64_t>(next_event_ / kCpuTicks) + 1);
        break;
      }
      debug_.instruction(false);
      cpu_.step();
      if (reset_due_) {
        restart_processor();
      }
    }
    run_timer();
    if (slow_time_ + kSlowStep <= now()) {
      run_slow_chips();
    }
    if (video_event_ <= now()) {
      video_.run_to(now());
      video_event_ = std::max(video_.next_event(), now() + 1);
    }
    run_sound();
    update_dma_requests();
    if (dma_.active() || wide_dma_.active()) {
      run_dma();
    }
    update_requests();
    cpu_.set_intr(pic_.interrupt());
    schedule();
  }

  void run_timer() {
    const std::int64_t end = now();
    while (timer_time_ <= end) {
      const std::int64_t due = (end - timer_time_) / kTimerTicks + 1;
      const auto quiet = static_cast<int>(std::min<std::int64_t>(due, quiet_clocks()));
      if (quiet > 0) {
        for (int channel = 0; channel < 3; ++channel) {
          timer_.skip(channel, quiet);
        }
        timer_time_ += quiet * kTimerTicks;
        continue;
      }
      timer_time_ += kTimerTicks;
      const bool refreshing = timer_.output(1);
      for (int channel = 0; channel < 3; ++channel) {
        (void)timer_.clock(channel);
      }
      refresh_ = refresh_ != (!refreshing && timer_.output(1));
      pic_.set_request(kTimerLine, timer_.output(0));
    }
    timer_event_ = timer_time_ + quiet_clocks() * kTimerTicks;
  }
  [[nodiscard]] int quiet_clocks() const {
    return std::min({timer_.quiet_clocks(0), timer_.quiet_clocks(1), timer_.quiet_clocks(2)});
  }

  void run_slow_chips() {
    if (const std::int64_t microseconds = (now() - slow_time_) / kMicrosecond; microseconds > 0) {
      keyboard_.advance(static_cast<int>(microseconds));
      slow_time_ += microseconds * kMicrosecond;
    }
    reset_due_ = reset_due_ || keyboard_.take_reset();
    update_a20();
  }

  void update_dma_requests() {
    wide_dma_.set_dreq(kDiscChannel, drive_.data_request());
    wide_dma_.set_dreq(kSoundChannel, pcm_.data_request());
  }

  // A controller takes the bus between two instructions, and the processor waits for it.
  void run_dma() {
    constexpr int kMostClocks = 1000;
    constexpr int kCpuClocksPerClock = 3; // of a controller at about 4 MHz
    int clocks = 0;
    const auto serve = [&clocks](auto& controller, auto& host) {
      while (controller.active() && clocks < kMostClocks) {
        controller.set_hlda(controller.hrq());
        controller.clock(host);
        ++clocks;
        if (!controller.hrq()) {
          break;
        }
      }
      controller.set_hlda(false);
    };
    serve(dma_, *this);
    WideBus wide{*this};
    serve(wide_dma_, wide);
    cpu_.stall(clocks * kCpuClocksPerClock);
  }

  void update_requests() {
    pic_.set_request(kKeyboardLine, keyboard_.keyboard_interrupt());
    pic_.set_request(kPadLine, pad_line_);
    pic_.set_request(kDiscLine, drive_.interrupt());
    pic_.set_request(kSoundLine, pcm_.interrupt());
    slave_pic_.set_request(kVerticalLine, video_.interrupt() || mouse_line_);
    pic_.set_request(kSecondLine, slave_pic_.interrupt());
  }

  // ---- sound ----
  [[nodiscard]] int sound_time() const { return static_cast<int>((now() - sound_start_) / kSoundTicks); }

  // The samples and the disc, each at its own times.
  void run_sound() {
    const std::int64_t end = now();
    while (true) {
      std::int64_t disc = devices::MitsumiCd::kNever;
      if (drive_.next_event() != devices::MitsumiCd::kNever) {
        disc = drive_.next_event() * kMicrosecond;
      }
      const std::int64_t time = std::min({end, pcm_.next_event(), disc});
      mix_disc(time);
      if (time == end && pcm_.next_event() > end && disc > end) {
        break;
      }
      if (disc <= time) {
        drive_.run_to(time / kMicrosecond);
        if (drive_.audio_frames() != disc_frame_) {
          disc_frame_ = drive_.audio_frames();
          disc_sample_ = 0;
        }
      }
      if (pcm_.next_event() <= time) {
        pcm_.step();
        put_sound(time);
        update_dma_requests();
        serve_samples();
      }
    }
  }
  // A sample's word has to come before the next is due: the controller gets the bus at once.
  void serve_samples() {
    if (wide_dma_.active() && pcm_.data_request()) {
      run_dma();
    }
  }

  void mix_disc(std::int64_t time) {
    const std::span<const std::int16_t> samples = drive_.audio();
    if (samples.empty()) {
      if (disc_left_ != 0 || disc_right_ != 0) {
        disc_left_ = disc_right_ = 0;
        put_sound(time);
      }
      return;
    }
    const std::int64_t start = drive_.audio_start() * kMicrosecond;
    while (disc_sample_ < devices::MitsumiCd::kSamplesPerFrame) {
      const std::int64_t at = start + disc_sample_ * kSampleTicks;
      if (at > time) {
        break;
      }
      const auto pair = static_cast<std::size_t>(disc_sample_) * 2;
      disc_left_ = samples[pair];
      disc_right_ = samples[pair + 1];
      put_sound(at);
      ++disc_sample_;
    }
  }

  void put_sound(std::int64_t time) {
    constexpr int kLevel = 112; // of 256: two of them together stay below the most
    const std::array<int, 2> pcm = pcm_.output();
    const auto level = [this](int value) { return value * kLevel / 256 * volume_ / 256; };
    const int left = level(pcm[0] + disc_left_);
    const int right = level(pcm[1] + disc_right_);
    if (left != left_ || right != right_) {
      const std::int64_t place = std::max<std::int64_t>(time - sound_start_, 0) / kSoundTicks;
      synth_.add_delta(static_cast<std::uint32_t>(place), left - left_, right - right_);
      left_ = left;
      right_ = right;
    }
  }

  static devices::EgaVga::Config video_config() {
    devices::EgaVga::Config config;
    config.kind = devices::EgaVga::Kind::kTandyVis;
    config.memory = 0x40000;
    config.dot_ticks.fill(kDotTicks);
    config.dot_ticks[0] = kSlowDotTicks;
    return config;
  }

  std::vector<std::uint8_t> rom_;
  std::array<std::uint8_t, 0x100000> ram_{};
  devices::EgaVga video_{video_config()};
  devices::I8237A<> dma_;
  devices::I8237A<std::uint16_t> wide_dma_;
  devices::I8253 timer_{devices::I8253::Part::k8254};
  devices::I8259 pic_{true};
  devices::I8259 slave_pic_{false};
  devices::I8042 keyboard_;
  devices::MitsumiCd drive_;
  devices::Ds6417 card_;
  Pcm pcm_{kSampleTicks};
  devices::YmOpl opl_{devices::YmOpl::Kind::kOpl3, kOplMultiplier};

  std::array<std::uint8_t, 16> pages_{};
  std::array<std::uint8_t, 16> board_{}; // the system chip's own registers
  std::uint8_t board_index_ = 0;
  std::uint8_t port_b_ = 0;
  std::uint8_t system_port_ = 0;
  bool refresh_ = false;
  bool a20_ = true;
  bool reset_due_ = false;
  bool mouse_line_ = false;

  std::array<std::size_t, 10> buttons_{};
  std::uint16_t pad_ = 0;
  std::uint8_t pad_status_ = 0;
  bool second_pad_ = false; // is the next to be read
  bool pad_line_ = false;

  std::uint8_t card_control_ = 0;
  std::uint8_t card_value_ = 0;
  int card_bits_ = 0;

  std::int64_t timer_time_ = 0;
  std::int64_t timer_event_ = 0;
  std::int64_t slow_time_ = 0;
  std::int64_t video_event_ = 0;
  std::int64_t next_event_ = 0;
  std::int64_t frame_start_ = 0;
  std::int64_t sound_start_ = 0;

  std::uint32_t disc_frame_ = 0;
  int disc_sample_ = 0;
  int disc_left_ = 0;
  int disc_right_ = 0;
  int left_ = 0;
  int right_ = 0;
  int volume_ = 256;

  Processor cpu_{*this};

  DiscSlot disc_slot_;
  SlotBay bay_;
  CardMemory kept_{card_};
  X86Debug<Processor> debug_{cpu_, [this](std::uint32_t address) { return peek(address); }, devices::X86Isa::k80286,
                             "80286"};
  SystemBus bus_{*this};
  ByteSpanDomain ram_domain_{"RAM", std::span<std::uint8_t>(ram_)};
  ByteSpanDomain video_domain_{"Video RAM", std::span<std::uint8_t>(video_.memory())};
  ByteSpanDomain card_domain_{"Memory card", card_.memory()};
};

class VisFactory final : public CoreFactory {
public:
  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"vis",
                                "",
                                "VIS",
                                "Tandy Video Information System",
                                "Carl, Vitrine contributors",
                                "Tandy's player of 1992 for discs with pictures, sound and programs, sold as the "
                                "Memorex VIS: a PC for the television, with Microsoft's Modular Windows.",
                                "Tandy",
                                1992};
    return kInfo;
  }

  [[nodiscard]] std::span<const ModelParts> parts() const override {
    static const std::vector<ModelParts> kParts = {{"", "Intel 80286, 12.5 MHz", "Tandy's VGA for the television",
                                                    "Yamaha YMF262, 16-bit samples, CD audio",
                                                    "1M, 256K for the picture, 32K on a memory card", "compact disc"}};
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync;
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
    static const std::vector<FirmwareRequirement> kFirmware = {
        {"vis.rom0",
         "VIS ROM, first half: Modular Windows",
         true,
         {{"04260ef1e65e482c9c49d25ace40e22487d6aab9", kBankSize, "p513bk0b.bin"}}},
        {"vis.rom1",
         "VIS ROM, second half: Modular Windows and the BIOS",
         true,
         {{"a0262109e10a07a11eca43371be9978fff060bc5", kBankSize, "p513bk1b.bin"}}}};
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override {
    return {{"P1 Up", "Up, Pad1 Up, Pad1 LStickUp"},
            {"P1 Down", "Down, Pad1 Down, Pad1 LStickDown"},
            {"P1 Left", "Left, Pad1 Left, Pad1 LStickLeft"},
            {"P1 Right", "Right, Pad1 Right, Pad1 LStickRight"},
            {"P1 A", "Z, Return, Pad1 A"},
            {"P1 B", "X, Pad1 B"},
            {"P1 1", "1, Pad1 X"},
            {"P1 2", "2, Pad1 Y"},
            {"P1 3", "3, Pad1 LB"},
            {"P1 4", "4, Pad1 RB"}};
  }

  std::unique_ptr<emu::Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Machine>(params);
  }
};

} // namespace
} // namespace vis

const emu::CoreFactory& vis_factory() {
  static const vis::VisFactory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
