// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// Acorn's Systems 1 to 5 (see docs/acornsys.md). The machine is in machine.h; this is the core around it: settings, the
// controller, the firmware, the media slots and the services.

#include "cores/acornsys/acornsys.h"

#include "common/hash.h"
#include "cores/acornsys/keyboard.h"
#include "cores/acornsys/machine.h"
#include "devices/cpu/m6502/m6502_disassembler.h"
#include "devices/storage/floppy/analysis/disk_info.h"
#include "devices/storage/floppy/formats/acorn/acorn_formats.h"
#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/formats/flux/flux_tools.h"
#include "devices/storage/tape/formats/tape_formats.h"
#include "emu/media_queue.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdio>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace vitrine::cores {

namespace {

using namespace vitrine::emu;
using acornsys::Machine;
using acornsys::Model;

// ---- settings ----

struct ModelInfo {
  const char* id;
  const char* label;
  const char* summary;
  Model model;
  const char* firmware;
  const char* firmware_name;
};
constexpr ModelInfo kModels[] = {
    {"system1", "System 1", "The first Acorn: two circuit boards, a keypad, a nine-digit display and a tape interface.",
     Model::System1, "acornsys.monitor", "System 1 monitor"},
    {"system2", "System 2", "A rack with a 40-column teletext card, a keyboard, 8K of memory and COS on tape.",
     Model::System2, "acornsys.cos", "Acorn COS ROM"},
    {"system3", "System 3", "The System 2 with disk drives, 16K of memory and Acorn DOS.", Model::System3,
     "acornsys.dos", "Acorn DOS ROM"},
    {"system4", "System 4", "The System 3 in a rack twice as large, with room for two drives and more cards.",
     Model::System4, "acornsys.dos", "Acorn DOS ROM"},
    {"system5", "System 5", "A 2 MHz 6502A, 48K of memory, 80 columns and disk drives.", Model::System5,
     "acornsys.dos5", "System 5 DOS ROM"},
};

const ModelInfo& model_info(const std::string& id) {
  for (const ModelInfo& model : kModels) {
    if (id == model.id) {
      return model;
    }
  }
  return kModels[0];
}

const SettingsSchema& sync_schema_instance() {
  static const SettingsSchema schema = [] {
    SettingsSchema s;
    std::vector<SettingOption> models;
    for (const ModelInfo& model : kModels) {
      models.push_back({model.id, model.label});
    }
    s.add_enum("model", "Model", "The computer.", "system3", models);
    s.add_enum("memory", "Memory",
               "The memory cards of a System 2, 3 or 4: one 8K card in the System 2 and two in the others, or enough "
               "for memory everywhere from &2000 to &DFFF, which BBC BASIC and the file server need. The System 5 has "
               "that already.",
               "own", {{"own", "The model's own"}, {"48", "48K"}});
    s.add_enum("socket", "ROM address",
               "Where the file in the ROM slot is seen. The memory card's own sockets are at &A000 and &B000; a BASIC "
               "ROM goes at &C000, in place of any memory there. The System 1 has no socket.",
               "A000", {{"A000", "&A000"}, {"B000", "&B000"}, {"C000", "&C000"}, {"D000", "&D000"}});
    return s;
  }();
  return schema;
}

const SettingsSchema& settings_schema_instance() {
  static const SettingsSchema schema = [] {
    SettingsSchema s;
    s.add_enum("screen", "Screen",
               "The monitor's tube. The 40-column card has colour for programs that use the teletext codes; the "
               "80-column card has one colour, which a green tube shows as green. The System 1 has its own display.",
               "colour", {{"colour", "Colour (white for one colour)"}, {"green", "Green"}});
    s.add_int("brightness", "Brightness", "The monitor's brightness: turning it up lifts the black level.", 0, -100,
              100);
    return s;
  }();
  return schema;
}

std::string hex(std::uint64_t v, int digits) {
  char buf[24];
  std::snprintf(buf, sizeof buf, "%0*llX", digits, static_cast<unsigned long long>(v));
  return buf;
}

std::string lower_extension(const std::string& name) {
  const auto dot = name.find_last_of('.');
  if (dot == std::string::npos) {
    return {};
  }
  std::string ext = name.substr(dot + 1);
  for (auto& c : ext) {
    c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  }
  return ext;
}

// The tape recorder's controls, as its own buttons.
constexpr std::array<const char*, 6> kTapeControls = {"Play Tape", "Stop Tape", "Rewind Tape",
                                                      "Next Tape Block", "Prev Tape Block", "Record Tape"};

// A memory domain over the CPU's view: a window of the machine's address space, writable when it is RAM.
class WindowDomain final : public MemoryDomain {
public:
  WindowDomain(std::string name, Machine& m, std::uint32_t base, std::uint32_t size, bool writable)
      : m_(m), name_(std::move(name)), base_(base), size_(size), writable_(writable) {}
  [[nodiscard]] std::string_view name() const override { return name_; }
  [[nodiscard]] std::uint64_t size() const override { return size_; }
  [[nodiscard]] bool writable() const override { return writable_; }
  [[nodiscard]] std::uint8_t peek(std::uint64_t address) const override {
    return m_.peek(static_cast<std::uint16_t>(base_ + address));
  }
  void poke(std::uint64_t address, std::uint8_t value) override {
    if (writable_) {
      m_.poke_ram(static_cast<std::uint16_t>(base_ + address), value);
    }
  }

private:
  Machine& m_;
  std::string name_;
  std::uint32_t base_, size_;
  bool writable_;
};

class AcornSystem final : public Core,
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
  explicit AcornSystem(const CoreCreateParams& params) : controller_def_("Acorn System Controller") {
    const auto& sync = params.sync_settings;
    const ModelInfo& info = model_info(sync.get_string("model"));
    acornsys::Config config;
    config.model = info.model;
    config.full_memory = sync.get_string("memory") == "48";
    config.socket = static_cast<std::uint16_t>(std::stoi(sync.get_string("socket"), nullptr, 16));
    auto rom = params.firmware ? params.firmware(info.firmware) : std::nullopt;
    if (!rom) {
      throw std::runtime_error(std::string("The ") + info.firmware_name + " is missing (" + info.firmware +
                               "): see the firmware manager.");
    }
    config.monitor = std::move(*rom);
    if (info.model == Model::System5) {
      if (auto characters = params.firmware("acornsys.characters")) {
        config.character = std::move(*characters);
      }
    }
    machine_ = std::make_unique<Machine>(std::move(config));
    build_controller();
    if (machine_->has_disk()) {
      for (int d = 0; d < 2; ++d) {
        drive_slot_[static_cast<std::size_t>(d)] = media_slots_.size();
        media_slots_.push_back({d == 0 ? "drive_0" : "drive_1", d == 0 ? "Drive 0" : "Drive 1",
                                devices::with_flux_extensions({"ssd", "dsk"})});
      }
    }
    if (machine_->has_tape()) {
      tape_slot_ = media_slots_.size();
      media_slots_.push_back({"tape", "Tape", {"uef", "csw", "wav"}});
    }
    if (!machine_->has_panel()) {
      rom_slot_ = media_slots_.size();
      media_slots_.push_back({"rom", "ROM", {"rom", "bin"}});
    }
    put_settings(params.settings);
  }

