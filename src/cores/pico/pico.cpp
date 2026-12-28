// SPDX-License-Identifier: GPL-3.0-or-later AND BSD-3-Clause AND ISC
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0 src/mame/sega/segapico.cpp (the registers at 800000h), copyright-holders Emmanuel
// Vadot Derived from: ares @ 620acad1fa ares/md/bus/, ares/md/cpu/ (the 68000's waits), Copyright (c) 2004-2025 ares
// team, Near et al

// Sega's Pico of 1993: a Mega Drive's 68000, RAM and video chip without the Z80 and the FM sound, with a pen, a board
// to draw on, four coloured keys, and a voice of its own. The cartridges are books: the console sees which page is
// open.
//
//   000000h  the cartridge
//   800000h  the version, the keys, the pen's place, the page, the voice
//   C00000h  the video chip and the tones
//   E00000h  64K of RAM, over and over
//
// Time is the console's crystal: seven clocks of it are one of the 68000. See docs/pico.md.

#include "cores/pico/pico.h"

#include "Moira.h"
#include "common/sha1.h"
#include "cores/megadrive/cartridge.h"
#include "cores/megadrive/screen.h"
#include "cores/shared/cartridge_batteries.h"
#include "cores/shared/m68000_debug.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/slot_bay.h"
#include "devices/sound/sega315_5641/sega315_5641.h"
#include "devices/sound/sn76489/sn76489.h"
#include "devices/video/sega315_5313/sega315_5313.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace vitrine::cores {
namespace pico {

using namespace vitrine::emu;

constexpr int kNtscCrystal = 53'693'175;
constexpr int kPalCrystal = 53'203'424;
constexpr int kCpuClocks = 7;
constexpr int kToneClocks = 240;
constexpr int kLineClocks = 3420;

constexpr std::uint32_t kAddressMask = 0xFFFFFF;
constexpr std::size_t kRamWords = 0x8000;
constexpr std::uint32_t kRegisters = 0x800000;
constexpr std::uint32_t kVideo = 0xC00000;
constexpr std::uint32_t kRam = 0xE00000;
constexpr std::uint16_t kNothing = 0xFFFF;

// The pen's places: the board to draw on, and the open book above it (notaz's document on the Pico).
constexpr int kPenLeft = 0x03C;
constexpr int kPenColumns = 0x17C - kPenLeft + 1;
constexpr int kBoardTop = 0x1FC;
constexpr int kBoardRows = 0x2F7 - kBoardTop + 1;
constexpr int kBookTop = 0x2F8;
constexpr int kBookRows = 0x3F3 - kBookTop + 1;
constexpr std::int32_t kPenMost = 1023;

struct Model {
  const char* value;
  const char* name;
  bool pal;
  std::uint8_t version;
  unsigned region; // of the cartridge's header
};
constexpr std::array<Model, 3> kModels = {
    {{"pico_us", "Pico (America)", false, 0x40, megadrive::Header::kAmerica},
     {"pico_eu", "Pico (Europe)", true, 0x20, megadrive::Header::kEurope},
     {"pico_jp", "Kids Computer Pico (Japan)", false, 0x00, megadrive::Header::kJapan}}};

const Model& find_model(std::string_view value) {
  const auto found = std::ranges::find(kModels, value, &Model::value);
  return found != kModels.end() ? *found : kModels.front();
}

class Machine;

class Processor final : public Moira {
public:
  explicit Processor(Machine& machine) : machine_(machine) {}

  using Moira::sync;

