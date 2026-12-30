// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders:hap
// Derived from: MAME @ db241df3f0 src/mame/handheld/lk3000.cpp (what the processor's pins are wired to)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later. Vitrine's own machine.

// Lexicon's LK-3000 of 1979. The case has only the keys and the display. What is in a module has always been a 3870,
// an F8 with 2K of ROM, 64 bytes of memory and a timer, and beside it 8K of words, or 1K of memory with a battery.
//
//   port 0  bits 0-6  the lower address of the words, the other way round; bit 7 lets them through
//           all       the lower address of the memory
//   port 1  the words, the memory's data, the display's data; bits 0-3 the keys
//   port 4  bits 0-1  which of a display's four places; bits 2, 3 and 5 which display takes the data
//           bits 0-2 and 4  the line of keys that is asked
//           bit 6     writes the memory as it falls; bits 6 and 7 let it be read
//   port 5  the rest of the addresses
//   ports 6 and 7  the chip's timer
//
// See docs/lk3000.md.

#include "cores/lk3000/lk3000.h"

#include "common/sha1.h"
#include "cores/lk3000/case.h"
#include "cores/shared/bus_domain.h"
#include "cores/shared/cartridge_batteries.h"
#include "cores/shared/f8_debug.h"
#include "cores/shared/slot_bay.h"
#include "devices/cpu/f8/f8.h"
#include "devices/io/mk3870_timer/mk3870_timer.h"
#include "devices/video/dl1416/dl1416.h"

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
#include <utility>
#include <vector>

namespace vitrine::cores {
namespace {

using namespace emu;

constexpr std::size_t kProgramSize = 0x800; // in the 3870
constexpr std::size_t kWordsSize = 0x2000;
constexpr std::size_t kMemorySize = 0x400;
constexpr const char* kCalculator = "527216b6e15b9ab5f83742f437a5a8d8eef14ce2"; // the one that is alone in its module

void check_module(std::span<const std::uint8_t> image, const std::string& /*name*/) {
  if (image.size() < kProgramSize || image.size() > kProgramSize + kWordsSize) {
    throw std::runtime_error("This isn't a module for the LK-3000: they have the processor's 2K, and up to 8K more.");
  }
}

// A module's chips as they were read one by one: the processor's, then the others by their names.
std::optional<std::vector<std::uint8_t>> join_chips(std::span<const NamedFile> files) {
  std::vector<const NamedFile*> chips;
  for (const NamedFile& file : files) {
    if (file.data.size() != kProgramSize && file.data.size() != kWordsSize / 2 && file.data.size() != kWordsSize) {
      return std::nullopt;
    }
    chips.push_back(&file);
  }
  std::ranges::stable_sort(chips, [](const NamedFile* a, const NamedFile* b) {
    return std::pair(a->data.size() != kProgramSize, a->name) < std::pair(b->data.size() != kProgramSize, b->name);
  });
  std::vector<std::uint8_t> image;
  for (const NamedFile* chip : chips) {
    if ((chip->data.size() == kProgramSize) != image.empty()) {
      return std::nullopt; // none that is the processor's, or a second
    }
    image.insert(image.end(), chip->data.begin(), chip->data.end());
  }
  if (image.empty() || image.size() > kProgramSize + kWordsSize) {
    return std::nullopt;
  }
  return image;
}

class Lk3000Machine;
struct Link {
  Lk3000Machine* machine_;
  std::uint8_t read(std::uint16_t address);
  // The chip has no memory that a program can write to but its registers.
  void write(std::uint16_t /*address*/, std::uint8_t /*value*/) {}
  std::uint8_t input(std::uint8_t port);
  void output(std::uint8_t port, std::uint8_t value);
  std::uint16_t interrupt_vector();
  void instruction_start(std::uint16_t pc, bool interrupt);
};
using Cpu = devices::F8<Link>;

class Lk3000Machine final : public handhelds::HandheldMachine {
  friend struct Link;

public:
  explicit Lk3000Machine(const CoreCreateParams& params)
      : HandheldMachine(lk3000::machine(), params.message), link_{this}, cpu_(link_),
        debug_(
            cpu_, [this](std::uint16_t address) { return peek(address); }, clock_),
        bus_([this](std::uint16_t address) { return peek(address); }, [](std::uint16_t, std::uint8_t) {}),
        module_slot_(
            {"module", "Module", {"bin"}, false}, check_module,
            [this](std::span<const std::uint8_t> image, const std::string&, bool restored) {
              plug_in(image, restored);
            },
            join_chips) {
    add_domain(scratchpad_domain_);
    add_domain(memory_domain_);
    add_domain(display_domain());
    add_domain(bus_);
    offer_debugger(debug_);
    bay_.attach(module_slot_);
    offer<MediaBay>(bay_);
    offer<SaveRam>(batteries_);
    put_settings(params.settings);
    power_on();
  }

  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_handheld_frame(input);
    const bool cleared = pressed(handhelds::Button::Power::Restart);
    if (cleared) {
      restart_chip();
    }
    const bool runs = !cleared && !module_.empty();
    while (frame_cycle_ < frame_cycles_) {
      constexpr int kIdle = 8;
      const int clocks = runs ? cpu_.step() : kIdle;
      advance_clock(clocks);
      timer_.run_to(clock_);
      cpu_.set_interrupt(timer_.interrupt());
      place_ = (place_ + 1) % lk3000::kPlaces;
      show();
    }
    return end_handheld_frame(flags);
  }