  // ---- Core ----

  [[nodiscard]] const ControllerDefinition& controller() const override { return controller_def_; }

  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    poll_input(input);
    auto& m = *machine_;
    m.input_read = false;
    const std::uint64_t before = m.cpu_cycles();
    m.execute_frame(flags.render_video);
    audio_ = m.end_audio_frame();
    if (!flags.render_audio) {
      audio_ = {};
    }
    ++counters_.frame;
    counters_.is_lag = !m.input_read;
    if (counters_.is_lag) {
      ++counters_.lag_count;
    }
    return {counters_.is_lag, m.cpu_cycles() - before};
  }

  [[nodiscard]] VideoView video() const override {
    if (const auto* panel = machine_->panel()) {
      constexpr int kWidth = acornsys::FrontPanel::kWidth;
      constexpr int kHeight = acornsys::FrontPanel::kHeight;
      return {panel->picture().data(), kWidth, kHeight, kWidth, kWidth, kHeight, 1};
    }
    const auto& monitor = machine_->monitor;
    return {monitor.picture().data(), monitor.width(), monitor.height(), monitor.width(), monitor.width(),
            monitor.virtual_height(), 1};
  }
  [[nodiscard]] AudioView audio() const override { return {audio_}; }
  [[nodiscard]] Rational refresh_rate() const override { return Rational{50, 1}; }
  [[nodiscard]] FrameCounters counters() const override { return counters_; }
  void reset_counters() override { counters_ = {}; }

  void put_settings(const SettingsValues& s) override {
    auto& monitor = machine_->monitor;
    monitor.set_tube(s.get_string("screen") == "green" ? devices::CrtMonitor::Tube::Green
                                                       : devices::CrtMonitor::Tube::Colour);
    monitor.set_brightness(static_cast<int>(s.get_int("brightness")));
  }

  void sync_state(StateArchive& ar) override {
    ar.section("acornsys", 1, [&] {
      ar.section("counters", 1, [&] {
        ar.sync("frame", counters_.frame);
        ar.sync("lag_count", counters_.lag_count);
        ar.sync("is_lag", counters_.is_lag);
      });
      ar.sync_array("held", std::span(held_));
      // the media are not in the state; which were queued and which were in is
      ar.section("media", 1, [&] {
        tapes_.sync_state(ar, "acornsys/tape");
        if (ar.is_reading() && tapes_.current() != in_deck_) {
          load_tape();
        }
        roms_.sync_state(ar, "acornsys/rom");
        if (ar.is_reading() && roms_.current() != in_socket_) {
          load_rom();
        }
        for (std::size_t d = 0; d < disks_.size(); ++d) {
          disks_[d].sync_state(ar, "acornsys/disk" + std::to_string(d));
          if (ar.is_reading() && disks_[d].current() != in_drive_[d]) {
            load_drive(d);
          }
        }
      });
      machine_->sync_state(ar);
      for (auto& q : disks_) {
        for (auto& e : q.entries()) {
          e.value->sync_writes(ar);
        }
      }
    });
  }

