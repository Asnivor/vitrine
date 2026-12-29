// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Grgo Ružičanin and funacan contributors
// Copyright (c) 2026 ACR-GD
// Derived from: Funacan @ 7517ca0727 src/bus/bus.{h,cpp}, src/sound/apu.{h,cpp}, src/joypad.h, src/timing.h
// Modifications: Copyright (C) 2026 Vitrine contributors

// Funtech's Super A'Can of 1995, sold in Taiwan. A 68000 with 64K:
//
//   000000h  the cartridge's first ROM, 2M; the console's own 4K before it until the program has been let in
//   200000h  its second
//   E80000h  the sound processor's 64K
//   E90000h  the UM6619: the two processors' messages, the timer, the memories' switches, two transfers
//   EB0D00h  the cartridge's UM6650, which lets it in
//   EC0000h  the cartridge's 32K with a battery, on odd addresses
//   F00000h  the UM6618: its registers, at F00200h its colours, at F40000h its 128K
//   F80000h  the console's ROM again, and the cartridge's second
//   FC0000h  the RAM, four times
//
// and in the UM6619 a 65C02 with the sampler, which reads the controllers too. Time is in the 68000's clocks. See
// docs/supracan.md.

#include "cores/supracan/supracan.h"

#include "Moira.h"
#include "common/sha1.h"
#include "cores/shared/cartridge_batteries.h"
#include "cores/shared/m68000_debug.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/slot_bay.h"
#include "cores/supracan/lockout.h"
#include "devices/cpu/m6502/m6502.h"
#include "devices/sound/um6619/um6619_sampler.h"
#include "devices/storage/cartridge/super_acan/super_acan_cartridge.h"
#include "devices/video/um6618/um6618.h"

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
namespace acan {

using namespace emu;
using devices::Um6618;
using devices::Um6619Sampler;

constexpr int kClockHz = 10'738'635; // 53.693175 MHz / 5
constexpr int kLineClocks = 684;
constexpr int kLines = 262;
constexpr int kFrameClocks = kLineClocks * kLines;
constexpr int kSoundClocks = 3; // of the 65C02's one
constexpr int kDotClocks = 5;   // the oscillator's to one of ours
constexpr std::uint32_t kAddressMask = 0xFFFFFF;
constexpr std::size_t kRamWords = 0x8000;
constexpr std::size_t kSaveSize = 0x8000;
constexpr std::size_t kBootSize = 0x1000;
constexpr std::size_t kSoundRomSize = 0x2000;
constexpr std::size_t kChipSize = 0x200000;

constexpr const char* kBootRom = "supracan.boot";
constexpr const char* kSoundRom1 = "supracan.sound1";
constexpr const char* kSoundRom2 = "supracan.sound2";
constexpr const char* kKeyRom = "supracan.key";

class Machine;

class Processor final : public Moira {
public:
  explicit Processor(Machine& machine) : machine_(machine) {}

  using Moira::sync;

  void execute_instruction() {
    try {
      execute();
    } catch (const BusError&) {
      // A second fault while the first is taken stops a 68000 (MC68000 User's Manual, "Double Bus Fault").
      flags |= State::HALTED;
      setPC(getPC0());
    }
  }

  Machine& machine_;
};

struct CpuArchive {
  StateArchive& archive;

  template <class T>
  CpuArchive& operator<<(T& value) {
    archive.sync("CPU", value);
    return *this;
  }
};

struct SoundLink {
  Machine* machine_;
  std::uint8_t read(std::uint16_t address);
  void write(std::uint16_t address, std::uint8_t value);
};

// In the order in which a controller sends them.
constexpr std::array<const char*, 12> kPad = {"A",    "B",     "Start", "Select", "Up", "Down",
                                              "Left", "Right", "X",     "Y",      "L",  "R"};
constexpr std::size_t kPlayers = 2;

std::vector<std::uint8_t> swapped(std::span<const std::uint8_t> bytes) {
  std::vector<std::uint8_t> out(bytes.begin(), bytes.end());
  for (std::size_t place = 0; place + 1 < out.size(); place += 2) {
    std::swap(out[place], out[place + 1]);
  }
  return out;
}

std::vector<std::uint8_t> rom(const CoreCreateParams& params, const char* id, std::size_t size) {
  auto bytes = params.firmware ? params.firmware(id) : std::nullopt;
  if (!bytes || bytes->size() != size) {
    throw std::runtime_error("The Super A'Can needs its own ROMs: see the firmware manager.");
  }
  return *std::move(bytes);
}

// A cartridge of two chips, as they are when each has been read by itself: the one that begins as a program is the
// first.
std::optional<std::vector<std::uint8_t>> join_chips(std::span<const NamedFile> files) {
  constexpr std::size_t kSmallest = 0x10000;
  std::vector<std::span<const std::uint8_t>> chips;
  for (const NamedFile& file : files) {
    if (file.data.size() >= kSmallest) {
      chips.emplace_back(file.data);
    }
  }
  std::ranges::stable_partition(chips, devices::is_super_acan_cartridge);
  if (chips.empty() || !devices::is_super_acan_cartridge(chips.front())) {
    return std::nullopt;
  }
  std::vector<std::uint8_t> image;
  for (const auto& chip : chips) {
    image.insert(image.end(), chip.begin(), chip.end());
  }
  return image;
}

// The class is in this file because Moira is built in a private namespace for this core.
class Machine final : public MachineBase {
  friend struct SoundLink;

public:
  explicit Machine(const CoreCreateParams& params)
      : MachineBase("Super A'Can", kClockHz, kFrameClocks), boot_(swapped(rom(params, kBootRom, kBootSize))),
        sound_boot_(sound_image(params)),
        cartridge_slot_(
            {"cartridge", "Cartridge", {"bin"}, false},
            [](std::span<const std::uint8_t> image, const std::string&) {
              if (image.size() > devices::kLargestSuperAcanCartridge || image.size() % 2 != 0 ||
                  !devices::is_super_acan_cartridge(image)) {
                throw std::runtime_error("this isn't a Super A'Can cartridge");
              }
            },
            [this](std::span<const std::uint8_t> image, const std::string&, bool restored) { insert(image, restored); },
            join_chips) {
    if (const auto key = params.firmware ? params.firmware(kKeyRom) : std::nullopt) {
      lockout_.set_key(*key);
    }
    for (std::size_t player = 0; player < kPlayers; ++player) {
      for (std::size_t index = 0; index < kPad.size(); ++index) {
        pads_[player][index] = controller_.add_button("P" + std::to_string(player + 1) + " " + kPad[index], "Controls");
      }
    }
    add_power_buttons();
    bay_.attach(cartridge_slot_);
    add_domain(ram_domain_);
    add_domain(bus_);
    add_domain(picture_domain_);
    add_domain(color_domain_);
    add_domain(sound_domain_);
    add_domain(save_domain_);
    add_domain(rom_domain_);
    offer<MediaBay>(bay_);
    offer<SaveRam>(batteries_);
    offer_debugger(debug_);
    put_settings(params.settings);
    power_on();
  }

