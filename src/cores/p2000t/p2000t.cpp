// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Paul Daniels, Erwin Jansen, Curt Coder
// Derived from: MAME @ db241df3f0 src/mame/philips/p2000t.cpp (the models, firmware, ports, keyboard wiring and
//               interrupts), src/devices/machine/mdcr.cpp and src/lib/formats/p2000t_cas.cpp
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/p2000t/p2000t.h"

#include "common/hash.h"
#include "cores/p2000t/keyboard.h"
#include "cores/p2000t/machine.h"
#include "cores/p2000t/mdcr.h"
#include "devices/cpu/z80/z80_disassembler.h"
#include "devices/cpu/z80/z80_trace.h"
#include "devices/storage/tape/formats/tape_formats.h"
#include "emu/media_queue.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace vitrine::cores {

namespace {

using namespace vitrine::emu;

constexpr std::array<const char*, 6> kTapeControls = {"Play Tape",       "Stop Tape",       "RTZ Tape",
                                                      "Next Tape Block", "Prev Tape Block", "Record Tape"};

const SettingsSchema& sync_schema_instance() {
  static const SettingsSchema schema = [] {
    SettingsSchema s;
    s.add_enum("model", "Model",
               "The Philips P2000 model: the P2000T with its 40 x 24 teletext display on a TV, or the P2000M "
               "with its 80-column monochrome monitor and 2K attribute RAM.",
               "P2000T", {{"P2000T", "Philips P2000T"}, {"P2000M", "Philips P2000M (80 columns)"}});
    s.add_enum("ram", "RAM",
               "The RAM fitted, as MAME offers it: 16K at &6000-&9FFF, 32K also at &A000-&DFFF, and from 48K on "
               "8K banks at &E000-&FFFF selected by port &94 (102K as MAME's 8 banks).",
               "16K",
               {{"16K", "16K"}, {"32K", "32K"}, {"48K", "48K"}, {"64K", "64K"}, {"80K", "80K"}, {"102K", "102K"}});
    s.add_enum("disks", "Disk drives",
               "The extension board with its floppy controller and two 5.25-inch drives, and at least 48K. The machine "
               "starts a disk by a cartridge that asks for it, such as Disk BASIC's.",
               "none", {{"none", "None"}, {"two", "Two drives"}});
    s.add_enum("cpm_board", "CP/M board",
               "Philips' board that puts RAM where the monitor is, for CP/M; with the MultiWare board's 256K as well, "
               "which some CP/M systems use as a RAM disk.",
               "none", {{"none", "None"}, {"cpm", "CP/M board"}, {"ramdisk", "CP/M board and 256K RAM disk"}});
    s.add_bool("accelerate_loaders", "Accelerate loaders",
               "While the ROM's cassette loader waits for the read clock to flip, the tape is moved on to the next "
               "bit (every transition and timeout is still decoded, in order) so loading takes a fraction of the "
               "time. Off, it loads in real time.",
               true);
    return s;
  }();
  return schema;
}

const SettingsSchema& settings_schema_instance() {
  static const SettingsSchema schema = [] {
    SettingsSchema s;
    s.add_int("volume", "Volume", "The 1-bit sound output's volume.", 75, 0, 100);
    s.add_int("tape_volume", "Tape volume", "The cassette's signal while it plays.", 0, 0, 100);
    return s;
  }();
  return schema;
}

std::size_t ram_bytes_from_setting(const std::string& value) {
  int kb = 16;
  if (value == "32K") {
    kb = 32;
  } else if (value == "48K") {
    kb = 48;
  } else if (value == "64K") {
    kb = 64;
  } else if (value == "80K") {
    kb = 80;
  } else if (value == "102K") {
    kb = 102;
  }
  return static_cast<std::size_t>(kb) * 1024;
}

std::string lower_extension(const std::string& name) {
  const auto dot = name.find_last_of('.');
  if (dot == std::string::npos) {
    return {};
  }
  std::string extension = name.substr(dot + 1);
  for (auto& c : extension) {
    c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  }
  return extension;
}

class P2000TCore final : public Core,
                         private MemoryDomains,
                         private MediaBay,
                         private TapeDeckStatus,
                         private DriveLight,
                         private DriveActivity,
                         private DiskInfo,
                         private OnScreenKeyboard,
                         private Debuggable,
                         private Disassembler,
                         private Tracer,
                         private ExecHooks {
public:
  explicit P2000TCore(const CoreCreateParams& params) : controller_def_("Philips P2000 Controller") {
    const auto& sync = params.sync_settings;
    const auto firmware = [&](const char* id, std::size_t bytes, const char* what) {
      auto data = params.firmware ? params.firmware(id) : std::nullopt;
      if (!data || data->size() != bytes) {
        throw std::runtime_error(std::string("The P2000 needs its ") + what + " (" + id +
                                 "): see the firmware manager.");
      }
      return std::move(*data);
    };
    p2000t::Config config;
    config.model = sync.get_string("model") == "P2000M" ? p2000t::Model::P2000M : p2000t::Model::P2000T;
    config.monitor_rom = firmware("p2000t.monitor", 0x1000, "monitor ROM");
    config.basic_rom = firmware("p2000t.basic", 0x4000, "BASIC cartridge ROM");
    default_cartridge_ = config.basic_rom;
    if (config.model == p2000t::Model::P2000M) {
      constexpr std::size_t kUpper = 0x800;
      constexpr std::size_t kLower = 0x400;
      auto upper = params.firmware ? params.firmware("p2000t.charset_upper") : std::nullopt;
      const auto lower = params.firmware ? params.firmware("p2000t.charset_lower") : std::nullopt;
      if (upper && lower && upper->size() == kUpper && lower->size() == kLower) {
        config.charset_rom = std::move(*upper);
        config.charset_rom.insert(config.charset_rom.end(), lower->begin(), lower->end());
      } else {
        config.charset_rom = firmware("p2000t.charset", (256 - 32) * 10, "P2000M character generator ROM");
      }
    }
    config.ram_bytes = ram_bytes_from_setting(sync.get_string("ram"));
    config.accelerate_loaders = sync.get_bool("accelerate_loaders");
    config.disks = sync.get_string("disks") == "two";
    if (const auto board = sync.get_string("cpm_board"); board != "none") {
      config.cpm_board = board == "cpm" ? p2000t::CpmBoard::Kind::Cpm : p2000t::CpmBoard::Kind::WithRamDisk;
    }
    machine_ = std::make_unique<p2000t::Machine>(std::move(config));
    build_controller();
    media_slots_.push_back({"cartridge", "Cartridge", {"bin", "rom"}});
    media_slots_.push_back({"tape", "Tape", {"cas", "wav", "csw"}});
    if (auto* board = machine_->disk_board()) {
      board->station().attach(disks_);
      media_slots_.insert(media_slots_.end(), disks_.slots().begin(), disks_.slots().end());
    }
    put_settings(params.settings);
  }

  [[nodiscard]] const ControllerDefinition& controller() const override { return controller_def_; }

  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    poll_input(input);
    machine_->printer.begin_frame();
    machine_->execute_frame(flags.render_video);
    audio_ = machine_->end_audio_frame();
    if (!flags.render_audio) {
      audio_ = {};
    }
    ++counters_.frame;
    counters_.is_lag = !machine_->input_read;
    if (counters_.is_lag) {
      ++counters_.lag_count;
    }
    return {counters_.is_lag, static_cast<std::uint64_t>(p2000t::Machine::kFrameCycles)};
  }