  void execute_instruction() {
    try {
      execute();
    } catch (const BusError&) {
      flags |= State::HALTED; // a second fault while the first is taken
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

// The class is in this file because Moira is built in a private namespace for this core.
class Machine final : public MachineBase {
  using Vdp = devices::Sega315_5313<Machine>;
  friend class devices::Sega315_5313<Machine>;

public:
  Machine(const Model& model, const CoreCreateParams& params)
      : MachineBase(model.name, (model.pal ? kPalCrystal : kNtscCrystal) / kCpuClocks,
                    (model.pal ? Vdp::kPalLines : Vdp::kNtscLines) * kLineClocks / kCpuClocks),
        model_(model), vdp_(*this, model.pal),
        cartridge_slot_({"cartridge", "Book", {"md", "bin", "gen"}, false}, check_image,
                        [this](std::span<const std::uint8_t> image, const std::string&, bool restored) {
                          image_ = image.empty() ? std::vector<std::uint8_t>{} : megadrive::as_in_cartridge(image);
                          insert(restored);
                        }),
        message_(params.message) {
    constexpr int kNoiseTaps = 0x0009;
    constexpr int kNoiseLength = 16;
    tones_.set_variant(kNoiseTaps, kNoiseLength, false);
    voice_.set_clock((model.pal ? kPalCrystal : kNtscCrystal) / kCpuClocks);

    constexpr std::array<const char*, kKeyCount> kNames = {
        "P1 Up",        "P1 Down",          "P1 Left",
        "P1 Right",     "P1 Red Button",    "P1 Pen Button",
        "P1 Next Page", "P1 Previous Page", "P1 Pen to Book or Board"};
    for (std::size_t index = 0; index < kNames.size(); ++index) {
      keys_[index] = controller_.add_button(kNames[index], "Player 1");
    }
    pen_x_ = controller_.add_axis("P1 Pen X", {0, kPenMost, kPenMost / 2}, "Player 1");
    pen_y_ = controller_.add_axis("P1 Pen Y", {0, kPenMost, kPenMost / 2}, "Player 1");
    add_power_buttons();

    bay_.attach(cartridge_slot_);
    add_domain(ram_domain_);
    add_domain(bus_);
    add_domain(picture_domain_);
    add_domain(colour_domain_);
    add_domain(scroll_domain_);
    add_domain(cartridge_domain_);
    add_domain(cartridge_ram_domain_);
    offer<MediaBay>(bay_);
    offer<SaveRam>(batteries_);
    offer_debugger(debug_);
    put_settings(params.settings);
    insert(true);
    power_on();
  }

  // ---- emu::Core ----
  [[nodiscard]] Rational refresh_rate() const override {
    return {static_cast<std::uint64_t>(model_.pal ? kPalCrystal : kNtscCrystal),
            static_cast<std::uint64_t>((model_.pal ? Vdp::kPalLines : Vdp::kNtscLines) * kLineClocks)};
  }

  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_frame(input);
    sample(input);
    cartridge_.restore_kept(); // if what the battery kept has just been loaded
    while (!vdp_.take_frame()) {
      if (stalled_) {
        if (vdp_.holds_bus()) {
          cpu_.sync(1);
          continue;
        }
        stalled_ = false;
      }
      debug_.instruction(cpu_.getPC(), false);
      cpu_.execute_instruction();
    }
    cartridge_.store_kept();
    if (flags.render_video) {
      paint();
    }
    play();
    voice_.end_frame(frame_cycle_, synth_);
    return end_frame(flags, frame_cycle_);
  }

  [[nodiscard]] VideoView video() const override { return view_; }

  void put_settings(const SettingsValues& settings) override {
    constexpr int kFull = 75;
    constexpr int kToneLevel = 48;
    const auto volume = static_cast<int>(settings.get_int("volume"));
    voice_.set_volume(static_cast<int>(settings.get_int("voice")) * volume / kFull);
    tones_.set_volume(static_cast<int>(settings.get_int("tones")) * volume * kToneLevel / (kFull * 100));
    border_ = settings.get_bool("border");
    pen_mark_ = settings.get_bool("pen_mark");
    paint();
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("pico", 1, [&] {
      cartridge_slot_.sync_state(archive);
      batteries_.sync_state(archive);
      cartridge_.sync_state(archive);
      CpuArchive adapter{archive};
      cpu_.serialize(adapter);
      vdp_.sync_state(archive);
      voice_.sync_state(archive);
      tones_.sync_state(archive);
      archive.sync_array("ram", std::span(ram_));
      archive.sync("vdp_time", vdp_time_);
      archive.sync("tone_time", tone_time_);
      archive.sync("stalled", stalled_);
      archive.sync("ram_refresh", ram_refresh_);
      archive.sync("cartridge_refresh", cartridge_refresh_);
      archive.sync("level", level_);
      archive.sync("voice_asks", voice_asks_);
      archive.sync("held", held_);
      archive.sync("pages", pages_);
      archive.sync("on_book", on_book_);
      archive.sync("pen_column", pen_column_);
      archive.sync("pen_row", pen_row_);
    });
  }

  // ---- the 68000's bus ----
  // One bus cycle: `lanes` has a bit for each byte strobed (2 the even, upper one; 1 the odd).
  std::uint16_t bus_read(std::uint32_t address) {
    address &= kAddressMask & ~1U;
    take_bus();
    const std::uint16_t open = cpu_.getIRC();
    if (address >= kRam) {
      wait_for_ram();
      debug_.ram_access(address, false);
      return ram_[address >> 1 & (kRamWords - 1)];
    }
    if (address < kRegisters) {
      wait_for_cartridge();
      return cartridge_.read(address, open);
    }
    if (address >= kVideo) {
      return read_video(address, open);
    }
    return address < kRegisters + 0x20 ? read_register(address) : open;
  }

  void bus_write(std::uint32_t address, std::uint16_t value, int lanes) {
    address &= kAddressMask & ~1U;
    take_bus();
    if (address >= kRam) {
      wait_for_ram();
      debug_.ram_access(address, true);
      const unsigned mask = ((lanes & 2) != 0 ? 0xFF00U : 0U) | ((lanes & 1) != 0 ? 0x00FFU : 0U);
      std::uint16_t& word = ram_[address >> 1 & (kRamWords - 1)];
      word = static_cast<std::uint16_t>((word & ~mask) | (value & mask));
    } else if (address < kRegisters) {
      wait_for_cartridge();
      cartridge_.write(address, value, lanes);
    } else if (address >= kVideo) {
      write_video(address, value, lanes);
    } else {
      write_register(address, value, lanes);
    }
  }

  void acknowledge(int level) {
    if (level == kVoiceLevel) {
      voice_asks_ = false;
    } else {
      vdp_.acknowledge(level);
    }
    set_level();
  }

  void advance(int cycles) {
    advance_clock(cycles);
    ram_refresh_ += cycles;
    cartridge_refresh_ += cycles;
    while (vdp_time_ <= clock_ * kCpuClocks) {
      vdp_time_ += vdp_.step();
    }
    if (voice_.busy()) {
      voice_.run_to(frame_cycle_, synth_);
      voice_asks_ = voice_.take_empty() || voice_asks_;
    }
    set_level();
  }

  // Without side effects, for the tools.
  [[nodiscard]] std::uint8_t peek(std::uint32_t address) {
    address &= kAddressMask;
    std::uint16_t word = kNothing;
    if (address >= kRam) {
      word = ram_[address >> 1 & (kRamWords - 1)];
    } else if (address < kRegisters) {
      word = cartridge_.read(address & ~1U, kNothing);
    }
    return static_cast<std::uint8_t>((address & 1) != 0 ? word : word >> 8);
  }
  void poke(std::uint32_t address, std::uint8_t value) {
    address &= kAddressMask;
    if (address >= kRam) {
      std::uint16_t& word = ram_[address >> 1 & (kRamWords - 1)];
      word = static_cast<std::uint16_t>((address & 1) != 0 ? (word & 0xFF00) | value : (word & 0x00FF) | value << 8);
    }
  }

private:
  enum Key : std::size_t { kRed = 4, kPenButton, kNextPage, kPreviousPage, kOtherPlane, kKeyCount };
  static constexpr int kVoiceLevel = 3;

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
      const std::uint16_t word = words_[address / 2 % words_.size()];
      return static_cast<std::uint8_t>((address & 1) != 0 ? word : word >> 8);
    }
    void poke(std::uint64_t address, std::uint8_t value) override {
      std::uint16_t& word = words_[address / 2 % words_.size()];
      word = static_cast<std::uint16_t>((address & 1) != 0 ? (word & 0xFF00) | value : (word & 0x00FF) | value << 8);
    }

  private:
    std::string name_;
    std::span<std::uint16_t> words_;
  };

