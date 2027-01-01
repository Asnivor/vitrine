// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2025 StrikerX3 and Ymir contributors
// Derived from: Ymir @ d82da4045e libs/ymir-core/src/ymir/sys/saturn.cpp, include/ymir/sys/*
// The clocks of the processors' writes: Mednafen, beetle-saturn-libretro @ 863e8760cc mednafen/ss/{scu.inc,sh7095.inc},
// and how long they hold up the VDP1: vdp1.c
// Modifications: Copyright (C) 2026 Vitrine contributors

// Sega's Saturn of 1994: two SH-2 at 27 or 29 MHz on one bus, the VDP1 for sprites and polygons, the VDP2 for the
// planes behind them, a 68EC000 with the SCSP for sound, a CD drive with a computer of its own, and the SCU between
// them all.
//
//   0000000h  the BIOS, 512K            5800000h  the CD block
//   0100000h  the manager (SMPC)        5A00000h  the sound's memory, 512K, and the SCSP
//   0180000h  the backup RAM, 32K       5C00000h  the VDP1: memory, picture, registers
//   0200000h  1M of slower RAM          5E00000h  the VDP2: memory, colours, registers
//   1000000h  one SH-2 calls the other  5FE0000h  the SCU
//   2000000h  the cartridge             6000000h  1M of RAM
//
// Time is in the SH-2s' clocks, whose rate the program can change. See docs/saturn.md.

#include "cores/saturn/saturn.h"

#include "common/least.h"
#include "cores/saturn/bus_times.h"
#include "cores/saturn/cartridge.h"
#include "cores/saturn/controllers.h"
#include "cores/saturn/follower.h"
#include "cores/saturn/manager.h"
#include "cores/saturn/sound_aside.h"
#include "cores/saturn/sound_board.h"
#include "cores/shared/cartridge_batteries.h"
#include "cores/shared/disc_slot.h"
#include "cores/shared/kept_memory.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/sh_debug.h"
#include "cores/shared/slot_bay.h"
#include "devices/cpu/sh2/sh7604.h"
#include "devices/cpu/sh2/sh7604_recompiler.h"
#include "devices/rtc/start_time.h"
#include "devices/soc/saturn_scu/scu.h"
#include "devices/storage/memory_card/saturn/saturn_backup.h"
#include "devices/storage/optical/saturn_cd/saturn_cd.h"
#include "devices/video/saturn_vdp1/vdp1.h"
#include "devices/video/saturn_vdp2/vdp2.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <limits>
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
using devices::SaturnVdp1;
using devices::SaturnVdp2;
using devices::Scsp;
using devices::optical::SaturnCd;
using saturn::Cartridge;
using saturn::Follower;
using saturn::Held;
using saturn::Manager;
using saturn::Peripheral;
using saturn::SoundAside;

constexpr std::size_t kBiosSize = 0x80000, kWorkSize = 0x100000, kBackupSize = 0x8000;
constexpr std::size_t kSmallestRom = 0x400; // our own test ROM's

constexpr const char* kWorldBios = "saturn.bios";
constexpr const char* kJapaneseBios = "saturn.bios_jp";
constexpr const char* kHitachiBios = "saturn.bios_hisaturn";
constexpr const char* kVictorBios = "saturn.bios_vsaturn";

struct Model {
  const char* value;
  const char* name;
  const char* bios;
  std::uint8_t area; // as the manager reports it
  bool pal;
  bool japanese;
};
constexpr std::array<Model, 5> kModels{{{"us", "Sega Saturn (America)", kWorldBios, 0x4, false, false},
                                        {"eu", "Sega Saturn (Europe, PAL)", kWorldBios, 0xC, true, false},
                                        {"jp", "Sega Saturn (Japan)", kJapaneseBios, 0x1, false, true},
                                        {"hisaturn", "Hitachi HiSaturn (Japan)", kHitachiBios, 0x1, false, true},
                                        {"vsaturn", "Victor V-Saturn (Japan)", kVictorBios, 0x1, false, true}}};

const Model& model_of(std::string_view value) {
  const auto found = std::ranges::find(kModels, value, &Model::value);
  return found != kModels.end() ? *found : kModels.front();
}

// The SH-2s' clocks a second, times `part`: the slower rate for pictures of 320 dots, the faster for 352.
struct Rates {
  std::int64_t part, slow, fast;
};
constexpr Rates kNtscRates{11, 295'312'500, 315'000'000}, kPalRates{4, 106'640'625, 113'750'000};

struct ButtonName {
  const char* name;
  std::uint16_t bit;
  const char* key; // the first player's
  const char* pad;
};
constexpr std::array<ButtonName, 13> kButtons{{{"Up", Held::kUp, "Up", "Up"},
                                               {"Down", Held::kDown, "Down", "Down"},
                                               {"Left", Held::kLeft, "Left", "Left"},
                                               {"Right", Held::kRight, "Right", "Right"},
                                               {"A", Held::kA, "Z", "A"},
                                               {"B", Held::kB, "X", "B"},
                                               {"C", Held::kC, "C", "RB"},
                                               {"X", Held::kX, "A", "X"},
                                               {"Y", Held::kY, "S", "Y"},
                                               {"Z", Held::kZ, "D", "LB"},
                                               {"L", Held::kL, "Q", "LT"},
                                               {"R", Held::kR, "W", "RT"},
                                               {"Start", Held::kStart, "Return", "Start"}}};
constexpr int kMostPlayers = 8;  // that have controls by themselves: the frontend knows as many gamepads
constexpr int kAimMost = 10'000; // a gun's axes, over the whole picture

struct PortChoice {
  const char* value;
  const char* label;
  Peripheral kind;
};
constexpr std::array<PortChoice, 8> kPortChoices{{{"pad", "Control pad", Peripheral::Pad},
                                                  {"analog", "3D control pad", Peripheral::Analog},
                                                  {"wheel", "Arcade racer, a wheel", Peripheral::Wheel},
                                                  {"stick", "Mission stick", Peripheral::Stick},
                                                  {"sticks", "Two mission sticks", Peripheral::TwoSticks},
                                                  {"mouse", "Mouse", Peripheral::Mouse},
                                                  {"gun", "Light gun", Peripheral::Gun},
                                                  {"none", "Nothing", Peripheral::None}}};
constexpr const char* kBox = "box"; // the six-player adaptor

// The language in the last of the four bytes that the battery keeps.
struct Language {
  const char* value;
  const char* label;
  std::uint8_t code;
};
constexpr std::uint8_t kEnglish = 0, kJapanese = 5;
constexpr std::array<Language, 6> kLanguages{{{"english", "English", kEnglish},
                                              {"german", "German", 1},
                                              {"french", "French", 2},
                                              {"spanish", "Spanish", 3},
                                              {"italian", "Italian", 4},
                                              {"japanese", "Japanese", kJapanese}}};

// A backup memory as the file it came from, or as a plain one if that is a single save, or another size, or nothing.
MediaBay::Written backup_as_file(std::span<const std::uint8_t> file, const std::string& name,
                                 std::span<const std::uint8_t> memory) {
  const auto parts = devices::saturn_backups(file);
  const auto same = std::ranges::find(parts, memory.size(), &devices::SaturnBackup::size);
  std::string extension = file_extension(name);
  if (same == parts.end() || extension.empty()) {
    return {{memory.begin(), memory.end()}, memory.size() == kBackupSize ? "bkr" : "bcr", !file.empty()};
  }
  std::vector<std::uint8_t> image(file.begin(), file.end());
  devices::put_saturn_backup(image, *same, memory);
  return {std::move(image), std::move(extension)};
}

KeptMemory::Format backup_format(std::size_t size) {
  return {[size](auto file) { return devices::saturn_backup_with(file, size); }, backup_as_file};
}

class AddressSpace final : public MemoryDomain {
public:
  static constexpr std::uint32_t kSize = 0x8000000;
  using Peek = std::function<std::uint8_t(std::uint32_t)>;
  using Poke = std::function<void(std::uint32_t, std::uint8_t)>;