  [[nodiscard]] VideoView video() const override {
    const int width = machine_->picture_width();
    const int height = machine_->picture_height();
    return {machine_->picture(), width, height, width, machine_->virtual_width(), machine_->virtual_height(), 1};
  }
  [[nodiscard]] AudioView audio() const override { return {audio_}; }
  [[nodiscard]] Rational refresh_rate() const override {
    return Rational{static_cast<std::uint64_t>(p2000t::Machine::kCpuHz),
                    static_cast<std::uint64_t>(p2000t::Machine::kFrameCycles)};
  }
  [[nodiscard]] FrameCounters counters() const override { return counters_; }
  void reset_counters() override { counters_ = {}; }

  void put_settings(const SettingsValues& s) override {
    volume_ = static_cast<int>(s.get_int("volume"));
    machine_->set_volume(volume_);
    tape_volume_ = static_cast<int>(s.get_int("tape_volume"));
    machine_->set_tape_volume(tape_volume_);
  }

  void sync_state(StateArchive& ar) override {
    ar.section("p2000t", 1, [&] {
      ar.section("counters", 1, [&] {
        ar.sync("frame", counters_.frame);
        ar.sync("lag_count", counters_.lag_count);
        ar.sync("is_lag", counters_.is_lag);
      });
      ar.sync_array("held", std::span(held_));
      ar.section("media", 1, [&] {
        carts_.sync_state(ar, "p2000t/cartridge");
        if (ar.is_reading() && carts_.current() != in_cartridge_) {
          load_cartridge();
        }
        tapes_.sync_state(ar, "p2000t/tape");
        if (ar.is_reading() && tapes_.current() != in_deck_) {
          load_tape();
        }
      });
      machine_->sync_state(ar);
    });
  }

protected:
  [[nodiscard]] void* query_service(ServiceId id) override {
    switch (id) {
    case ServiceId::MemoryDomains:
      return static_cast<MemoryDomains*>(this);
    case ServiceId::MediaBay:
      return static_cast<MediaBay*>(this);
    case ServiceId::TapeDeck:
      return static_cast<TapeDeckStatus*>(this);
    case ServiceId::DriveLight:
      return static_cast<DriveLight*>(this);
    case ServiceId::DriveActivity:
      return machine_->disk_board() != nullptr ? static_cast<DriveActivity*>(this) : nullptr;
    case ServiceId::DiskInfo:
      return machine_->disk_board() != nullptr ? static_cast<DiskInfo*>(this) : nullptr;
    case ServiceId::OnScreenKeyboard:
      return static_cast<OnScreenKeyboard*>(this);
    case ServiceId::Debuggable:
      return static_cast<Debuggable*>(this);
    case ServiceId::Disassembler:
      return static_cast<Disassembler*>(this);
    case ServiceId::Tracer:
      return static_cast<Tracer*>(this);
    case ServiceId::ExecHooks:
      return static_cast<ExecHooks*>(this);
    case ServiceId::Printer:
      return static_cast<Printer*>(&machine_->printer);
    default:
      return nullptr;
    }
  }

private:
  struct KeyButton {
    std::size_t index = 0;
    int row = 0;
    int bit = 0;
  };

