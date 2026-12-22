// SPDX-License-Identifier: GPL-2.0-or-later
// copyright-holders:Dirk Best, Paul Danials
// Derived from: MAME src/mame/nascom/nascom1.cpp (the Nascom 1/2 memory map, ports, keyboard matrix,
//               UART wiring, cassette modulation, character layouts and reset address)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors
//
// The Nascom 1 (1978) and Nascom 2 (1979), single-board computers built around a Z80, memory-mapped
// character display RAM, a 6402-style UART for the cassette and a 48 x 16 monochrome display. The
// Nascom 2 runs at 4 MHz with a wait state, has the Nas-Sys 3 monitor and an 8K Microsoft BASIC ROM
// at &E000, and uses Kansas City FSK on the cassette at 300 or 1200 baud; the Nascom 1 runs at 2 MHz
// with NAS-BUG and its own pulse modulation. See docs/nascom.md.

#include "cores/nascom/nascom.h"

#include "common/hash.h"
#include "cores/nascom/cassette.h"
#include "cores/nascom/keyboard.h"
#include "cores/nascom/uart.h"
#include "devices/cpu/z80/z80.h"
#include "devices/cpu/z80/z80_trace.h"
#include "devices/io/z80pio/z80pio.h"
#include "devices/sound/synth/band_limited_synth.h"
#include "devices/storage/tape/deck/tape_deck.h"
#include "devices/storage/tape/formats/tape_formats.h"
#include "devices/video/crt_monitor/crt_monitor.h"
#include "emu/media_queue.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine::cores {