  AddressSpace(Peek peek, Poke poke) : peek_(std::move(peek)), poke_(std::move(poke)) {}

  [[nodiscard]] std::string_view name() const override { return "System Bus"; }
  [[nodiscard]] std::uint64_t size() const override { return kSize; }
  [[nodiscard]] std::uint8_t peek(std::uint64_t address) const override {
    return peek_(static_cast<std::uint32_t>(address % kSize));
  }
  void poke(std::uint64_t address, std::uint8_t value) override {
    poke_(static_cast<std::uint32_t>(address % kSize), value);
  }

private:
  Peek peek_;
  Poke poke_;
};

// Memory that the picture is drawn from, which is told of what others change there.
class PictureDomain final : public MemoryDomain {
public:
  using Poke = void (devices::SaturnVdp2::*)(std::uint32_t, std::uint8_t);
  PictureDomain(std::string name, devices::SaturnVdp2& chip, std::span<const std::uint8_t> bytes, Poke poke)
      : name_(std::move(name)), chip_(chip), bytes_(bytes), poke_(poke) {}
  [[nodiscard]] std::string_view name() const override { return name_; }
  [[nodiscard]] std::uint64_t size() const override { return bytes_.size(); }
  [[nodiscard]] bool writable() const override { return true; }
  [[nodiscard]] std::uint8_t peek(std::uint64_t address) const override { return bytes_[address % bytes_.size()]; }
  void poke(std::uint64_t address, std::uint8_t value) override {
    (chip_.*poke_)(static_cast<std::uint32_t>(address % bytes_.size()), value);
  }

private:
  std::string name_;
  devices::SaturnVdp2& chip_;
  std::span<const std::uint8_t> bytes_;
  Poke poke_;
};

class Machine final : public MachineBase, private Manager::Console, private SaturnVdp2::Console {
public:
  using Cpu = devices::Sh7604<Machine>;
  using Scu = devices::SaturnScu<Machine>;

  Machine(const Model& model, const CoreCreateParams& params)
      : MachineBase(model.name, Scsp::kClockHz, kLongestFrame), model_(model),
        rates_(model.pal ? kPalRates : kNtscRates), master_(*this, false), slave_(*this, true), scu_(*this),
        manager_(*this), vdp2_(*this, vdp1_, model.pal), sound_time_(Scsp::kClockHz * rates_.part, rates_.slow),
        disc_time_(SaturnCd::kClockHz * rates_.part, rates_.slow),
        automatic_(params.sync_settings.get_string("cartridge") == "auto"),
        chosen_(chosen_cartridge(params.sync_settings.get_string("cartridge"))),
        disc_slot_("cdrom", "CD-ROM",
                   [this](const devices::optical::CdImage* disc, bool restored) { insert_disc(disc, restored); }),
        cartridge_slot_({"cartridge", "ROM cartridge", {"bin"}, false}, check_rom,
                        [this](std::span<const std::uint8_t> rom, const std::string&, bool restored) {
                          insert_rom(rom, restored);
                        }),
        debug_(
            master_, now_, [this](std::uint32_t address) { return peek_word(address); }, "SH-2", true),
        bus_([this](std::uint32_t address) { return peek(address); },
             [this](std::uint32_t address, std::uint8_t value) { poke(address, value); }),
        bios_(load_bios(model, params)) {
    manager_.set_area(model.area);
    read_clock_start(params);
    prepare_kept(params.sync_settings.get_string("language"));
    plug_in(params);
    add_power_buttons();

    batteries_.add("settings", manager_.kept(), first_kept_);
    bay_.attach(disc_slot_);
    bay_.attach(cartridge_slot_);
    bay_.attach(memory_.slot());
    bay_.attach(memory_cartridge_.slot());
    add_domain(high_domain_);
    add_domain(bus_);
    add_domain(low_domain_);
    add_domain(vdp1_domain_);
    add_domain(vdp2_domain_);
    add_domain(colour_domain_);
    add_domain(sound_domain_);
    add_domain(backup_domain_);
    add_domain(bios_domain_);
    offer<MediaBay>(bay_);
    offer<SaveRam>(batteries_);
    offer_debugger(debug_);
    choose_cartridge();
    power_on();
  }