  void sync_state(StateArchive& archive) override {
    sync_handheld(archive);
    archive.section("lk3000", 1, [&] {
      module_slot_.sync_state(archive); // first, as it puts the module's own memory in
      batteries_.sync_state(archive);
      archive.sync_array("memory", std::span(memory_));
      archive.sync_array("codes", std::span(codes_));
      archive.sync("port0", port0_);
      archive.sync("port1", port1_);
      archive.sync("port4", port4_);
      archive.sync("port5", port5_);
      archive.sync("place", place_);
      cpu_.sync_state(archive);
      timer_.sync_state(archive);
    });
    place_ %= lk3000::kPlaces;
  }

private:
  static constexpr std::uint8_t kKeysAsked = 0x10; // on port 4
  static constexpr std::uint8_t kMemoryWrites = 0x40;
  static constexpr std::uint8_t kMemoryAnswers = 0xC0;

  [[nodiscard]] std::uint32_t asked() const {
    return (port4_ & kKeysAsked) != 0 ? 1U << (~static_cast<unsigned>(port4_) & 7) : 0U;
  }
  // One place at a time goes to the picture, which is as good as all: they come round many times in a frame.
  void show() { put({1U << place_, devices::Dl1416::segments_of(codes_[place_]), asked(), 0}); }

  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const {
    return module_.empty() ? std::uint8_t{0xFF} : module_[address % kProgramSize];
  }

  [[nodiscard]] std::size_t memory_place() const { return port0_ | (port5_ & 3U) << 8; }

  // Which of the four displays takes the data, or a number past them.
  static constexpr std::size_t chosen_display(std::uint8_t port4) {
    const unsigned lines = ~static_cast<unsigned>(port4);
    return (lines >> 2 & 3) | (lines >> 2 & 8);
  }

  std::uint8_t read_data() {
    std::uint8_t value = port1_;
    if ((port4_ & kKeysAsked) != 0) {
      value = static_cast<std::uint8_t>(value | (answer() & 0x0F));
    }
    if ((port0_ & 0x80) != 0) {
      const unsigned address = (~static_cast<unsigned>(port0_) & 0x7F) | (~static_cast<unsigned>(port5_) & 0x3F) << 7;
      if (const std::size_t at = kProgramSize + address; at < module_.size()) {
        value = static_cast<std::uint8_t>(value | (~static_cast<unsigned>(module_[at]) & 0xFF));
      }
    }
    if (has_memory_ && (port4_ & kMemoryAnswers) != 0) {
      value |= memory_[memory_place()];
    }
    return value;
  }

  void write_control(std::uint8_t value) {
    const std::uint8_t before = std::exchange(port4_, value);
    constexpr std::size_t kDisplays = 4;
    const std::size_t display = chosen_display(value);
    if (display < kDisplays && display != chosen_display(before)) {
      const unsigned data = ~static_cast<unsigned>(port1_);
      codes_[display * kDisplays + (~static_cast<unsigned>(value) & 3)] =
          static_cast<std::uint8_t>((data & 0x3F) | (port1_ << 1 & 0x40));
    }
    if (has_memory_ && (before & ~value & kMemoryWrites) != 0) {
      memory_[memory_place()] = port1_;
    }
    show();
  }