  static void check_image(std::span<const std::uint8_t> image, const std::string& name) {
    constexpr std::size_t kLargest = 0x800000;
    if (image.empty() || image.size() > kLargest) {
      throw std::invalid_argument(name + " isn't a Pico's cartridge: they have up to 8M");
    }
  }

  void insert(bool restored) {
    batteries_.remove();
    cartridge_.insert(image_, image_.empty() ? megadrive::Game{} : megadrive::find_game(image_));
    if (const auto memory = cartridge_.kept(); !memory.empty()) {
      batteries_.insert(sha1_hex(std::as_bytes(std::span(image_))), memory);
    }
    cartridge_domain_.rebind(image_);
    cartridge_ram_domain_.rebind(cartridge_.kept());
    if (restored) {
      return;
    }
    const unsigned regions = megadrive::read_header(image_).regions;
    if (message_ && regions != 0 && (regions & model_.region) == 0) {
      using megadrive::Header;
      message_((regions & Header::kEurope) != 0    ? "This book is for the European console."
               : (regions & Header::kAmerica) != 0 ? "This book is for the American console."
                                                   : "This book is for the Japanese console.");
    }
    power_on(); // it goes in with the power off
  }

  // ---- power and reset ----
  void power_on() override {
    ram_.fill(0);
    vdp_.power_on();
    cartridge_.power_on();
    ram_refresh_ = cartridge_refresh_ = 0;
    pages_ = 0; // the book is shut
    on_book_ = false;
    held_ = 0;
    start();
  }
  void reset_line() override {
    vdp_.reset();
    cartridge_.reset();
    start();
  }
  void start() {
    vdp_time_ = clock_ * kCpuClocks;
    stalled_ = false;
    voice_.reset();
    voice_asks_ = false;
    tones_.reset(false);
    level_ = 0;
    cpu_.setIPL(0);
    cpu_.reset();
  }