  // ---- emu::Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_frame(input);
    manager_.set_reset_button(reset_held_);
    read_input(input);
    manager_.clear_polled();
    meet_sound();        // a debugger may have begun to watch
    vdp1_.take_memory(); // or have written there
    const unsigned before = vdp2_.finished();
    while (vdp2_.finished() == before) {
      constexpr int kMostAtOnce = 600; // about a sample of the sound
      limit_ = std::min(next_event(), now_ + kMostAtOnce);
      run_processors();
      now_ = std::max(now_, limit_);
      run_devices();
    }
    vdp2_.settle();
    meet_sound();
    master_.wake();
    slave_.wake();
    polled_ = manager_.polled();
    return end_frame(flags, frame_cycle_);
  }

  [[nodiscard]] Rational refresh_rate() const override {
    const auto clocks = static_cast<std::uint64_t>(wide() ? 1820 : 1708);
    const auto halves = static_cast<std::uint64_t>((model_.pal ? 626 : 526) - (vdp2_.interlaced() ? 1 : 0));
    return {static_cast<std::uint64_t>(fast_ ? rates_.fast : rates_.slow) * 2,
            clocks * halves * static_cast<std::uint64_t>(rates_.part)};
  }

  [[nodiscard]] VideoView video() const override {
    // As much of a television's picture as the dots cover.
    const int across = model_.pal ? (wide() ? 365 : 354) : (wide() ? 302 : 293);
    return {vdp2_.pixels().data(), vdp2_.dots(), vdp2_.lines(), vdp2_.dots(), across, field_lines()};
  }

  void put_settings(const SettingsValues& settings) override {
    use_recompiler(master_code_, master_, slave_code_.get(), settings.get_bool("recompiler"));
    use_recompiler(slave_code_, slave_, master_code_.get(), settings.get_bool("recompiler"));
    sound_.chip().use_recompiler(settings.get_bool("recompiler"));
    vdp2_.draw_aside(settings.get_bool("picture_aside"));
    vdp1_.draw_aside(settings.get_bool("sprites_aside"));
    const bool aside = settings.get_bool("sound_aside") && SoundAside::worthwhile();
    if (aside != (sound_aside_ != nullptr)) { // between pictures, when nothing is under way
      aside_runs_ = false;
      sound_aside_ = aside ? std::make_unique<SoundAside>(sound_) : nullptr;
    }
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("saturn", 5, [&] {
      disc_slot_.sync_state(archive);
      cartridge_slot_.sync_state(archive);
      if (archive.section_version() >= 4) {
        memory_.slot().sync_state(archive);
        memory_cartridge_.slot().sync_state(archive);
      }
      batteries_.sync_state(archive);
      archive.sync("fast", fast_);
      archive.sync("now", now_);
      archive.sync("bus_free", bus_times_.free());
      if (archive.section_version() >= 5) {
        bus_times_.sync_state(archive);
      } else {
        bus_times_.forget_turns();
      }
      archive.sync("chips_free", chips_free_);
      archive.sync("slave_on", slave_on_);
      archive.sync("vector", vector_);
      archive.sync("sprites_time", sprites_time_);
      if (archive.section_version() >= 3) {
        archive.sync("sprites_held", sprites_held_);
      } else {
        sprites_held_ = 0;
      }
      archive.sync("sounded", sounded_);
      archive.sync("sound_calls", sound_calls_);
      archive.sync("second", second_);
      archive.sync_array("output", std::span(output_));
      if (archive.is_reading()) {
        set_rates();
      }
      sound_time_.sync_state(archive, "sound_time");
      disc_time_.sync_state(archive, "disc_time");
      archive.section("master", 1, [&] { master_.sync_state(archive); });
      archive.section("slave", 1, [&] { slave_.sync_state(archive); });
      scu_.sync_state(archive);
      manager_.sync_state(archive);
      cartridge_.sync_state(archive);
      drive_.sync_state(archive);
      sound_.sync_state(archive);
      heeds_sound_ = sound_.chip().interrupts_wanted();
      aside_runs_ = aside_runs_ && !heeds_sound_;
      vdp1_.sync_state(archive);
      vdp2_.sync_state(archive);
      archive.sync_array("high", std::span(high_));
      archive.sync_array("low", std::span(low_));
      archive.sync_array("backup", std::span(backup_));
    });
  }

  // ---- the SH-2s' side (devices::Sh7604) ----
  std::uint32_t sh2_read(Cpu& cpu, std::uint32_t address, int bytes, std::int64_t& time) {
    address &= kReach;
    time = take_bus_to_read(time, address, bytes);
    if (address >= kHighRam) {
      if (&cpu == &master_) {
        debug_.ram_access(address, false);
      }
      return load(high_, address & (kWorkSize - 1), bytes);
    }
    const std::uint32_t value = read_bus(address, bytes, time);
    if (address >= 0x5C00000 && address < 0x5D00000) {
      hold_sprites(time, bytes, address < 0x5C80000 ? 41 : 44);
    }
    return value;
  }
  void sh2_lock(Cpu& /*cpu*/) { asks_lock_ = true; }
  void sh2_read_line(Cpu& cpu, std::uint32_t address, std::span<std::uint32_t, 4> line, std::int64_t& time) {
    if ((address & kReach) >= kHighRam) { // the chips always give four long words
      time = take_bus(time, clocks_for(address & kReach, 4), kEarly);
      const std::uint32_t at = address & (kWorkSize - 1);
      for (std::uint32_t index = 0; index < line.size(); ++index) {
        line[index] = load(high_, at + index * 4, 4);
      }
      return;
    }
    for (std::uint32_t& word : line) {
      word = sh2_read(cpu, address, 4, time);
      address += 4;
    }
  }
  void sh2_write(Cpu& cpu, std::uint32_t address, std::uint32_t value, int bytes, std::int64_t& time) {
    address &= kReach;
    time = take_bus_to_write(time, address, bytes);
    if (address >= kHighRam) {
      if (&cpu == &master_) {
        debug_.ram_access(address, true);
      }
      store(high_, address & (kWorkSize - 1), value, bytes);
      return;
    }
    write_bus(address, value, bytes, time);
    if (address >= 0x5C00000 && address < 0x5E00000) {
      hold_sprites(time, bytes, address < 0x5D00000 ? 25 : 22);
    }
  }
  // A write for which the other processor needn't catch up, to the memory where most go. If it isn't one, nothing is
  // done.
  bool sh2_write_soon(Cpu& cpu, std::uint32_t address, std::uint32_t value, int bytes, std::int64_t& time) {
    if (address < kHighRam || asks_lock_ || locked_ ||
        (leads_ ? other_of(first_leads_).time() + kEarly < std::min(time, limit_) : time >= wants_.time)) {
      return false;
    }
    constexpr int kWrite = 4;
    time = bus_times_.take(std::max(time, scu_.busy_until()), kWrite);
    if (&cpu == &master_) {
      debug_.ram_access(address & kReach, true);
    }
    store(high_, address & (kWorkSize - 1), value, bytes);
    return true;
  }
  std::uint8_t sh2_vector(Cpu& cpu, int level) {
    if (&cpu != &master_) { // nobody tells it one
      return static_cast<std::uint8_t>(0x40 + level / 2);
    }
    const std::uint8_t vector = vector_;
    scu_.acknowledge();
    return vector;
  }
  [[nodiscard]] std::int64_t sh2_limit(Cpu& /*cpu*/) const { return std::min(limit_, turn_end_); }
  void sh2_transferred(Cpu& /*cpu*/, int /*channel*/) {}
  void sh2_sent(Cpu& /*cpu*/, std::uint8_t /*value*/) {}

  // ---- the SCU's side (devices::SaturnScu) ----
  std::uint32_t scu_read(std::uint32_t address, int bytes) { return read_bus(address & kReach, bytes, now_); }
  void scu_write(std::uint32_t address, std::uint32_t value, int bytes) {
    write_bus(address & kReach, value, bytes, now_);
  }
  void scu_interrupt(int level, std::uint8_t vector) {
    vector_ = vector;
    master_.set_interrupt(level);
  }

