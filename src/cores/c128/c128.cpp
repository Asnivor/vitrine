// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/c128/c128.h"

#include "common/hash.h"
#include "cores/c128/machine.h"
#include "cores/c64/c64.h"
#include "cores/c64/control_ports.h"
#include "cores/c64/keyboard.h"
#include "cores/c64/osk.h"
#include "cores/c64/tape_media.h"
#include "devices/cpu/m6502/m6502_disassembler.h"
#include "devices/cpu/z80/z80_trace.h"
#include "devices/storage/tape/formats/tape_formats.h"
#include "devices/video/vic2/vic2_palette.h"
#include "emu/media_queue.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <stdexcept>

namespace vitrine::cores {

namespace {

using namespace emu;
using namespace c128;

struct ExtraKey {
  const char* name;
  const char* binding;
  const char* label;
};

// The VIC-IIe's three active-low keyboard selects, in bit order on CIA1 PB.
constexpr std::array kExtra{
    ExtraKey{"Help", "Page Up", "HELP"},
    ExtraKey{"Keypad 8", "Keypad 8", "8"},
    ExtraKey{"Keypad 5", "Keypad 5", "5"},
    ExtraKey{"Tab", "Tab", "TAB"},
    ExtraKey{"Keypad 2", "Keypad 2", "2"},
    ExtraKey{"Keypad 4", "Keypad 4", "4"},
    ExtraKey{"Keypad 7", "Keypad 7", "7"},
    ExtraKey{"Keypad 1", "Keypad 1", "1"},
    ExtraKey{"Esc", "`", "ESC"},
    ExtraKey{"Keypad Plus", "Keypad +", "+"},
    ExtraKey{"Keypad Minus", "Keypad -", "-"},
    ExtraKey{"Line Feed", "Page Down", "LINE FEED"},
    ExtraKey{"Keypad Enter", "Keypad Enter", "ENTER"},
    ExtraKey{"Keypad 6", "Keypad 6", "6"},
    ExtraKey{"Keypad 9", "Keypad 9", "9"},
    ExtraKey{"Keypad 3", "Keypad 3", "3"},
    ExtraKey{"Alt", "Right Alt", "ALT"},
    ExtraKey{"Keypad 0", "Keypad 0", "0"},
    ExtraKey{"Keypad Decimal", "Keypad .", "."},
    ExtraKey{"Cursor Up", "Up", "UP"},
    ExtraKey{"Cursor Down", "Down", "DOWN"},
    ExtraKey{"Cursor Left", "Left", "LEFT"},
    ExtraKey{"Cursor Right", "Right", "RIGHT"},
    ExtraKey{"No Scroll", "ScrollLock", "NO SCROLL"},
    ExtraKey{"Caps Lock", "CapsLock", "CAPS LOCK"},
    ExtraKey{"40/80", "End", "40/80 DISPLAY"},
};

constexpr std::array kModels{"C128Pal", "C128Ntsc", "C128DPal", "C128DNtsc", "C128DCRPal", "C128DCRNtsc"};
constexpr std::array kDirections{"Up", "Down", "Left", "Right", "Fire"};
constexpr std::uint16_t kC128BasicTextTop = 0x1210;        // TEXT_TOP: C128 BASIC 7.0's end-of-program-text pointer.
constexpr std::uint16_t kC128KeyboardBuffer = 0x034a;      // C128 BASIC 7.0's keyboard input buffer.
constexpr std::uint16_t kC128KeyboardBufferCount = 0x00d0; // NDX: C128 BASIC 7.0's keyboard buffer count.
constexpr unsigned kBase = static_cast<unsigned>(c64::kKeys.size());
constexpr unsigned kControls = kBase + static_cast<unsigned>(kExtra.size());
enum Button : unsigned {
  Power = kControls,
  Reset,
  PlayTape,
  StopTape,
  RewindTape,
  NextBlock,
  PreviousBlock,
  Freeze,
  Joysticks,
  RecordTape = Joysticks + 10, // (added after the joysticks, so no older button moves)
  ButtonCount
};
enum Slot : std::size_t { Disk, Tape, Cartridge, FunctionRom, Program };

class BusDomain final : public MemoryDomain {
public:
  explicit BusDomain(Machine& board) : board_(board) {}
  [[nodiscard]] std::string_view name() const override { return "System Bus"; }
  [[nodiscard]] std::uint64_t size() const override { return 65536; }
  [[nodiscard]] std::uint8_t peek(std::uint64_t a) const override { return board_.peek(static_cast<std::uint16_t>(a)); }
  void poke(std::uint64_t a, std::uint8_t v) override { board_.poke(static_cast<std::uint16_t>(a), v); }

private:
  Machine& board_;
};

class C128Core final : public Core,
                       public MemoryDomains,
                       public Debuggable,
                       public Disassembler,
                       public Tracer,
                       public ExecHooks,
                       public OnScreenKeyboard,
                       public MediaBay,
                       public DriveActivity,
                       public TapeDeckStatus,
                       public DriveLight {
public:
  C128Core(Config config, const SettingsValues& settings, bool boot80, c64::ControlPorts ports)
      : machine_(std::move(config)), palette_(devices::vic2_rgb_palette(machine_.vic.revision())), ports_(ports) {
    for (const auto& key : c64::kKeys) {
      controller_.add_button(key.control, "Keyboard");
    }
    for (const auto& key : kExtra) {
      controller_.add_button(std::string("Key ") + key.name, "Keyboard");
    }
    controller_.add_button("Power", "Machine");
    controller_.add_button("Reset", "Machine");
    for (const auto* control : {"Play Tape", "Stop Tape", "Rewind Tape", "Next Tape Block", "Previous Tape Block"}) {
      controller_.add_button(control, "Datasette");
    }
    controller_.add_button("Freeze", "Cartridge");
    for (int port = 1; port <= 2; ++port) {
      for (const auto* key : kDirections) {
        controller_.add_button("P" + std::to_string(port) + " " + key, "Joystick");
      }
    }
    controller_.add_button("Record Tape", "Datasette");
    ports_.add_controls(controller_);
    machine_.sense80 = machine_.boot80 = boot80;
    put_settings(settings);
    render();
  }

  [[nodiscard]] const ControllerDefinition& controller() const override { return controller_; }

  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    machine_.keyboard.fill(0);
    for (unsigned i = 0; i < kBase; ++i) {
      if (!input.pressed(i)) {
        continue;
      }
      const auto& key = c64::kKeys[i];
      if (key.column >= 0) {
        machine_.keyboard[key.column] |= static_cast<std::uint8_t>(1 << key.row);
      } else if (key.row == c64::kShiftLock && !previous_[i]) {
        shift_lock_ = !shift_lock_;
      }
    }
    if (shift_lock_) {
      machine_.keyboard[1] |= 0x80;
    }
    for (unsigned i = 0; i < 24; ++i) {
      if (input.pressed(kBase + i) && (i != 23 || !previous_[kBase + i])) {
        if (i == 23) {
          no_scroll_ = !no_scroll_;
        } else {
          machine_.keyboard[8 + i / 8] |= static_cast<std::uint8_t>(1 << (i % 8));
        }
      }
    }
    if (no_scroll_) {
      machine_.keyboard[10] |= 0x80;
    }
    if (input.pressed(kBase + 24) && !previous_[kBase + 24]) {
      machine_.caps = !machine_.caps;
    }
    if (input.pressed(kBase + 25) && !previous_[kBase + 25]) {
      machine_.sense80 = !machine_.sense80;
    }
    machine_.restore = input.pressed(30);
    machine_.joysticks.fill(0);
    for (unsigned i = 0; i < 10; ++i) {
      if (input.pressed(Joysticks + i)) {
        machine_.joysticks[i / 5] |= static_cast<std::uint8_t>(1 << (i % 5));
      }
    }
    for (std::size_t port = 0; port < 2; ++port) {
      if (const auto reading = ports_.read(port, input)) {
        machine_.set_pots(port, reading->x, reading->y);
        machine_.joysticks[port] = reading->lines;
      }
    }
    if (input.pressed(Power) && !previous_[Power]) {
      machine_.power_on();
    } else if (input.pressed(Reset) && !previous_[Reset]) {
      machine_.reset();
    }
    const auto pressed = [&](Button button) { return input.pressed(button) && !previous_[button]; };
    if (pressed(PlayTape)) {
      machine_.tape_play(true);
    }
    if (pressed(StopTape)) {
      machine_.tape_press_stop();
    }
    if (pressed(RecordTape)) {
      machine_.tape_press_record();
    }
    if (pressed(RewindTape)) {
      machine_.tape.rewind();
    }
    if (pressed(NextBlock) || pressed(PreviousBlock)) {
      machine_.tape.skip_block(pressed(NextBlock));
    }
    if (pressed(Freeze) && machine_.cart && machine_.c64_mode()) {
      machine_.cart->press_freeze();
    }
    for (unsigned i = 0; i < ButtonCount; ++i) {
      previous_[i] = input.pressed(i);
    }
    const auto cycles = machine_.frame();
    load_program();
    if (machine_.drive1571) {
      drive_steps_ += machine_.drive1571->take_steps();
      drive_bumps_ += machine_.drive1571->take_bump();
    }
    if (machine_.drive1541) {
      drive_steps_ += machine_.drive1541->take_steps();
      drive_bumps_ += machine_.drive1541->take_bump();
    }
    ++counters_.frame;
    counters_.is_lag = !machine_.input_read;
    counters_.lag_count += counters_.is_lag;
    if (flags.render_video) {
      render();
    }
    audio_size_ = flags.render_audio ? machine_.samples * 2 : 0;
    for (int i = 0; i < audio_size_; ++i) {
      stereo_[i] = machine_.mono[i / 2];
    }
    return {counters_.is_lag, cycles};
  }