protected:
  [[nodiscard]] void* query_service(ServiceId id) override {
    const bool disk = machine_->has_disk();
    const bool tape = machine_->has_tape();
    switch (id) {
    case ServiceId::MemoryDomains: return static_cast<MemoryDomains*>(this);
    case ServiceId::MediaBay: return static_cast<MediaBay*>(this);
    case ServiceId::TapeDeck: return tape ? static_cast<TapeDeckStatus*>(this) : nullptr;
    case ServiceId::DriveLight: return static_cast<DriveLight*>(this);
    case ServiceId::DriveActivity: return disk ? static_cast<DriveActivity*>(this) : nullptr;
    case ServiceId::DiskInfo: return disk ? static_cast<DiskInfo*>(this) : nullptr;
    case ServiceId::OnScreenKeyboard: return static_cast<OnScreenKeyboard*>(this);
    case ServiceId::Debuggable: return static_cast<Debuggable*>(this);
    case ServiceId::Disassembler: return static_cast<Disassembler*>(this);
    case ServiceId::Tracer: return static_cast<Tracer*>(this);
    case ServiceId::ExecHooks: return static_cast<ExecHooks*>(this);
    default: return nullptr;
    }
  }

private:
  // ---- the controller ----

  void build_controller() {
    if (machine_->has_panel()) {
      for (const auto& key : acornsys::pad_keys()) {
        key_buttons_.push_back(controller_def_.add_button(key.control, "Keypad"));
      }
    } else {
      for (const auto& key : acornsys::keys()) {
        key_buttons_.push_back(controller_def_.add_button(key.control, "Keyboard"));
      }
    }
    btn_power_ = controller_def_.add_button("Power", "Power");
    if (machine_->has_tape()) {
      for (const char* t : kTapeControls) {
        tape_buttons_.push_back(controller_def_.add_button(t, "Cassette"));
      }
    }
  }

  void poll_input(const InputFrame& input) {
    auto& m = *machine_;
    const bool power = input.pressed(btn_power_);
    if (power && !held_[0]) {
      m.power_on();
    }
    held_[0] = power;
    std::array<bool, 72> down{};
    for (std::size_t i = 0; i < key_buttons_.size(); ++i) {
      down[i] = input.pressed(key_buttons_[i]);
    }
    const auto keys = std::span<const bool>(down).first(key_buttons_.size());
    bool reset = false;
    if (m.has_panel()) {
      m.set_pad(keys);
      for (std::size_t i = 0; i < keys.size(); ++i) {
        reset = reset || (keys[i] && acornsys::pad_keys()[i].column == acornsys::PadKey::kReset);
      }
    } else {
      m.keyboard.set_keys(keys, static_cast<std::int64_t>(m.cpu_cycles()));
      for (std::size_t i = 0; i < keys.size(); ++i) {
        reset = reset || (keys[i] && acornsys::keys()[i].kind == acornsys::KeyKind::Break);
      }
    }
    m.set_break(reset);
    for (std::size_t t = 0; t < tape_buttons_.size(); ++t) {
      const bool now = input.pressed(tape_buttons_[t]);
      const bool fresh = now && !held_[1 + t];
      held_[1 + t] = now;
      if (!fresh) {
        continue;
      }
      switch (t) {
      case 0: m.deck.play(); break;
      case 1: m.deck.stop(); break;
      case 2: m.deck.rewind(); break;
      case 3: m.deck.skip_block(true); break;
      case 4: m.deck.skip_block(false); break;
      case 5: m.deck.record(); break;
      default: break;
      }
    }
  }

  // ---- MediaBay ----

  void load_tape() {
    in_deck_ = tapes_.current();
    // nothing in the machine works the recorder: PLAY is pressed when the program is asked for
    if (const auto* e = tapes_.current_entry()) {
      machine_->deck.load(e->value);
    } else {
      machine_->deck.eject();
    }
  }

  void load_rom() {
    in_socket_ = roms_.current();
    const auto* e = roms_.current_entry();
    machine_->set_socket_rom(e != nullptr ? e->value : std::vector<std::uint8_t>{});
  }

  [[nodiscard]] std::span<const MediaSlot> slots() const override { return media_slots_; }

  [[nodiscard]] int drive_of(std::size_t slot) const {
    for (int d = 0; d < 2; ++d) {
      if (drive_slot_[static_cast<std::size_t>(d)] == slot) {
        return d;
      }
    }
    return -1;
  }

  void load_drive(std::size_t d) {
    in_drive_[d] = disks_[d].current();
    const auto* e = disks_[d].current_entry();
    machine_->insert_disk(static_cast<int>(d), e != nullptr ? e->value : nullptr);
  }

  std::size_t add(std::size_t slot, std::vector<std::uint8_t> image, std::string name) override {
    const auto hash = fnv1a64(std::as_bytes(std::span(image)));
    if (const int d = drive_of(slot); d >= 0) {
      std::shared_ptr<devices::FluxDisk> disk;
      try {
        const std::string ext = lower_extension(name);
        if (ext == "dsk") {
          // a raw dump, as the Atom's: FM, ten 256-byte sectors a track, single sided
          disk = std::make_shared<devices::FluxDisk>(devices::load_acorn_disc("system.ssd", image));
        } else if (devices::is_acorn_disc_name(name)) {
          disk = std::make_shared<devices::FluxDisk>(devices::load_acorn_disc(name, image));
        } else if (devices::is_known_disk_image(image)) {
          disk = std::make_shared<devices::FluxDisk>(devices::load_disk_image(image));
        } else {
          throw std::runtime_error(name + " is not a disk image that the Acorn Systems read");
        }
      } catch (const devices::DiskFormatError& e) {
        throw std::runtime_error(e.what());
      }
      auto& queue = disks_[static_cast<std::size_t>(d)];
      const auto index = queue.add(std::move(name), hash, std::move(disk));
      if (!queue.current()) {
        select(slot, index);
      }
      return index;
    }
    if (slot == tape_slot_) {
      std::vector<devices::TapeBlock> blocks;
      try {
        blocks = devices::read_tape(image);
      } catch (const devices::TapeFormatError& e) {
        throw std::runtime_error(e.what());
      }
      const auto index = tapes_.add(std::move(name), hash, std::move(blocks));
      if (!tapes_.current()) {
        select(slot, index);
      }
      return index;
    }
    if (slot == rom_slot_) {
      if (image.empty() || image.size() > 0x4000) {
        throw std::runtime_error(name + " is not a ROM of up to 16K");
      }
      const auto index = roms_.add(std::move(name), hash, std::move(image));
      if (!roms_.current()) {
        select(slot, index);
      }
      return index;
    }
    throw std::out_of_range("no such media slot");
  }

  void select(std::size_t slot, std::optional<std::size_t> index) override {
    if (slot == tape_slot_) {
      tapes_.set_current(index);
      load_tape();
      return;
    }
    if (slot == rom_slot_) {
      roms_.set_current(index);
      load_rom();
      return;
    }
    if (const int d = drive_of(slot); d >= 0) {
      disks_[static_cast<std::size_t>(d)].set_current(index);
      load_drive(static_cast<std::size_t>(d));
    }
  }

  void remove(std::size_t slot, std::size_t index) override {
    if (const int d = drive_of(slot); d >= 0) {
      auto& q = disks_[static_cast<std::size_t>(d)];
      if (q.current() == index) {
        select(slot, std::nullopt);
      }
      q.remove(index);
      in_drive_[static_cast<std::size_t>(d)] = q.current();
      return;
    }
    if (slot == tape_slot_) {
      if (tapes_.current() == index) {
        select(slot, std::nullopt);
      }
      tapes_.remove(index);
      in_deck_ = tapes_.current();
      return;
    }
    if (slot == rom_slot_) {
      if (roms_.current() == index) {
        select(slot, std::nullopt);
      }
      roms_.remove(index);
      in_socket_ = roms_.current();
    }
  }

  [[nodiscard]] std::vector<std::string> queue(std::size_t slot) const override {
    if (const int d = drive_of(slot); d >= 0) {
      return disks_[static_cast<std::size_t>(d)].names();
    }
    if (slot == tape_slot_) {
      return tapes_.names();
    }
    return slot == rom_slot_ ? roms_.names() : std::vector<std::string>{};
  }

  [[nodiscard]] std::optional<std::size_t> current(std::size_t slot) const override {
    if (const int d = drive_of(slot); d >= 0) {
      return disks_[static_cast<std::size_t>(d)].current();
    }
    if (slot == tape_slot_) {
      return tapes_.current();
    }
    return slot == rom_slot_ ? roms_.current() : std::nullopt;
  }

  [[nodiscard]] std::optional<bool> write_protected(std::size_t slot) const override {
    const int d = drive_of(slot);
    const auto* e = d >= 0 ? disks_[static_cast<std::size_t>(d)].current_entry() : nullptr;
    return e != nullptr ? std::optional<bool>(e->value->write_protected) : std::nullopt;
  }

  bool set_write_protected(std::size_t slot, bool on) override {
    const int d = drive_of(slot);
    const auto* e = d >= 0 ? disks_[static_cast<std::size_t>(d)].current_entry() : nullptr;
    if (e == nullptr) {
      return false;
    }
    e->value->write_protected = on;
    return true;
  }

  // A flux dump's files, one for each track, make a disk together.
  [[nodiscard]] std::optional<std::vector<std::uint8_t>> merge_files(std::size_t slot,
                                                                     std::span<const NamedFile> files) const override {
    return drive_of(slot) >= 0 ? devices::merge_flux_streams(files) : std::nullopt;
  }
  [[nodiscard]] std::optional<Written> written(std::size_t slot, std::size_t index) const override {
    if (slot == tape_slot_) {
      if (tapes_.current() != index || !machine_->deck.has_recordings()) {
        return std::nullopt;
      }
      return Written{devices::write_csw(machine_->deck.blocks()), "csw"};
    }
    const int d = drive_of(slot);
    if (d < 0) {
      return std::nullopt;
    }
    const auto& q = disks_[static_cast<std::size_t>(d)];
    if (index >= q.entries().size()) {
      return std::nullopt;
    }
    const auto& e = q.entries()[index];
    if (!e.value || !e.value->has_writes()) {
      return std::nullopt;
    }
    if (auto captured = devices::written_capture(*e.value, e.name)) {
      return captured;
    }
    if (lower_extension(e.name) == "dsk") {
      // back as a raw sector dump
      return Written{devices::acorn_disc_from_flux(*e.value, "system.ssd"), "dsk"};
    }
    return devices::write_disk_image(*e.value, e.name, "ssd");
  }

  bool seek(std::size_t slot, std::size_t position) override {
    if (slot != tape_slot_ || position >= machine_->deck.blocks().size()) {
      return false;
    }
    machine_->deck.set_current_block(static_cast<int>(position));
    return true;
  }

  [[nodiscard]] std::optional<std::size_t> position(std::size_t slot) const override {
    return slot == tape_slot_ && machine_->deck.loaded()
               ? std::optional<std::size_t>(static_cast<std::size_t>(machine_->deck.current_block()))
               : std::nullopt;
  }

  // ---- TapeDeckStatus ----

  [[nodiscard]] std::size_t media_slot() const override { return tape_slot_; }
  [[nodiscard]] bool loaded() const override { return machine_->deck.loaded(); }
  [[nodiscard]] bool playing() const override { return machine_->deck.playing(); }
  [[nodiscard]] int current_block() const override { return machine_->deck.current_block(); }
  [[nodiscard]] std::vector<std::string> blocks() const override {
    std::vector<std::string> out;
    for (const auto& b : machine_->deck.blocks()) {
      std::string name = devices::tape_block_type_name(b.type);
      for (const auto& [kind, value] : b.info) {
        if (kind == devices::TapeInfo::Program || kind == devices::TapeInfo::DataBytes) {
          name += ": " + value;
        }
      }
      out.push_back(std::move(name));
    }
    return out;
  }
  [[nodiscard]] double position_seconds() const override {
    return static_cast<double>(machine_->deck.elapsed_tstates()) / 3'500'000.0;
  }
  [[nodiscard]] double length_seconds() const override {
    return static_cast<double>(machine_->deck.length_tstates()) / 3'500'000.0;
  }
  [[nodiscard]] Controls controls() const override {
    return {"Play Tape", "Stop Tape", "Rewind Tape", "Next Tape Block", "Prev Tape Block", "Record Tape"};
  }
  [[nodiscard]] bool tape_recording() const override { return machine_->deck.recording(); }
  [[nodiscard]] std::optional<BlankTape> blank_tape() const override {
    return BlankTape{devices::write_csw({}), "csw"};
  }

  // ---- DriveLight ----

  [[nodiscard]] bool light_on() const override {
    return machine_->deck.playing() || (machine_->has_disk() && machine_->i8271.busy());
  }
  [[nodiscard]] std::string light_label() const override {
    return machine_->has_disk() ? "Disk" : "Tape";
  }

  // ---- DriveActivity and DiskInfo ----

  [[nodiscard]] std::vector<DriveActivity::Drive> drives() const override {
    std::vector<DriveActivity::Drive> out;
    for (int d = 0; d < 2; ++d) {
      const auto& drive = machine_->drive(d);
      DriveActivity::Drive a;
      a.kind = "5.25inch";
      a.motor = drive.motor_on;
      a.disk = drive.disk != nullptr;
      a.steps = drive.steps_taken;
      a.step_ms = 6;
      out.push_back(a);
    }
    return out;
  }

  [[nodiscard]] int disk_drives() const override { return 2; }
  [[nodiscard]] DiskInfo::Live disk_live(int drive) const override {
    const auto& d = machine_->drive(drive);
    return DiskInfo::Live{d.current_cylinder(), d.motor_on};
  }
  [[nodiscard]] std::optional<DiskInfo::Report> disk_report(int drive) const override {
    const auto d = static_cast<std::size_t>(drive & 1);
    const devices::FluxDisk* disk = machine_->drive(drive).disk.get();
    if (disk == nullptr) {
      return std::nullopt;
    }
    if (disk != report_disk_[d] || disk->changes() != report_changes_[d]) {
      report_disk_[d] = disk;
      report_changes_[d] = disk->changes();
      std::string name;
      if (const auto c = disks_[d].current(); c && *c < disks_[d].entries().size()) {
        name = disks_[d].entries()[*c].name;
      }
      report_[d] = devices::disk_info_report(devices::analyse_disk(*disk), std::move(name));
    }
    return report_[d];
  }

  // ---- OnScreenKeyboard ----

  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override {
    return machine_->has_panel() ? acornsys::pad_layout() : acornsys::keyboard_rows();
  }
  [[nodiscard]] KeyboardStyle keyboard_style() const override {
    return {machine_->has_panel() ? "acornsys1" : "acornsys"};
  }
  [[nodiscard]] std::vector<std::string> lit_keys() const override {
    std::vector<std::string> lit;
    if (!machine_->has_panel() && machine_->keyboard.caps_lock()) {
      lit.emplace_back("Key CAPS LOCK");
    }
    if (!machine_->has_panel() && machine_->keyboard.shift_lock()) {
      lit.emplace_back("Key SHIFT LOCK");
    }
    return lit;
  }

  // ---- Debuggable, Disassembler, Tracer and ExecHooks ----

  [[nodiscard]] std::vector<RegisterValue> registers() const override {
    const auto& c = machine_->cpu;
    return {{"A", c.A, 8}, {"X", c.X, 8}, {"Y", c.Y, 8}, {"S", c.S, 8}, {"P", c.P, 8}, {"PC", c.PC, 16}};
  }
  bool set_register(std::string_view name, std::uint64_t value) override {
    auto& c = machine_->cpu;
    const auto v8 = static_cast<std::uint8_t>(value);
    if (name == "A") { c.A = v8; return true; }
    if (name == "X") { c.X = v8; return true; }
    if (name == "Y") { c.Y = v8; return true; }
    if (name == "S") { c.S = v8; return true; }
    if (name == "P") { c.P = v8; return true; }
    if (name == "PC") { c.PC = static_cast<std::uint16_t>(value); return true; }
    return false;
  }
  [[nodiscard]] std::uint64_t total_cycles() const override { return machine_->cpu_cycles(); }

  [[nodiscard]] std::string cpu_name() const override { return "6502"; }
  [[nodiscard]] std::string pc_register() const override { return "PC"; }
  [[nodiscard]] Disassembly disassemble(std::uint64_t address) const override {
    auto d = devices::disassemble_m6502(static_cast<std::uint16_t>(address), peek(), devices::M6502Variant::Nmos6502);
    return {std::move(d.text), d.length};
  }
  [[nodiscard]] std::string trace_header() const override {
    return "6502: PC, opcode, registers (A, X, Y, S, P), cycles";
  }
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
    if (!hook) {
      machine_->io_write_hook = nullptr;
      return true;
    }
    machine_->io_write_hook = [h = std::move(hook)](std::uint16_t a, std::uint8_t v) { h(a, v); };
    return true;
  }
  bool set_ram_access_hook(std::function<void(std::uint64_t address, bool write)> hook) override {
    machine_->mem_access_hook = std::move(hook);
    return true;
  }
  void hook_cpu() {
    auto& m = *machine_;
    if (!trace_sink_ && !exec_hook_ && !step_hook_) {
      m.step_hook = nullptr;
      return;
    }
    m.step_hook = [this](std::uint16_t pc, bool interrupt) {
      if (trace_sink_) {
        if (interrupt) {
          trace_sink_({"====IRQ====", {}});
        }
        const auto& c = machine_->cpu;
        const auto d = devices::disassemble_m6502(pc, peek(), devices::M6502Variant::Nmos6502);
        std::string flags = "nv-bdizc";
        for (int i = 0; i < 8; ++i) {
          if ((c.P & (0x80 >> i)) != 0) {
            flags[static_cast<std::size_t>(i)] = static_cast<char>(flags[static_cast<std::size_t>(i)] - 32);
          }
        }
        trace_sink_({"&" + hex(pc, 4) + "  " + d.text,
                     "A:" + hex(c.A, 2) + " X:" + hex(c.X, 2) + " Y:" + hex(c.Y, 2) + " S:" + hex(c.S, 2) +
                         " P:" + flags + " Cy:" + std::to_string(machine_->cpu_cycles())});
      }
      if (exec_hook_) {
        exec_hook_(pc);
      }
      if (step_hook_) {
        step_hook_({pc, 0x100u + machine_->cpu.S, interrupt});
      }
    };
  }
  [[nodiscard]] std::function<std::uint8_t(std::uint16_t)> peek() const {
    return [m = machine_.get()](std::uint16_t a) { return m->peek(a); };
  }

  // ---- MemoryDomains ----

  void build_domains() {
    const auto add = [&](std::string name, std::uint32_t base, std::uint32_t size, bool writable) {
      domains_.push_back(std::make_unique<WindowDomain>(std::move(name), *machine_, base, size, writable));
      domain_ptrs_.push_back(domains_.back().get());
    };
    // the largest memory first: the main one
    for (const auto& region : machine_->regions()) {
      add(std::string(region.name), region.base, region.size, !region.rom);
    }
    add("System Bus", 0x0000, 0x10000, false);
  }

  [[nodiscard]] std::span<MemoryDomain* const> domains() override {
    if (domain_ptrs_.empty()) {
      build_domains();
    }
    return domain_ptrs_;
  }
  [[nodiscard]] MemoryDomain* main_memory() override { return domains().front(); }

  std::unique_ptr<Machine> machine_;
  FrameCounters counters_;
  std::span<const std::int16_t> audio_;

  ControllerDefinition controller_def_;
  std::vector<std::size_t> key_buttons_;  // in the order of acornsys::keys() or pad_keys()
  std::size_t btn_power_ = 0;
  std::vector<std::size_t> tape_buttons_;
  std::array<bool, 1 + kTapeControls.size()> held_{};

  std::vector<MediaSlot> media_slots_;
  std::size_t tape_slot_ = ~std::size_t{0};
  std::size_t rom_slot_ = ~std::size_t{0};
  MediaQueue<std::vector<devices::TapeBlock>> tapes_;
  MediaQueue<std::vector<std::uint8_t>> roms_;
  std::optional<std::size_t> in_deck_, in_socket_;
  std::array<std::size_t, 2> drive_slot_{~std::size_t{0}, ~std::size_t{0}};
  std::array<MediaQueue<std::shared_ptr<devices::FluxDisk>>, 2> disks_;
  std::array<std::optional<std::size_t>, 2> in_drive_;
  mutable std::array<const devices::FluxDisk*, 2> report_disk_{};
  mutable std::array<std::uint64_t, 2> report_changes_{};
  mutable std::array<std::optional<DiskInfo::Report>, 2> report_{};

  std::function<void(const TraceLine&)> trace_sink_;
  std::function<void(std::uint64_t)> exec_hook_;
  std::function<void(const Step&)> step_hook_;

  std::vector<std::unique_ptr<MemoryDomain>> domains_;
  std::vector<MemoryDomain*> domain_ptrs_;
};