namespace {

using namespace vitrine::emu;

constexpr int kCrystalHz = 16'000'000;
constexpr int kN1CpuHz = kCrystalHz / 8;  // 2 MHz
constexpr int kN2CpuHz = kCrystalHz / 4;  // 4 MHz
// Video timing: the 48-character line occupies 384 dots in a 648-dot, 64 us PAL line and 312
// lines, with the picture centred so the monitor shows blank border all round. 10.125 MHz keeps the
// CPU's cycles per line whole: 256 on the 4 MHz Nascom 2, 128 on the 2 MHz Nascom 1.
constexpr int kPixelHz = 10'125'000;
constexpr int kLineDots = 648;
constexpr int kFrameLines = 312;
constexpr int kVisibleDots = 48 * 8;
constexpr int kN1VisibleLines = 16 * 16;
constexpr int kN2VisibleLines = 16 * 14;
constexpr int kSyncDots = 40;
constexpr int kActiveStart = 100;
constexpr int kVSyncLine = 300;
constexpr int kVSyncLines = 3;
constexpr int kRomSize = 0x0800;
constexpr int kVideoBase = 0x0800;
constexpr int kWorkBase = 0x0C00;
constexpr int kExpansionBase = 0x1000;
constexpr int kBasicBase = 0xE000;
constexpr int kBasicSize = 0x2000;
constexpr int kScreenTopOffset = 0x03CA;
constexpr int kScreenBodyOffset = 0x000A;
constexpr int kScreenStride = 64;

constexpr std::uint32_t kBlack = 0xFF000000u;
constexpr std::uint32_t kWhite = 0xFFFFFFFFu;

// The cassette timers in CPU T-states: the Nascom 1's 3906.25 Hz UART clock is the 2 MHz CPU / 512,
// the Nascom 2's 19230.77 Hz clock is the 4 MHz CPU / 208, and the 40 kHz cassette input sampler is
// the CPU / 50 (Nascom 1) or / 100 (Nascom 2).
constexpr int kN1KansasPeriod = 512;
constexpr int kN1SamplePeriod = 50;
constexpr int kN2KansasPeriod = 208;
constexpr int kN2SamplePeriod = 100;
constexpr std::int64_t kAccelerateWindow = 500'000;

enum class Model { Nascom1, Nascom2 };

struct MonitorRom {
  const char* value;
  const char* firmware_id;
  const char* label;
  std::size_t size;
  bool nascom2;
};

constexpr MonitorRom kMonitorRoms[] = {
    {"Nas-Sys 3", "nascom.nassys3", "Nas-Sys 3", 0x800, true},
    {"Nas-Sys 1", "nascom.nassys1", "Nas-Sys 1", 0x800, true},
    {"Nas-Sys 3 (AVC)", "nascom.nassys3a", "Nas-Sys 3 (AVC)", 0x800, true},
    {"Nas-Sys 3 (NET)", "nascom.nassys3n", "Nas-Sys 3 (NET)", 0x800, true},
    {"NasBug T4", "nascom.nasbugt4", "NasBug T4", 0x800, false},
    {"NasBug T1", "nascom.nasbugt1", "NasBug T1", 0x400, false},
    {"NasBug T2", "nascom.nasbugt2", "NasBug T2", 0x400, false},
    {"B-Bug", "nascom.bbug", "B-Bug", 0x800, false},
};

const MonitorRom* find_monitor(std::string_view value) {
  for (const auto& rom : kMonitorRoms) {
    if (rom.value == value) {
      return &rom;
    }
  }
  return nullptr;
}

const SettingsSchema& sync_schema_instance() {
  static const SettingsSchema schema = [] {
    SettingsSchema s;
    s.add_enum("model", "Model",
               "The machine: the Nascom 2 (Nas-Sys 3 and its 8K BASIC ROM) or the Nascom 1 (NAS-BUG).",
               "Nascom 2", {{"Nascom 2", "Nascom 2"}, {"Nascom 1", "Nascom 1"}});
    s.add_enum("monitor", "Monitor ROM",
               "The monitor ROM: Nas-Sys 1/3/3A/3N for the Nascom 2, NasBug T1/T2/T4 or B-Bug for the Nascom 1 "
               "(as MAME's BIOS choices).",
               "Nas-Sys 3",
               {{"Nas-Sys 3", "Nas-Sys 3"},
                {"Nas-Sys 1", "Nas-Sys 1"},
                {"Nas-Sys 3 (AVC)", "Nas-Sys 3 (AVC)"},
                {"Nas-Sys 3 (NET)", "Nas-Sys 3 (NET)"},
                {"NasBug T4", "NasBug T4"},
                {"NasBug T1", "NasBug T1"},
                {"NasBug T2", "NasBug T2"},
                {"B-Bug", "B-Bug"}});
    s.add_enum("ram", "Expansion RAM",
               "The RAM above the 1K screen and 1K work RAM (MAME's RAM options for both machines).", "48",
               {{"8", "8K"}, {"16", "16K"}, {"32", "32K"}, {"48", "48K"}});
    s.add_enum("baud", "Cassette baud rate", "The Nascom 2's cassette baud-rate switch: 300 or 1200 baud.", "300",
               {{"300", "300 baud"}, {"1200", "1200 baud"}});
    s.add_bool("accelerate", "Accelerate cassette loading",
               "While the monitor waits for the UART's next byte, the cassette's clocks are moved on to just before "
               "it: every bit is still decoded, in a fraction of the time. Off, tapes load in real time.",
               true);
    s.add_bool("auto_tape", "Cassette motor",
               "The tape deck plays and stops as the monitor switches its cassette motor line (port 0 bit 4).", true);
    return s;
  }();
  return schema;
}

const SettingsSchema& settings_schema_instance() {
  static const SettingsSchema schema = SettingsSchema{};
  return schema;
}

class Nascom;

struct Link {
  Nascom* m;
  std::uint8_t FetchMemory(std::uint16_t address);
  std::uint8_t ReadMemory(std::uint16_t address);
  void WriteMemory(std::uint16_t address, std::uint8_t value);
  std::uint8_t ReadHardware(std::uint16_t port);
  void WriteHardware(std::uint16_t port, std::uint8_t value);
  std::uint8_t FetchDB() { return 0xFF; }
  void OnExecFetch(std::uint16_t) {}
  void IRQCallback() {}
  void NMICallback() {}
  void IRQACKCallback();
};
using Cpu = devices::Z80<Link>;

class Nascom final : public Core,
                     private MemoryDomains,
                     private MediaBay,
                     private OnScreenKeyboard,
                     private DriveLight,
                     private TapeDeckStatus,
                     private Debuggable,
                     private Disassembler,
                     private Tracer,
                     private ExecHooks {
  friend struct Link;
  struct TapeLink final : devices::TapeHost {
    Nascom* m = nullptr;
    [[nodiscard]] std::int64_t total_cycles() const override;
  };
  struct SystemBusDomain final : MemoryDomain {
    Nascom* m = nullptr;
    [[nodiscard]] std::string_view name() const override;
    [[nodiscard]] std::uint64_t size() const override;
    [[nodiscard]] std::uint8_t peek(std::uint64_t address) const override;
    void poke(std::uint64_t address, std::uint8_t value) override;
  };

public:
  explicit Nascom(const CoreCreateParams& params)
      : monitor_rom_(kRomSize, 0xFF),
        monitor_(monitor_profile(params.sync_settings.get_string("model") == "Nascom 1" ? Model::Nascom1
                                                                                          : Model::Nascom2)),
        deck_(tape_link_, static_cast<double>(params.sync_settings.get_string("model") == "Nascom 1" ? kN1CpuHz
                                                                                                      : kN2CpuHz) /
                              3'500'000.0) {
    const auto& sync = params.sync_settings;
    model_ = sync.get_string("model") == "Nascom 1" ? Model::Nascom1 : Model::Nascom2;
    nascom2_ = model_ == Model::Nascom2;
    wait_state_ = nascom2_;
    ram_size_ = static_cast<std::size_t>(std::stoi(sync.get_string("ram"))) * 1024;
    baud1200_ = nascom2_ && sync.get_string("baud") == "1200";
    accelerate_ = sync.get_bool("accelerate");
    auto_tape_ = sync.get_bool("auto_tape");
    tape_link_.m = this;

    monitor_value_ = sync.get_string("monitor");
    const MonitorRom* rom = find_monitor(monitor_value_);
    if (rom == nullptr || rom->nascom2 != nascom2_) {
      throw std::runtime_error(nascom2_ ? "The Nascom 2 uses the Nas-Sys monitors"
                                        : "The Nascom 1 uses the NasBug or B-Bug monitors");
    }
    const auto load = [&](const char* id, const char* what, std::size_t size) {
      auto data = params.firmware ? params.firmware(id) : std::nullopt;
      if (!data || data->size() != size) {
        throw std::runtime_error(std::string("The ") + (nascom2_ ? "Nascom 2" : "Nascom 1") + " needs its " + what +
                                 " (" + id + "): see the firmware manager.");
      }
      return std::move(*data);
    };
    {
      const auto data = load(rom->firmware_id, rom->label, rom->size);
      std::fill(monitor_rom_.begin(), monitor_rom_.end(), std::uint8_t{0xFF});
      std::copy(data.begin(), data.end(), monitor_rom_.begin());
    }
    const auto chars = load("nascom.chars", "character generator ROM", 0x800);
    std::copy(chars.begin(), chars.end(), font_.begin());
    if (nascom2_) {
      const auto graphics = load("nascom.graphics", "graphics ROM", 0x800);
      std::copy(graphics.begin(), graphics.end(), font_.begin() + 0x800);
      const auto basic = load("nascom.basic", "8K BASIC ROM", kBasicSize);
      std::copy(basic.begin(), basic.end(), basic_rom_.begin());
    }

    keyboard_ = std::make_unique<nascom::Keyboard>(controller_, nascom2_);
    for (const char* name : {"Play Tape", "Stop Tape", "RTZ Tape", "Next Tape Block", "Prev Tape Block",
                             "Record Tape"}) {
      tape_buttons_.push_back(controller_.add_button(name, "Tape"));
    }
    btn_reset_ = controller_.add_button("Reset", "Power");
    btn_power_ = controller_.add_button("Power", "Power");

    pio_.in_pa = [] { return std::uint8_t{0xFF}; };
    pio_.in_pb = [] { return std::uint8_t{0xFF}; };
    pio_.out_pa = [](std::uint8_t) {};
    pio_.out_pb = [](std::uint8_t) {};
    pio_.int_callback = [](bool) {};

    synth_.set_rates(static_cast<double>(cpu_hz()), kAudioSampleRate);
    synth_.end_frame(static_cast<std::uint32_t>(frame_cycles()));
    synth_.clear();
    put_settings(params.settings);
    power_on();
  }

  [[nodiscard]] const ControllerDefinition& controller() const override { return controller_; }
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return keyboard_->layout(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"nascom"}; }
  [[nodiscard]] Rational refresh_rate() const override {
    return Rational{static_cast<std::uint64_t>(kPixelHz), static_cast<std::uint64_t>(kLineDots * kFrameLines)};
  }
  [[nodiscard]] FrameCounters counters() const override { return counters_; }
  void reset_counters() override { counters_ = {}; }
  [[nodiscard]] AudioView audio() const override { return {audio_}; }
  [[nodiscard]] VideoView video() const override {
    return {monitor_.picture().data(),
            monitor_.width(),
            monitor_.height(),
            monitor_.width(),
            monitor_.width(),
            monitor_.virtual_height(),
            2};
  }
  void put_settings(const SettingsValues&) override {}

  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    const bool power = input.pressed(btn_power_);
    const bool reset = input.pressed(btn_reset_);
    if (power && !power_held_) {
      power_on();
    } else if (!reset && reset_held_) {
      reset_machine();
    }
    power_held_ = power;
    reset_held_ = reset;
    for (std::size_t index = 0; index < tape_buttons_.size(); ++index) {
      const bool down = input.pressed(tape_buttons_[index]);
      if (down && !tape_held_[index]) {
        tape_button(static_cast<int>(index));
      }
      tape_held_[index] = down;
    }
    keyboard_->sample(input);
    polled_ = false;
    render_video_ = flags.render_video;