  void build_controller() {
    for (const auto& key : p2000t::keys()) {
      KeyButton button;
      button.index = controller_def_.add_button(key.control, "Keyboard");
      button.row = key.row;
      button.bit = key.bit;
      key_buttons_.push_back(button);
    }
    btn_reset_ = controller_def_.add_button("Reset", "Power");
    btn_power_ = controller_def_.add_button("Power", "Power");
    btn_nmi_ = controller_def_.add_button("NMI", "Power");
    for (const char* control : kTapeControls) {
      tape_buttons_.push_back(controller_def_.add_button(control, "Cassette"));
    }
  }

  bool edge(std::size_t index, bool down) {
    const bool fresh = down && held_.at(index) == 0;
    held_.at(index) = down ? 1 : 0;
    return fresh;
  }

  void tape_button(int button) {
    auto& mdcr = machine_->mdcr();
    const std::int64_t now = machine_->now_tape_units();
    switch (button) {
    case 0:
      mdcr.manual_play(now);
      break;
    case 1:
      mdcr.manual_stop(now);
      break;
    case 2:
      mdcr.manual_rewind(now);
      break;
    case 3:
    case 4: {
      const std::size_t count = mdcr.blocks().size();
      if (count == 0) {
        break;
      }
      const int current = mdcr.current_block();
      const int next = button == 3 ? (current + 1) % static_cast<int>(count)
                                   : (current + static_cast<int>(count) - 1) % static_cast<int>(count);
      mdcr.seek_block(static_cast<std::size_t>(next), now);
      break;
    }
    case 5:
      mdcr.manual_record(now);
      break;
    default:
      break;
    }
  }

  void poll_input(const InputFrame& input) {
    auto& m = *machine_;
    if (edge(0, input.pressed(btn_power_))) {
      m.power_on();
    }
    const bool reset_down = input.pressed(btn_reset_);
    if (edge(1, reset_down)) {
      m.reset_machine();
    }
    m.set_reset_held(reset_down);
    if (edge(2, input.pressed(btn_nmi_))) {
      m.pulse_nmi();
    }
    for (std::size_t t = 0; t < tape_buttons_.size(); ++t) {
      if (edge(3 + t, input.pressed(tape_buttons_[t]))) {
        tape_button(static_cast<int>(t));
      }
    }
    m.clear_keys();
    for (const auto& key : key_buttons_) {
      if (input.pressed(key.index)) {
        m.set_key(key.row, key.bit, true);
      }
    }
  }

