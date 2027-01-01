// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Acorn Atom (see docs/atom.md). The machine is in machine.h; this is the core around it:
// settings, the controller, the firmware, the media slots and the services.

#include "cores/atom/atom.h"

#include "common/hash.h"
#include "cores/atom/keyboard.h"
#include "cores/atom/machine.h"
#include "devices/cpu/m6502/m6502_disassembler.h"
#include "devices/storage/floppy/analysis/disk_info.h"
#include "devices/storage/floppy/formats/acorn/acorn_formats.h"
#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/formats/flux/flux_tools.h"
#include "devices/storage/program/atom_atm/atm.h"
#include "devices/storage/tape/formats/tape_formats.h"
#include "emu/media_queue.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace vitrine::cores {

namespace {

using namespace vitrine::emu;

// ---- settings ----

const SettingsSchema& sync_schema_instance() {
  static const SettingsSchema schema = [] {
    SettingsSchema s;
    s.add_enum("model", "Model",
               "The Atom: its RAM and the floating-point ROM at &D000. The 12K machine is the usual expanded "
               "one; 5K has 3K of text RAM and 1K of video RAM, 2K none and 1K. The disk pack adds Acorn's "
               "8271 interface, its DOS ROM and &2000-&27FF of RAM.",
               "Atom12",
               {{"Atom12", "Atom 12K, floating point"},
                {"Atom12NoFP", "Atom 12K, no floating point"},
                {"Atom5", "Atom 5K, floating point"},
                {"Atom5NoFP", "Atom 5K, no floating point"},
                {"Atom2", "Atom 2K, floating point"},
                {"Atom2NoFP", "Atom 2K, no floating point"},
                {"AtomDisk", "Atom 12K with the disk pack"}});
    s.add_bool("colour_card", "Colour card",
               "Acorn's Colour Card, or an equivalent: the MC6847's colours instead of the greys a "
               "black-and-white TV makes of them. The Atom was sold for a monochrome TV; off by default.",
               false);
    s.add_bool("accelerate_loaders", "Accelerate loaders",
               "Run the kernel's tape byte routine outside the CPU, as it would run, with the tape wound on: a "
               "300-baud tape loads as fast as the machine can take it, with the same bytes.",
               true);
    s.add_bool("autorun", "Autorun", "For a BASIC .atm program, type RUN and Return once it is loaded.", true);
    return s;
  }();
  return schema;
}

const SettingsSchema& settings_schema_instance() {
  static const SettingsSchema schema = [] {
    SettingsSchema s;
    s.add_int("volume", "Volume", "The speaker's volume.", 75, 0, 100);
    return s;
  }();
  return schema;
}

struct ModelSpec {
  int ram_kb = 12;
  bool fp = true;
  bool disk = false;
};

ModelSpec model_spec(const std::string& v) {
  if (v == "Atom12NoFP") return {12, false, false};
  if (v == "Atom5") return {5, true, false};
  if (v == "Atom5NoFP") return {5, false, false};
  if (v == "Atom2") return {2, true, false};
  if (v == "Atom2NoFP") return {2, false, false};
  if (v == "AtomDisk") return {12, true, true};
  return {12, true, false};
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
  WindowDomain(std::string name, atom::Machine& m, std::uint32_t base, std::uint32_t size, bool writable)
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
  atom::Machine& m_;
  std::string name_;
  std::uint32_t base_, size_;
  bool writable_;
};

class Atom final : public Core,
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
  explicit Atom(const CoreCreateParams& params) : controller_def_("Acorn Atom Controller") {
    message_ = params.message;
    const auto& sync = params.sync_settings;
    const ModelSpec spec = model_spec(sync.get_string("model"));
    autorun_ = sync.get_bool("autorun");

    const auto firmware = [&](std::string_view id, const char* what) {
      auto rom = params.firmware ? params.firmware(id) : std::nullopt;
      if (!rom) {
        throw std::runtime_error(std::string("The ") + what + " is missing (" + std::string(id) +
                                 "): see the firmware manager.");
      }
      return std::move(*rom);
    };
    atom::Config config;
    config.ram_kb = spec.ram_kb;
    config.fp_rom = spec.fp;
    config.disk_pack = spec.disk;
    config.colour_card = sync.get_bool("colour_card");
    config.accelerate_loaders = sync.get_bool("accelerate_loaders");
    config.basic_kernel = firmware("atom.abasic", "Atom BASIC and kernel ROM (IC20)");
    if (spec.fp) {
      config.fp = firmware("atom.afloat", "Atom floating-point ROM (IC21)");
    }
    if (spec.disk) {
      config.dos = firmware("atom.dosrom", "Atom DOS ROM (U15)");
    }
    machine_ = std::make_unique<atom::Machine>(std::move(config));
    build_controller();
    if (machine_->has_disk()) {
      for (int d = 0; d < 2; ++d) {
        drive_slot_[static_cast<std::size_t>(d)] = media_slots_.size();
        media_slots_.push_back({d == 0 ? "drive_0" : "drive_1", d == 0 ? "Drive 0" : "Drive 1",
                                devices::with_flux_extensions({"ssd", "dsk"})});
      }
    }
    tape_slot_ = media_slots_.size();
    media_slots_.push_back({"tape", "Tape", {"uef", "csw", "wav"}});
    program_slot_ = media_slots_.size();
    media_slots_.push_back({"program", "Program", {"atm", "tap"}});
    put_settings(params.settings);
  }