    const auto frame_end = static_cast<std::int64_t>(frame_cycles());
    int next_line = 0;
    while (cpu_.TotalExecutedCycles < frame_end) {
      while (next_line < kFrameLines &&
             static_cast<std::int64_t>(next_line) * cycles_per_line() <= cpu_.TotalExecutedCycles) {
        emit_line(next_line++, render_video_);
      }
      run_tape_events(now(), false);
      if (reset_held_) {
        cpu_.TotalExecutedCycles = frame_end;  // the CPU waits; the video runs on
        continue;
      }
      cpu_.ExecuteOne();
    }
    while (next_line < kFrameLines) {
      emit_line(next_line++, render_video_);
    }
    run_tape_events(now(), false);
    monitor_.end_frame();
    const auto cycles = static_cast<std::uint32_t>(frame_end);
    audio_ = synth_.end_frame(cycles);
    if (!flags.render_audio) {
      audio_ = {};
    }
    cpu_.TotalExecutedCycles -= frame_end;
    frame_base_ += frame_end;
    ++counters_.frame;
    counters_.is_lag = !polled_;
    if (!polled_) {
      ++counters_.lag_count;
    }
    return {counters_.is_lag, static_cast<std::uint64_t>(cycles)};
  }

  void sync_state(StateArchive& archive) override {
    archive.section("nascom", 1, [&] {
      archive.section("counters", 1, [&] {
        archive.sync("frame", counters_.frame);
        archive.sync("lag_count", counters_.lag_count);
        archive.sync("is_lag", counters_.is_lag);
      });
      archive.section("machine", 1, [&] {
        archive.sync("frame_base", frame_base_);
        archive.sync("kb_select", kb_select_);
        archive.sync("kb_control", kb_control_);
        archive.sync("port0", port0_);
        archive.sync("motor", motor_);
        archive.sync("power_held", power_held_);
        archive.sync("reset_held", reset_held_);
        archive.sync("cass_old", cass_old_);
        archive.sync("sample_count", sample_count_);
        archive.sync("cassinbit", cassinbit_);
        archive.sync("kansas_count", kansas_count_);
        archive.sync("kansas_cassold", kansas_cassold_);
        archive.sync("cass_level", cass_level_);
        archive.sync("next_sample_cycle", next_sample_cycle_);
        archive.sync("next_kansas_cycle", next_kansas_cycle_);
        archive.sync("tape_time", tape_time_);
        archive.sync_array("tape_held", std::span(tape_held_));
        archive.sync_array("ram", std::span(ram_));
        archive.sync_array("video_ram", std::span(video_ram_));
        const std::uint64_t rom_hash = fnv1a64(std::as_bytes(std::span(monitor_rom_)));
        std::uint64_t saved_rom_hash = rom_hash;
        archive.sync("monitor_rom", saved_rom_hash);
        if (archive.is_reading() && saved_rom_hash != rom_hash) {
          throw StateError("this state uses a different monitor ROM");
        }
      });
      archive.section("uart", 1, [&] { uart_.sync_state(archive); });
      archive.section("pio", 1, [&] { pio_.sync_state(archive); });
      archive.section("tape", 1, [&] {
        const auto previous = tapes_.current();
        tapes_.sync_state(archive, "nascom/tape");
        if (archive.is_reading() && previous != tapes_.current()) {
          load_tape();
        }
        deck_.sync_state(archive);
      });
      cpu_.sync_state(archive);
      synth_.sync_state(archive);
      monitor_.sync_state(archive);
    });
    if (archive.is_reading()) {
      audio_ = {};
    }
  }

  // ---- MediaBay ----

  [[nodiscard]] std::span<const MediaSlot> slots() const override { return media_slots_; }
  std::size_t add(std::size_t slot, std::vector<std::uint8_t> image, std::string name) override {
    if (slot == snapshot_slot_) {
      load_snapshot(image, name);
      snapshot_name_ = std::move(name);
      return 0;
    }
    if (slot != tape_slot_) {
      throw std::out_of_range("No such media slot");
    }
    std::vector<devices::TapeBlock> blocks;
    try {
      if (devices::is_wav(image) || devices::is_csw(image)) {
        blocks = devices::read_tape(image);
      } else {
        blocks = nascom::cas_to_tape(nascom::read_cas(image), nascom2_, baud1200_);
      }
    } catch (const devices::TapeFormatError& e) {
      throw std::runtime_error(e.what());
    }
    const auto hash = fnv1a64(std::as_bytes(std::span(image)));
    const auto index = tapes_.add(std::move(name), hash, std::move(blocks));
    if (!tapes_.current()) {
      select(slot, index);
    }
    return index;
  }
  void select(std::size_t slot, std::optional<std::size_t> index) override {
    if (slot == snapshot_slot_) {
      if (!index) {
        snapshot_name_.clear();
      }
      return;
    }
    if (slot != tape_slot_) {
      return;
    }
    tapes_.set_current(index);
    load_tape();
  }
  void remove(std::size_t slot, std::size_t index) override {
    if (slot == snapshot_slot_) {
      snapshot_name_.clear();
      return;
    }
    if (slot != tape_slot_) {
      return;
    }
    if (tapes_.current() == index) {
      select(slot, std::nullopt);
    }
    tapes_.remove(index);
    in_deck_ = tapes_.current();
  }
  [[nodiscard]] std::vector<std::string> queue(std::size_t slot) const override {
    if (slot == snapshot_slot_) {
      return snapshot_name_.empty() ? std::vector<std::string>{} : std::vector<std::string>{snapshot_name_};
    }
    return slot == tape_slot_ ? tapes_.names() : std::vector<std::string>{};
  }
  [[nodiscard]] std::optional<std::size_t> current(std::size_t slot) const override {
    if (slot == snapshot_slot_) {
      return snapshot_name_.empty() ? std::nullopt : std::optional<std::size_t>(0);
    }
    return slot == tape_slot_ ? tapes_.current() : std::nullopt;
  }
  bool seek(std::size_t slot, std::size_t pos) override {
    if (slot != tape_slot_ || pos >= deck_.blocks().size()) {
      return false;
    }
    deck_.stop(false);
    deck_.set_current_block(static_cast<int>(pos));
    sync_deck_level();
    reset_cassette_decoder();
    return true;
  }
  [[nodiscard]] std::optional<std::size_t> position(std::size_t slot) const override {
    return slot == tape_slot_ && deck_.loaded()
               ? std::optional<std::size_t>(static_cast<std::size_t>(deck_.current_block()))
               : std::nullopt;
  }
  [[nodiscard]] std::optional<Written> written(std::size_t slot, std::size_t index) const override {
    if (slot != tape_slot_ || tapes_.current() != index || !deck_.has_recordings()) {
      return std::nullopt;
    }
    return Written{devices::write_csw(deck_.blocks()), "csw"};
  }

  // ---- TapeDeckStatus and DriveLight ----
  [[nodiscard]] bool light_on() const override { return deck_.playing() || deck_.recording(); }
  [[nodiscard]] std::string light_label() const override { return "Tape"; }
  [[nodiscard]] std::size_t media_slot() const override { return tape_slot_; }
  [[nodiscard]] bool loaded() const override { return deck_.loaded(); }
  [[nodiscard]] bool playing() const override { return deck_.playing(); }
  [[nodiscard]] bool tape_recording() const override { return deck_.recording(); }
  [[nodiscard]] int current_block() const override { return deck_.current_block(); }
  [[nodiscard]] std::vector<std::string> blocks() const override {
    std::vector<std::string> result;
    for (int index = 0; index < static_cast<int>(deck_.blocks().size()); ++index) {
      result.push_back(deck_.block_info(index));
    }
    return result;
  }
  [[nodiscard]] double position_seconds() const override {
    return static_cast<double>(deck_.elapsed_tstates()) / 3'500'000.0;
  }
  [[nodiscard]] double length_seconds() const override {
    return static_cast<double>(deck_.length_tstates()) / 3'500'000.0;
  }
  [[nodiscard]] Controls controls() const override {
    return {"Play Tape", "Stop Tape", "RTZ Tape", "Next Tape Block", "Prev Tape Block", "Record Tape"};
  }
  [[nodiscard]] std::optional<BlankTape> blank_tape() const override {
    return BlankTape{devices::write_csw({}), "csw"};
  }
  [[nodiscard]] std::vector<Block> block_details() const override {
    std::vector<Block> details;
    const auto& tape = deck_.blocks();
    for (std::size_t index = 0; index < tape.size(); ++index) {
      const auto& block = tape[index];
      Block detail;
      detail.type = devices::tape_block_type_name(block.type);
      detail.title = block.info.empty() ? detail.type : block.info.front().second;
      for (const auto& [kind, value] : block.info) {
        detail.fields.emplace_back(devices::tape_info_name(kind), value);
      }
      detail.start_seconds = static_cast<double>(deck_.block_start_tstates(static_cast<int>(index))) / 3'500'000.0;
      std::int64_t length = 0;
      for (const int period : block.periods) {
        length += period;
      }
      detail.length_seconds = static_cast<double>(length) / 3'500'000.0;
      details.push_back(std::move(detail));
    }
    return details;
  }

  // ---- Debuggable, Disassembler, Tracer and ExecHooks ----
  [[nodiscard]] std::vector<RegisterValue> registers() const override {
    const auto& cpu = cpu_;
    using C = Cpu;
    const auto r16 = [&](std::uint16_t lo, std::uint16_t hi) -> std::uint64_t { return cpu.reg16(lo, hi); };
    return {{"A", cpu.Regs[C::A], 8},
            {"F", cpu.Regs[C::F], 8},
            {"AF", r16(C::F, C::A), 16},
            {"BC", r16(C::C, C::B), 16},
            {"DE", r16(C::E, C::D), 16},
            {"HL", r16(C::L, C::H), 16},
            {"IX", r16(C::Ixl, C::Ixh), 16},
            {"IY", r16(C::Iyl, C::Iyh), 16},
            {"SP", r16(C::SPl, C::SPh), 16},
            {"PC", r16(C::PCl, C::PCh), 16},
            {"I", cpu.Regs[C::I], 8},
            {"R", cpu.Regs[C::R], 8},
            {"Shadow AF", r16(C::F_s, C::A_s), 16},
            {"Shadow BC", r16(C::C_s, C::B_s), 16},
            {"Shadow DE", r16(C::E_s, C::D_s), 16},
            {"Shadow HL", r16(C::L_s, C::H_s), 16},
            {"IM", static_cast<std::uint64_t>(cpu.InterruptMode()), 8},
            {"IFF1", cpu.IFF1() ? 1u : 0u, 1},
            {"IFF2", cpu.IFF2() ? 1u : 0u, 1}};
  }
  bool set_register(std::string_view name, std::uint64_t value) override {
    auto& cpu = cpu_;
    using C = Cpu;
    const auto v16 = static_cast<std::uint16_t>(value);
    const auto v8 = static_cast<std::uint16_t>(value & 0xFF);
    struct Pair {
      std::string_view name;
      std::uint16_t lo, hi;
    };
    static constexpr Pair kPairs[] = {{"AF", C::F, C::A},     {"BC", C::C, C::B},     {"DE", C::E, C::D},
                                      {"HL", C::L, C::H},     {"IX", C::Ixl, C::Ixh}, {"IY", C::Iyl, C::Iyh},
                                      {"SP", C::SPl, C::SPh}, {"PC", C::PCl, C::PCh}};
    for (const auto& pair : kPairs) {
      if (name == pair.name) {
        cpu.set_reg16(pair.lo, pair.hi, v16);
        return true;
      }
    }
    struct Single {
      std::string_view name;
      std::uint16_t r;
    };
    static constexpr Single kSingles[] = {{"A", C::A}, {"F", C::F}, {"I", C::I}, {"R", C::R}};
    for (const auto& single : kSingles) {
      if (name == single.name) {
        cpu.Regs[single.r] = v8;
        return true;
      }
    }
    return false;
  }
  [[nodiscard]] std::uint64_t total_cycles() const override { return static_cast<std::uint64_t>(now()); }
  [[nodiscard]] std::string cpu_name() const override { return "Z80"; }
  [[nodiscard]] std::string pc_register() const override { return "PC"; }
  [[nodiscard]] Disassembly disassemble(std::uint64_t address) const override {
    auto d = devices::disassemble_z80(static_cast<std::uint16_t>(address), peek());
    return {std::move(d.text), d.length};
  }
  [[nodiscard]] std::string trace_header() const override { return devices::kZ80TraceHeader; }
  void set_trace_sink(std::function<void(const TraceLine&)> sink) override {
    trace_sink_ = std::move(sink);
    hook_cpu();
  }
  void set_exec_hook(std::function<void(std::uint64_t)> hook) override {
    exec_hook_ = std::move(hook);
    hook_cpu();
  }
  bool set_step_hook(std::function<void(const Step&)> hook) override {
    step_hook_ = std::move(hook);
    hook_cpu();
    return true;
  }
  bool set_port_write_hook(std::function<void(std::uint64_t, std::uint8_t)> hook) override {
    port_write_hook_ = std::move(hook);
    return true;
  }
  bool set_ram_access_hook(std::function<void(std::uint64_t, bool)> hook) override {
    ram_access_hook_ = std::move(hook);
    return true;
  }
  void hook_cpu() {
    if (!trace_sink_ && !exec_hook_ && !step_hook_) {
      cpu_.TraceCallback = nullptr;
      return;
    }
    cpu_.TraceCallback = [this](const char* event) {
      if (event != nullptr) {
        if (trace_sink_) {
          trace_sink_({event, {}});
        }
        interrupt_taken_ = true;
        return;
      }
      const auto pc = cpu_.reg16(Cpu::PCl, Cpu::PCh);
      if (trace_sink_) {
        trace_sink_({devices::z80_trace_disassembly(pc, peek()), devices::z80_trace_registers(cpu_)});
      }
      if (exec_hook_) {
        exec_hook_(pc);
      }
      if (step_hook_) {
        step_hook_({pc, cpu_.reg16(Cpu::SPl, Cpu::SPh), interrupt_taken_});
      }
      interrupt_taken_ = false;
    };
  }
  [[nodiscard]] std::function<std::uint8_t(std::uint16_t)> peek() const {
    return [this](std::uint16_t address) { return peek_bus(address); };
  }

  // ---- MemoryDomains ----
  [[nodiscard]] std::span<MemoryDomain* const> domains() override {
    if (domain_ptrs_.empty()) {
      bus_domain_.m = this;
      domain_ptrs_ = {&ram_domain_, &bus_domain_, &video_domain_, &monitor_domain_, &font_domain_, &basic_domain_};
    }
    return domain_ptrs_;
  }
  [[nodiscard]] MemoryDomain* main_memory() override { return &ram_domain_; }