class AcornSystemFactory final : public CoreFactory {
public:
  [[nodiscard]] std::vector<emu::MachinePreset> presets() const override {
    std::vector<emu::MachinePreset> presets;
    for (const ModelInfo& model : kModels) {
      presets.push_back({model.id,
                         std::string("Acorn ") + model.label,
                         model.summary,
                         {{"model", SettingValue(std::string(model.id))}}});
    }
    presets.push_back({"system2-basic",
                       "Acorn System 2 with a BASIC ROM",
                       "The System 2 with its ROM slot at &C000, where BASIC goes.",
                       {{"model", SettingValue(std::string("system2"))},
                        {"socket", SettingValue(std::string("C000"))}}});
    presets.push_back({"system4-48k",
                       "Acorn System 4 with 48K",
                       "The System 4 with its memory filled up, for BBC BASIC from disk.",
                       {{"model", SettingValue(std::string("system4"))}, {"memory", SettingValue(std::string("48"))}}});
    return presets;
  }

  [[nodiscard]] const CoreInfo& info() const override {
    static const CoreInfo kInfo{"acornsys",
                                "Acorn System",
                                "Acorn System",
                                "Acorn System",
                                "Vitrine contributors",
                                "Acorn's first computers: the System 1 with its keypad and red display, and the racks "
                                "that followed it, the Systems 2 to 5.",
                                "Acorn",
                                1979};
    return kInfo;
  }