  // ---- emu::Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_frame(input);
    for (std::size_t player = 0; player < kPlayers; ++player) {
      unsigned held = 0;
      for (std::size_t index = 0; index < kPad.size(); ++index) {
        held |= input.pressed(pads_[player][index]) ? 0x8000U >> index : 0U;
      }
      ports_[player].held = static_cast<std::uint16_t>(held);
    }
    while (frame_cycle_ < kFrameClocks) {
      if (picture_transfer_.left != 0 || transfer_.left != 0) {
        move_word();
      } else {
        debug_.instruction(cpu_.getPC(), false);
        cpu_.execute_instruction();
      }
    }
    return end_frame(flags);
  }

  [[nodiscard]] VideoView video() const override {
    // A line's dots take 47.7 of the 52.7 microseconds that fill a tube.
    constexpr int kShown = 585;
    return {picture_.pixels(), picture_.width(), picture_.height(), Um6618::kMaxWidth, kShown, picture_.height() * 2};
  }

  void put_settings(const SettingsValues& settings) override {
    // The games play softly: twice the chip's level.
    constexpr int kFull = 75;
    volume_ = static_cast<int>(settings.get_int("volume")) * 512 / kFull;
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("supracan", 1, [&] {
      cartridge_slot_.sync_state(archive);
      batteries_.sync_state(archive);
      CpuArchive adapter{archive};
      cpu_.serialize(adapter);
      sound_cpu_.sync_state(archive);
      picture_.sync_state(archive);
      sampler_.sync_state(archive);
      lockout_.sync_state(archive);
      archive.sync_array("ram", std::span(ram_));
      archive.sync_array("sound_ram", std::span(sound_ram_));
      archive.sync_array("saves", std::span(saves_));
      archive.sync("line", line_);
      archive.sync("next_line", next_line_);
      archive.sync("sound_at", sound_at_);
      archive.sync("asked", asked_);
      archive.sync("level", level_);
      archive.sync("mask", mask_);
      archive.sync("switches", switches_);
      archive.sync("scratch", scratch_);
      archive.sync("timer_control", timer_control_);
      archive.sync("timer_reload", timer_reload_);
      archive.sync("timer_count", timer_count_);
      archive.sync("timer_clock", timer_clock_);
      for (Channel& channel : channels_) {
        archive.sync_array("channel", std::span(channel));
      }
      for (Transfer* const transfer : {&transfer_, &picture_transfer_}) {
        archive.sync("from", transfer->from);
        archive.sync("to", transfer->to);
        archive.sync("left", transfer->left);
        archive.sync("control", transfer->control);
        archive.sync("from_step", transfer->from_step);
        archive.sync("to_step", transfer->to_step);
        archive.sync("channel", transfer->channel);
      }
      archive.sync("waits_for_grant", waits_for_grant_);
      for (Port& port : ports_) {
        archive.sync("held", port.held);
        archive.sync("sending", port.sending);
        archive.sync("received", port.received);
      }
      archive.sync("port_lines", port_lines_);
      archive.sync_array("messages", std::span(messages_));
      archive.sync_array("message_waits", std::span(message_waits_));
      archive.sync_array("sound_page", std::span(sound_page_));
      archive.sync("answer", answer_);
      archive.sync("sound_enabled", sound_enabled_);
      archive.sync("sound_asked", sound_asked_);
      archive.sync("sampler_index", sampler_index_);
      archive.sync("left", left_);
      archive.sync("right", right_);
    });
  }

  // ---- the 68000's bus ----
  // One bus cycle: `lanes` has a bit for each byte strobed (2 the even, upper one; 1 the odd).
  std::uint16_t bus_read(std::uint32_t address, int lanes) {
    address &= kAddressMask & ~1U;
    if (address >= 0xFC0000) {
      debug_.ram_access(address, false);
      return ram_[address >> 1 & (kRamWords - 1)];
    }
    if (address >> 16 == 0xE8) {
      wait_for_sound(lanes);
      return sound_word(address);
    }
    if (address >> 6 == 0xE90000 >> 6) {
      return read_system(address & 0x3E);
    }
    if (address >> 9 == 0xF00000 >> 9) {
      return picture_.read(address >> 1 & 0xFF, line_clock() * kDotClocks);
    }
    return quiet_word(address);
  }