  [[nodiscard]] VideoView video() const override {
    if (width80()) {
      return {
          vdc_pixels_.data(), devices::Vdc8563::kWidth, devices::Vdc8563::kHeight, devices::Vdc8563::kWidth, 720, 540};
    }
    const int width = vic_width();
    return {vic_pixels_.data(), width, vic_height(), width, width, vic_height()};
  }

  [[nodiscard]] AudioView audio() const override { return {{stereo_.data(), static_cast<std::size_t>(audio_size_)}}; }
  [[nodiscard]] Rational refresh_rate() const override {
    return {machine_.clock_hz(),
            static_cast<std::uint64_t>(machine_.vic.cycles_per_line() * machine_.vic.lines_per_frame())};
  }
  [[nodiscard]] FrameCounters counters() const override { return counters_; }
  void reset_counters() override { counters_ = {}; }
  void put_settings(const SettingsValues& settings) override {
    const auto& display = settings.get_string("screen");
    screen_ = display == "40" ? 40 : display == "80" ? 80 : 0;
    render();
  }

  void sync_state(StateArchive& ar) override {
    ar.section("C128", 3, [&] {
      ar.sync("Frame", counters_.frame);
      ar.sync("Lag count", counters_.lag_count);
      ar.sync("Lag", counters_.is_lag);
      // (version 2 added Record Tape, the last button)
      ar.sync_array("Previous input",
                    ar.section_version() >= 2 ? std::span(previous_) : std::span(previous_).first(RecordTape));
      if (ar.section_version() >= 3) {
        ar.sync_array("Mouse in port 1", std::span(ports_.mouse_position(0)));
        ar.sync_array("Mouse in port 2", std::span(ports_.mouse_position(1)));
      }
      ar.sync("Shift lock", shift_lock_);
      ar.sync("No scroll", no_scroll_);
      ar.sync("Drive steps", drive_steps_);
      ar.sync("Drive bumps", drive_bumps_);
      const auto before = disks_.current_entry() ? disks_.current_entry()->value : nullptr;
      disks_.sync_state(ar, "drive 8");
      const auto after = disks_.current_entry() ? disks_.current_entry()->value : nullptr;
      if (ar.is_reading() && before != after) {
        machine_.set_disk(after);
      }
      for (auto& disk : disks_.entries()) {
        disk.value->sync_writes(ar);
      }
      auto sync_media = [&](auto& queue, Slot slot) {
        const auto old = queue.current_entry() ? std::optional(queue.current_entry()->hash) : std::nullopt;
        queue.sync_state(ar, slots_[slot].id);
        const auto now = queue.current_entry() ? std::optional(queue.current_entry()->hash) : std::nullopt;
        if (ar.is_reading() && old != now) {
          mount(slot);
        }
      };
      sync_media(tapes_, Tape);
      sync_media(cartridges_, Cartridge);
      sync_media(functions_, FunctionRom);
      programs_.sync_state(ar, slots_[Program].id);
      ar.sync("Program pending", program_pending_);
      machine_.sync_state(ar);
    });
    if (ar.is_reading()) {
      audio_size_ = 0;
      render();
    }
  }