  // ---- the keys, the pen and the pages ----
  void sample(const InputFrame& input) {
    unsigned held = 0;
    for (std::size_t index = 0; index < keys_.size(); ++index) {
      held |= input.pressed(keys_[index]) ? 1U << index : 0U;
    }
    const unsigned pressed = held & ~held_;
    held_ = held;
    constexpr std::uint8_t kLastPage = 0x3F; // a sensor for each
    if ((pressed >> kNextPage & 1) != 0) {
      pages_ = static_cast<std::uint8_t>((pages_ << 1 | 1) & kLastPage);
    }
    if ((pressed >> kPreviousPage & 1) != 0) {
      pages_ = static_cast<std::uint8_t>(pages_ >> 1);
    }
    on_book_ = on_book_ != ((pressed >> kOtherPlane & 1) != 0);
    pen_column_ = input.axis(pen_x_) * kPenColumns / (kPenMost + 1);
    pen_row_ = input.axis(pen_y_) * (on_book_ ? kBookRows : kBoardRows) / (kPenMost + 1);
  }

  std::uint16_t read_register(std::uint32_t address) {
    const int x = kPenLeft + pen_column_;
    const int y = (on_book_ ? kBookTop : kBoardTop) + pen_row_;
    int value = 0;
    switch (address >> 1 & 15) {
    case 0:
      value = model_.version;
      break;
    case 1: {
      polled_ = true;
      constexpr unsigned kFirstKeys = 0x1F; // the four colours and the red one
      value = static_cast<int>(~((held_ & kFirstKeys) | (held_ >> kPenButton & 1) << 7) & 0xFF);
      break;
    }
    case 2:
      polled_ = true;
      value = x >> 8;
      break;
    case 3:
      value = x & 0xFF;
      break;
    case 4:
      value = y >> 8;
      break;
    case 5:
      value = y & 0xFF;
      break;
    case 6:
      polled_ = true;
      value = pages_;
      break;
    case 8:
      value = voice_.space();
      break;
    case 9:
      return voice_.busy() ? 0 : 0x8000;
    default:
      break;
    }
    return static_cast<std::uint16_t>(value << 8 | value);
  }