  // ---- Core ----

  [[nodiscard]] const ControllerDefinition& controller() const override { return controller_def_; }

  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    poll_input(input);
    auto& m = *machine_;
    m.printer.begin_frame();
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
    const auto& pic = machine_->picture();
    // 720 VDG half-pixels, the 240 lines a TV shows: 617 by 480 at NTSC's square pixel size
    return {pic.data(), atom::Machine::kPictureWidth, atom::Machine::kPictureHeight,
            atom::Machine::kPictureWidth, 617, 480, 1};
  }
  [[nodiscard]] AudioView audio() const override { return {audio_}; }
  [[nodiscard]] Rational refresh_rate() const override {
    return Rational{static_cast<std::uint64_t>(atom::Machine::kMasterHz),
                    static_cast<std::uint64_t>(atom::Machine::kFrameTicks)};
  }
  [[nodiscard]] FrameCounters counters() const override { return counters_; }
  void reset_counters() override { counters_ = {}; }

  void put_settings(const SettingsValues& s) override {
    machine_->set_volume(static_cast<int>(s.get_int("volume")));
  }

  void sync_state(StateArchive& ar) override {
    ar.section("atom", 2, [&] {
      ar.section("counters", 1, [&] {
        ar.sync("frame", counters_.frame);
        ar.sync("lag_count", counters_.lag_count);
        ar.sync("is_lag", counters_.is_lag);
      });
      ar.sync_array("held", std::span(held_));
      // the media are not in the state; which were queued and which were in is
      ar.section("media", 1, [&] {
        tapes_.sync_state(ar, "atom/tape");
        if (ar.is_reading() && tapes_.current() != in_deck_) {
          load_tape();
        }
        programs_.sync_state(ar, "atom/program");
        if (ar.is_reading() && programs_.current() != in_program_) {
          load_program();
        }
        for (std::size_t d = 0; d < disks_.size(); ++d) {
          disks_[d].sync_state(ar, "atom/disk" + std::to_string(d));
          if (ar.is_reading() && disks_[d].current() != in_drive_[d]) {
            load_drive(d);
          }
        }
      });
      if (ar.section_version() >= 2) { // version 2 added the BASIC autorun's typing
        ar.sync_array("autorun_keys", std::span(autorun_keys_));
        ar.sync("autorun_count", autorun_count_);
        ar.sync("autorun_index", autorun_index_);
        ar.sync("autorun_hold", autorun_hold_);
        ar.sync("autorun_wait", autorun_wait_);
      }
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
    switch (id) {
    case ServiceId::MemoryDomains: return static_cast<MemoryDomains*>(this);
    case ServiceId::MediaBay: return static_cast<MediaBay*>(this);
    case ServiceId::TapeDeck: return static_cast<TapeDeckStatus*>(this);
    case ServiceId::DriveLight: return static_cast<DriveLight*>(this);
    case ServiceId::DriveActivity: return machine_->has_disk() ? static_cast<DriveActivity*>(this) : nullptr;
    case ServiceId::DiskInfo: return machine_->has_disk() ? static_cast<DiskInfo*>(this) : nullptr;
    case ServiceId::OnScreenKeyboard: return static_cast<OnScreenKeyboard*>(this);
    case ServiceId::Printer:
      return static_cast<Printer*>(&machine_->printer);
    case ServiceId::Debuggable: return static_cast<Debuggable*>(this);
    case ServiceId::Disassembler: return static_cast<Disassembler*>(this);
    case ServiceId::Tracer: return static_cast<Tracer*>(this);
    case ServiceId::ExecHooks: return static_cast<ExecHooks*>(this);
    default: return nullptr;
    }
  }

private:
  void say(const std::string& text) const {
    if (message_) {
      message_(text);
    }
  }

  // ---- the controller ----

  void build_controller() {
    for (const auto& k : atom::keys()) {
      const auto index = controller_def_.add_button(k.control, "Keyboard");
      if (k.code == atom::kKeyBreak) {
        btn_break_ = index;
      } else {
        key_buttons_.push_back({index, k.code});
      }
    }
    btn_power_ = controller_def_.add_button("Power", "Power");
    for (const char* t : kTapeControls) {
      tape_buttons_.push_back(controller_def_.add_button(t, "Cassette"));
    }
  }

  void poll_input(const InputFrame& input) {
    auto& m = *machine_;
    const bool power = input.pressed(btn_power_);
    if (power && !held_[0]) {
      m.power_on();
    }
    held_[0] = power;
    m.clear_keys();
    for (const auto& [index, code] : key_buttons_) {
      if (input.pressed(index)) {
        m.set_key(code, true);
      }
    }
    m.set_break(input.pressed(btn_break_));
    if (autorun_index_ < autorun_count_) {
      if (autorun_wait_ > 0) {
        --autorun_wait_;
      } else if (autorun_hold_ > 0) {
        m.set_key(static_cast<int>(autorun_keys_[autorun_index_]), true);
        --autorun_hold_;
        if (autorun_hold_ == 0) {
          autorun_wait_ = 4;
        }
      } else {
        ++autorun_index_;
        autorun_hold_ = 4;
      }
    }
    for (std::size_t t = 0; t < tape_buttons_.size(); ++t) {
      const bool down = input.pressed(tape_buttons_[t]);
      const bool fresh = down && !held_[1 + t];
      held_[1 + t] = down;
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
    if (const auto* e = tapes_.current_entry()) {
      machine_->deck.load(e->value);
      machine_->deck.play();  // the Atom has no motor line: the recorder's PLAY is the transport
    } else {
      machine_->deck.eject();
    }
  }

  void load_program() {
    in_program_ = programs_.current();
    if (const auto* e = programs_.current_entry()) {
      if (!machine_->quick_load(e->value)) {
        throw std::runtime_error(e->name + " is not an Atom .atm program");
      }
      const auto program = devices::read_atm(e->value);
      if (autorun_ && program && program->run == devices::AtmProgram::kBasic) {
        autorun_count_ = 0;
        for (const char* control : {"Key R", "Key U", "Key N", "Key RETURN"}) {
          const auto button = controller_def_.find_button(control);
          for (const auto& key : key_buttons_) {
            if (button.has_value() && *button == key.first) {
              autorun_keys_[autorun_count_] = static_cast<std::uint8_t>(key.second);
              ++autorun_count_;
              break;
            }
          }
        }
        autorun_index_ = 0;
        autorun_hold_ = 4;
        autorun_wait_ = 0;
      } else {
        autorun_count_ = 0;
        autorun_index_ = 0;
        autorun_hold_ = 0;
        autorun_wait_ = 0;
      }
    }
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
          // the Atom's DOS: FM, ten 256-byte sectors a track, 40 tracks, single sided (a raw dump)
          disk = std::make_shared<devices::FluxDisk>(devices::load_acorn_disc("atom.ssd", image));
        } else if (devices::is_acorn_disc_name(name)) {
          disk = std::make_shared<devices::FluxDisk>(devices::load_acorn_disc(name, image));
        } else if (devices::is_known_disk_image(image)) {
          disk = std::make_shared<devices::FluxDisk>(devices::load_disk_image(image));
        } else {
          throw std::runtime_error(name + " is not a disk image the Atom reads");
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
    if (slot == program_slot_) {
      if (!devices::read_atm(image)) {
        throw std::runtime_error(name + " is not an Atom .atm program");
      }
      const auto index = programs_.add(std::move(name), hash, std::move(image));
      if (!programs_.current()) {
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
    if (slot == program_slot_) {
      programs_.set_current(index);
      load_program();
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
    if (slot == program_slot_) {
      if (programs_.current() == index) {
        select(slot, std::nullopt);
      }
      programs_.remove(index);
      in_program_ = programs_.current();
    }
  }

  [[nodiscard]] std::vector<std::string> queue(std::size_t slot) const override {
    if (const int d = drive_of(slot); d >= 0) {
      return disks_[static_cast<std::size_t>(d)].names();
    }
    if (slot == tape_slot_) {
      return tapes_.names();
    }
    return slot == program_slot_ ? programs_.names() : std::vector<std::string>{};
  }

  [[nodiscard]] std::optional<std::size_t> current(std::size_t slot) const override {
    if (const int d = drive_of(slot); d >= 0) {
      return disks_[static_cast<std::size_t>(d)].current();
    }
    if (slot == tape_slot_) {
      return tapes_.current();
    }
    return slot == program_slot_ ? programs_.current() : std::nullopt;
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
      // back as the Atom's own raw sector dump
      return Written{devices::acorn_disc_from_flux(*e.value, "atom.ssd"), "dsk"};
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

  [[nodiscard]] bool light_on() const override { return machine_->tape_motor() || machine_->fdc_active(); }
  [[nodiscard]] std::string light_label() const override {
    return machine_->fdc_active() || (machine_->has_disk() && !machine_->tape_motor()) ? "Disk" : "Tape";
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

  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return atom::keyboard_rows(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"atom"}; }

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
    auto add = [&](std::string name, std::uint32_t base, std::uint32_t size, bool writable) -> MemoryDomain* {
      domains_.push_back(std::make_unique<WindowDomain>(std::move(name), *machine_, base, size, writable));
      return domains_.back().get();
    };
    MemoryDomain* lower = add("Lower RAM", 0x0000, 0x400, true);
    if (machine_->has_disk()) {
      add("DOS RAM", 0x2000, 0x800, true);
    }
    const int text = machine_->ram_kb() == 2 ? 0 : machine_->ram_kb() == 5 ? 3 * 1024 : 5 * 1024;
    MemoryDomain* text_domain = text > 0 ? add("Text RAM", 0x2800, static_cast<std::uint32_t>(text), true) : nullptr;
    const int video = machine_->ram_kb() == 12 ? 6 * 1024 : 1024;
    add("Video RAM", 0x8000, static_cast<std::uint32_t>(video), true);
    add("BASIC ROM", 0xC000, 0x1000, false);
    if (machine_->has_fp()) {
      add("Floating Point ROM", 0xD000, 0x1000, false);
    }
    if (machine_->has_disk()) {
      add("DOS ROM", 0xE000, 0x1000, false);
    }
    add("Kernel ROM", 0xF000, 0x1000, false);
    add("System Bus", 0x0000, 0x10000, false);
    for (auto& d : domains_) {
      domain_ptrs_.push_back(d.get());
    }
    main_domain_ = text_domain != nullptr ? text_domain : lower;
  }

  [[nodiscard]] std::span<MemoryDomain* const> domains() override {
    if (domain_ptrs_.empty()) {
      build_domains();
    }
    return domain_ptrs_;
  }
  [[nodiscard]] MemoryDomain* main_memory() override {
    if (domain_ptrs_.empty()) {
      build_domains();
    }
    return main_domain_;
  }

  std::unique_ptr<atom::Machine> machine_;
  MessageSink message_;
  FrameCounters counters_;
  std::span<const std::int16_t> audio_;

  ControllerDefinition controller_def_;
  std::vector<std::pair<std::size_t, int>> key_buttons_;
  std::size_t btn_break_ = 0, btn_power_ = 0;
  std::vector<std::size_t> tape_buttons_;
  std::array<bool, 10> held_{};

  std::vector<MediaSlot> media_slots_;
  std::size_t tape_slot_ = 0, program_slot_ = 0;
  bool autorun_ = true;
  // RUN and RETURN, typed after a BASIC program is quick-loaded: the keys' matrix positions, a fixed array so that
  // run_frame allocates nothing
  std::array<std::uint8_t, 4> autorun_keys_{};
  std::size_t autorun_count_ = 0;
  std::size_t autorun_index_ = 0;
  int autorun_hold_ = 0, autorun_wait_ = 0;
  MediaQueue<std::vector<devices::TapeBlock>> tapes_;
  MediaQueue<std::vector<std::uint8_t>> programs_;
  std::optional<std::size_t> in_deck_, in_program_;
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
  MemoryDomain* main_domain_ = nullptr;
};

class AtomFactory final : public CoreFactory {
public:
  // The machine's presets (docs/machine-configuration.md): each model, then its common expansions.
  [[nodiscard]] std::vector<emu::MachinePreset> presets() const override {
    auto presets = emu::model_presets(sync_schema(), "model", "Acorn ");
    presets.push_back(
        {"atom-colour",
         "Acorn Atom with the Colour Card",
         "The 12K Atom with floating point and the Colour Card.",
         {{"model", emu::SettingValue(std::string("Atom12"))}, {"colour_card", emu::SettingValue(true)}}});
    return presets;
  }

  [[nodiscard]] const CoreInfo& info() const override {
    static const CoreInfo kInfo{"atom", "Atom", "Acorn Atom", "Acorn Atom", "Vitrine contributors",
                                "The Acorn Atom in 2K, 5K and 12K, with or without the floating-point ROM and "
                                "with the Acorn disk pack.",
                                "Acorn", 1980};
    return kInfo;
  }
  [[nodiscard]] std::span<const vitrine::emu::ModelParts> parts() const override {
    static constexpr vitrine::emu::ModelParts kParts[] = {
        {"", "MOS 6502, 1 MHz", "Motorola MC6847", "beeper", "12K", "cassette"},
        {"Atom5|Atom5NoFP", "", "", "", "5K", ""},
        {"Atom2|Atom2NoFP", "", "", "", "2K", ""},
        {"AtomDisk", "", "", "", "", "cassette, 5.25-inch disk (Intel 8271)"},
    };
    return kParts;
  }
  [[nodiscard]] const SettingsSchema& sync_schema() const override { return sync_schema_instance(); }
  [[nodiscard]] const SettingsSchema& settings_schema() const override { return settings_schema_instance(); }
  [[nodiscard]] std::span<const FirmwareRequirement> firmware() const override {
    using S = KnownDump::Status;
    static const std::vector<FirmwareRequirement> kFirmware = {
        {"atom.abasic", "Atom BASIC and kernel (IC20)", true,
         {{"0072c83458a9690a3ea1f6094f0f38cf8e96a445", 8192, "BASIC and kernel", S::Ideal}}},
        {"atom.afloat", "Atom floating-point ROM (IC21)", false,
         {{"ebcde5b36cb3a3344567cbba4c7b9fde015f4802", 4096, "Floating point", S::Ideal}}},
        {"atom.dosrom", "Atom DOS ROM (U15)", false,
         {{"71ea0a4b8d9c3caf9718fc7cc279f4306a23b39c", 4096, "DOS", S::Ideal}}},
    };
    return kFirmware;
  }
  [[nodiscard]] std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Atom>(params);
  }
  [[nodiscard]] std::map<std::string, std::string> default_bindings() const override {
    std::map<std::string, std::string> b{
        {"Key ESC", "Escape"},          {"Key SPACE", "Space"},        {"Key RETURN", "Return"},
        {"Key DELETE", "Backspace"},    {"Key COPY", "Tab"},           {"Key LOCK", "CapsLock"},
        {"Key CTRL", "Left Ctrl"},      {"Key REPT", "Right Ctrl"},    {"Key SHIFT", "Left Shift, Right Shift"},
        {"Key BREAK", "Insert"},        {"Key Minus", "-"},            {"Key SemiColon", ";"},
        {"Key Colon", "'"},             {"Key Comma", ","},            {"Key Period", "."},
        {"Key Slash", "/"},             {"Key RightBracket", "]"},     {"Key LeftBracket", "["},
        {"Key Backslash", "\\"},        {"Key At", "="},               {"Key Caret", "Backquote"},
        {"Key CursorUpDown", "Up, Down"}, {"Key CursorLeftRight", "Left, Right"},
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

const emu::CoreFactory& atom_factory() {
  static const AtomFactory factory;
  return factory;
}

} // namespace vitrine::cores