  [[nodiscard]] std::span<MemoryDomain* const> domains() override { return domains_; }
  [[nodiscard]] MemoryDomain* main_memory() override { return &bank0_; }
  [[nodiscard]] std::string cpu_name() const override { return machine_.z80_active() ? "Z80" : "8502"; }
  [[nodiscard]] std::string pc_register() const override { return "PC"; }
  [[nodiscard]] std::uint64_t total_cycles() const override { return machine_.cycles; }

  [[nodiscard]] std::vector<RegisterValue> registers() const override {
    if (machine_.z80_active()) {
      const auto& z = machine_.z80;
      std::vector<RegisterValue> result;
      for (const auto& pair : kPairs) {
        result.push_back({std::string(pair.name), z.reg16(pair.lo, pair.hi), 16});
      }
      return result;
    }
    const auto& c = machine_.cpu;
    return {{"A", c.A, 8}, {"X", c.X, 8}, {"Y", c.Y, 8}, {"S", c.S, 8}, {"P", c.P, 8}, {"PC", c.PC, 16}};
  }

  bool set_register(std::string_view name, std::uint64_t value) override {
    if (machine_.z80_active()) {
      for (const auto& pair : kPairs) {
        if (pair.name == name) {
          machine_.z80.set_reg16(pair.lo, pair.hi, static_cast<std::uint16_t>(value));
          return true;
        }
      }
      return false;
    }
    auto& c = machine_.cpu;
    if (name == "PC") {
      c.PC = static_cast<std::uint16_t>(value);
      return true;
    }
    const std::array values{&c.A, &c.X, &c.Y, &c.S, &c.P};
    constexpr std::array<std::string_view, 5> names{"A", "X", "Y", "S", "P"};
    if (const auto it = std::ranges::find(names, name); it != names.end()) {
      *values[it - names.begin()] = static_cast<std::uint8_t>(value);
      return true;
    }
    return false;
  }

  [[nodiscard]] Disassembly disassemble(std::uint64_t address) const override {
    const auto mem = [this](std::uint16_t a) { return bus_.peek(a); };
    const auto a = static_cast<std::uint16_t>(address);
    if (machine_.z80_active()) {
      auto result = devices::disassemble_z80(a, mem);
      return {std::move(result.text), result.length};
    }
    auto result = devices::disassemble_m6502(a, mem, devices::M6502Variant::Nmos6502);
    return {std::move(result.text), result.length};
  }