  void bus_write(std::uint32_t address, std::uint16_t value, int lanes) {
    address &= kAddressMask & ~1U;
    const auto mask = static_cast<std::uint16_t>(((lanes & 2) != 0 ? 0xFF00U : 0U) | ((lanes & 1) != 0 ? 0x00FFU : 0U));
    const auto merged = [&](std::uint16_t word) { return static_cast<std::uint16_t>((word & ~mask) | (value & mask)); };
    if (address >= 0xFC0000) {
      debug_.ram_access(address, true);
      std::uint16_t& word = ram_[address >> 1 & (kRamWords - 1)];
      word = merged(word);
    } else if (address >= 0xF40000 && address < 0xF60000) {
      std::uint16_t& word = picture_.memory()[(address & 0x1FFFF) >> 1];
      word = merged(word);
    } else if (address >> 16 == 0xE8) {
      wait_for_sound(lanes);
      if ((lanes & 2) != 0) {
        write_sound_memory(address & 0xFFFF, static_cast<std::uint8_t>(value >> 8));
      }
      if ((lanes & 1) != 0) {
        write_sound_memory((address & 0xFFFF) + 1, static_cast<std::uint8_t>(value & 0xFF));
      }
    } else if (address >> 9 == 0xF00000 >> 9) {
      const unsigned index = address >> 1 & 0xFF;
      picture_.write(index, merged(picture_.peek(index)));
      if (index == Um6618::kTransfer + 7) {
        start_picture_transfer();
      }
    } else if (address >> 9 == 0xF00200 >> 9) {
      std::uint16_t& color = picture_.colors()[address >> 1 & 0xFF];
      color = merged(color);
    } else if (address >> 6 == 0xE90000 >> 6) {
      write_system(address & 0x3E, value, mask);
    } else if (address == kScratch) {
      scratch_ = merged(scratch_);
    } else if ((lanes & 1) != 0 && has_cartridge()) {
      const auto byte = static_cast<std::uint8_t>(value & 0xFF);
      if (address >> 2 == 0xEB0D00 >> 2) {
        lockout_.write((address & 2) != 0, byte);
      } else if (address >> 16 == 0xEC) {
        saves_[(address & 0xFFFF) >> 1] = byte;
      }
    }
  }

  void advance(int cycles) {
    advance_clock(cycles);
    run_timer(cycles);
    while (sound_at_ + kSoundClocks <= clock_) {
      sound_at_ += kSoundClocks;
      run_sound();
    }
    while (next_line_ <= clock_) {
      next_line_ += kLineClocks;
      begin_line((line_ + 1) % kLines);
    }
  }

  void acknowledge(std::uint8_t level) {
    asked_ = static_cast<std::uint8_t>(asked_ & ~(1U << level));
    put_level();
  }

  // Without side effects, for the tools.
  [[nodiscard]] std::uint8_t peek(std::uint32_t address) const {
    address &= kAddressMask;
    const std::uint32_t even = address & ~1U;
    std::uint16_t word = 0;
    if (address >= 0xFC0000) {
      word = ram_[even >> 1 & (kRamWords - 1)];
    } else if (address >> 16 == 0xE8) {
      word = sound_word(even);
    } else if (address >> 9 == 0xF00000 >> 9) {
      word = picture_.peek(even >> 1 & 0xFF);
    } else {
      word = quiet_word(even);
    }
    return static_cast<std::uint8_t>((address & 1) != 0 ? word & 0xFF : word >> 8);
  }
  void poke(std::uint32_t address, std::uint8_t value) {
    address &= kAddressMask;
    if (address >= 0xFC0000) {
      put_byte(ram_[address >> 1 & (kRamWords - 1)], address, value);
    } else if (address >> 16 == 0xE8) {
      sound_ram_[address & 0xFFFF] = value;
    } else if (address >= 0xF40000 && address < 0xF60000) {
      put_byte(picture_.memory()[(address & 0x1FFFF) >> 1], address, value);
    }
  }

private:
  static constexpr std::uint32_t kScratch = 0xE90B3C;
  using Channel = std::array<std::uint16_t, 6>; // from where, to where, how many less one, and how

  // What a transfer has still to do; `left` is nought without one.
  struct Transfer {
    std::uint32_t from = 0;
    std::uint32_t to = 0;
    std::uint32_t left = 0;
    std::uint16_t control = 0;
    std::uint32_t from_step = 0;
    std::uint32_t to_step = 0;
    std::uint8_t channel = 0;
  };
  // A controller, and the board's register that its bits come into.
  struct Port {
    std::uint16_t held = 0;
    std::uint16_t sending = 0xFFFF;
    std::uint8_t received = 0;
  };
  // The 65C02's interrupts that the UM6619 keeps; the sampler has two more, bits 6 and 7.
  enum SoundInterrupt : std::uint8_t { kSecondMessage = 0x04, kFirstMessage = 0x08, kCalled = 0x20 };
  enum Level : std::uint8_t { kTimer = 3, kLine = 4, kRaster = 5, kAnswer = 6, kBlank = 7 };