protected:
  [[nodiscard]] void* query_service(ServiceId id) override {
    switch (id) {
    case ServiceId::MemoryDomains:
      return static_cast<MemoryDomains*>(this);
    case ServiceId::MediaBay:
      return static_cast<MediaBay*>(this);
    case ServiceId::OnScreenKeyboard:
      return static_cast<OnScreenKeyboard*>(this);
    case ServiceId::DriveLight:
      return static_cast<DriveLight*>(this);
    case ServiceId::TapeDeck:
      return static_cast<TapeDeckStatus*>(this);
    case ServiceId::Debuggable:
      return static_cast<Debuggable*>(this);
    case ServiceId::Disassembler:
      return static_cast<Disassembler*>(this);
    case ServiceId::Tracer:
      return static_cast<Tracer*>(this);
    case ServiceId::ExecHooks:
      return static_cast<ExecHooks*>(this);
    default:
      return nullptr;
    }
  }

private:
  [[nodiscard]] int cpu_hz() const { return nascom2_ ? kN2CpuHz : kN1CpuHz; }
  [[nodiscard]] int cycles_per_line() const {
    return static_cast<int>(static_cast<std::int64_t>(kLineDots) * cpu_hz() / kPixelHz);
  }
  [[nodiscard]] int frame_cycles() const { return cycles_per_line() * kFrameLines; }
  [[nodiscard]] std::int64_t now() const { return frame_base_ + cpu_.TotalExecutedCycles; }

  static devices::CrtMonitor::Profile monitor_profile(Model model) {
    devices::CrtMonitor::Profile::Signal signal;
    signal.pixel_hz = kPixelHz;
    signal.line_pixels = kLineDots;
    signal.field_lines = kFrameLines;
    signal.sync_pixels = kSyncDots;
    signal.pal = true;
    signal.active_start = kActiveStart;
    signal.active_width = kVisibleDots;
    const int active_lines = model == Model::Nascom2 ? kN2VisibleLines : kN1VisibleLines;
    const int top = (kFrameLines - active_lines) / 2;
    signal.active_first_line = kFrameLines - kVSyncLine + top;
    signal.active_lines = active_lines;
    return devices::CrtMonitor::Profile::tv(signal);
  }

  // ---- video ----

  void emit_line(int line, bool render) {
    const int active_lines = nascom2_ ? kN2VisibleLines : kN1VisibleLines;
    const int char_height = nascom2_ ? 14 : 16;
    const int top = (kFrameLines - active_lines) / 2;
    const bool visible_line = line >= top && line < top + active_lines;
    const int y = line - top;
    const bool v_sync = line >= kVSyncLine && line < kVSyncLine + kVSyncLines;
    for (int dot = 0; dot < kLineDots; ++dot) {
      std::uint32_t colour = kBlack;
      const int x = dot - kActiveStart;
      if (render && visible_line && x >= 0 && x < kVisibleDots) {
        const int row = y / char_height;
        const int raster = y % char_height;
        const int column = x / 8;
        const int offset =
            row == 0 ? kScreenTopOffset + column : kScreenBodyOffset + (row - 1) * kScreenStride + column;
        const std::uint8_t raw = video_ram_[static_cast<std::size_t>(offset)];
        const std::uint8_t code = nascom2_ ? raw : static_cast<std::uint8_t>(raw & 0x7F);
        const std::uint8_t bits = font_[static_cast<std::size_t>(code) * 16 + static_cast<std::size_t>(raster)];
        // The character ROM holds each row most significant bit first: bit 7 is the leftmost dot (MAME's
        // nascom1_charlayout: x offsets 0-7, counted from the most significant bit).
        colour = ((bits >> (7 - (x & 7))) & 1U) != 0 ? kWhite : kBlack;
      }
      monitor_.video_clock(colour, dot < kSyncDots, v_sync, render);
    }
  }

  // ---- bus ----

  [[nodiscard]] std::uint8_t peek_bus(std::uint16_t address) const { return read_bus(address); }

  [[nodiscard]] std::uint8_t read_bus(std::uint16_t address) const {
    if (address < kRomSize) {
      return monitor_rom_[address];
    }
    if (address < kWorkBase) {
      return video_ram_[address - kVideoBase];
    }
    if (address < kExpansionBase) {
      return ram_[address];
    }
    if (address < kExpansionBase + ram_size_) {
      return ram_[address];
    }
    if (nascom2_ && address >= kBasicBase) {
      return basic_rom_[address - kBasicBase];
    }
    return 0xFF;
  }

  [[nodiscard]] std::uint8_t read(std::uint16_t address) const { return read_bus(address); }

  void write(std::uint16_t address, std::uint8_t value) {
    if (address < kVideoBase) {
      return;  // monitor ROM
    }
    if (address < kWorkBase) {
      video_ram_[address - kVideoBase] = value;
      return;
    }
    if (address < kExpansionBase) {
      ram_[address] = value;
      return;
    }
    if (address < kExpansionBase + ram_size_) {
      ram_[address] = value;
    }
  }

  std::uint8_t in(std::uint16_t port) {
    const int decoded = nascom2_ ? (port & 0xFF) : (port & 0x0F);
    switch (decoded) {
    case 0x00:  // keyboard matrix's selected row
      polled_ = true;
      return keyboard_->read_row(kb_select_);
    case 0x01:  // UART data
      return uart_.receive();
    case 0x02:  // UART status
      if (accelerate_ && !uart_.data_available() && deck_.playing()) {
        accelerate_tape();
      }
      return uart_.status();
    case 0x04:
    case 0x05:
    case 0x06:
    case 0x07:
      return pio_.read(decoded - 0x04);
    default:
      return 0xFF;
    }
  }

  void out(std::uint16_t port, std::uint8_t value) {
    if (port_write_hook_) [[unlikely]] {
      port_write_hook_(port, value);
    }
    const int decoded = nascom2_ ? (port & 0xFF) : (port & 0x0F);
    switch (decoded) {
    case 0x00:
      port0_write(value);
      return;
    case 0x01:  // UART data
      uart_.transmit(value);
      return;
    case 0x04:
    case 0x05:
    case 0x06:
    case 0x07:
      pio_.write(decoded - 0x04, value);
      return;
    default:
      return;
    }
  }

  void port0_write(std::uint8_t value) {
    const std::uint8_t changed = static_cast<std::uint8_t>(value ^ port0_);
    if ((changed & 0x10) != 0) {
      motor_ = (value & 0x10) != 0;
      if (auto_tape_) {
        if (motor_ && deck_.loaded() && !deck_.recording() && !deck_.playing()) {
          deck_.play();
        } else if (!motor_ && deck_.playing()) {
          deck_.stop(false);
        }
      }
    }
    // d0's falling edge advances the keyboard's row-select counter; d1's falling edge resets it.
    if (((kb_control_ & ~value) & 1U) != 0) {
      kb_select_ = static_cast<std::uint8_t>((kb_select_ + 1) & 7);
    }
    if (((kb_control_ & ~value) & 2U) != 0) {
      kb_select_ = 0;
    }
    kb_control_ = static_cast<std::uint8_t>(value & 3);
    port0_ = value;
  }

  // ---- cassette ----

  void reset_cassette_decoder() {
    cass_old_ = false;
    sample_count_ = 0;
    cassinbit_ = true;
    kansas_count_ = 0;
    kansas_cassold_ = true;
    cass_level_ = true;
    uart_.set_si(true);
    const auto t = now();
    next_sample_cycle_ = t;
    next_kansas_cycle_ = t;
    tape_time_ = t;
  }

  void sample_tick(std::int64_t t) {
    const bool cass_ws = deck_.playing() ? deck_.ear_bit(t) : false;
    ++sample_count_;
    if (nascom2_) {
      if (cass_ws != cass_old_) {
        cass_old_ = cass_ws;
        cassinbit_ = sample_count_ < 12;
        sample_count_ = 0;
      }
    } else {
      if (cass_ws != cass_old_) {
        cass_old_ = cass_ws;
        cassinbit_ = true;
        sample_count_ = 0;
      } else if (sample_count_ > 10) {
        sample_count_ = 10;
        cassinbit_ = !cass_ws;
      }
    }
    uart_.set_si(cassinbit_);
  }

  void kansas_tick(std::int64_t t) {
    if (nascom2_) {
      const unsigned twobit = kansas_count_ & 3U;
      if (twobit == 0) {
        kansas_cassold_ = uart_.so();
      }
      const bool bit =
          kansas_cassold_ ? ((kansas_count_ >> 2) & 1U) != 0 : ((kansas_count_ >> 3) & 1U) != 0;
      cass_level_ = !bit;
      ++kansas_count_;
      if (baud1200_ || twobit == 0) {
        uart_.clock();
      }
    } else {
      if (uart_.so()) {
        cass_level_ = (kansas_count_ & 1U) == 0;
        ++kansas_count_;
      } else {
        cass_level_ = true;
      }
      uart_.clock();
    }
    if (deck_.recording()) {
      deck_.record_level(cass_level_, t);
    }
  }

  void run_tape_events(std::int64_t limit, bool stop_on_dav) {
    const int sample_period = nascom2_ ? kN2SamplePeriod : kN1SamplePeriod;
    const int kansas_period = nascom2_ ? kN2KansasPeriod : kN1KansasPeriod;
    while (true) {
      const std::int64_t next = std::min(next_sample_cycle_, next_kansas_cycle_);
      if (next > limit || (stop_on_dav && (uart_.data_available() || !deck_.playing()))) {
        break;
      }
      if (next_sample_cycle_ <= next_kansas_cycle_) {
        tape_time_ = next_sample_cycle_;
        sample_tick(next_sample_cycle_);
        next_sample_cycle_ += sample_period;
      } else {
        tape_time_ = next_kansas_cycle_;
        kansas_tick(next_kansas_cycle_);
        next_kansas_cycle_ += kansas_period;
      }
    }
  }

  // Loader acceleration: the monitor polls port 2 in a tight loop; while it waits, run the cassette
  // clocks ahead until the UART has the next byte (every bit is still decoded from the signal).
  void accelerate_tape() {
    const std::int64_t next = std::min(next_sample_cycle_, next_kansas_cycle_);
    const std::int64_t base = std::max(now(), next);
    run_tape_events(base + kAccelerateWindow, true);
  }

  void tape_button(int button) {
    switch (button) {
    case 0:
      sync_deck_level();
      deck_.play();
      break;
    case 1:
      deck_.stop(false);
      break;
    case 2:
      deck_.rewind();
      sync_deck_level();
      break;
    case 3:
      deck_.skip_block(true);
      sync_deck_level();
      break;
    case 4:
      deck_.skip_block(false);
      sync_deck_level();
      break;
    case 5:
      deck_.record();
      break;
    default:
      break;
    }
  }

  // The deck applies a block's first period's level only when it moves to that period; give it the
  // level of the period the head is already on, so the first pulse is not lost.
  void sync_deck_level() {
    const auto& blocks = deck_.blocks();
    const int index = deck_.current_block();
    if (index < 0 || static_cast<std::size_t>(index) >= blocks.size() || deck_.position() != 0) {
      return;
    }
    const auto& block = blocks[static_cast<std::size_t>(index)];
    if (!block.periods.empty()) {
      deck_.set_ear_level(!block.levels.empty() ? block.levels[0] != 0 : block.initial_level);
    }
  }

  void load_tape() {
    in_deck_ = tapes_.current();
    deck_.eject();
    if (const auto* entry = tapes_.current_entry()) {
      deck_.load(entry->value);
    }
    sync_deck_level();
    reset_cassette_decoder();
  }

  // ---- snapshots (.nas, MAME's textual memory dump) ----

  void load_snapshot(std::span<const std::uint8_t> image, const std::string& name) {
    bool any = false;
    std::size_t pos = 0;
    while (pos < image.size()) {
      std::size_t end = pos;
      while (end < image.size() && image[end] != '\n') {
        ++end;
      }
      const auto line = image.subspan(pos, end - pos);
      pos = end < image.size() ? end + 1 : image.size();
      std::vector<std::string> tokens;
      std::string token;
      for (const std::uint8_t c : line) {
        if (c == ' ' || c == '\t' || c == '\r' || c == '\x08' || c == '\x1f') {
          if (!token.empty()) {
            tokens.push_back(std::move(token));
            token.clear();
          }
        } else {
          token.push_back(static_cast<char>(c));
        }
      }
      if (!token.empty()) {
        tokens.push_back(std::move(token));
      }
      if (tokens.empty()) {
        continue;
      }
      const auto parse_hex = [](const std::string& text, std::size_t max_digits) -> std::optional<std::uint32_t> {
        if (text.empty() || text.size() > max_digits) {
          return std::nullopt;
        }
        std::uint32_t value = 0;
        for (const char c : text) {
          std::uint32_t digit;
          if (c >= '0' && c <= '9') {
            digit = static_cast<std::uint32_t>(c - '0');
          } else if (c >= 'A' && c <= 'F') {
            digit = static_cast<std::uint32_t>(c - 'A' + 10);
          } else if (c >= 'a' && c <= 'f') {
            digit = static_cast<std::uint32_t>(c - 'a' + 10);
          } else {
            return std::nullopt;
          }
          value = (value << 4) | digit;
        }
        return value;
      };
      const auto address = parse_hex(tokens[0], 4);
      if (!address || tokens.size() < 2) {
        continue;  // a trailing "." or other non-record line in TOSEC's dumps
      }
      const std::size_t count = std::min<std::size_t>(8, tokens.size() - 1);
      for (std::size_t index = 0; index < count; ++index) {
        const auto byte = parse_hex(tokens[index + 1], 2);
        if (!byte) {
          throw std::runtime_error("Not a Nascom .nas snapshot: " + name);
        }
        write(static_cast<std::uint16_t>(address.value() + index), static_cast<std::uint8_t>(*byte));
      }
      any = true;
    }
    if (!any) {
      throw std::runtime_error("Not a Nascom .nas snapshot: " + name);
    }
  }

  // ---- power and reset ----

  void power_on() {
    ram_.fill(0);
    video_ram_.fill(0);
    synth_.clear();
    const auto cycles = cpu_.TotalExecutedCycles;
    cpu_.Reset();
    cpu_.TotalExecutedCycles = cycles;
    reset_machine();
  }

  void reset_machine() {
    cpu_.ResetLine();
    kb_select_ = 0;
    kb_control_ = 0;
    port0_ = 0;
    motor_ = false;
    if (auto_tape_ && deck_.playing()) {
      deck_.stop(false);
    }
    uart_.reset();
    pio_.reset();
    reset_cassette_decoder();
  }

  // ---- the machine ----
  Model model_ = Model::Nascom2;
  bool nascom2_ = true;
  bool wait_state_ = true;
  std::size_t ram_size_ = 48 * 1024;
  bool baud1200_ = false;
  bool accelerate_ = true;
  bool auto_tape_ = true;
  std::string monitor_value_;
  std::vector<std::uint8_t> monitor_rom_;
  std::array<std::uint8_t, 0x1000> font_{};
  std::array<std::uint8_t, kBasicSize> basic_rom_{};
  std::array<std::uint8_t, 0x10000> ram_{};
  std::array<std::uint8_t, 0x0400> video_ram_{};
  Cpu cpu_{Link{this}};
  nascom::Ay31015 uart_;
  devices::Z80Pio pio_;
  devices::CrtMonitor monitor_;
  devices::StereoSynth synth_;
  ControllerDefinition controller_{"Nascom"};
  std::unique_ptr<nascom::Keyboard> keyboard_;
  std::vector<std::size_t> tape_buttons_;
  std::array<bool, 6> tape_held_{};
  std::size_t btn_reset_ = 0, btn_power_ = 0;
  bool reset_held_ = false, power_held_ = false;
  bool polled_ = false;
  bool render_video_ = true;
  std::int64_t frame_base_ = 0;
  FrameCounters counters_{};
  std::span<const std::int16_t> audio_;

  // port 0, keyboard scan and cassette motor
  std::uint8_t kb_select_ = 0, kb_control_ = 0, port0_ = 0;
  bool motor_ = false;

  // cassette clocks and receiver
  int sample_count_ = 0;
  bool cass_old_ = false, cassinbit_ = true;
  unsigned kansas_count_ = 0;
  bool kansas_cassold_ = true, cass_level_ = true;
  std::int64_t next_sample_cycle_ = 0, next_kansas_cycle_ = 0;
  std::int64_t tape_time_ = 0;

  TapeLink tape_link_{};
  devices::TapeDeck deck_;
  MediaQueue<std::vector<devices::TapeBlock>> tapes_;
  std::optional<std::size_t> in_deck_;
  std::string snapshot_name_;

  std::vector<MediaSlot> media_slots_{{"tape", "Tape", {"cas", "wav", "csw"}},
                                      {"snapshot", "Snapshot (.nas)", {"nas"}, false}};
  const std::size_t tape_slot_ = 0, snapshot_slot_ = 1;

  std::function<void(const TraceLine&)> trace_sink_;
  std::function<void(std::uint64_t)> exec_hook_;
  std::function<void(const Step&)> step_hook_;
  std::function<void(std::uint64_t, std::uint8_t)> port_write_hook_;
  std::function<void(std::uint64_t, bool)> ram_access_hook_;
  bool interrupt_taken_ = false;

  ByteSpanDomain ram_domain_{"RAM", ram_};
  ByteSpanDomain video_domain_{"Video RAM", video_ram_};
  ByteSpanDomain monitor_domain_{"Monitor ROM", monitor_rom_, false};
  ByteSpanDomain font_domain_{"Character ROM", font_, false};
  ByteSpanDomain basic_domain_{"BASIC ROM", basic_rom_, false};
  SystemBusDomain bus_domain_;
  std::vector<MemoryDomain*> domain_ptrs_;
};