  [[nodiscard]] std::string trace_header() const override { return "C128 instruction and active CPU registers"; }
  void set_trace_sink(std::function<void(const TraceLine&)> sink) override {
    trace_ = std::move(sink);
    update_instruction_hook();
  }
  void set_exec_hook(std::function<void(std::uint64_t)> hook) override {
    exec_ = std::move(hook);
    update_instruction_hook();
  }
  bool set_step_hook(std::function<void(const Step&)> hook) override {
    step_ = std::move(hook);
    update_instruction_hook();
    return true;
  }
  bool set_port_write_hook(std::function<void(std::uint64_t, std::uint8_t)> hook) override {
    machine_.port_write = std::move(hook);
    return true;
  }
  bool set_ram_access_hook(std::function<void(std::uint64_t, bool)> hook) override {
    machine_.ram_access = std::move(hook);
    return true;
  }

  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"c128"}; }
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override {
    auto rows = c64::keyboard_rows();
    auto key = [](int i, float width = 1.0f) {
      return KeyCap{std::string("Key ") + kExtra[i].name, kExtra[i].label, {}, width, false, {}, false, true};
    };
    auto pad = [&](KeyboardRow& row, std::initializer_list<int> keys) {
      KeyCap gap;
      gap.width = 0.5f;
      row.keys.push_back(gap);
      for (int i : keys) {
        row.keys.push_back(key(i));
      }
    };
    pad(rows[0], {6, 1, 14, 9});
    pad(rows[1], {5, 2, 13, 10});
    pad(rows[2], {7, 4, 15, 12});
    pad(rows[3], {17, 18});
    rows.insert(rows.begin(), {{key(8), key(3), key(16), key(11, 1.5f), key(0), key(23, 1.6f), key(19), key(20),
                                key(21), key(22), key(24, 1.6f), key(25, 2.2f)},
                               0});
    return rows;
  }

  [[nodiscard]] std::span<const MediaSlot> slots() const override { return slots_; }
  std::size_t add(std::size_t slot, std::vector<std::uint8_t> image, std::string name) override {
    const auto hash = fnv1a64(std::as_bytes(std::span(image)));
    std::size_t index;
    switch (slot) {
    case Disk:
      if (!machine_.drive1571 && !machine_.drive1541) {
        throw std::runtime_error("Drive firmware is unavailable");
      }
      index = disks_.add(std::move(name), hash, std::make_shared<devices::GcrDisk>(devices::load_gcr_disk(image)));
      break;
    case Tape: {
      std::vector<devices::TapeBlock> blocks;
      if (devices::is_wav(image)) {
        blocks = devices::read_wav(image);
      } else if (devices::is_csw(image)) {
        blocks = devices::read_csw(image);
      } else {
        const auto pulses = c64::tape_pulses(image, name, machine_.clock_hz());
        blocks = devices::c64_tape_blocks(pulses, machine_.clock_hz());
      }
      index = tapes_.add(std::move(name), hash, std::move(blocks));
      break;
    }
    case Cartridge:
      (void)c64::Cartridge::from_image(image);
      index = cartridges_.add(std::move(name), hash, std::move(image));
      break;
    case FunctionRom:
      if (image.size() != 32768) {
        throw std::runtime_error("An external function ROM must be 32 KB");
      }
      index = functions_.add(std::move(name), hash, std::move(image));
      break;
    case Program: {
      auto files = c64::program_files(image, name);
      if (files.empty() || files.front().data.empty()) {
        throw std::runtime_error("Program contains no data");
      }
      index = programs_.add(std::move(name), hash, std::move(files.front()));
      break;
    }
    default:
      throw std::runtime_error("Invalid C128 media slot");
    }
    if (!current(slot) || slot == Program) {
      select(slot, index);
    }
    return index;
  }

  void select(std::size_t slot, std::optional<std::size_t> index) override {
    const auto select = [&](auto& queue) {
      queue.set_current(index);
      mount(slot);
    };
    switch (slot) {
    case Disk:
      select(disks_);
      break;
    case Tape:
      select(tapes_);
      break;
    case Cartridge:
      select(cartridges_);
      machine_.power_on();
      break;
    case FunctionRom:
      select(functions_);
      break;
    case Program:
      programs_.set_current(index);
      program_pending_ = programs_.current().has_value();
      break;
    default:
      break;
    }
  }

  void remove(std::size_t slot, std::size_t index) override {
    const auto erase = [&](auto& queue) {
      if (queue.current() == index) {
        select(slot, std::nullopt);
      }
      queue.remove(index);
    };
    switch (slot) {
    case Disk:
      erase(disks_);
      break;
    case Tape:
      erase(tapes_);
      break;
    case Cartridge:
      erase(cartridges_);
      break;
    case FunctionRom:
      erase(functions_);
      break;
    case Program:
      erase(programs_);
      break;
    default:
      break;
    }
  }

  [[nodiscard]] std::vector<std::string> queue(std::size_t slot) const override {
    switch (slot) {
    case Disk:
      return disks_.names();
    case Tape:
      return tapes_.names();
    case Cartridge:
      return cartridges_.names();
    case FunctionRom:
      return functions_.names();
    case Program:
      return programs_.names();
    default:
      return {};
    }
  }
  [[nodiscard]] std::optional<std::size_t> current(std::size_t slot) const override {
    switch (slot) {
    case Disk:
      return disks_.current();
    case Tape:
      return tapes_.current();
    case Cartridge:
      return cartridges_.current();
    case FunctionRom:
      return functions_.current();
    case Program:
      return programs_.current();
    default:
      return std::nullopt;
    }
  }
  bool seek(std::size_t slot, std::size_t index) override {
    if (slot != Tape || index >= machine_.tape.blocks().size()) {
      return false;
    }
    machine_.tape.set_current_block(static_cast<int>(index));
    return true;
  }
  [[nodiscard]] std::optional<std::size_t> position(std::size_t slot) const override {
    const int block = machine_.tape.current_block();
    return slot == Tape && block >= 0 ? std::optional<std::size_t>(static_cast<std::size_t>(block)) : std::nullopt;
  }
  [[nodiscard]] std::size_t media_slot() const override { return Tape; }
  [[nodiscard]] bool loaded() const override { return machine_.tape.loaded(); }
  [[nodiscard]] bool playing() const override { return machine_.tape.playing(); }
  [[nodiscard]] int current_block() const override { return machine_.tape.current_block(); }
  [[nodiscard]] std::vector<std::string> blocks() const override {
    std::vector<std::string> out;
    for (std::size_t i = 0; i < machine_.tape.blocks().size(); ++i) {
      out.push_back(machine_.tape.block_info(static_cast<int>(i)));
    }
    return out;
  }
  [[nodiscard]] double position_seconds() const override {
    return static_cast<double>(machine_.tape.elapsed_tstates()) / 3'500'000.0;
  }
  [[nodiscard]] double length_seconds() const override {
    return static_cast<double>(machine_.tape.length_tstates()) / 3'500'000.0;
  }
  [[nodiscard]] Controls controls() const override {
    return {"Play Tape", "Stop Tape", "Rewind Tape", "Next Tape Block", "Previous Tape Block", "Record Tape"};
  }
  [[nodiscard]] bool tape_recording() const override { return machine_.tape.recording(); }
  [[nodiscard]] std::optional<BlankTape> blank_tape() const override {
    return BlankTape{devices::write_c64_tap({}, machine_.clock_hz()), "tap"};
  }

  [[nodiscard]] bool light_on() const override {
    return (machine_.c64_mode() && machine_.drive1541 ? machine_.drive1541->led()
                                                      : machine_.drive1571 && machine_.drive1571->led()) ||
           machine_.tape.playing();
  }
  [[nodiscard]] std::string light_label() const override { return machine_.tape.playing() ? "Tape" : "Disk"; }

  [[nodiscard]] std::optional<bool> write_protected(std::size_t slot) const override {
    if (const auto* entry = disks_.current_entry(); slot == Disk && entry) {
      return entry->value->write_protected;
    }
    return std::nullopt;
  }
  bool set_write_protected(std::size_t slot, bool on) override {
    if (auto* entry = disks_.current_entry(); slot == Disk && entry) {
      entry->value->write_protected = on;
      return true;
    }
    return false;
  }
  [[nodiscard]] std::optional<Written> written(std::size_t slot, std::size_t index) const override {
    if (slot == Tape) {
      if (tapes_.current() != index || !machine_.tape.has_recordings()) {
        return std::nullopt;
      }
      return Written{devices::write_c64_tap(machine_.tape.blocks(), machine_.clock_hz()), "tap"};
    }
    if (slot != Disk || index >= disks_.size()) {
      return std::nullopt;
    }
    const auto& disk = *disks_.entries()[index].value;
    if (!disk.dirty) {
      return std::nullopt;
    }
    return Written{devices::to_g64(disk), disk.double_sided ? "g71" : "g64"};
  }
  [[nodiscard]] std::vector<Drive> drives() const override {
    const bool motor = machine_.drive1541 && machine_.c64_mode() ? machine_.drive1541->motor()
                                                                 : machine_.drive1571 && machine_.drive1571->motor();
    return !machine_.drive1541 && !machine_.drive1571
               ? std::vector<Drive>{}
               : std::vector<Drive>{{"5.25inch", motor, disks_.current().has_value(), drive_steps_, 6, drive_bumps_}};
  }