  static void put_byte(std::uint16_t& word, std::uint64_t address, std::uint8_t value) {
    word = static_cast<std::uint16_t>((address & 1) != 0 ? (word & 0xFF00) | value : (word & 0x00FF) | value << 8);
  }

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
  // A memory of words, as the 68000 sees its bytes.
  class WordDomain final : public MemoryDomain {
  public:
    WordDomain(std::string name, std::span<std::uint16_t> words) : name_(std::move(name)), words_(words) {}
    [[nodiscard]] std::string_view name() const override { return name_; }
    [[nodiscard]] std::uint64_t size() const override { return words_.size() * 2; }
    [[nodiscard]] Endian endian() const override { return Endian::Big; }
    [[nodiscard]] std::uint8_t peek(std::uint64_t address) const override {
      const std::uint16_t word = words_[address / 2];
      return static_cast<std::uint8_t>((address & 1) != 0 ? word & 0xFF : word >> 8);
    }
    void poke(std::uint64_t address, std::uint8_t value) override { put_byte(words_[address / 2], address, value); }

  private:
    std::string name_;
    std::span<std::uint16_t> words_;
  };

  // The sound ROMs, which the sound processor's memory begins with. The images have the samples' bytes changed over.
  static std::vector<std::uint8_t> sound_image(const CoreCreateParams& params) {
    constexpr std::size_t kSamples = 0x1000;
    std::vector<std::uint8_t> image = rom(params, kSoundRom1, kSoundRomSize);
    const auto samples = swapped(std::span(image).subspan(kSamples));
    std::ranges::copy(samples, image.begin() + kSamples);
    const auto more = swapped(rom(params, kSoundRom2, kSoundRomSize));
    image.insert(image.end(), more.begin(), more.end());
    return image;
  }

  // ---- the cartridge ----
  void insert(std::span<const std::uint8_t> image, bool restored) {
    batteries_.remove();
    saves_.fill(0);
    program_.clear();
    data_.clear();
    if (!image.empty()) {
      program_ = devices::super_acan_in_order(image);
      if (program_.size() > kChipSize) {
        data_.assign(program_.begin() + kChipSize, program_.end());
        program_.resize(kChipSize);
      }
      batteries_.insert(sha1_hex(std::as_bytes(image)), saves_);
    }
    rom_domain_.rebind(program_);
    if (!restored) {
      power_on(); // it goes in with the power off
    }
  }
  [[nodiscard]] bool has_cartridge() const { return !program_.empty(); }

  static std::uint16_t chip_word(std::span<const std::uint8_t> chip, std::uint32_t address) {
    if (chip.empty()) {
      return 0xFFFF;
    }
    const std::size_t place = (address & (kChipSize - 1)) % chip.size();
    return static_cast<std::uint16_t>(chip[place] << 8 | chip[place + 1]);
  }

  // What can be read without anything happening.
  [[nodiscard]] std::uint16_t quiet_word(std::uint32_t address) const {
    if (address < 2 * kChipSize) {
      if (address < kBootSize && (switches_ & 2) == 0) {
        return chip_word(boot_, address);
      }
      return chip_word(address < kChipSize ? program_ : data_, address);
    }
    if (address >= 0xF80000) {
      const std::uint32_t place = address - 0xF80000;
      if (place < kBootSize && (switches_ & 8) == 0) {
        return chip_word(boot_, place);
      }
      return data_.empty() ? chip_word(program_, place) : chip_word(data_, address);
    }
    if (address >= 0xF40000 && address < 0xF60000) {
      return picture_.memory()[(address & 0x1FFFF) >> 1];
    }
    if (address >> 9 == 0xF00200 >> 9) {
      return picture_.color(address >> 1 & 0xFF);
    }
    if (address == kScratch) {
      return scratch_;
    }
    if (has_cartridge() && address >> 2 == 0xEB0D00 >> 2) {
      return static_cast<std::uint16_t>(0xFF00 | lockout_.read((address & 2) != 0));
    }
    if (has_cartridge() && address >> 16 == 0xEC) {
      return static_cast<std::uint16_t>(0xFF00 | saves_[(address & 0xFFFF) >> 1]);
    }
    return 0xFFFF;
  }
  [[nodiscard]] std::uint16_t sound_word(std::uint32_t address) const {
    const std::size_t place = address & 0xFFFE;
    return static_cast<std::uint16_t>(sound_ram_[place] << 8 | sound_ram_[place + 1]);
  }

  // ---- power and reset ----
  void power_on() override {
    ram_.fill(0);
    lockout_.power_on();
    start();
  }
  // The cartridge's own chips don't have the reset line.
  void reset_line() override { start(); }
  void start() {
    picture_.power_on();
    sampler_.reset();
    sound_ram_.fill(0);
    std::ranges::copy(sound_boot_, sound_ram_.begin());
    sound_page_.fill(0);
    messages_ = {};
    message_waits_ = {};
    answer_ = sound_enabled_ = sound_asked_ = sampler_index_ = port_lines_ = 0;
    for (Port& port : ports_) {
      port.sending = 0xFFFF;
      port.received = 0;
    }
    sound_cpu_.power_on();
    asked_ = level_ = mask_ = 0;
    switches_ = scratch_ = timer_control_ = timer_reload_ = timer_count_ = 0;
    timer_clock_ = 0;
    channels_ = {};
    transfer_ = {};
    picture_transfer_ = {};
    sound_at_ = clock_;
    line_ = Um6618::kMaxHeight; // a frame ends with the picture
    next_line_ = clock_ + kLineClocks;
    cpu_.setIPL(0);
    cpu_.reset();
  }