  // ---- media: cartridges and the tape ----

  void load_cartridge() {
    in_cartridge_ = carts_.current();
    if (const auto* entry = carts_.current_entry()) {
      machine_->set_cartridge(entry->value);
    } else {
      machine_->set_cartridge(default_cartridge_);
    }
  }

  void load_tape() {
    in_deck_ = tapes_.current();
    if (const auto* entry = tapes_.current_entry()) {
      machine_->load_tape(entry->value);
    } else {
      machine_->eject_tape();
    }
  }

  [[nodiscard]] std::span<const MediaSlot> slots() const override { return media_slots_; }

  std::size_t add(std::size_t slot, std::vector<std::uint8_t> image, std::string name) override {
    if (slot == 0) {
      if (image.empty() || image.size() > 0x4000) {
        throw std::runtime_error("A P2000 cartridge is at most 16K");
      }
      const auto hash = fnv1a64(std::as_bytes(std::span(image)));
      const auto index = carts_.add(std::move(name), hash, std::move(image));
      if (!carts_.current()) {
        select(0, index);
      }
      return index;
    }
    if (slot == 1) {
      const auto hash = fnv1a64(std::as_bytes(std::span(image)));
      std::vector<devices::TapeBlock> blocks;
      try {
        if (lower_extension(name) == "cas") {
          blocks = p2000t::read_p2000t_cas(image, name);
        } else {
          blocks = devices::read_tape(image);
        }
      } catch (const devices::TapeFormatError& e) {
        throw std::runtime_error(e.what());
      }
      const auto index = tapes_.add(std::move(name), hash, std::move(blocks));
      if (!tapes_.current()) {
        select(1, index);
      }
      return index;
    }
    return disks_.add(slot - kFirstDisk, std::move(image), std::move(name));
  }

  void select(std::size_t slot, std::optional<std::size_t> index) override {
    if (slot == 0) {
      carts_.set_current(index);
      load_cartridge();
    } else if (slot == 1) {
      tapes_.set_current(index);
      load_tape();
    } else {
      disks_.select(slot - kFirstDisk, index);
    }
  }

  void remove(std::size_t slot, std::size_t index) override {
    if (slot == 0) {
      if (carts_.current() == index) {
        select(0, std::nullopt);
      }
      carts_.remove(index);
      in_cartridge_ = carts_.current();
    } else if (slot == 1) {
      if (tapes_.current() == index) {
        select(1, std::nullopt);
      }
      tapes_.remove(index);
      in_deck_ = tapes_.current();
    } else {
      disks_.remove(slot - kFirstDisk, index);
    }
  }

  [[nodiscard]] std::vector<std::string> queue(std::size_t slot) const override {
    if (slot == 0) {
      return carts_.names();
    }
    return slot == 1 ? tapes_.names() : disks_.queue(slot - kFirstDisk);
  }
  [[nodiscard]] std::optional<std::size_t> current(std::size_t slot) const override {
    if (slot == 0) {
      return carts_.current();
    }
    return slot == 1 ? tapes_.current() : disks_.current(slot - kFirstDisk);
  }
  bool seek(std::size_t slot, std::size_t position) override {
    if (slot != 1 || position >= machine_->mdcr().blocks().size()) {
      return false;
    }
    machine_->mdcr().seek_block(position, machine_->now_tape_units());
    return true;
  }
  [[nodiscard]] std::optional<std::size_t> position(std::size_t slot) const override {
    if (slot != 1 || !machine_->mdcr().loaded() || machine_->mdcr().current_block() < 0) {
      return std::nullopt;
    }
    return static_cast<std::size_t>(machine_->mdcr().current_block());
  }
  [[nodiscard]] std::optional<bool> write_protected(std::size_t slot) const override {
    return slot < kFirstDisk ? std::nullopt : disks_.write_protected(slot - kFirstDisk);
  }
  bool set_write_protected(std::size_t slot, bool on) override {
    return slot >= kFirstDisk && disks_.set_write_protected(slot - kFirstDisk, on);
  }
  [[nodiscard]] std::optional<std::vector<std::uint8_t>> merge_files(std::size_t slot,
                                                                     std::span<const NamedFile> files) const override {
    return slot < kFirstDisk ? std::nullopt : disks_.merge_files(slot - kFirstDisk, files);
  }
  [[nodiscard]] std::optional<Written> written(std::size_t slot, std::size_t index) const override {
    if (slot >= kFirstDisk) {
      return disks_.written(slot - kFirstDisk, index);
    }
    if (slot != 1 || tapes_.current() != index || !machine_->mdcr().dirty()) {
      return std::nullopt;
    }
    return Written{devices::write_csw(machine_->mdcr().blocks()), "csw"};
  }