private:
  static constexpr std::uint32_t kReach = AddressSpace::kSize - 1, kHighRam = 0x6000000, kScuFrom = 0x5FE0000;
  static constexpr int kLongestFrame = 1'000'000; // of the SCSP's clocks, with room for a change of the picture's size
  static constexpr std::uint16_t kOpen = 0xFFFF;

  // ---- power and reset ----
  static std::vector<std::uint8_t> load_bios(const Model& model, const CoreCreateParams& params) {
    auto rom = params.firmware ? params.firmware(model.bios) : std::nullopt;
    if (!rom || rom->size() < kSmallestRom || rom->size() > kBiosSize) {
      throw std::runtime_error(std::string("The ") + model.name + " needs its BIOS of 512K: see the firmware manager.");
    }
    rom->resize(kBiosSize, 0xFF);
    return std::move(*rom);
  }
  void read_clock_start(const CoreCreateParams& params) {
    const auto start = devices::parse_start_time(params.sync_settings.get_string("clock_start"));
    if (!start) {
      throw std::runtime_error("The Saturn's clock setting must be a date and time: YYYY-MM-DD HH:MM:SS.");
    }
    const std::chrono::year_month_day date{std::chrono::year{start->year},
                                           std::chrono::month{static_cast<unsigned>(start->month)},
                                           std::chrono::day{static_cast<unsigned>(start->day)}};
    const auto day = std::chrono::sys_days(date).time_since_epoch();
    constexpr int kMinute = 60, kHour = 3600;
    clock_start_ = std::chrono::duration_cast<std::chrono::seconds>(day).count() + start->hour * kHour +
                   start->minute * kMinute + start->second;
  }
  // The console asks for the language and the time at its first start, unless it has been told.
  void prepare_kept(std::string_view language) {
    if (language == "ask") {
      return;
    }
    const auto found = std::ranges::find(kLanguages, language, &Language::value);
    const std::uint8_t own = model_.japanese ? kJapanese : kEnglish;
    first_kept_[Manager::kOwnBytes - 1] = found != kLanguages.end() ? found->code : own;
    first_kept_.back() = 1;
    manager_.kept() = first_kept_;
  }

  void power_on() override {
    fast_ = false;
    set_rates();
    bus_times_.reset();
    now_ = chips_free_ = sprites_time_ = sprites_held_ = sounded_ = 0;
    sound_time_.restart();
    disc_time_.restart();
    std::ranges::fill(high_, std::uint8_t{0});
    std::ranges::fill(low_, std::uint8_t{0});
    second_ = 0;
    vector_ = 0;
    sound_calls_ = false;
    cartridge_.clear();
    manager_.set_seconds(clock_start_);
    manager_.reset();
    scu_.power_on();
    vdp2_.settle(); // it may be drawing from the frame buffer
    vdp1_.power_on();
    vdp2_.power_on(now_);
    sound_.power_on();
    meet_sound();
    drive_.reset(true, disc_time_.now());
    slave_on_ = false;
    slave_.power_on(now_);
    master_.power_on(now_);
    master_.set_interrupt(0);
    slave_.set_interrupt(0);
  }
  // The button only tells the program, which starts again by itself.
  void reset_line() override {}

  void set_rates() {
    const std::int64_t rate = fast_ ? rates_.fast : rates_.slow;
    sound_time_.set_rate(rate);
    disc_time_.set_rate(rate);
  }

  // ---- what the manager does (Manager::Console) ----
  void manager_interrupt() override { scu_.raise(Scu::kManager, now_); }
  void pad_interrupt() override { scu_.raise(Scu::kPad, now_); }
  void latch_beam(int x, int y) override { vdp2_.latch(static_cast<unsigned>(x), static_cast<unsigned>(y)); }
  void set_second_processor(bool on) override {
    if (on && !slave_on_) {
      slave_.reset(now_);
    }
    slave_on_ = on;
  }
  void set_sound_processor(bool on) override {
    meet_sound();
    sound_.set_running(on);
  }
  void reset_console() override {
    manager_.reset();
    drive_.reset(false, disc_time_.now());
    reset_chips(false);
    master_.reset(now_);
  }
  void change_clock(bool faster) override {
    reset_chips(faster);
    master_.raise_nmi();
  }
  void raise_nmi() override { master_.raise_nmi(); }
  [[nodiscard]] bool faster_clock() const override { return fast_; }
  // Their memories stay.
  void reset_chips(bool fast) {
    meet_sound();
    fast_ = fast;
    set_rates();
    slave_on_ = false;
    scu_.reset(false);
    master_.set_interrupt(0);
    slave_.set_interrupt(0);
    vdp2_.settle();
    vdp1_.reset();
    vdp2_.reset(now_);
    sound_.reset();
    meet_sound();
  }

  // ---- what the picture does (SaturnVdp2::Console) ----
  void hblank(bool /*in_vblank*/, std::int64_t now) override {
    now_ = std::max(now_, now);
    scu_.hblank(now_);
  }
  void vblank(bool begins, std::int64_t now) override {
    now_ = std::max(now_, now);
    scu_.vblank(begins, now_);
    if (begins) {
      manager_.vblank();
    }
  }
  void before_vblank(std::int64_t /*now*/) override { manager_.before_vblank(); }

  // ---- time ----
  [[nodiscard]] std::int64_t next_event() const {
    return least<std::int64_t>(vdp2_.next_event(), scu_.next_event(), manager_.next_event(),
                               disc_time_.moment(drive_.next_event()));
  }
  // A chip has been told to do its work, which may be done before the others look up again.
  void plan() { limit_ = std::min(limit_, next_event()); }

  using Recompiler = devices::Sh7604Recompiler<Machine>;
  void use_recompiler(std::unique_ptr<Recompiler>& code, Cpu& cpu, const Recompiler* other, bool on) {
    if (!on) {
      code.reset();
    } else if (code == nullptr) {
      if (auto made = std::make_unique<Recompiler>(cpu, *this, false, other); made->available()) {
        code = std::move(made);
      }
    }
  }

  // One processor, until `end` or until the devices are due. What it does in its cache is nobody else's business, so it
  // may be ahead; but before it uses the bus the other gets as far, so that each sees what the other wrote at its time
  // and waits for its turn.
  template <bool kMaster>
  void run_processor(std::int64_t end) {
    auto& cpu = kMaster ? master_ : slave_;
    // A debugger wants to see each instruction.
    Recompiler* const code = debug_.watching() ? nullptr : (kMaster ? master_code_ : slave_code_).get();
    turn_end_ = end;
    while (cpu.time() < std::min(limit_, turn_end_)) {
      if (cpu.waits()) { // for the other's signal, perhaps
        const std::int64_t to = leads_ ? std::min(turn_end_, other_of(kMaster).time() + kWaitingLead) : turn_end_;
        if (cpu.wait_until(std::min(limit_, to))) {
          return;
        }
      }
      if (code != nullptr) {
        code->run();
        continue;
      }
      if constexpr (kMaster) {
        debug_.instruction(cpu.next(), false);
      }
      cpu.step();
    }
  }
  Cpu& other_of(bool master) { return master ? slave_ : master_; }
  // For an access at `time`. The other one's next may come at the end of an instruction that began before it: then this
  // one has its place on the bus already.
  void bring_up_other(std::int64_t time, int clocks) {
    const bool master = first_leads_;
    leads_ = false;
    wants_ = {.time = time, .clocks = clocks};
    if (master) {
      run_processor<false>(time);
    } else {
      run_processor<true>(time);
    }
    leads_ = true;
    turn_end_ = other_of(master).time() + kLead;
  }
  void run_processors() {
    if (debug_.watching() == skips_waiting_) { // a debugger wants to see each instruction
      skips_waiting_ = !skips_waiting_;
      master_.look_for_waiting(skips_waiting_);
      slave_.look_for_waiting(skips_waiting_);
    }
    while (slave_on_) {
      if (slave_.time() < master_.time()) {
        if (slave_.time() >= limit_) {
          return;
        }
        first_leads_ = false;
        leads_ = true;
        run_processor<false>(master_.time() + kLead);
      } else {
        if (master_.time() >= limit_) {
          return;
        }
        first_leads_ = leads_ = true;
        run_processor<true>(slave_.time() + kLead);
      }
      leads_ = false;
    }
    run_processor<true>(limit_);
  }
  void run_devices() {
    vdp2_.run_to(now_);
    // The second SH-2 has the picture's two signals as levels.
    constexpr int kVblankLevel = 6, kHblankLevel = 2;
    slave_.set_interrupt(vdp2_.in_vblank() ? kVblankLevel : vdp2_.in_hblank() ? kHblankLevel : 0);
    run_sprites(now_);
    scu_.run_to(now_);
    manager_.run_to(now_);
    run_drive(now_);
    run_sound(now_);
  }
  // A processor at the VDP1's memory holds up the drawing: so many clocks for a word, but not longer than it took.
  void hold_sprites(std::int64_t time, int bytes, int clocks) {
    if (time > sprites_held_) {
      vdp1_.hold(static_cast<int>(std::min<std::int64_t>(clocks * (bytes == 4 ? 2 : 1), time - sprites_held_)));
      sprites_held_ = time;
    }
  }
  void run_sprites(std::int64_t time) {
    if (time <= sprites_time_) {
      return;
    }
    vdp1_.run(static_cast<int>(time - sprites_time_));
    sprites_time_ = time;
    if (vdp1_.take_end()) {
      scu_.raise(Scu::kSpritesEnd, now_);
    }
  }
  void run_drive(std::int64_t time) {
    disc_time_.run_to(time);
    drive_.run_to(disc_time_.now());
    if (drive_.take_interrupt()) {
      scu_.raise(Scu::kDisc, now_);
    }
  }
  void run_sound(std::int64_t time) {
    constexpr int kSlot = Scsp::kClocksPerSlot;
    sound_time_.run_to(time);
    while (sounded_ + kSlot <= sound_time_.now()) {
      sounded_ += kSlot;
      if (aside_runs_) {
        if (sound_aside_->step()) {
          sample_times_.push_back(sound_time());
          const auto [left, right] = drive_.take_sample();
          sound_aside_->set_music(left, right);
        }
      } else if (sound_.step()) {
        hear(sound_time(), {sound_.chip().left(), sound_.chip().right()});
        const auto [left, right] = drive_.take_sample();
        sound_.chip().set_music(left, right);
      }
      advance_clock(kSlot);
      second_ += kSlot;
      if (second_ >= Scsp::kClockHz) {
        second_ -= Scsp::kClockHz;
        manager_.count_second();
      }
      if (heeds_sound_) {
        look_at_sound_calls();
      }
    }
  }
  void hear(std::uint32_t time, SoundAside::Levels levels) {
    synth_.add_delta(time, levels[0] - output_[0], levels[1] - output_[1]);
    output_ = levels;
  }
  void look_at_sound_calls() {
    if (const bool calls = sound_.chip().interrupt(); calls != sound_calls_) {
      sound_calls_ = calls;
      if (calls) {
        scu_.raise(Scu::kSound, now_);
      }
    }
  }
  // Before anything looks at the sound board or stops it, and at each picture's end. The board's interrupt needs to be
  // looked at after every step, and the board stays in this thread, while it is on. Its own processor may switch it on,
  // which is noticed here: so this happens at the same times with a second thread and without.
  void meet_sound() {
    if (aside_runs_) {
      std::size_t index = 0;
      sound_aside_->settle([&](const SoundAside::Levels& levels) { hear(sample_times_[index++], levels); });
      sample_times_.clear();
    }
    look_at_sound_calls();
    heeds_sound_ = sound_.chip().interrupts_wanted();
    aside_runs_ = sound_aside_ != nullptr && !heeds_sound_ && !debug_.watching();
  }
  void write_sound_chip(std::uint32_t at, std::uint16_t value, std::uint16_t mask) {
    constexpr std::uint32_t kControl = 0x400, kControlEnd = 0x440; // the interrupts are among these
    if (at >= kControl && at < kControlEnd) {
      meet_sound();
      sound_.chip().write(at, value, mask);
      meet_sound();
    } else if (aside_runs_) {
      sound_aside_->write_chip(at, value, mask);
    } else {
      sound_.chip().write(at, value, mask);
    }
  }

  // ---- the bus ----
  // The two processors have one, and the SCU takes it for its transfers.
  // `early`: how far the other may be behind.
  std::int64_t take_bus(std::int64_t time, int clocks, int early = 0) {
    const bool locks = std::exchange(asks_lock_, false);
    if (std::exchange(locked_, false)) { // nobody comes between
      return bus_times_.take_last(std::max(time, scu_.busy_until()), clocks);
    }
    time = wait_for_bus(time, clocks, early);
    locked_ = locks;
    return time;
  }
  std::int64_t wait_for_bus(std::int64_t time, int clocks, int early) {
    if (leads_ && other_of(first_leads_).time() + early < std::min(time, limit_)) {
      bring_up_other(time, clocks);
      if (std::exchange(wants_.time, kNoTime) == kNoTime) {
        return wants_.end;
      }
    } else if (time >= wants_.time) {
      wants_.end = bus_times_.take(std::max(wants_.time, scu_.busy_until()), wants_.clocks);
      wants_.time = kNoTime;
    }
    return bus_times_.take(std::max(time, scu_.busy_until()), clocks);
  }
  // In the work memory a processor may be as much before the other one: what comes of it is the same as if its program
  // had begun so many clocks sooner. All else has to be in order.
  [[nodiscard]] static int early_at(std::uint32_t address) {
    return address >= kHighRam || address >> 20 == 0x02 ? kEarly : 0;
  }
  [[nodiscard]] static bool on_chips(std::uint32_t address) { return address >= 0x5A00000 && address < 0x5FC0000; }
  std::int64_t take_bus_to_read(std::int64_t time, std::uint32_t address, int bytes) {
    return take_bus(on_chips(address) ? std::max(time, chips_free_) : time, clocks_for(address, bytes),
                    early_at(address));
  }
  // What goes to a video or sound chip is handed over in words, and the bus is free while the chip takes them in.
  std::int64_t take_bus_to_write(std::int64_t time, std::uint32_t address, int bytes) {
    if (on_chips(address)) {
      const int taking_in = address < 0x5C00000 ? 17 : address < 0x5E00000 ? 9 : 3;
      for (int left = bytes; left > 0; left -= 2) {
        time = take_bus(std::max(time, chips_free_), 2);
        chips_free_ = time + taking_in;
      }
      return time;
    }
    constexpr int kWrite = 4; // to the work memory, two of them until it is ready for the next, or to the SCU
    return take_bus(time, address >= kScuFrom ? kWrite : clocks_for(address, bytes), early_at(address));
  }
  // As the program "misctest" measured them on a console, by Ymir's source. A write is quicker: see above.
  [[nodiscard]] static int clocks_for(std::uint32_t address, int bytes) {
    struct Clocks {
      std::uint8_t half, whole;
    };
    static constexpr auto kClocks = [] {
      std::array<Clocks, kReach / 0x100000 + 1> table{};
      const auto set = [&table](std::size_t from, std::size_t to, Clocks clocks) {
        std::fill(table.begin() + static_cast<std::ptrdiff_t>(from), table.begin() + static_cast<std::ptrdiff_t>(to),
                  clocks);
      };
      set(0x00, 0x80, {4, 8}); // the cartridge, and what isn't there
      set(0x00, 0x01, {9, 17});
      set(0x01, 0x02, {9, 18});
      set(0x02, 0x03, {8, 16});
      set(0x10, 0x20, {9, 18});
      set(0x50, 0x58, {16, 16});
      set(0x58, 0x59, {8, 8});
      set(0x5A, 0x5C, {47, 47});
      set(0x5C, 0x5D, {45, 45});
      set(0x5D, 0x5E, {29, 29});
      set(0x5E, 0x60, {40, 40});
      set(0x60, 0x80, {8, 8});
      return table;
    }();
    constexpr int kScu = 8;
    if (address >= kScuFrom && address < kHighRam) {
      return kScu;
    }
    const Clocks& clocks = kClocks[address >> 20];
    return bytes == 4 ? clocks.whole : clocks.half;
  }

  [[nodiscard]] static std::uint32_t load(std::span<const std::uint8_t> memory, std::size_t at, int bytes) {
    if (bytes == 4) {
      return static_cast<std::uint32_t>(memory[at]) << 24 | static_cast<std::uint32_t>(memory[at + 1]) << 16 |
             static_cast<std::uint32_t>(memory[at + 2]) << 8 | memory[at + 3];
    }
    return bytes == 2 ? static_cast<std::uint32_t>(memory[at] << 8 | memory[at + 1]) : memory[at];
  }
  static void store(std::span<std::uint8_t> memory, std::size_t at, std::uint32_t value, int bytes) {
    if (bytes == 4) {
      memory[at] = static_cast<std::uint8_t>(value >> 24);
      memory[at + 1] = static_cast<std::uint8_t>(value >> 16);
      memory[at + 2] = static_cast<std::uint8_t>(value >> 8);
      memory[at + 3] = static_cast<std::uint8_t>(value);
    } else if (bytes == 2) {
      memory[at] = static_cast<std::uint8_t>(value >> 8);
      memory[at + 1] = static_cast<std::uint8_t>(value);
    } else {
      memory[at] = static_cast<std::uint8_t>(value);
    }
  }

  // A wide access is two of 16 bits everywhere but in the SCU.
  std::uint32_t read_bus(std::uint32_t address, int bytes, std::int64_t time) {
    if (address >= kHighRam) {
      return load(high_, address & (kWorkSize - 1), bytes);
    }
    if (address >= kScuFrom) {
      begin_scu(time);
      const std::uint32_t value = scu_.read(address & 0xFC, now_);
      plan();
      return bytes == 4 ? value : value >> scu_shift(address, bytes) & (bytes == 2 ? 0xFFFFU : 0xFFU);
    }
    if (address >> 20 == 0x00) {
      return load(bios_, address & (kBiosSize - 1), bytes);
    }
    if (address >> 20 == 0x02) {
      return load(low_, address & (kWorkSize - 1), bytes);
    }
    if (bytes == 4) {
      const std::uint32_t high = read_half(address, time);
      return high << 16 | read_half(address + 2, time);
    }
    const std::uint32_t half = read_half(address & ~1U, time);
    return bytes == 2 ? half : (address & 1) != 0 ? half & 0xFFU : half >> 8;
  }
  void write_bus(std::uint32_t address, std::uint32_t value, int bytes, std::int64_t time) {
    if (address >= kHighRam) {
      store(high_, address & (kWorkSize - 1), value, bytes);
    } else if (address >= kScuFrom) {
      const int shift = scu_shift(address, bytes);
      const std::uint32_t mask = (bytes == 4 ? 0xFFFFFFFFU : bytes == 2 ? 0xFFFFU : 0xFFU) << shift;
      begin_scu(time);
      scu_.write(address & 0xFC, value << shift, mask, now_);
      plan();
    } else if (address >> 20 == 0x02) {
      store(low_, address & (kWorkSize - 1), value, bytes);
    } else if (bytes == 4) {
      write_half(address, static_cast<std::uint16_t>(value >> 16), 0xFFFF, time);
      write_half(address + 2, static_cast<std::uint16_t>(value), 0xFFFF, time);
    } else if (bytes == 2) {
      write_half(address, static_cast<std::uint16_t>(value), 0xFFFF, time);
    } else {
      const bool odd = (address & 1) != 0;
      write_half(address & ~1U, static_cast<std::uint16_t>((value & 0xFF) * 0x101),
                 odd ? std::uint16_t{0xFF} : std::uint16_t{0xFF00}, time);
    }
  }
  [[nodiscard]] static int scu_shift(std::uint32_t address, int bytes) {
    return (4 - bytes - static_cast<int>(address & 3)) * 8;
  }
  // A transfer that begins with this access moves its data at once.
  void begin_scu(std::int64_t time) { now_ = std::max(now_, std::min(time, limit_)); }

  // The CD block's registers, or 40h if there is none. The first is far below the others as well, for transfers.
  [[nodiscard]] static std::uint32_t drive_register(std::uint32_t address) {
    const std::uint32_t at = address & 0xFFFFF;
    return at >= 0x90000 && at < 0xA0000 ? at & 0x3E : at >= 0x18000 && at < 0x20000 ? 0 : 0x40;
  }

  std::uint16_t read_half(std::uint32_t address, std::int64_t time) {
    if (address >= 0x2000000 && address < 0x5000000) {
      return cartridge_.read(address);
    }
    switch (address >> 20) {
    case 0x01:
      return static_cast<std::uint16_t>(
          0xFF00 | (address < 0x180000 ? manager_.read(address | 1) : backup_[address / 2 & (kBackupSize - 1)]));
    case 0x58: {
      const std::uint32_t at = drive_register(address);
      if (at > 0x3E) {
        return kOpen;
      }
      run_drive(time);
      const std::uint16_t value = drive_.read(at, disc_time_.now());
      after_drive();
      return value;
    }
    case 0x5A:
    case 0x5B:
      run_sound(time);
      meet_sound();
      if (address >= 0x5B00000) {
        return sound_.chip().read(address & 0xFFE);
      }
      return address < 0x5A00000 + Scsp::kMemory
                 ? static_cast<std::uint16_t>(load(sound_.chip().memory(), address & (Scsp::kMemory - 2), 2))
                 : std::uint16_t{0};
    case 0x5C:
      run_sprites(time);
      return address < 0x5C80000 ? vdp1_.read_memory(address) : vdp1_.read_frame(address);
    case 0x5D:
      run_sprites(time);
      return vdp1_.read(address & 0x1E);
    case 0x5E:
      return vdp2_.read_memory(address);
    case 0x5F:
      return address < 0x5F80000   ? vdp2_.read_colour(address)
             : address < 0x5FC0000 ? vdp2_.read(address, time)
                                   : static_cast<std::uint16_t>((address & 2) == 0 ? 0x000E : 0);
    default:
      return kOpen;
    }
  }
  void write_half(std::uint32_t address, std::uint16_t value, std::uint16_t mask, std::int64_t time) {
    if (address >= 0x2000000 && address < 0x5000000) {
      cartridge_.write(address, value, mask);
      return;
    }
    if (address >= 0x1000000 && address < 0x2000000) { // a call to the other processor, through its timer
      (address < 0x1800000 ? slave_ : master_).capture();
      return;
    }
    switch (address >> 20) {
    case 0x01:
      if ((mask & 0xFF) == 0) {
        return;
      }
      if (address < 0x180000) {
        manager_.write(address | 1, static_cast<std::uint8_t>(value), time);
        plan();
      } else {
        backup_[address / 2 & (kBackupSize - 1)] = static_cast<std::uint8_t>(value);
      }
      return;
    case 0x58:
      if (const std::uint32_t at = drive_register(address); at <= 0x3E) {
        run_drive(time);
        drive_.write(at, value, disc_time_.now());
        after_drive();
      }
      return;
    case 0x5A:
      // The space is twice as large as the memory, and its upper half is empty: GunBlaze-S copies its sound program
      // with a count of a whole megabyte.
      if (address < 0x5A00000 + Scsp::kMemory) {
        run_sound(time);
        if (aside_runs_) {
          sound_aside_->write_memory(address & (Scsp::kMemory - 2), value, mask);
        } else {
          sound_.write_memory(address & (Scsp::kMemory - 2), value, mask);
        }
      }
      return;
    case 0x5B:
      run_sound(time);
      write_sound_chip(address & 0xFFE, value, mask);
      return;
    case 0x5C:
      run_sprites(time);
      if (address < 0x5C80000) {
        vdp1_.write_memory(address, value, mask);
      } else {
        vdp1_.write_frame(address, value, mask);
      }
      return;
    case 0x5D:
      run_sprites(time);
      vdp1_.write(address & 0x1E, value);
      return;
    case 0x5E:
      vdp2_.write_memory(address, value, mask);
      return;
    case 0x5F:
      if (address < 0x5F80000) {
        vdp2_.write_colour(address, value, mask);
      } else if (address < 0x5FC0000) {
        vdp2_.write(address, value, mask);
      }
      return;
    default:
      return;
    }
  }
  void after_drive() {
    if (drive_.take_interrupt()) {
      scu_.raise(Scu::kDisc, now_);
    }
    plan();
  }

  // ---- the host's look at it, which changes nothing ----
  [[nodiscard]] std::uint8_t peek(std::uint32_t address) const {
    address &= kReach;
    if (address >= kHighRam) {
      return high_[address & (kWorkSize - 1)];
    }
    switch (address >> 20) {
    case 0x00:
      return bios_[address & (kBiosSize - 1)];
    case 0x02:
      return low_[address & (kWorkSize - 1)];
    default:
      return 0xFF;
    }
  }
  [[nodiscard]] std::uint32_t peek_word(std::uint32_t address) const {
    return static_cast<std::uint32_t>(peek(address & ~1U) << 8 | peek(address | 1));
  }
  void poke(std::uint32_t address, std::uint8_t value) {
    if (address >= kHighRam) {
      high_[address & (kWorkSize - 1)] = value;
    } else if (address >> 20 == 0x02) {
      low_[address & (kWorkSize - 1)] = value;
    }
  }

  [[nodiscard]] bool wide() const { return vdp2_.dots() % 352 == 0; }
  [[nodiscard]] int field_lines() const { return vdp2_.lines() > 256 ? vdp2_.lines() / 2 : vdp2_.lines(); }

  // ---- the disc and the cartridge ----
  [[nodiscard]] static Cartridge::Kind chosen_cartridge(std::string_view name) {
    return name == "backup" ? Cartridge::Kind::Backup
           : name == "1m"   ? Cartridge::Kind::Memory1M
           : name == "4m"   ? Cartridge::Kind::Memory4M
                            : Cartridge::Kind::None;
  }
  void insert_disc(const devices::optical::CdImage* disc, bool restored) {
    drive_.set_disc(disc, restored);
    if (!restored && automatic_ && disc != nullptr) {
      chosen_ = cartridge_for(*disc);
      choose_cartridge();
    }
  }
  // A disc's first sector says whether the game can use RAM in the slot. Capcom's want 4M, the others 1M.
  [[nodiscard]] static Cartridge::Kind cartridge_for(const devices::optical::CdImage& disc) {
    constexpr std::size_t kNumber = 0x20, kDevices = 0x50, kDevicesSize = 0x10;
    constexpr std::string_view kSaturn = "SEGA SEGASATURN", kCapcom = "T-12";
    std::array<std::uint8_t, 2048> sector{};
    if (!disc.read_data(0, sector)) {
      return Cartridge::Kind::None;
    }
    const std::string text(sector.begin(), sector.end());
    if (!text.starts_with(kSaturn) || text.substr(kDevices, kDevicesSize).find('W') == std::string::npos) {
      return Cartridge::Kind::Backup;
    }
    return text.compare(kNumber, kCapcom.size(), kCapcom) == 0 ? Cartridge::Kind::Memory4M : Cartridge::Kind::Memory1M;
  }
  static void check_rom(std::span<const std::uint8_t> rom, const std::string& /*name*/) {
    constexpr std::size_t kSmallest = 0x1000;
    if (rom.size() < kSmallest || rom.size() > Cartridge::kMostRom || rom.size() % 2 != 0) {
      throw std::runtime_error("A Saturn ROM cartridge has between 4K and 32M.");
    }
  }
  void insert_rom(std::span<const std::uint8_t> rom, bool restored) {
    cartridge_.set_rom(rom);
    has_rom_ = !rom.empty();
    if (!restored) {
      choose_cartridge();
    }
  }
  void choose_cartridge() {
    if (const Cartridge::Kind kind = has_rom_ ? Cartridge::Kind::Rom : chosen_; kind != cartridge_.kind()) {
      cartridge_.insert(kind);
    }
  }

  // ---- the controllers ----
  static constexpr std::size_t kNoControl = ~std::size_t{0};
  struct Player {
    std::size_t socket = 0, place = 0;
    Peripheral kind = Peripheral::None;
    std::array<std::size_t, kButtons.size()> buttons{};
    std::array<std::size_t, 6> axes{kNoControl, kNoControl, kNoControl, kNoControl, kNoControl, kNoControl};
    std::array<std::size_t, 2> way{};    // a mouse's or gun's
    std::array<std::size_t, 3> clicks{}; // left, middle, right
    std::size_t start = 0;
  };
  void plug_in(const CoreCreateParams& params) {
    int number = 1;
    for (std::size_t index = 0; index < 2; ++index) {
      const std::string choice = params.sync_settings.get_string(index == 0 ? "port1" : "port2");
      const bool box = choice == kBox;
      saturn::Socket& socket = manager_.socket(index);
      socket.set_box(box);
      const auto found = std::ranges::find(kPortChoices, choice, &PortChoice::value);
      const Peripheral kind = found == kPortChoices.end() ? Peripheral::Pad : found->kind;
      for (std::size_t place = 0; place < (box ? saturn::Socket::kPlaces : 1U); ++place) {
        socket.plug(place, kind);
        if (kind != Peripheral::None) {
          players_.push_back(add_player(number++, index, place, kind));
        }
      }
    }
  }
  Player add_player(int number, std::size_t socket, std::size_t place, Peripheral kind) {
    const std::string name = "P" + std::to_string(number) + " ", group = "Player " + std::to_string(number);
    const auto button = [&](const char* what) { return controller_.add_button(name + what, group); };
    Player player;
    player.socket = socket;
    player.place = place;
    player.kind = kind;
    if (kind == Peripheral::Mouse) {
      constexpr AxisSpec kWay{-255, 255, 0};
      player.way = {controller_.add_axis(name + "Mouse X", kWay, "Mouse"),
                    controller_.add_axis(name + "Mouse Y", kWay, "Mouse")};
      player.clicks = {button("Mouse Left"), button("Mouse Middle"), button("Mouse Right")};
      player.start = button("Start");
      return player;
    }
    if (kind == Peripheral::Gun) {
      constexpr AxisSpec kAim{0, kAimMost, kAimMost / 2};
      player.way = {controller_.add_axis(name + "Gun X", kAim, group),
                    controller_.add_axis(name + "Gun Y", kAim, group)};
      player.clicks[0] = button("Trigger");
      player.clicks[2] = button("Reload");
      player.start = button("Start");
      return player;
    }
    for (std::size_t index = 0; index < kButtons.size(); ++index) {
      player.buttons[index] = button(kButtons[index].name);
    }
    const auto axis = [&](std::size_t index, const char* what, int neutral) {
      player.axes[index] = controller_.add_axis(name + what, {0, 255, neutral}, group);
    };
    constexpr int kMiddle = 128;
    const bool two = kind == Peripheral::TwoSticks, stick = two || kind == Peripheral::Stick;
    if (kind != Peripheral::Pad) {
      axis(0, "Stick X", kMiddle);
    }
    if (stick || kind == Peripheral::Analog) {
      axis(1, "Stick Y", kMiddle);
    }
    if (stick) {
      axis(2, two ? "Left Throttle" : "Throttle", 0);
    }
    if (two) {
      axis(3, "Right X", kMiddle);
      axis(4, "Right Y", kMiddle);
      axis(5, "Right Throttle", 0);
    }
    return player;
  }
  void read_input(const InputFrame& input) {
    for (const Player& player : players_) {
      Held held;
      const auto press = [&held](bool down, std::uint16_t bit) {
        if (down) {
          held.buttons = static_cast<std::uint16_t>(held.buttons & ~bit);
        }
      };
      if (player.kind == Peripheral::Mouse || player.kind == Peripheral::Gun) {
        press(input.pressed(player.start), Held::kStart);
        held.x = input.axis(player.way[0]);
        held.y = input.axis(player.way[1]);
        held.left = input.pressed(player.clicks[0]);
        held.right = input.pressed(player.clicks[2]);
        if (player.kind == Peripheral::Mouse) {
          held.middle = input.pressed(player.clicks[1]);
        } else {
          held.x = held.x * (vdp2_.dots() - 1) / kAimMost;
          held.y = held.y * (field_lines() - 1) / kAimMost;
        }
      } else {
        for (std::size_t index = 0; index < kButtons.size(); ++index) {
          press(input.pressed(player.buttons[index]), kButtons[index].bit);
        }
        for (std::size_t index = 0; index < player.axes.size(); ++index) {
          if (player.axes[index] != kNoControl) {
            held.axes[index] = static_cast<std::uint8_t>(input.axis(player.axes[index]));
          }
        }
        if (player.kind == Peripheral::Analog) { // its triggers go all the way
          held.axes[2] = held.down(Held::kL) ? 0xFF : 0;
          held.axes[3] = held.down(Held::kR) ? 0xFF : 0;
        }
      }
      manager_.socket(player.socket).hold(player.place, held);
    }
  }

  const Model model_;
  const Rates rates_;
  Cpu master_, slave_;
  Scu scu_;
  Manager manager_;
  SaturnVdp1 vdp1_;
  SaturnVdp2 vdp2_;
  SaturnCd drive_;
  saturn::SoundBoard sound_;
  std::unique_ptr<SoundAside> sound_aside_; // after the board, so that it ends first
  Cartridge cartridge_;

  std::vector<std::uint8_t> high_ = std::vector<std::uint8_t>(kWorkSize);
  std::vector<std::uint8_t> low_ = std::vector<std::uint8_t>(kWorkSize);
  std::vector<std::uint8_t> backup_ = std::vector<std::uint8_t>(kBackupSize);

  bool fast_ = false; // the clock
  std::int64_t now_ = 0, limit_ = 0;
  std::int64_t turn_end_ = 0; // of the processor that runs
  static constexpr int kLead = 128, kWaitingLead = 16;
  static constexpr int kEarly = 64; // clocks: see early_at()
  static constexpr std::int64_t kNoTime = std::numeric_limits<std::int64_t>::max();
  bool first_leads_ = false; // which one is ahead, while
  bool leads_ = false;       // it runs, and not the other to catch up
  struct Access {
    std::int64_t time = kNoTime;
    std::int64_t end = 0;
    int clocks = 0;
  } wants_;                                 // of the one ahead, while the other catches up
  bool asks_lock_ = false, locked_ = false; // for TAS, which reads and writes; never from one instruction to the next
  saturn::BusTimes bus_times_;
  std::int64_t chips_free_ = 0;   // when the video and sound chips have taken in what was last written to them
  std::int64_t sprites_time_ = 0; // how far the VDP1 has come
  std::int64_t sprites_held_ = 0; // when a processor last had its memory
  Follower sound_time_, disc_time_;
  std::int64_t sounded_ = 0; // how much of it the sound has done
  std::int32_t second_ = 0;
  bool slave_on_ = false;
  std::unique_ptr<Recompiler> master_code_, slave_code_;
  bool skips_waiting_ = false; // of the two processors, in loops that wait for an interrupt
  bool sound_calls_ = false;
  std::uint8_t vector_ = 0;
  std::array<std::int32_t, 2> output_{};
  bool heeds_sound_ = false; // whether its interrupt is looked at after each step: see meet_sound()
  bool aside_runs_ = false;  // whether the sound board is in the other thread's hands
  std::vector<std::uint32_t> sample_times_;

  std::int64_t clock_start_ = 0;
  Manager::Kept first_kept_{};
  std::vector<Player> players_;

  const bool automatic_;
  Cartridge::Kind chosen_;
  bool has_rom_ = false;
  CartridgeBatteries batteries_{"Saturn-backup"};
  DiscSlot disc_slot_;
  ImageSlot cartridge_slot_;
  KeptMemory memory_{{"memory", "The console's memory", {"bkr", "bup", "sav", "srm", "ram", "bin"}, false},
                     batteries_,
                     "internal",
                     std::span(backup_),
                     devices::blank_saturn_backup(kBackupSize),
                     backup_format(kBackupSize)};
  KeptMemory memory_cartridge_{
      {"memory_cartridge", "Backup memory cartridge", {"bcr", "bup", "sav", "srm", "ram", "bin"}, false},
      batteries_,
      "cartridge",
      cartridge_.backup(),
      devices::blank_saturn_backup(Cartridge::kBackup),
      backup_format(Cartridge::kBackup)};
  SlotBay bay_;
  ShDebug<Cpu> debug_;
  AddressSpace bus_;
  std::vector<std::uint8_t> bios_;
  ByteSpanDomain high_domain_{"RAM", std::span(high_)};
  ByteSpanDomain low_domain_{"Low RAM", std::span(low_)};
  ByteSpanDomain vdp1_domain_{"VDP1 RAM", vdp1_.memory()};
  PictureDomain vdp2_domain_{"VDP2 RAM", vdp2_, vdp2_.memory(), &devices::SaturnVdp2::poke_memory};
  PictureDomain colour_domain_{"Colours", vdp2_, vdp2_.colours(), &devices::SaturnVdp2::poke_colour};
  ByteSpanDomain sound_domain_{"Sound RAM", sound_.chip().memory()};
  ByteSpanDomain backup_domain_{"Backup RAM", std::span(backup_)};
  ByteSpanDomain bios_domain_{"BIOS", std::span(bios_), false};
};