  // ---- the beam and the interrupts ----
  [[nodiscard]] int line_clock() const {
    return static_cast<int>(std::clamp<std::int64_t>(clock_ - (next_line_ - kLineClocks), 0, kLineClocks - 1));
  }
  void begin_line(int line) {
    line_ = line;
    if (line == Um6618::kMaxHeight) {
      ask(kBlank);
      if ((mask_ & 0x80) != 0 && sound_runs()) {
        sound_cpu_.set_nmi(true);
      }
      if (timer_control_ == kFrameTimer) {
        count_timer();
      }
    } else {
      sound_cpu_.set_nmi(false);
    }
    if (line >= 1 && line < Um6618::kMaxHeight) {
      ask(kLine);
    }
    const auto is_now = [&](unsigned index) {
      const unsigned value = picture_.peek(index);
      return (value & 0x8000) != 0 && (value & 0xFF) == (static_cast<unsigned>(line) & 0xFF);
    };
    if (is_now(Um6618::kRasterOn)) {
      ask(kRaster);
    }
    if (is_now(Um6618::kRasterOff)) {
      acknowledge(kRaster);
    }
    picture_.begin_line(line);
  }
  void ask(Level level) {
    asked_ = static_cast<std::uint8_t>(asked_ | 1U << level);
    put_level();
  }
  void put_level() {
    const unsigned open = 1U << kTimer | 1U << kRaster | 1U << kAnswer | (mask_ & 0x90U); // bits 4 and 7 are masked
    const unsigned wanted = asked_ & open;
    std::uint8_t level = 0;
    for (std::uint8_t one = kTimer; one <= kBlank; ++one) {
      level = (wanted >> one & 1) != 0 ? one : level;
    }
    if (level != level_) {
      level_ = level;
      cpu_.setIPL(level);
    }
  }

  // The timer counts down; nobody has measured how long its steps are in its other modes.
  static constexpr std::uint16_t kFrameTimer = 0xA300;
  void run_timer(int cycles) {
    if (timer_control_ >> 8 != 0xA2) {
      return;
    }
    constexpr int kShortStep = 1024;
    constexpr int kLongStep = 9040;
    const unsigned mode = timer_control_ & 0xF;
    if (mode != 0 && mode != 1 && mode != 0xF) {
      return;
    }
    const int step = mode == 0 ? kClockHz : mode == 1 ? kShortStep : kLongStep;
    timer_clock_ += cycles;
    if (timer_clock_ >= step) {
      timer_clock_ -= step;
      if (mode == 0) {
        ask(kTimer);
      } else {
        count_timer();
      }
    }
  }
  void count_timer() {
    if (timer_count_ == 0) {
      timer_count_ = timer_reload_;
      ask(kTimer);
    } else {
      --timer_count_;
    }
  }

  // ---- E90000h ----
  std::uint16_t read_system(unsigned at) {
    const auto both = [](unsigned byte) { return static_cast<std::uint16_t>(byte << 8 | byte); };
    if (at >= 0x20) {
      const unsigned index = (at & 0xF) >> 1;
      return index < channels_[0].size() ? channels_[at >= 0x30 ? 1 : 0][index] : std::uint16_t{0};
    }
    switch (at) {
    case 0x04:
      return static_cast<std::uint16_t>(sound_page_[0x0C] << 8 | sound_page_[0x0D]);
    case 0x0C:
      acknowledge(kAnswer);
      return both(answer_);
    case 0x10:
      return both(mask_);
    case 0x14:
      return timer_control_;
    case 0x16:
      return timer_reload_;
    case 0x18: // games take their chances from it
      acknowledge(kTimer);
      return static_cast<std::uint16_t>(clock_ & 0xFFFF);
    case 0x1C:
      return switches_;
    default:
      return 0;
    }
  }

  void write_system(unsigned at, std::uint16_t value, std::uint16_t mask) {
    const auto merged = [&](std::uint16_t word) { return static_cast<std::uint16_t>((word & ~mask) | (value & mask)); };
    if (at >= 0x20) {
      const std::size_t which = at >= 0x30 ? 1 : 0;
      const std::size_t index = (at & 0xF) >> 1;
      Channel& channel = channels_[which];
      if (index < channel.size()) {
        channel[index] = merged(channel[index]);
        if (index + 1 == channel.size() && (mask & 0xFF) != 0) {
          start_transfer(which);
        }
      }
      return;
    }
    switch (at) {
    case 0x0A:
      if ((sound_enabled_ & kCalled) != 0) {
        sound_asked_ |= kCalled;
      }
      break;
    case 0x10:
      mask_ = static_cast<std::uint8_t>(value & 0xFF); // a byte is on both halves of the bus
      put_level();
      break;
    case 0x14:
      timer_control_ = merged(timer_control_);
      if (timer_control_ >> 8 == 0xA2 || timer_control_ == kFrameTimer) {
        timer_count_ = timer_reload_;
        timer_clock_ = 0;
      }
      break;
    case 0x16:
      timer_reload_ = merged(timer_reload_);
      break;
    case 0x1C: {
      constexpr unsigned kOneWay = 0x0A; // the console's ROM goes for good
      const bool ran = sound_runs();
      switches_ = static_cast<std::uint16_t>((merged(switches_) & 0x0FU) | (switches_ & kOneWay));
      if (sound_runs() && !ran) {
        sound_cpu_.set_nmi(false);
        sound_cpu_.reset_now();
      }
      break;
    }
    default:
      break;
    }
  }