protected:
  void* query_service(ServiceId id) override {
    switch (id) {
    case ServiceId::MemoryDomains:
      return static_cast<MemoryDomains*>(this);
    case ServiceId::Debuggable:
      return static_cast<Debuggable*>(this);
    case ServiceId::Disassembler:
      return static_cast<Disassembler*>(this);
    case ServiceId::Tracer:
      return static_cast<Tracer*>(this);
    case ServiceId::ExecHooks:
      return static_cast<ExecHooks*>(this);
    case ServiceId::OnScreenKeyboard:
      return static_cast<OnScreenKeyboard*>(this);
    case ServiceId::MediaBay:
      return static_cast<MediaBay*>(this);
    case ServiceId::DriveActivity:
      return static_cast<DriveActivity*>(this);
    case ServiceId::TapeDeck:
      return static_cast<TapeDeckStatus*>(this);
    case ServiceId::DriveLight:
      return static_cast<DriveLight*>(this);
    default:
      return nullptr;
    }
  }

private:
  using Z = devices::Z80<Z80Link>;
  struct Pair {
    std::string_view name;
    std::uint16_t lo, hi;
  };
  static constexpr std::array kPairs{Pair{"AF", Z::F, Z::A},     Pair{"BC", Z::C, Z::B},     Pair{"DE", Z::E, Z::D},
                                     Pair{"HL", Z::L, Z::H},     Pair{"IX", Z::Ixl, Z::Ixh}, Pair{"IY", Z::Iyl, Z::Iyh},
                                     Pair{"SP", Z::SPl, Z::SPh}, Pair{"PC", Z::PCl, Z::PCh}};

  void mount(std::size_t slot) {
    switch (slot) {
    case Disk:
      machine_.set_disk(disks_.current_entry() ? disks_.current_entry()->value : nullptr);
      break;
    case Tape:
      machine_.tape_press_stop();
      if (auto* entry = tapes_.current_entry()) {
        machine_.tape.load(entry->value);
      } else {
        machine_.tape.eject();
      }
      break;
    case Cartridge:
      if (auto* entry = cartridges_.current_entry()) {
        machine_.cart = c64::Cartridge::from_image(entry->value);
      } else {
        machine_.cart.reset();
      }
      break;
    case FunctionRom:
      if (auto* entry = functions_.current_entry()) {
        machine_.function_rom = entry->value;
      } else {
        machine_.function_rom.clear();
      }
      break;
    default:
      break;
    }
  }

  void load_program() {
    const auto* entry = programs_.current_entry();
    if (!program_pending_ || !entry || machine_.z80_active()) {
      return;
    }
    auto& ram = machine_.ram;
    const auto& file = entry->value;
    const bool mode64 = machine_.c64_mode();
    const bool editor80 = machine_.boot80 && !mode64;
    auto screen = editor80 ? std::span<const std::uint8_t>(machine_.vdc.ram()).first(2000)
                           : std::span<const std::uint8_t>(ram).subspan(0x0400, 1000);
    constexpr std::array<std::uint8_t, 6> ready{18, 5, 1, 4, 25, 46};
    if (std::ranges::search(screen, ready).empty()) {
      return;
    }
    const auto length = std::min<std::size_t>(file.data.size(), 65536u - file.load);
    std::copy_n(file.data.begin(), length, ram.begin() + file.load);
    if (mode64) {
      const auto end = static_cast<std::uint16_t>(file.load + length);
      auto pointer = [&](int at) {
        ram[at] = static_cast<std::uint8_t>(end);
        ram[at + 1] = static_cast<std::uint8_t>(end >> 8);
      };
      pointer(0xae);
      if (file.load == 0x0801) {
        pointer(0x2d);
        pointer(0x2f);
        pointer(0x31);
        std::copy_n("RUN\r", 4, ram.begin() + 0x277);
        ram[0xc6] = 4;
      }
    } else if (file.load == 0x1c01) {
      const auto end = static_cast<std::uint16_t>(file.load + length);
      ram[kC128BasicTextTop] = static_cast<std::uint8_t>(end);
      ram[kC128BasicTextTop + 1] = static_cast<std::uint8_t>(end >> 8);
      std::copy_n("RUN\r", 4, ram.begin() + kC128KeyboardBuffer);
      ram[kC128KeyboardBufferCount] = 4;
    }
    program_pending_ = false;
  }

  void update_instruction_hook() {
    machine_.instruction = {};
    if (trace_ || exec_ || step_) {
      machine_.instruction = [this](std::uint16_t pc, bool interrupt) {
        const bool z80 = machine_.z80_active();
        if (trace_) {
          const auto& c = machine_.cpu;
          char line[96];
          const auto prefix = z80 ? "Z80" : "8502";
          std::snprintf(line, sizeof line, "%s $%04X", prefix, pc);
          auto regs = z80 ? devices::z80_trace_registers(machine_.z80) : std::string{};
          if (!z80) {
            char values[64];
            std::snprintf(values, sizeof values, "A:%02X X:%02X Y:%02X S:%02X P:%02X", c.A, c.X, c.Y, c.S, c.P);
            regs = values;
          }
          trace_({std::string(line) + "  " + disassemble(pc).text, std::move(regs)});
        }
        if (exec_) {
          exec_(pc);
        }
        if (step_) {
          const auto sp = z80 ? machine_.z80.reg16(Z::SPl, Z::SPh) : 0x100u + machine_.cpu.S;
          step_({pc, sp, interrupt});
        }
      };
    }
  }
  [[nodiscard]] bool width80() const {
    return screen_ == 80 || (screen_ == 0 && machine_.boot80 && !machine_.c64_mode());
  }
  [[nodiscard]] int vic_width() const { return machine_.vic.pal() ? 404 : 420; }
  [[nodiscard]] int vic_height() const { return machine_.vic.pal() ? 288 : 235; }
  void render() {
    if (width80()) {
      machine_.vdc.draw(vdc_pixels_);
      return;
    }
    const auto& vic = machine_.vic;
    const int first_line = vic.pal() ? 24 : 28;
    const int first_dot = vic.pal() ? 88 : 80;
    const int width = vic_width();
    if (machine_.fast()) {
      std::ranges::fill(vic_pixels_, palette_[machine_.border()] | 0xff000000);
      return;
    }
    for (int y = 0; y < vic_height(); ++y) {
      const auto* line = vic.frame() + (y + first_line) * vic.frame_stride();
      for (int x = 0; x < width; ++x) {
        vic_pixels_[y * width + x] = palette_[line[(first_dot + x) % vic.frame_width()] & 15] | 0xff000000;
      }
    }
  }

  Machine machine_;
  const std::array<std::uint32_t, 16> palette_;
  c64::ControlPorts ports_;
  ControllerDefinition controller_{"Commodore 128"};
  FrameCounters counters_{};
  std::array<std::uint8_t, ButtonCount> previous_{};
  bool shift_lock_ = false, no_scroll_ = false;
  int screen_ = 0, audio_size_ = 0;
  std::array<std::int16_t, 2200> stereo_{};
  std::array<std::uint32_t, 420 * 288> vic_pixels_{};
  devices::Vdc8563::Frame vdc_pixels_{};
  const std::array<MediaSlot, 5> slots_{{
      {"disk", "Drive 8", {"d64", "d71", "g64", "g71"}},
      {"tape", "Datasette", {"tap", "t64", "wav", "csw"}},
      {"cartridge", "C64 cartridge", {"crt", "rom", "bin"}},
      {"function_rom", "External function ROM", {"f128"}},
      {"program", "Quick-load program", {"prg", "p00"}},
  }};
  MediaQueue<std::shared_ptr<devices::GcrDisk>> disks_;
  MediaQueue<std::vector<devices::TapeBlock>> tapes_;
  MediaQueue<std::vector<std::uint8_t>> cartridges_, functions_;
  MediaQueue<c64::ProgramFile> programs_;
  bool program_pending_ = false;
  std::uint64_t drive_steps_ = 0, drive_bumps_ = 0;
  BusDomain bus_{machine_};
  ByteSpanDomain bank0_{"RAM Bank 0", std::span(machine_.ram).first(65536)};
  ByteSpanDomain bank1_{"RAM Bank 1", std::span(machine_.ram).subspan(65536)};
  ByteSpanDomain vram_{"VDC RAM", machine_.vdc.ram()};
  std::array<MemoryDomain*, 4> domains_{&bus_, &bank0_, &bank1_, &vram_};
  std::function<void(const TraceLine&)> trace_;
  std::function<void(std::uint64_t)> exec_;
  std::function<void(const Step&)> step_;
};