class SaturnFactory final : public CoreFactory {
public:
  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"saturn",
                                "",
                                "Saturn",
                                "Sega Saturn",
                                "StrikerX3 and Ymir contributors, Vitrine contributors",
                                "Sega's console of 1994 with two processors and two picture chips, strong in 2D games "
                                "and in conversions from the arcades.",
                                "Sega",
                                1994};
    return kInfo;
  }
  [[nodiscard]] std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = {
        {kWorldBios,
         "Saturn BIOS, America and Europe",
         true,
         {{"faa8ea183a6d7bbe5d4e03bb1332519800d3fbc3", kBiosSize, "mpr-17933.bin"},
          {"3bb41feb82838ab9a35601ac666de5aacfd17a58", kBiosSize, "sega_100a.bin"}}},
        {kJapaneseBios,
         "Saturn BIOS, Japan",
         false,
         {{"df94c5b4d47eb3cc404d88b33a8fda237eaf4720", kBiosSize, "sega_101.bin"},
          {"7b23b53d62de0f29a23e423d0fe751dfb469c2fa", kBiosSize, "sega1003.bin"},
          {"2b8cb4f87580683eb4d760e4ed210813d667f0a2", kBiosSize, "sega_100.bin"}}},
        {kHitachiBios,
         "HiSaturn BIOS",
         false,
         {{"8a22710e09ce75f39625894366cafe503ed1942d", kBiosSize, "mpr-18100.bin"},
          {"49d8493008fa715ca0c94d99817a5439d6f2c796", kBiosSize, "hisaturn.bin"}}},
        {kVictorBios,
         "V-Saturn BIOS",
         false,
         {{"4154e11959f3d5639b11d7902b3a393a99fb5776", kBiosSize, "vsaturn.bin"}}}};
    return kFirmware;
  }
  [[nodiscard]] std::span<const ModelParts> parts() const override {
    static const std::vector<ModelParts> kParts = [] {
      std::vector<ModelParts> parts;
      for (const Model& model : kModels) {
        parts.push_back({model.value, "Two Hitachi SH-2, 28.6 MHz, and a Motorola 68EC000",
                         "Sega VDP1, sprites and polygons, and VDP2, five planes",
                         "Yamaha YMF292 (SCSP), 32 voices, and CD audio",
                         "2M, 1.5M and 4K for the picture, 512K for sound, 32K backup RAM",
                         "CD-ROM, cartridges with ROM, RAM or backup memory"});
      }
      return parts;
    }();
    return kParts;
  }
  [[nodiscard]] const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      std::vector<SettingOption> models;
      for (const Model& model : kModels) {
        models.push_back({model.value, model.name});
      }
      schema.add_enum("model", "Model", "A console plays the discs of its own part of the world.", "us", models);
      std::vector<SettingOption> ports;
      for (const PortChoice& choice : kPortChoices) {
        if (choice.kind == Peripheral::None) {
          ports.push_back({kBox, "Six-player adaptor with six pads"});
        }
        ports.push_back({choice.value, choice.label});
      }
      schema.add_enum("port1", "Port 1", "What is plugged in on the left.", "pad", ports);
      schema.add_enum("port2", "Port 2", "What is plugged in on the right.", "pad", ports);
      schema.add_enum(
          "cartridge", "Cartridge",
          "What is in the slot on the top. Automatic looks at the disc: RAM for the games that say they use "
          "it, and backup memory for all others.",
          "auto",
          {{"auto", "Automatic"},
           {"backup", "Backup memory, 512K"},
           {"1m", "RAM, 1M"},
           {"4m", "RAM, 4M"},
           {"none", "Nothing"}});
      std::vector<SettingOption> languages{{"auto", "The model's own"}};
      for (const Language& language : kLanguages) {
        languages.push_back({language.value, language.label});
      }
      languages.push_back({"ask", "Let the console ask"});
      schema.add_enum(
          "language", "Language",
          "The language that the console tells games when it is new. Later the console's own menu changes it.", "auto",
          languages);
      schema.add_string("clock_start", "Clock start",
                        "The date and time that the console's clock starts at, as YYYY-MM-DD HH:MM:SS.",
                        "1997-01-01 12:00:00");
      return schema;
    }();
    return kSync;
  }
  [[nodiscard]] const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      schema.add_bool("recompiler", "Recompiler",
                      "Translates the programs of the console's two main processors into this computer's own "
                      "instructions, which is faster. What the console does stays the same.",
                      true);
      schema.add_bool("picture_aside", "Second processor for the picture",
                      "Draws the picture on another of this computer's processors while the console runs on, which is "
                      "faster. The picture and what the console does stay exactly the same. It needs a computer with "
                      "four processors or more.",
                      true);
      schema.add_bool(
          "sprites_aside", "Another processor for the sprites",
          "Draws the console's sprites and polygons on one more of this computer's processors, which is faster. The "
          "picture and what the console does stay exactly the same. It needs a computer with six processors or more; "
          "with fewer, the setting changes nothing.",
          true);
      schema.add_bool(
          "sound_aside", "Another processor for the sound",
          "Runs the console's sound on one more of this computer's processors, which is faster. The sound and "
          "what the console does stay exactly the same. It needs a computer with six processors or more; "
          "with fewer, the setting changes nothing.",
          true);
      return schema;
    }();
    return kSettings;
  }
  [[nodiscard]] std::map<std::string, std::string> default_bindings() const override {
    std::map<std::string, std::string> keys;
    for (int number = 1; number <= kMostPlayers; ++number) {
      const std::string player = "P" + std::to_string(number) + " ", pad = "Pad" + std::to_string(number) + " ";
      for (const ButtonName& button : kButtons) {
        keys[player + button.name] = (number == 1 ? std::string(button.key) + ", " : std::string()) + pad + button.pad;
      }
      keys[player + "Throttle"] = pad + "RStickY";
      keys[player + "Left Throttle"] = keys[player + "Right Throttle"] = pad + "DPadY";
      keys[player + "Right X"] = pad + "RStickX";
      keys[player + "Right Y"] = pad + "RStickY";
    }
    for (const char* player : {"P1 ", "P2 "}) {
      const std::string name(player);
      keys[name + "Mouse Left"] = keys[name + "Trigger"] = "Mouse Left";
      keys[name + "Mouse Middle"] = "Mouse Middle";
      keys[name + "Mouse Right"] = keys[name + "Reload"] = "Mouse Right";
    }
    return keys;
  }
  [[nodiscard]] std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Machine>(model_of(params.sync_settings.get_string("model")), params);
  }
};

} // namespace

const emu::CoreFactory& saturn_factory() {
  static const SaturnFactory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