  // Programs also write "SEGA" at 800018h, as for the Mega Drive's licence check. What it does isn't known.
  void write_register(std::uint32_t address, std::uint16_t value, int lanes) {
    const auto high = static_cast<std::uint8_t>(value >> 8);
    if (address == kRegisters + 0x10) {
      voice_.run_to(frame_cycle_, synth_);
      if ((lanes & 2) != 0) {
        voice_.write_data(high);
      }
      if ((lanes & 1) != 0) {
        voice_.write_data(static_cast<std::uint8_t>(value));
      }
    } else if (address == kRegisters + 0x12 && (lanes & 2) != 0) {
      voice_.run_to(frame_cycle_, synth_);
      voice_.write_control(high);
    }
  }

  // ---- the 68000's waits ----
  void set_level() {
    if (const int level = std::max(vdp_.interrupt_level(), voice_asks_ ? kVoiceLevel : 0); level != level_) {
      level_ = level;
      cpu_.setIPL(static_cast<std::uint8_t>(level));
    }
  }
  void take_bus() {
    while (vdp_.holds_bus()) {
      if (vdp_.frame_ready()) {
        stalled_ = true; // a copy can take many frames: the rest of the wait comes after this instruction
        return;
      }
      cpu_.sync(1);
    }
  }
  // The memories have to be refreshed: an access that comes then is held up.
  static int refresh_wait(int& count, int first, int period, int most) {
    count %= period;
    return count < first ? 0 : std::min(most, period - count);
  }
  void wait_for_cartridge() {
    constexpr int kPeriod = 128;
    if (const int wait = refresh_wait(cartridge_refresh_, 121, kPeriod, 2); wait != 0) {
      cpu_.sync(wait);
      cartridge_refresh_ -= kPeriod;
    }
  }
  void wait_for_ram() {
    constexpr int kPeriod = 132;
    if (const int wait = refresh_wait(ram_refresh_, 113, kPeriod, 3); wait != 0) {
      cpu_.sync(wait);
      ram_refresh_ = 0;
    }
  }
  // Whoever asked waits for the chip. A read that was never set up would wait for ever.
  template <class Busy>
  void wait_while(Busy busy) {
    constexpr int kMost = 20'000;
    for (int count = 0; count < kMost && busy(); ++count) {
      cpu_.sync(1);
    }
  }

  // ---- the video chip's ports ----
  std::uint16_t read_video(std::uint32_t address, std::uint16_t open) {
    if ((address & 0x0700E0) != 0) {
      return open;
    }
    switch (address >> 2 & 7) {
    case 0:
      vdp_.ask_data();
      wait_while([this] { return !vdp_.data_ready(); });
      return vdp_.read_data();
    case 1:
      return static_cast<std::uint16_t>((open & ~unsigned{Vdp::kStatusBits}) | vdp_.read_status());
    case 2:
    case 3:
      return vdp_.read_counters();
    default:
      return open;
    }
  }
  void write_video(std::uint32_t address, std::uint16_t value, int lanes) {
    if ((address & 0x0700E0) != 0) {
      return;
    }
    switch (address >> 2 & 7) {
    case 0:
      wait_while([this] { return vdp_.queue_full(); });
      vdp_.write_data(value);
      break;
    case 1:
      vdp_.write_control(value);
      break;
    case 4:
    case 5:
      if ((lanes & 1) != 0) {
        play();
        tones_.write_byte(static_cast<std::uint8_t>(value));
      }
      break;
    case 6:
      vdp_.write_test_address(value);
      break;
    case 7:
      vdp_.write_test_data(value);
      break;
    default:
      break;
    }
    set_level();
  }