  // ---- the transfers ----
  // The 68000 is held once its instruction is done, for the whole of one.
  static constexpr int kGrant = 4;
  static constexpr int kBusCycle = 4;

  void start_transfer(std::size_t which) {
    const Channel& channel = channels_[which];
    const std::uint16_t control = channel[5];
    if ((control & 0x8800) == 0 || transfer_.left != 0) {
      return;
    }
    const auto step = [](bool down) { return down ? ~std::uint32_t{1} : std::uint32_t{2}; };
    transfer_.from = static_cast<std::uint32_t>(channel[0]) << 16 | channel[1];
    transfer_.to = static_cast<std::uint32_t>(channel[2]) << 16 | channel[3];
    transfer_.left = channel[4] + 1U;
    transfer_.control = control;
    transfer_.from_step = (control & 0x1000) != 0 ? step((control & 0x0200) != 0) : 0;
    transfer_.to_step = step((control & 0x0400) != 0);
    transfer_.channel = static_cast<std::uint8_t>(which);
    grant();
  }
  // Into the picture's memory; one of the other kind can start it, and waits for it.
  void start_picture_transfer() {
    const auto own = [this](unsigned index) { return picture_.peek(Um6618::kTransfer + index); };
    const std::uint16_t control = own(7);
    if ((control & 0x8000) == 0 || picture_transfer_.left != 0) {
      return;
    }
    constexpr std::uint32_t kPictureMemory = 0xF40000;
    picture_transfer_.to = static_cast<std::uint32_t>(own(1)) << 16 | own(2);
    if ((control & 0x6000) != 0) {
      picture_transfer_.to |= kPictureMemory;
    }
    picture_transfer_.to_step = own(3) * 2U;
    picture_transfer_.from = static_cast<std::uint32_t>(own(4)) << 16 | own(5);
    picture_transfer_.from_step = own(6) * 2U;
    picture_transfer_.left = own(0) + 1U;
    picture_transfer_.control = control;
    grant();
  }
  void grant() { waits_for_grant_ = !moving_; }

  void move_word() {
    moving_ = true;
    if (waits_for_grant_) {
      waits_for_grant_ = false;
      cpu_.sync(kGrant);
    }
    if (picture_transfer_.left != 0) {
      Transfer& it = picture_transfer_;
      const bool fills = (it.control & 0x0100) != 0;
      cpu_.sync(kBusCycle);
      bus_write(it.to, fills ? std::uint16_t{0} : bus_read(it.from, 3), 3);
      it.to += it.to_step;
      it.from += fills ? 0 : it.from_step;
      if (--it.left == 0) {
        const auto put = [this](unsigned index, std::uint32_t word) {
          picture_.write(Um6618::kTransfer + index, static_cast<std::uint16_t>(word & 0xFFFF));
        };
        put(1, it.to >> 16);
        put(2, it.to);
        put(4, it.from >> 16);
        put(5, it.from);
      }
    } else {
      Transfer& it = transfer_;
      cpu_.sync(kBusCycle);
      const std::uint16_t word = bus_read(it.from, 3);
      cpu_.sync(kBusCycle);
      const std::uint32_t to = it.to;
      it.from += it.from_step;
      it.to += it.to_step;
      if ((it.control & 0x0100) != 0 && (it.to & 0xF) == 0) { // round the same eight words
        it.to -= 0x10;
      }
      if (--it.left == 0) {
        Channel& channel = channels_[it.channel];
        channel[0] = static_cast<std::uint16_t>(it.from >> 16);
        channel[1] = static_cast<std::uint16_t>(it.from & 0xFFFF);
        channel[2] = static_cast<std::uint16_t>(it.to >> 16);
        channel[3] = static_cast<std::uint16_t>(it.to & 0xFFFF);
      }
      bus_write(to, word, 3);
    }
    moving_ = false;
  }

  // ---- the sound processor's side ----
  [[nodiscard]] bool sound_runs() const { return (switches_ & 1) != 0; }
  void wait_for_sound(int lanes) {
    constexpr int kByteWait = 3;
    if (!moving_) {
      cpu_.sync(lanes == 3 ? 2 * kByteWait : kByteWait);
    }
  }
  [[nodiscard]] std::uint8_t sound_interrupts() const {
    return static_cast<std::uint8_t>(sound_asked_ | (sampler_.timer_interrupt() ? 0x80U : 0U) |
                                     (sampler_.stream_interrupt() ? 0x40U : 0U));
  }

  void run_sound() {
    if (sound_runs()) {
      sound_cpu_.set_irq((sound_interrupts() & sound_enabled_) != 0);
      sound_cpu_.tick();
    }
    if (sampler_.tick()) {
      const auto level = [this](int sample) { return std::clamp(sample * volume_ / 256, -0x8000, 0x7FFF); };
      const int left = level(sampler_.left());
      const int right = level(sampler_.right());
      synth_.add_delta(sound_time(), left - left_, right - right_);
      left_ = left;
      right_ = right;
    }
  }

  // The 68000's writes. All is memory to it, and three places are heard on the other side.
  void write_sound_memory(std::uint32_t at, std::uint8_t value) {
    sound_ram_[at] = value;
    if (at == 0x404 || at == 0x405) {
      messages_[at - 0x404] = value;
      message_waits_[at - 0x404] = true;
      sound_asked_ |= at == 0x404 ? kFirstMessage : kSecondMessage;
    } else if (at == 0x40A) {
      answer_ = value;
    }
  }