// ---- the nested bus and tape-host types ----

std::int64_t Nascom::TapeLink::total_cycles() const {
  // Acceleration runs the cassette clocks ahead of the CPU; the deck's clock must not go backwards
  // when the monitor stops and restarts its motor during a load.
  return std::max(m->now(), m->tape_time_);
}

std::string_view Nascom::SystemBusDomain::name() const { return "System Bus"; }
std::uint64_t Nascom::SystemBusDomain::size() const { return 0x10000; }
std::uint8_t Nascom::SystemBusDomain::peek(std::uint64_t address) const {
  return m->peek_bus(static_cast<std::uint16_t>(address));
}
void Nascom::SystemBusDomain::poke(std::uint64_t address, std::uint8_t value) {
  m->write(static_cast<std::uint16_t>(address), value);
}

// ---- the CPU's bus ----

std::uint8_t Link::FetchMemory(std::uint16_t address) {
  if (m->wait_state_) {
    ++m->cpu_.TotalExecutedCycles;  // the Nascom 2's 4 MHz bus runs with a wait state
  }
  return m->read(address);
}

std::uint8_t Link::ReadMemory(std::uint16_t address) {
  if (m->ram_access_hook_) [[unlikely]] {
    m->ram_access_hook_(address, false);
  }
  if (m->wait_state_) {
    ++m->cpu_.TotalExecutedCycles;
  }
  return m->read(address);
}