  // For the video chip.
  std::uint16_t vdp_read(std::uint32_t address) {
    address &= kAddressMask & ~1U;
    if (address >= kRam) {
      return ram_[address >> 1 & (kRamWords - 1)];
    }
    return address < kRegisters ? cartridge_.read(address, kNothing) : kNothing;
  }
  static void vdp_sound_interrupt(bool /*on*/) {}
  static void vdp_line_blank(bool /*on*/) {}

  // ---- sound and picture ----
  void play() {
    const std::int64_t end = clock_ * kCpuClocks;
    while (tone_time_ + kToneClocks <= end) {
      tone_time_ += kToneClocks;
      const std::int64_t time = tone_time_ / kCpuClocks - (clock_ - frame_cycle_);
      tones_.tick(false, 0, synth_, static_cast<std::uint32_t>(std::max<std::int64_t>(time, 0)));
    }
  }

  // On the board the programs show where the pen is. On the book the child sees it, so that a mark stands in for that.
  void paint() {
    view_ = megadrive::arrange_picture(vdp_, model_.pal, border_, picture_);
    if (!on_book_ || !pen_mark_ || view_.width == 0) {
      return;
    }
    constexpr int kArm = 5;
    constexpr std::uint32_t kInvert = 0x00FFFFFF;
    const int x = pen_column_ * view_.width / kPenColumns;
    const int y = pen_row_ * view_.height / kBookRows;
    const auto mark = [&](int column, int row) {
      if (column >= 0 && column < view_.width && row >= 0 && row < view_.height) {
        picture_[static_cast<std::size_t>(row) * static_cast<std::size_t>(view_.width) +
                 static_cast<std::size_t>(column)] ^= kInvert;
      }
    };
    for (int step = -kArm; step <= kArm; ++step) {
      mark(x + step, y);
      if (step != 0) {
        mark(x, y + step);
      }
    }
  }

  const Model& model_;
  Processor cpu_{*this};
  Vdp vdp_;
  devices::Sega315_5641 voice_;
  devices::Sn76489 tones_;
  std::vector<std::uint8_t> image_;
  megadrive::Cartridge cartridge_;
  CartridgeBatteries batteries_{"Pico-books"};
  std::array<std::uint16_t, kRamWords> ram_{};

  // In the crystal's clocks: up to where each has run.
  std::int64_t vdp_time_ = 0;
  std::int64_t tone_time_ = 0;
  bool stalled_ = false; // the 68000 still has to wait for the bus
  int ram_refresh_ = 0;  // cycles since the last
  int cartridge_refresh_ = 0;
  int level_ = 0; // the interrupts'
  bool voice_asks_ = false;

  std::array<std::size_t, kKeyCount> keys_{};
  std::size_t pen_x_ = 0;
  std::size_t pen_y_ = 0;
  unsigned held_ = 0;
  std::uint8_t pages_ = 0; // a bit for each that is turned
  bool on_book_ = false;   // the pen: over the book, not the board
  int pen_column_ = 0;
  int pen_row_ = 0;

  bool border_ = false;
  bool pen_mark_ = true;
  std::vector<std::uint32_t> picture_;
  VideoView view_{};