  // ---- TapeDeckStatus ----

  [[nodiscard]] std::size_t media_slot() const override { return 1; }
  [[nodiscard]] bool loaded() const override { return machine_->mdcr().loaded(); }
  [[nodiscard]] bool playing() const override { return machine_->mdcr().motor_on(); }
  [[nodiscard]] bool tape_recording() const override {
    return machine_->mdcr().recording() || machine_->mdcr().record_armed();
  }
  [[nodiscard]] std::optional<BlankTape> blank_tape() const override {
    return BlankTape{devices::write_csw(p2000t::blank_tape_blocks()), "csw"};
  }
  [[nodiscard]] int current_block() const override { return machine_->mdcr().current_block(); }
  [[nodiscard]] std::vector<std::string> blocks() const override {
    std::vector<std::string> out;
    for (const auto& block : machine_->mdcr().blocks()) {
      std::string name = devices::tape_block_type_name(block.type);
      for (const auto& [kind, value] : block.info) {
        if (kind == devices::TapeInfo::Title || kind == devices::TapeInfo::TextDescription) {
          name += ": " + value;
          break;
        }
      }
      out.push_back(std::move(name));
    }
    return out;
  }
  [[nodiscard]] double position_seconds() const override { return machine_->mdcr().position_seconds(); }
  [[nodiscard]] double length_seconds() const override { return machine_->mdcr().length_seconds(); }
  [[nodiscard]] Controls controls() const override {
    return {"Play Tape", "Stop Tape", "RTZ Tape", "Next Tape Block", "Prev Tape Block", "Record Tape"};
  }

  // ---- DriveLight ----

  [[nodiscard]] bool disk_light() const {
    return machine_->disk_board() != nullptr && machine_->disk_board()->station().busy();
  }
  [[nodiscard]] bool light_on() const override {
    return disk_light() || machine_->mdcr().motor_on() || machine_->mdcr().recording() ||
           machine_->mdcr().record_armed();
  }
  [[nodiscard]] std::string light_label() const override { return disk_light() ? "Disk" : "Tape"; }

  // ---- DriveActivity and DiskInfo ----

  [[nodiscard]] const Upd765Station& station() const { return machine_->disk_board()->station(); }
  [[nodiscard]] std::vector<Drive> drives() const override { return station().drives(); }
  [[nodiscard]] int disk_drives() const override { return station().disk_drives(); }
  [[nodiscard]] Live disk_live(int drive) const override { return station().disk_live(drive); }
  [[nodiscard]] std::optional<Report> disk_report(int drive) const override { return station().disk_report(drive); }
  [[nodiscard]] std::string drive_slot_id(int drive) const override { return station().drive_slot_id(drive); }