class Factory final : public CoreFactory {
public:
  // The machine's presets (docs/machine-configuration.md): each model, then its common expansions.
  [[nodiscard]] std::vector<emu::MachinePreset> presets() const override {
    auto presets = emu::model_presets(sync_schema(), "model", "Commodore ");
    presets.push_back({"c128-80",
                       "Commodore C128 (PAL), 80 columns",
                       "The C128 with 64K of VDC RAM, starting in the 80-column editor.",
                       {{"model", emu::SettingValue(std::string("C128Pal"))},
                        {"vdc_ram", emu::SettingValue(std::string("64"))},
                        {"boot_80", emu::SettingValue(true)}}});
    return presets;
  }

  [[nodiscard]] const CoreInfo& info() const override {
    static const CoreInfo info{"c128",
                               "C128",
                               "Commodore 128",
                               "Commodore 128",
                               "Vitrine contributors",
                               "The Commodore 128, 128D and 128DCR in PAL and NTSC with 40- and 80-column displays.",
                               "Commodore", 1985};
    return info;
  }

  [[nodiscard]] std::span<const vitrine::emu::ModelParts> parts() const override {
    static constexpr vitrine::emu::ModelParts kParts[] = {
        {"", "MOS 8502 (a 6502), 1 or 2 MHz, Zilog Z80A", "MOS VIC-IIe 8566, MOS VDC 8563", "MOS SID 6581", "128K",
         "cassette, 5.25-inch disk (1571), cartridge"},
        {"C128Ntsc|C128DNtsc", "", "MOS VIC-IIe 8564, MOS VDC 8563", "", "", ""},
        {"C128DCRPal", "", "MOS VIC-IIe 8566, MOS VDC 8568", "MOS SID 8580", "", ""},
        {"C128DCRNtsc", "", "MOS VIC-IIe 8564, MOS VDC 8568", "MOS SID 8580", "", ""},
    };
    return kParts;
  }
  [[nodiscard]] const SettingsSchema& sync_schema() const override {
    static const auto schema = [] {
      auto s = SettingsSchema{}
                   .add_enum("model", "Model", "Commodore 128 hardware and video standard", kModels[0],
                             {{kModels[0], "C128 (PAL)"},
                              {kModels[1], "C128 (NTSC)"},
                              {kModels[2], "C128D (PAL)"},
                              {kModels[3], "C128D (NTSC prototype)"},
                              {kModels[4], "C128DCR (PAL)"},
                              {kModels[5], "C128DCR (NTSC)"}})
                   .add_enum("vdc_ram", "VDC RAM", "RAM fitted to the 8563. The 8568 always has 64 KB.", "16",
                             {{"16", "16 KB"}, {"64", "64 KB"}})
                   .add_bool("boot_80", "40/80 switch at power-on", "Boot to the 80-column editor", false)
                   .add_bool("external_1571", "External 1571",
                             "Fit a 1571 on the desktop C128 (as nearly every one had; the C128D has its own)", true)
                   .add_enum("rom_set", "ROM set", "KERNAL and character ROM language", "international",
                             {{"international", "International"},
                              {"de", "German"},
                              {"fi", "Swedish/Finnish"},
                              {"fr", "French"},
                              {"it", "Italian"},
                              {"no", "Norwegian"}});
      c64::ControlPorts::add_settings(s);
      return s;
    }();
    return schema;
  }