  std::uint8_t read_port(std::uint8_t port) {
    switch (port) {
    case 0:
      return port0_;
    case 1:
      return read_data();
    case 4:
      return port4_;
    case 5:
      return port5_;
    case 6:
      return devices::Mk3870Timer::read_control();
    case 7:
      return timer_.read_timer(clock_ + cpu_.elapsed());
    default:
      return 0;
    }
  }
  void write_port(std::uint8_t port, std::uint8_t value) {
    debug_.port_write(port, value);
    switch (port) {
    case 0:
      port0_ = value;
      break;
    case 1:
      port1_ = value;
      break;
    case 4:
      write_control(value);
      break;
    case 5:
      port5_ = value;
      break;
    case 6:
      timer_.write_control(value, clock_ + cpu_.elapsed());
      break;
    case 7:
      timer_.write_timer(value, clock_ + cpu_.elapsed());
      break;
    default:
      break;
    }
  }

  void plug_in(std::span<const std::uint8_t> image, bool restored) {
    batteries_.remove();
    module_.assign(image.begin(), image.end());
    memory_.fill(0xFF);
    has_memory_ = false;
    if (module_.size() == kProgramSize) {
      const std::string sha1 = sha1_hex(std::as_bytes(image));
      has_memory_ = sha1 != kCalculator;
      if (has_memory_) {
        const std::vector<std::uint8_t> blank(memory_.begin(), memory_.end());
        batteries_.add(sha1, memory_, blank);
      }
    }
    if (!restored) {
      power_on(); // the processor comes with it
    }
  }

  // ---- power and reset ----
  void power_on() override {
    cpu_.scratchpad.fill(0);
    codes_.fill(0);
    reset_line();
  }
  void reset_line() override {
    restart_handheld();
    restart_chip();
  }
  void restart_chip() {
    port0_ = port1_ = port4_ = port5_ = 0;
    timer_.reset();
    cpu_.reset();
    show();
  }

  Link link_;
  Cpu cpu_;
  devices::Mk3870Timer timer_;
  std::vector<std::uint8_t> module_;
  std::array<std::uint8_t, kMemorySize> memory_{};
  std::array<std::uint8_t, lk3000::kPlaces> codes_{}; // the displays', from the right
  std::uint8_t port0_ = 0;
  std::uint8_t port1_ = 0;
  std::uint8_t port4_ = 0;
  std::uint8_t port5_ = 0;
  std::uint8_t place_ = 0;
  bool has_memory_ = false;

  F8Debug<Cpu> debug_;
  BusDomain bus_;
  ByteSpanDomain scratchpad_domain_{"Scratchpad", std::span(cpu_.scratchpad)};
  ByteSpanDomain memory_domain_{"Module RAM", std::span(memory_)};
  CartridgeBatteries batteries_{"LK-3000-modules"};
  SlotBay bay_;
  ImageSlot module_slot_;
};

std::uint8_t Link::read(std::uint16_t address) { return machine_->peek(address); }
std::uint8_t Link::input(std::uint8_t port) { return machine_->read_port(port); }
void Link::output(std::uint8_t port, std::uint8_t value) { machine_->write_port(port, value); }
std::uint16_t Link::interrupt_vector() { return machine_->timer_.acknowledge(); }
void Link::instruction_start(std::uint16_t pc, bool interrupt) { machine_->debug_.instruction(pc, interrupt); }

class Lk3000Factory final : public CoreFactory {
public:
  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"lk3000",
                                "",
                                "LK-3000",
                                "Lexicon LK-3000",
                                "Vitrine contributors",
                                "A pocket computer with letters: a translator, a calculator or a notebook, by the "
                                "module that is in it.",
                                "Lexicon",
                                1979};
    return kInfo;
  }

  bool flat_screen(std::string_view /*model*/) const override { return true; }
  std::span<const ModelParts> parts() const override {
    static constexpr ModelParts kParts[] = {{"", "Mostek MK3870 (F8) in each module, 2 MHz",
                                             "16 letters of 16 bars, LED", "none", "64 bytes; 1K in the notebook",
                                             "module"}};
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kNone;
    return kNone;
  }
  const SettingsSchema& settings_schema() const override { return handhelds::handheld_settings(); }

  std::map<std::string, std::string> default_bindings() const override {
    static const std::array<const handhelds::Game*, 1> kMachines = {&lk3000::machine()};
    return handhelds::handheld_bindings(kMachines);
  }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Lk3000Machine>(params);
  }
};

} // namespace

const emu::CoreFactory& lk3000_factory() {
  static const Lk3000Factory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