  // ---- OnScreenKeyboard ----

  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return p2000t::keyboard_rows(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"p2000t"}; }

  // ---- Debuggable, Disassembler, Tracer and ExecHooks ----

  [[nodiscard]] std::vector<RegisterValue> registers() const override {
    const auto& c = machine_->cpu;
    using C = p2000t::Cpu;
    const auto r16 = [&](std::uint16_t lo, std::uint16_t hi) -> std::uint64_t { return c.reg16(lo, hi); };
    return {{"A", c.Regs[C::A], 8},
            {"F", c.Regs[C::F], 8},
            {"AF", r16(C::F, C::A), 16},
            {"BC", r16(C::C, C::B), 16},
            {"DE", r16(C::E, C::D), 16},
            {"HL", r16(C::L, C::H), 16},
            {"IX", r16(C::Ixl, C::Ixh), 16},
            {"IY", r16(C::Iyl, C::Iyh), 16},
            {"SP", r16(C::SPl, C::SPh), 16},
            {"PC", r16(C::PCl, C::PCh), 16},
            {"I", c.Regs[C::I], 8},
            {"R", c.Regs[C::R], 8}};
  }
  bool set_register(std::string_view name, std::uint64_t value) override {
    auto& c = machine_->cpu;
    using C = p2000t::Cpu;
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
        c.set_reg16(pair.lo, pair.hi, v16);
        return true;
      }
    }
    struct Single {
      std::string_view name;
      std::uint16_t reg;
    };
    static constexpr Single kSingles[] = {{"A", C::A}, {"F", C::F}, {"I", C::I}, {"R", C::R}};
    for (const auto& single : kSingles) {
      if (name == single.name) {
        c.Regs[single.reg] = v8;
        return true;
      }
    }
    return false;
  }
  [[nodiscard]] std::uint64_t total_cycles() const override {
    return static_cast<std::uint64_t>(machine_->now());
  }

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
    hook_cpu();
    return true;
  }
  bool set_ram_access_hook(std::function<void(std::uint64_t, bool)> hook) override {
    ram_access_hook_ = std::move(hook);
    hook_cpu();
    return true;
  }
  void hook_cpu() {
    auto& m = *machine_;
    m.mem_access_hook = ram_access_hook_;
    if (port_write_hook_) {
      m.io_write_hook = [this](std::uint16_t port, std::uint8_t value) { port_write_hook_(port, value); };
    } else {
      m.io_write_hook = nullptr;
    }
    if (!trace_sink_ && !exec_hook_ && !step_hook_) {
      m.cpu.TraceCallback = nullptr;
      return;
    }
    m.cpu.TraceCallback = [this](const char* event) {
      if (event != nullptr) {
        if (trace_sink_) {
          trace_sink_({event, {}});
        }
        interrupt_taken_ = true;
        return;
      }
      const auto pc = machine_->cpu.reg16(p2000t::Cpu::PCl, p2000t::Cpu::PCh);
      if (trace_sink_) {
        trace_sink_({devices::z80_trace_disassembly(pc, peek()), devices::z80_trace_registers(machine_->cpu)});
      }
      if (exec_hook_) {
        exec_hook_(pc);
      }
      if (step_hook_) {
        step_hook_({pc, machine_->cpu.reg16(p2000t::Cpu::SPl, p2000t::Cpu::SPh), interrupt_taken_});
      }
      interrupt_taken_ = false;
    };
  }
  [[nodiscard]] std::function<std::uint8_t(std::uint16_t)> peek() const {
    return [m = machine_.get()](std::uint16_t a) { return m->peek(a); };
  }

  // ---- MemoryDomains ----

  [[nodiscard]] std::span<MemoryDomain* const> domains() override {
    if (domain_ptrs_.empty()) {
      ram_domain_.rebind(machine_->ram());
      vram_domain_.rebind(machine_->vram());
      attr_domain_.rebind(machine_->attr());
      rom_domain_.rebind(std::span(const_cast<std::vector<std::uint8_t>&>(machine_->monitor_rom())));
      cart_domain_.rebind(std::span(const_cast<std::vector<std::uint8_t>&>(machine_->cartridge())));
      domain_ptrs_ = {&ram_domain_, &vram_domain_};
      if (machine_->model() == p2000t::Model::P2000M) {
        domain_ptrs_.push_back(&attr_domain_);
      }
      domain_ptrs_.push_back(&rom_domain_);
      domain_ptrs_.push_back(&cart_domain_);
      if (auto* board = machine_->cpm_board()) {
        cpm_domain_.rebind(board->ram());
        domain_ptrs_.push_back(&cpm_domain_);
      }
      domain_ptrs_.push_back(&bus_domain_);
    }
    return domain_ptrs_;
  }
  [[nodiscard]] MemoryDomain* main_memory() override { return &ram_domain_; }

  class BusDomain final : public MemoryDomain {
  public:
    explicit BusDomain(const std::unique_ptr<p2000t::Machine>& machine) : machine_(machine) {}
    [[nodiscard]] std::string_view name() const override { return "System Bus"; }
    [[nodiscard]] std::uint64_t size() const override { return 0x10000; }
    [[nodiscard]] std::uint8_t peek(std::uint64_t address) const override {
      return machine_->peek(static_cast<std::uint16_t>(address));
    }
    void poke(std::uint64_t address, std::uint8_t value) override {
      machine_->poke_ram(static_cast<std::uint16_t>(address), value);
    }

  private:
    const std::unique_ptr<p2000t::Machine>& machine_;
  };

  std::unique_ptr<p2000t::Machine> machine_;
  std::vector<std::uint8_t> default_cartridge_;
  int volume_ = 75;
  int tape_volume_ = 0;
  FrameCounters counters_;
  std::span<const std::int16_t> audio_;

  ControllerDefinition controller_def_;
  std::vector<KeyButton> key_buttons_;
  std::size_t btn_reset_ = 0;
  std::size_t btn_power_ = 0;
  std::size_t btn_nmi_ = 0;
  std::array<std::uint8_t, 12> held_{};
  std::vector<std::size_t> tape_buttons_;

  std::vector<MediaSlot> media_slots_;
  MediaQueue<std::vector<std::uint8_t>> carts_;
  std::optional<std::size_t> in_cartridge_;
  MediaQueue<std::vector<devices::TapeBlock>> tapes_;
  std::optional<std::size_t> in_deck_;
  static constexpr std::size_t kFirstDisk = 2;
  SlotBay disks_; // the drives', which come after the cartridge's and the tape's

  std::function<void(const TraceLine&)> trace_sink_;
  std::function<void(std::uint64_t)> exec_hook_;
  std::function<void(const Step&)> step_hook_;
  std::function<void(std::uint64_t, std::uint8_t)> port_write_hook_;
  std::function<void(std::uint64_t, bool)> ram_access_hook_;
  bool interrupt_taken_ = false;

  ByteSpanDomain ram_domain_{"RAM", {}};
  ByteSpanDomain vram_domain_{"Video RAM", {}};
  ByteSpanDomain attr_domain_{"Attribute RAM", {}};
  ByteSpanDomain rom_domain_{"Monitor ROM", {}, false};
  ByteSpanDomain cart_domain_{"Cartridge ROM", {}, false};
  ByteSpanDomain cpm_domain_{"CP/M board RAM", {}};
  BusDomain bus_domain_{machine_};
  std::vector<MemoryDomain*> domain_ptrs_;
};