  [[nodiscard]] const SettingsSchema& settings_schema() const override {
    static const auto schema = SettingsSchema{}.add_enum(
        "screen", "Screen", "Video output", "auto",
        {{"auto", "Follow the 40/80 key at boot"}, {"40", "40 columns"}, {"80", "80 columns"}});
    return schema;
  }

  [[nodiscard]] std::span<const FirmwareRequirement> firmware() const override;

  [[nodiscard]] std::map<std::string, std::string> default_bindings() const override {
    auto bindings = c64_factory().default_bindings();
    std::erase_if(bindings, [](const auto& binding) {
      const auto& name = binding.first;
      return name.ends_with(" Button");
    });
    bindings["Freeze"] = "Ctrl+Page Down";
    bindings["Play Tape"] = "Ctrl+Home";
    bindings["Stop Tape"] = "Ctrl+End";
    bindings["Key F1"] = "Right Alt+1";
    bindings["Key F3"] = "Right Alt+3";
    bindings["Key F5"] = "Right Alt+5";
    bindings["Key F7"] = "Right Alt+7";
    for (const auto& key : kExtra) {
      bindings[std::string("Key ") + key.name] = key.binding;
    }
    bindings["Key Left Arrow"] = "Insert";
    bindings["Key Control"] = "Left Ctrl";
    bindings["Key Restore"] = "PrintScreen";
    bindings["Key Run/Stop"] = "Escape";
    bindings["P1 Fire"] = "Pad2 A";
    bindings["P2 Fire"] = "Pad1 A";
    bindings["Key Commodore"] = "Left Alt";
    bindings["Key Lck"] = "Right Ctrl";
    bindings["Key Cursor Up/Down"] = "Right Shift+Down";
    bindings["Key Cursor Left/Right"] = "Right Shift+Right";
    return bindings;
  }

  [[nodiscard]] std::unique_ptr<Core> create(const CoreCreateParams& p) const override {
    auto rom = [&](std::string_view id, std::size_t size, bool required = true) {
      auto bytes = p.firmware ? p.firmware(id) : std::nullopt;
      if (bytes && bytes->size() == size) {
        return std::move(*bytes);
      }
      if (required) {
        throw std::runtime_error("Missing Commodore 128 firmware " + std::string(id));
      }
      return std::vector<std::uint8_t>{};
    };
    const auto& model = p.sync_settings.get_string("model");
    const auto& region = p.sync_settings.get_string("rom_set");
    Config config;
    config.pal = model.ends_with("Pal");
    config.dcr = model.starts_with("C128DCR");
    config.vdc64 = config.dcr || p.sync_settings.get_string("vdc_ram") == "64";
    config.national = region != "international";
    const auto suffix = config.national ? "." + region : std::string{};
    config.kernal = rom("c128.kernal" + suffix, 16384);
    config.chargen = rom("c128.chargen" + suffix, 8192);
    config.basic_lo = rom("c128.basiclo", 16384);
    config.basic_hi = rom("c128.basichi", 16384);
    config.basic64 = rom("c128.basic64", 8192);
    if (region == "no" || region == "fi") {
      config.kernal64 = rom("c128.kernal64." + region, 8192, false);
    }
    if (config.kernal64.empty()) {
      config.kernal64 = rom("c128.kernal64", 8192);
    }
    if (model.starts_with("C128D") || p.sync_settings.get_bool("external_1571")) {
      config.dos = rom("c128.1571", 32768);
    }
    config.dos1541 = rom("c128.1541ii", 16384, false);
    if (config.dos1541.empty()) {
      auto lo = rom("c128.1541.c000", 8192, false);
      auto hi = rom("c128.1541.e000", 8192, false);
      if (!lo.empty() && !hi.empty()) {
        lo.insert(lo.end(), hi.begin(), hi.end());
        config.dos1541 = std::move(lo);
      }
    }
    return std::make_unique<C128Core>(std::move(config), p.settings, p.sync_settings.get_bool("boot_80"),
                                      c64::ControlPorts(p.sync_settings));
  }
};