  [[nodiscard]] bool flat_screen(std::string_view model) const override { return model == "system1"; }
  [[nodiscard]] std::span<const ModelParts> parts() const override {
    static constexpr ModelParts kParts[] = {
        {"", "MOS 6502, 1 MHz", "Motorola 6845, Mullard SAA5050", "none", "17K", "5.25-inch disk (Intel 8271)"},
        {"system1", "", "nine-digit LED display", "", "1K", "cassette"},
        {"system2", "", "", "", "9K", "cassette"},
        {"system5", "MOS 6502A, 2 MHz", "Motorola 6845, 80 columns", "", "49K", ""},
    };
    return kParts;
  }

  [[nodiscard]] const SettingsSchema& sync_schema() const override { return sync_schema_instance(); }
  [[nodiscard]] const SettingsSchema& settings_schema() const override { return settings_schema_instance(); }

  [[nodiscard]] std::span<const FirmwareRequirement> firmware() const override {
    using S = KnownDump::Status;
    static const std::vector<FirmwareRequirement> kFirmware = {
        {"acornsys.dos", "Acorn DOS (Systems 3 and 4)", true,
         {{"4cb322dadcfba9c452797d6cc2096f0c92e8792c", 4096, "Acorn DOS", S::Ideal}}},
        {"acornsys.monitor", "System 1 monitor", false,
         {{"b987354c55beb5e2ced761970c3339b895a8c09d", 512, "System 1 monitor", S::Ideal}}},
        {"acornsys.cos", "Acorn COS (System 2)", false,
         {{"c587da5dcc6878dcd0bc823c508472d38296003e", 2048, "Acorn COS", S::Ideal},
          {"c8c1fbfb8d2e8aa0fdf8e3dc80993ad404cc943d", 2048, "Acorn COS 4.0", S::Acceptable}}},
        {"acornsys.dos5", "Acorn DOS (System 5)", false,
         {{"e588298239b5360b5d1e15d5cd9f7fe2b1693e5d", 8192, "System 5F, issue 1", S::Ideal}}},
        {"acornsys.characters", "80-column character generator (System 5)", false,
         {{"04c326a745ba6a78185ebc2adeecb53a166a6ab3", 2048, "80chvdu", S::Ideal}}},
    };
    return kFirmware;
  }

  [[nodiscard]] std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<AcornSystem>(params);
  }

  [[nodiscard]] std::map<std::string, std::string> default_bindings() const override { return acornsys::bindings(); }
};

} // namespace

const emu::CoreFactory& acornsys_factory() {
  static const AcornSystemFactory factory;
  return factory;
}

} // namespace vitrine::cores