class P2000TFactory final : public CoreFactory {
public:
  // The machine's presets (docs/machine-configuration.md): each model, then its common expansions.
  [[nodiscard]] std::vector<emu::MachinePreset> presets() const override {
    auto presets = emu::model_presets(sync_schema(), "model", "");
    const auto text = [](const char* value) { return emu::SettingValue(std::string(value)); };
    presets.push_back({"p2000m-disk",
                       "Philips P2000M with disk drives",
                       "The P2000M with its two drives and 48K, for Disk BASIC and the UCSD p-System.",
                       {{"model", text("P2000M")}, {"disks", text("two")}}});
    presets.push_back({"p2000m-cpm",
                       "Philips P2000M with disk drives and the CP/M board",
                       "The P2000M with its two drives and Philips' board for CP/M.",
                       {{"model", text("P2000M")}, {"disks", text("two")}, {"cpm_board", text("cpm")}}});
    return presets;
  }

  [[nodiscard]] const CoreInfo& info() const override {
    static const CoreInfo kInfo{"p2000t",
                                "",
                                "Philips P2000",
                                "Philips P2000",
                                "Vitrine contributors",
                                "The Philips P2000T (40 x 24 teletext display on a TV with a BASIC cartridge) and "
                                "P2000M (80-column monochrome monitor with attribute RAM), with the MDCR mini "
                                "cassette, 1-bit sound and expandable RAM.",
                                "Philips", 1980};
    return kInfo;
  }
  [[nodiscard]] std::span<const vitrine::emu::ModelParts> parts() const override {
    static constexpr vitrine::emu::ModelParts kParts[] = {
        {"", "Zilog Z80A, 2.5 MHz", "Mullard SAA5050 teletext", "beeper", "16K", "mini-cassette, cartridge"},
        {"P2000M", "", "discrete logic, 80 columns", "", "", "mini-cassette, cartridge, disk (NEC uPD765A)"},
    };
    return kParts;
  }
  [[nodiscard]] const SettingsSchema& sync_schema() const override { return sync_schema_instance(); }
  [[nodiscard]] const SettingsSchema& settings_schema() const override { return settings_schema_instance(); }
  [[nodiscard]] std::span<const FirmwareRequirement> firmware() const override {
    using S = KnownDump::Status;
    static const std::vector<FirmwareRequirement> kFirmware = {
        {"p2000t.monitor",
         "P2000T/P2000M monitor ROM (4K, both models)",
         true,
         {{"4dbb28adad30587f2ea536ba116898d459faccac", 4096, "p2000.rom (MAME p2000t/p2000m)", S::Ideal}}},
        {"p2000t.basic",
         "P2000T BASIC cartridge ROM (16K, Philips Cassette BASIC 1.1)",
         true,
         {{"fb5100436c99634a2592a10dff867f85bcff7aec", 16384, "p2000t_basic.rom", S::Ideal}}},
        {"p2000t.charset",
         "P2000M 80-column character generator ROM (2240 bytes: 224 characters of 6 x 10; P2000M only)",
         false,
         {{"4e1c59dc484505de1dc0b1ba7e5f70a54b0d4ccc", 2240, "p2000.chr (MAME p2000m, bad dump)", S::Bad}}},
        {"p2000t.charset_upper",
         "P2000M character generator, lines 1 to 8 (with the other four, used instead of the 2240-byte copy)",
         false,
         {{"07c1d6ad3815a0b5716751e38e063b672e0598c6", 2048, "p2000m_charrom_upper.bin", S::Ideal}}},
        {"p2000t.charset_lower",
         "P2000M character generator, lines 9 to 12",
         false,
         {{"07e6d8edef24613b68916d42b538c0484f9c7611", 1024, "p2000m_charrom_lower.bin", S::Ideal}}},
        {"p2000t.disk_basic",
         "Disk BASIC cartridge (16K), put in with a disk that needs it",
         false,
         {{"a2a0956c409ed1143604941f601d32372c0e04fb", 16384, "Basic-24.bin", S::Ideal}}},
        {"p2000t.pascal",
         "UCSD Pascal cartridge (16K), put in with its disk",
         false,
         {{"50c405f39c084bc7346206907b3f8bcec2a2b8a0", 16384, "UCSD Pascal.bin", S::Ideal}}},
        {"p2000t.cpm",
         "Philips CP/M 2.2 cartridge (8K), put in with a CP/M disk",
         false,
         {{"8c81089d70c579c2a2ac558896d216254b32837c", 8192, "MCPM.bin", S::Ideal}}},
    };
    return kFirmware;
  }
  [[nodiscard]] std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<P2000TCore>(params);
  }
  [[nodiscard]] std::map<std::string, std::string> default_bindings() const override {
    std::map<std::string, std::string> b{
        {"Key Space", "Space"},
        {"Key Return", "Return"},
        {"Key Shift", "Left Shift"},
        {"Key Right Shift", "Right Shift"},
        {"Key Shift Lock", "CapsLock"},
        {"Key Tab", "Tab"},
        {"Key Delete", "Backspace"},
        {"Key Code", "Escape"},
        {"Key Clrln", "End"},
        {"Key Left", "Left"},
        {"Key Right", "Right"},
        {"Key Up", "Up"},
        {"Key Down", "Down"},
        {"Key Minus", "-"},
        {"Key Semicolon", ";"},
        {"Key Colon", "'"},
        {"Key Comma", ","},
        {"Key Period", "."},
        {"Key Slash", "/"},
        {"Key Less", "`"},
        {"Key Fraction", "="},
        {"Key At", "["},
        {"Key Arrows", "]"},
        {"Key Hash", "\\"},
        {"Key Keypad 0", "Keypad 0"},
        {"Key Keypad 1", "Keypad 1"},
        {"Key Keypad 2", "Keypad 2"},
        {"Key Keypad 3", "Keypad 3"},
        {"Key Keypad 4", "Keypad 4"},
        {"Key Keypad 5", "Keypad 5"},
        {"Key Keypad 6", "Keypad 6"},
        {"Key Keypad 7", "Keypad 7"},
        {"Key Keypad 8", "Keypad 8"},
        {"Key Keypad 9", "Keypad 9"},
        {"Key Keypad 00", "Keypad ."},
        {"Key Keypad Comma", "Keypad Enter"},
        {"Key Keypad Plus", "Keypad Plus, Keypad *"},
        {"Key Keypad Minus", "Keypad Minus, Keypad /"},
    };
    for (char c = '0'; c <= '9'; ++c) {
      b[std::string("Key ") + c] = std::string(1, c);
    }
    for (char c = 'A'; c <= 'Z'; ++c) {
      b[std::string("Key ") + c] = std::string(1, c);
    }
    return b;
  }
};

} // namespace

const emu::CoreFactory& p2000t_factory() {
  static const P2000TFactory factory;
  return factory;
}

} // namespace vitrine::cores