  std::uint8_t sound_read(std::uint16_t address) {
    if (address >> 8 != 0x04) {
      return sound_ram_[address];
    }
    const unsigned at = address & 0xFF;
    const auto taken = [this](std::uint8_t interrupt) {
      sound_asked_ = static_cast<std::uint8_t>(sound_asked_ & ~interrupt);
    };
    switch (at) {
    case 0x02:
    case 0x03:
      polled_ = true;
      return ports_[at - 0x02].received;
    case 0x04:
    case 0x05: {
      constexpr std::uint8_t kNoMessage = 0xCD;
      const std::size_t which = at - 0x04;
      taken(which == 0 ? kFirstMessage : kSecondMessage);
      return std::exchange(message_waits_[which], false) ? messages_[which] : kNoMessage;
    }
    case 0x0A:
      taken(kCalled);
      return answer_;
    case 0x10:
      return sound_enabled_;
    case 0x11:
      return sound_interrupts();
    case 0x06:
    case 0x09:
    case 0x12:
    case 0x20:
      return 0;
    case 0x22:
      return sampler_.read(sampler_index_);
    default:
      return sound_page_[at];
    }
  }

  void sound_write(std::uint16_t address, std::uint8_t value) {
    if (address >> 8 != 0x04) {
      sound_ram_[address] = value;
      return;
    }
    const unsigned at = address & 0xFF;
    switch (at) {
    case 0x07:
      drive_ports(value);
      break;
    case 0x0A:
      answer_ = value;
      ask(kAnswer);
      break;
    case 0x10:
      sound_enabled_ = value;
      break;
    case 0x20:
      sampler_index_ = value;
      break;
    case 0x22:
      sampler_.write(sampler_index_, value);
      break;
    default:
      sound_page_[at] = value;
      break;
    }
  }

  // Two lines each to latch the controllers, to clock them and to clear what they have sent; what falls counts.
  void drive_ports(std::uint8_t value) {
    const unsigned fell = port_lines_ & ~static_cast<unsigned>(value);
    port_lines_ = value;
    for (std::size_t player = 0; player < kPlayers; ++player) {
      Port& port = ports_[player];
      const unsigned lines = fell >> player;
      if ((lines & 0x01) != 0) {
        port.sending = static_cast<std::uint16_t>(~port.held & 0xFFFF);
      }
      if ((lines & 0x04) != 0) {
        port.received = static_cast<std::uint8_t>((port.received << 1 | port.sending >> 15) & 0xFF);
        port.sending = static_cast<std::uint16_t>(port.sending << 1);
      }
      if ((lines & 0x10) != 0) {
        port.received = 0;
      }
    }
  }

  const std::vector<std::uint8_t> boot_;
  const std::vector<std::uint8_t> sound_boot_;
  std::array<std::uint16_t, kRamWords> ram_{};
  std::array<std::uint8_t, Um6619Sampler::kMemorySize> sound_ram_{};
  std::array<std::uint8_t, kSaveSize> saves_{};
  std::vector<std::uint8_t> program_;
  std::vector<std::uint8_t> data_;
  Lockout lockout_;
  Processor cpu_{*this};
  SoundLink sound_link_{this};
  devices::M6502<SoundLink> sound_cpu_{sound_link_, devices::M6502Variant::Wdc65C02};
  Um6618 picture_;
  Um6619Sampler sampler_{sound_ram_};
  CartridgeBatteries batteries_{"SuperACan"};
  int volume_ = 0;

  std::array<std::array<std::size_t, kPad.size()>, kPlayers> pads_{};
  std::array<Port, kPlayers> ports_{};
  unsigned port_lines_ = 0;

  int line_ = 0;
  std::int64_t next_line_ = 0;
  std::int64_t sound_at_ = 0;
  std::uint8_t asked_ = 0; // the 68000's interrupts, a bit for each level
  std::uint8_t level_ = 0;
  std::uint8_t mask_ = 0;
  std::uint16_t switches_ = 0; // bit 0 the sound processor runs, 1 and 3 the console's ROM is gone
  std::uint16_t scratch_ = 0;
  std::uint16_t timer_control_ = 0;
  std::uint16_t timer_reload_ = 0;
  std::uint16_t timer_count_ = 0;
  int timer_clock_ = 0;
  std::array<Channel, 2> channels_{};
  Transfer transfer_;
  Transfer picture_transfer_;
  bool waits_for_grant_ = false;
  bool moving_ = false; // a word of one, now

  std::array<std::uint8_t, 0x100> sound_page_{};
  std::array<std::uint8_t, 2> messages_{};
  std::array<bool, 2> message_waits_{};
  std::uint8_t answer_ = 0;
  std::uint8_t sound_enabled_ = 0;
  std::uint8_t sound_asked_ = 0;
  std::uint8_t sampler_index_ = 0;
  int left_ = 0;
  int right_ = 0;

  ImageSlot cartridge_slot_;
  SlotBay bay_;
  M68000Debug<Processor> debug_{cpu_, clock_};
  SystemBus bus_{*this};
  WordDomain ram_domain_{"RAM", ram_};
  WordDomain picture_domain_{"VRAM", picture_.memory()};
  WordDomain color_domain_{"Colours", picture_.colors()};
  ByteSpanDomain sound_domain_{"Sound RAM", std::span<std::uint8_t>(sound_ram_)};
  ByteSpanDomain save_domain_{"Cartridge RAM", std::span<std::uint8_t>(saves_)};
  ByteSpanDomain rom_domain_{"Cartridge", std::span<std::uint8_t>(program_), false};
};