  ImageSlot cartridge_slot_;
  SlotBay bay_;
  MessageSink message_;
  M68000Debug<Processor> debug_{cpu_, clock_};
  SystemBus bus_{*this};
  WordDomain ram_domain_{"RAM", ram_};
  WordDomain picture_domain_{"VRAM", vdp_.video_ram()};
  WordDomain colour_domain_{"Colour RAM", vdp_.colour_ram()};
  WordDomain scroll_domain_{"Scroll RAM", vdp_.scroll_ram()};
  ByteSpanDomain cartridge_domain_{"Cartridge", std::span<std::uint8_t>{}, false};
  ByteSpanDomain cartridge_ram_domain_{"Cartridge RAM", std::span<std::uint8_t>{}};
};

Machine& board(const Moira& cpu) { return static_cast<const Processor&>(cpu).machine_; }

void Moira::sync(int cycles) {
  clock += cycles;
  board(*this).advance(cycles);
}
std::uint8_t Moira::read8(std::uint32_t address) const {
  const std::uint16_t word = board(*this).bus_read(address);
  return static_cast<std::uint8_t>((address & 1) != 0 ? word & 0xFF : word >> 8);
}
std::uint16_t Moira::read16(std::uint32_t address) const { return board(*this).bus_read(address); }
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
bool Moira::acceptsTasWrite(std::uint32_t /*address*/) const { return false; }
IrqMode Moira::readIrqVector(std::uint8_t level, std::uint8_t* /*vector*/) const {
  board(*this).acknowledge(level);
  return IrqMode::AUTO;
}

#define VITRINE_MOIRA_HOST_SYNC
#define VITRINE_MOIRA_HOST_READ16_DASM
#define VITRINE_MOIRA_HOST_ACCEPTS_TAS_WRITE
#define VITRINE_MOIRA_HOST_READ_IRQ_VECTOR
#include "moira_hooks.h"

class PicoFactory final : public CoreFactory {
public:
  const CoreInfo& info() const override {
    static const CoreInfo kInfo{
        "pico",
        "",
        "Pico",
        "Sega Pico",
        "Emmanuel Vadot, ares team, Vitrine contributors",
        "Sega's console for small children, of 1993: a Mega Drive's processor and picture, with "
        "a pen, a board to draw on, and books for cartridges.",
        "Sega",
        1993};
    return kInfo;
  }

  [[nodiscard]] std::span<const ModelParts> parts() const override {
    static const std::vector<ModelParts> kParts = {
        {"pico_us|pico_jp", "Motorola 68000, 7.67 MHz", "Sega 315-5313", "SN76489 in the video chip, Sega 315-5641",
         "64K, 64K for the picture", "cartridge"},
        {"pico_eu", "Motorola 68000, 7.60 MHz", "Sega 315-5313", "SN76489 in the video chip, Sega 315-5641",
         "64K, 64K for the picture", "cartridge"}};
    return kParts;
  }

  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    return model_presets(sync_schema(), "model", "Sega ");
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      std::vector<SettingOption> models;
      for (const Model& model : kModels) {
        models.push_back({model.value, model.name});
      }
      schema.add_enum(
          "model", "Model",
          "Some books start on their own region's console only. America and Japan have 60 pictures a second, "
          "Europe 50.",
          "pico_us", std::move(models));
      return schema;
    }();
    return kSync;
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      schema.add_bool("pen_mark", "Show the pen on the book",
                      "A cross on the picture where the pen is, while it is on the book and not on the board.", true);
      schema.add_bool("border", "Border", "The picture with its border, in the colour that the game chose.", false);
      schema.add_int("volume", "Volume", "", 75, 0, 100);
      schema.add_int("voice", "Voice level", "The recorded sounds, in percent.", 100, 0, 100);
      schema.add_int("tones", "Tone level", "The tone generator's part, in percent.", 100, 0, 100);
      return schema;
    }();
    return kSettings;
  }

  std::map<std::string, std::string> default_bindings() const override {
    return {{"P1 Up", "Up, Pad1 Up"},
            {"P1 Down", "Down, Pad1 Down"},
            {"P1 Left", "Left, Pad1 Left"},
            {"P1 Right", "Right, Pad1 Right"},
            {"P1 Red Button", "Space, Pad1 B"},
            {"P1 Pen Button", "Z, Mouse Left, Pad1 A"},
            {"P1 Next Page", "PageDown, Pad1 RB"},
            {"P1 Previous Page", "PageUp, Pad1 LB"},
            {"P1 Pen to Book or Board", "Tab, Mouse Right, Pad1 Y"}};
  }

  std::unique_ptr<emu::Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Machine>(find_model(params.sync_settings.get_string("model")), params);
  }
};

} // namespace pico

const emu::CoreFactory& pico_factory() {
  static const pico::PicoFactory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