void Link::WriteMemory(std::uint16_t address, std::uint8_t value) {
  if (m->ram_access_hook_) [[unlikely]] {
    m->ram_access_hook_(address, true);
  }
  if (m->wait_state_) {
    ++m->cpu_.TotalExecutedCycles;
  }
  m->write(address, value);
}

std::uint8_t Link::ReadHardware(std::uint16_t port) { return m->in(port); }
void Link::WriteHardware(std::uint16_t port, std::uint8_t value) { m->out(port, value); }
void Link::IRQACKCallback() {
  if (m->wait_state_) {
    ++m->cpu_.TotalExecutedCycles;
  }
}

class NascomFactory final : public CoreFactory {
public:
  // The machine's presets (docs/machine-configuration.md): each model, then its common expansions.
  [[nodiscard]] std::vector<emu::MachinePreset> presets() const override {
    auto presets = emu::model_presets(sync_schema(), "model", "");
    return presets;
  }

  [[nodiscard]] const CoreInfo& info() const override {
    static const CoreInfo kInfo{"nascom",
                                "",
                                "Nascom",
                                "Nascom",
                                "Vitrine contributors",
                                "The Nascom 1 and Nascom 2 single-board computers: NAS-SYS and NAS-BUG monitors, "
                                "a 48 x 16 character display, cassette tapes and the Nascom 2's 8K BASIC.",
                                "Nascom", 1977};
    return kInfo;
  }
  [[nodiscard]] std::span<const vitrine::emu::ModelParts> parts() const override {
    static constexpr vitrine::emu::ModelParts kParts[] = {
        {"", "Zilog Z80A, 4 MHz", "discrete logic", "", "up to 64K", "cassette"},
        {"Nascom 1", "Zilog Z80, 2 MHz", "", "", "", ""},
    };
    return kParts;
  }
  [[nodiscard]] const SettingsSchema& sync_schema() const override { return sync_schema_instance(); }
  [[nodiscard]] const SettingsSchema& settings_schema() const override { return settings_schema_instance(); }
  [[nodiscard]] std::span<const FirmwareRequirement> firmware() const override {
    using S = KnownDump::Status;
    static const std::vector<FirmwareRequirement> kFirmware = {
        {"nascom.chars",
         "Nascom character generator ROM (MCM6576P, 2K)",
         true,
         {{"be6e1cc80e7f95a032759f7df19a43c27ff93a52", 2048, "Nascom character generator (MCM6576P)", S::Ideal}}},
        {"nascom.graphics",
         "Nascom 2 graphics ROM (NasGRA, 2K)",
         true,
         {{"d384297e9b02cbcb283c020da51b3032ff62b1ae", 2048, "Nascom 2 graphics ROM (NasGRA)", S::Ideal}}},
        {"nascom.basic",
         "Nascom 8K BASIC ROM",
         true,
         {{"c41669c2b6d6dea808741a2738426d97bccc9b07", 8192, "Nascom 8K BASIC (Microsoft)", S::Ideal}}},
        {"nascom.nassys3",
         "Nascom 2 monitor ROM (Nas-Sys 3)",
         true,
         {{"d55dccec2d1da992a39c38b0b6d24e3809073513", 2048, "Nas-Sys 3", S::Ideal}}},
        {"nascom.nasbugt4",
         "Nascom 1 monitor ROM (NasBug T4)",
         true,
         {{"00218652927afc6360c57e77d6a4fd32d4e34566", 2048, "NasBug T4", S::Ideal}}},
        {"nascom.nassys1",
         "Nascom 2 monitor ROM (Nas-Sys 1)",
         false,
         {{"29da7d462ba3f569f70ed3ecd93b981f81c7adfa", 2048, "Nas-Sys 1", S::Ideal}}},
        {"nascom.nassys3a",
         "Nascom 2 monitor ROM (Nas-Sys 3, AVC)",
         false,
         {{"7bfb574c1f8ce0f460a53b9a6c11c711aabccbb8", 2048, "Nas-Sys 3 (AVC)", S::Ideal}}},
        {"nascom.nassys3n",
         "Nascom 2 monitor ROM (Nas-Sys 3, NET)",
         false,
         {{"dab81511925be36044b3e8b0ba26a0c717fe83ae", 2048, "Nas-Sys 3 (NET)", S::Ideal}}},
        {"nascom.nasbugt1",
         "Nascom 1 monitor ROM (NasBug T1)",
         false,
         {{"3f9a8632826003d6ea59d2418674d0fb09b83a4c", 1024, "NasBug T1", S::Ideal}}},
        {"nascom.nasbugt2",
         "Nascom 1 monitor ROM (NasBug T2)",
         false,
         {{"485b20a560b587cf9bb4208ba203b12b3841689b", 1024, "NasBug T2", S::Ideal}}},
        {"nascom.bbug",
         "Nascom 1 monitor ROM (B-Bug)",
         false,
         {{"99ce4d771871b3d797cc465d6245c40e41acef3e", 2048, "B-Bug", S::Ideal}}},
    };
    return kFirmware;
  }
  [[nodiscard]] std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Nascom>(params);
  }
  [[nodiscard]] std::vector<std::string> per_model_sync_keys() const override { return {"ram", "monitor"}; }
  [[nodiscard]] std::map<std::string, SettingValue> model_sync_defaults(std::string_view model) const override {
    if (model == "Nascom 1") {
      return {{"ram", std::string("48")}, {"monitor", std::string("NasBug T4")}};
    }
    return {{"ram", std::string("48")}, {"monitor", std::string("Nas-Sys 3")}};
  }
  [[nodiscard]] std::map<std::string, std::string> default_bindings() const override {
    return nascom::Keyboard::bindings();
  }
};

} // namespace

const emu::CoreFactory& nascom_factory() {
  static const NascomFactory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