std::uint8_t SoundLink::read(std::uint16_t address) { return machine_->sound_read(address); }
void SoundLink::write(std::uint16_t address, std::uint8_t value) { machine_->sound_write(address, value); }

Machine& board(const Moira& cpu) { return static_cast<const Processor&>(cpu).machine_; }

void Moira::sync(int cycles) {
  clock += cycles;
  board(*this).advance(cycles);
}

std::uint8_t Moira::read8(std::uint32_t address) const {
  const bool odd = (address & 1) != 0;
  const std::uint16_t word = board(*this).bus_read(address, odd ? 1 : 2);
  return static_cast<std::uint8_t>(odd ? word & 0xFF : word >> 8);
}
std::uint16_t Moira::read16(std::uint32_t address) const { return board(*this).bus_read(address, 3); }
std::uint32_t Moira::read32(std::uint32_t address) const {
  const std::uint32_t high = read16(address);
  return (high << 16) | read16(address + 2);
}
void Moira::write8(std::uint32_t address, std::uint8_t value) const {
  // a byte goes out on both halves of the bus
  board(*this).bus_write(address, static_cast<std::uint16_t>((value << 8) | value), (address & 1) != 0 ? 1 : 2);
}
void Moira::write16(std::uint32_t address, std::uint16_t value) const { board(*this).bus_write(address, value, 3); }
void Moira::write32(std::uint32_t address, std::uint32_t value) const {
  write16(address, static_cast<std::uint16_t>(value >> 16));
  write16(address + 2, static_cast<std::uint16_t>(value & 0xFFFF));
}
std::uint16_t Moira::read16Dasm(std::uint32_t address) const {
  return static_cast<std::uint16_t>((board(*this).peek(address) << 8) | board(*this).peek(address + 1));
}
IrqMode Moira::readIrqVector(std::uint8_t level, std::uint8_t* /*vector*/) const {
  board(*this).acknowledge(level);
  return IrqMode::AUTO;
}

#define VITRINE_MOIRA_HOST_SYNC
#define VITRINE_MOIRA_HOST_READ16_DASM
#define VITRINE_MOIRA_HOST_READ_IRQ_VECTOR
#include "moira_hooks.h"

class SuperAcanFactory final : public CoreFactory {
public:
  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"supracan",
                                "",
                                "Super A'Can",
                                "Funtech Super A'Can",
                                "Grgo Ružičanin, ACR-GD, Vitrine contributors",
                                "Funtech's console of 1995, made and sold in Taiwan. Twelve games came out for it.",
                                "Funtech",
                                1995};
    return kInfo;
  }

  [[nodiscard]] std::span<const ModelParts> parts() const override {
    static const std::vector<ModelParts> kParts = {{"", "Motorola 68000, 10.7 MHz; 65C02 in the sound chip, 3.58 MHz",
                                                    "UMC UM6618, up to 320 by 240 dots, 256 of 32768 colours",
                                                    "UMC UM6619, sixteen voices of samples",
                                                    "64K, 128K for the picture, 64K for the sound", "cartridge"}};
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
        {kBootRom,
         "Super A'Can: the 68000's ROM, which tries the cartridge",
         true,
         {{"a8e75633662978d0a885f16a4ed0f898f278a10a", kBootSize, "internal_68k.bin"}}},
        {kSoundRom1,
         "Super A'Can: the first sound ROM",
         true,
         {{"8bf17bf311afeb9974bee058ba63eef5e8b6f5c1", kSoundRomSize, "internal_6502_1.bin"}}},
        {kSoundRom2,
         "Super A'Can: the second sound ROM",
         true,
         {{"ab8f15506308b89d2f8ef01b88aa2595d4e1e779", kSoundRomSize, "internal_6502_2.bin"}}},
        {kKeyRom,
         "Super A'Can: the ROM of the cartridges' UM6650. Without it a made-up one stands in.",
         false,
         {{"f94805457976d60b91e8df18f9f49cccec77be78", Lockout::kKeySize, "umc6650.bin"}}}};
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override {
    std::map<std::string, std::string> keys;
    struct Key {
      const char* control;
      const char* key;
      const char* pad;
    };
    // The buttons are where a modern pad's of the same names are.
    constexpr std::array<Key, kPad.size()> kKeys = {{{"Up", "Up", "Up"},
                                                     {"Down", "Down", "Down"},
                                                     {"Left", "Left", "Left"},
                                                     {"Right", "Right", "Right"},
                                                     {"A", "Z", "A"},
                                                     {"B", "X", "B"},
                                                     {"X", "A", "X"},
                                                     {"Y", "S", "Y"},
                                                     {"L", "D", "LB"},
                                                     {"R", "C", "RB"},
                                                     {"Start", "Return", "Start"},
                                                     {"Select", "Tab", "Back"}}};
    constexpr std::size_t kCross = 4;
    for (std::size_t player = 0; player < kPlayers; ++player) {
      const std::string number = std::to_string(player + 1);
      const std::string pad = "Pad" + number + " ";
      for (std::size_t index = 0; index < kKeys.size(); ++index) {
        std::string binding = player == 0 ? std::string(kKeys[index].key) + ", " : std::string();
        binding += pad + kKeys[index].pad;
        if (index < kCross) {
          binding += ", " + pad + "LStick" + kKeys[index].pad;
        }
        keys["P" + number + " " + kKeys[index].control] = binding;
      }
    }
    return keys;
  }

  std::unique_ptr<emu::Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Machine>(params);
  }
};

} // namespace acan

const emu::CoreFactory& supracan_factory() {
  static const acan::SuperAcanFactory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