std::span<const FirmwareRequirement> Factory::firmware() const {
  static const std::vector<FirmwareRequirement> items{
      {"c128.kernal",
       "International KERNAL, editor and Z80 boot ROM",
       true,
       {{"ceb6e1a1bf7e08eb9cbc651afa29e26adccf38ab", 16384, "318020-05"},
        {"3629b3fa28b6a30bcc027b647f26654929ed1b0f", 16384, "315078-03", KnownDump::Status::Acceptable}}},
      {"c128.basiclo", "BASIC 7.0 low ROM", true, {{"d53a7884404f7d18ebd60dd3080c8f8d71067441", 16384, "318018-04"}}},
      {"c128.basichi", "BASIC 7.0 high ROM", true, {{"c4fb4a714e48a7bf6c28659de0302183a0e0d6c0", 16384, "318019-04"}}},
      {"c128.chargen",
       "International character generator",
       true,
       {{"29ed066d513f2d5c09ff26d9166ba23c2afb2b3f", 8192, "390059-01"}}},
      {"c128.kernal.de", "German KERNAL", false, {{"98c34e0dec9f52d7862b56bb287d2573eb3f6364", 16384, "325172-01"}}},
      {"c128.chargen.de",
       "German character generator",
       false,
       {{"70eccd8b944146f6b60f1519b830a4ee8928d4fa", 8192, "325173-01D"},
        {"638f8aff51c2ac4f99a55b12c4f8c985ef4bebd3", 8192, "315079-01", KnownDump::Status::Acceptable}}},
      {"c128.kernal.fi",
       "Swedish/Finnish KERNAL",
       false,
       {{"d08e7991a6df14a843e92daafaf6756337959ba4", 16384, "kernalfi"}}},
      {"c128.chargen.fi",
       "Swedish/Finnish character generator",
       false,
       {{"aca3f7321ee7e6152f1f0afad646ae41964de4fb", 8192, "325181-01"}}},
      {"c128.kernal.fr", "French KERNAL", false, {{"a0680d04db3232fa9f58598e5c9f09c4fe94f601", 16384, "kernalfr"}}},
      {"c128.chargen.fr",
       "French character generator",
       false,
       {{"9119b27a1bf885fa4c76fff5d858c74c194dd2b8", 8192, "325167-02"}}},
      {"c128.kernal.it", "Italian KERNAL", false, {{"592a626eb2b5372596ac374d3505c3ce78dd040f", 16384, "kernalit"}}},
      {"c128.chargen.it",
       "Italian character generator",
       false,
       {{"9119b27a1bf885fa4c76fff5d858c74c194dd2b8", 8192, "325167-02"}}},
      {"c128.kernal.no", "Norwegian KERNAL", false, {{"00fe2fd610a812121befab1e7238fa882c0f8257", 16384, "kernalno"}}},
      {"c128.chargen.no",
       "Norwegian character generator",
       false,
       {{"5a87faa457979e7b6f434251a9e32f4483b337b3", 8192, "325078-02"}}},
      {"c128.basic64",
       "BASIC V2 ROM for C64 mode",
       true,
       {{"79015323128650c742a3694c9429aa91f355905e", 8192, "901226-01"}}},
      {"c128.kernal64", "C64 mode KERNAL", true, {{"1d503e56df85a62fee696e7618dc5b4e781df1bb", 8192, "901227-03"}}},
      {"c128.kernal64.no",
       "Norwegian C64 mode KERNAL",
       false,
       {{"b4862cac7b9319d8e912887c97fc270d4c239349", 8192, "325179-01"}}},
      {"c128.kernal64.fi",
       "Swedish/Finnish C64 mode KERNAL",
       false,
       {{"e4f52d9b36c030eb94524eb49f6f0774c1d02e5e", 8192, "325182-01"}}},
      {"c128.1571", "1571 DOS ROM", false, {{"f1be619c106641a685f6609e4d43d6fc9eac1e70", 32768, "310654-05"}}},
      {"c128.1541ii", "1541-II DOS ROM", false, {{"d3b78c3dbac55f5199f33f3fe0036439811f7fb3", 16384, "251968-03"}}},
      {"c128.1541.c000",
       "1541 DOS ROM ($C000)",
       false,
       {{"8e0547430135ba462525c224e76356bd3d430f11", 8192, "325302-01"}}},
      {"c128.1541.e000",
       "1541 DOS ROM ($E000)",
       false,
       {{"f5d60777440829e46dc91285e662ba072acd2d8b", 8192, "901229-05"}}},
  };
  return items;
}

} // namespace

const CoreFactory& c128_factory() {
  static const Factory factory;
  return factory;
}

} // namespace vitrine::cores
