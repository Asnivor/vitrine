// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/thomson/thomson.h"

#include "common/hash.h"
#include "cores/thomson/keyboard.h"
#include "devices/cpu/m6809/m6809_disassembler.h"
#include "devices/storage/floppy/formats/flux/flux_tools.h"
#include "devices/storage/tape/formats/tape_formats.h"
#include "emu/media_queue.h"

#include <algorithm>
#include <cstdio>
#include <stdexcept>

namespace vitrine::cores {
namespace {
using namespace vitrine::emu;
using thomson::Model;

std::string hex(std::uint64_t v, int digits) {
  char buf[24];
  std::snprintf(buf, sizeof buf, "%0*llX", digits, static_cast<unsigned long long>(v));
  return buf;
}

Model model_of(std::string_view name) {
  if (name == "TO7/70") {
    return Model::To770;
  }
  if (name == "MO5") {
    return Model::Mo5;
  }
  if (name == "TO8") {
    return Model::To8;
  }
  if (name == "TO8D") {
    return Model::To8d;
  }
  if (name == "TO9") {
    return Model::To9;
  }
  if (name == "TO9+") {
    return Model::To9p;
  }
  if (name == "MO6") {
    return Model::Mo6;
  }
  if (name == "MO5 NR") {
    return Model::Mo5nr;
  }
  if (name == "PC 128") {
    return Model::Pc128;
  }
  return name == "MO5E" ? Model::Mo5e : Model::To7;
}

// The host owns media files. Only the selected ROM is copied onto the machine's bus.
// Debugging uses the same 6809 services and data-cycle hooks as the Dragon core.
class Thomson final : public Core,
                      private MemoryDomains,
                      private MediaBay,
                      private TapeDeckStatus,
                      private DriveActivity,
                      private DriveLight,
                      private OnScreenKeyboard,
                      private Debuggable,
                      private Disassembler,
                      private Tracer,
                      private ExecHooks {
public:
  explicit Thomson(const CoreCreateParams& params)
      : model_(model_of(params.sync_settings.get_string("model"))), keyboard_(controller_, model_),
        machine_(std::make_unique<thomson::Machine>(model_, params.sync_settings.get_bool("extension"))) {
    const auto load = [&](const char* id, int address, std::size_t size, bool optional = false) {
      auto bytes = params.firmware ? params.firmware(id) : std::nullopt;
      if (!bytes || bytes->size() != size) {
        if (optional) {
          return false;
        }
        throw std::runtime_error(std::string("Missing or incorrectly sized firmware for ") + id);
      }
      std::copy(bytes->begin(), bytes->end(), machine_->rom_.begin() + address);
      return true;
    };
    if (machine_->enhanced()) {
      constexpr int kSoftware = thomson::Machine::kSoftware, kMonitor = thomson::Machine::kMonitor;
      constexpr int kPage = 0x4000;
      // Each local dump is a single bank. MO BASIC 1 banks omit the monitor at $F000.
      const int kBios = machine_->mo() ? 0x1000 : 0x2000;
      switch (model_) {
      case Model::To8:
        load("thomson.to8_basic8_0", kSoftware + 0 * kPage, 16384);
        load("thomson.to8_basic8_1", kSoftware + 1 * kPage, 16384);
        load("thomson.to8_basic8_2", kSoftware + 2 * kPage, 16384);
        load("thomson.to8_basic8_3", kSoftware + 3 * kPage, 16384);
        load("thomson.to8_to8_0", kMonitor + 0 * kBios, 8192);
        load("thomson.to8_to8_1", kMonitor + 1 * kBios, 8192);
        break;
      case Model::To8d:
        load("thomson.to8_basic8_0", kSoftware + 0 * kPage, 16384);
        load("thomson.to8_basic8_1", kSoftware + 1 * kPage, 16384);
        load("thomson.to8_basic8_2", kSoftware + 2 * kPage, 16384);
        load("thomson.to8_basic8_3", kSoftware + 3 * kPage, 16384);
        load("thomson.to8_to8d_to8d_0", kMonitor + 0 * kBios, 8192);
        load("thomson.to8_to8d_to8d_1", kMonitor + 1 * kBios, 8192);
        break;
      case Model::To9:
        load("thomson.to9_basic9_0", kSoftware + 0 * kPage, 16384);
        load("thomson.to9_basic9_1", kSoftware + 1 * kPage, 16384);
        load("thomson.to9_basic9_2", kSoftware + 2 * kPage, 16384);
        load("thomson.to9_basic9_3", kSoftware + 3 * kPage, 16384);
        // The ROM headers identify A as Fiches and B as Paragraphe.
        load("thomson.to9_soft9_0a", kSoftware + 4 * kPage, 16384);
        load("thomson.to9_soft9_0b", kSoftware + 6 * kPage, 16384);
        load("thomson.to9_soft9_1a", kSoftware + 5 * kPage, 16384);
        load("thomson.to9_soft9_1b", kSoftware + 7 * kPage, 16384);
        load("thomson.to9_to9", kMonitor + 0 * kBios, 8192);
        break;
      case Model::To9p:
        load("thomson.to9p_basicp_0", kSoftware + 0 * kPage, 16384);
        load("thomson.to9p_basicp_1", kSoftware + 1 * kPage, 16384);
        load("thomson.to9p_basicp_2", kSoftware + 2 * kPage, 16384);
        load("thomson.to9p_basicp_3", kSoftware + 3 * kPage, 16384);
        load("thomson.to9p_to9p_0", kMonitor + 0 * kBios, 8192);
        load("thomson.to9p_to9p_1", kMonitor + 1 * kBios, 8192);
        break;
      case Model::Mo6:
        load("thomson.mo6_basic6_0", kSoftware + 0 * kPage, 12288);
        load("thomson.mo6_basic6_1", kSoftware + 1 * kPage, 12288);
        load("thomson.mo6_basic6_2", kSoftware + 2 * kPage, 16384);
        load("thomson.mo6_basic6_3", kSoftware + 3 * kPage, 16384);
        load("thomson.mo6_mo6_0", kMonitor + 0 * kBios, 4096);
        load("thomson.mo6_mo6_1", kMonitor + 1 * kBios, 4096);
        break;
      case Model::Mo5nr:
        load("thomson.mo5nr_basicn_0", kSoftware + 0 * kPage, 12288);
        load("thomson.mo5nr_basicn_1", kSoftware + 1 * kPage, 12288);
        load("thomson.mo5nr_basicn_2", kSoftware + 2 * kPage, 16384);
        load("thomson.mo5nr_basicn_3", kSoftware + 3 * kPage, 16384);
        load("thomson.mo5nr_mo5nr_0", kMonitor + 0 * kBios, 4096);
        load("thomson.mo5nr_mo5nr_1", kMonitor + 1 * kBios, 4096);
        break;
      case Model::Pc128:
        load("thomson.mo6_pro128_basico_0", kSoftware + 0 * kPage, 12288);
        load("thomson.mo6_pro128_basico_1", kSoftware + 1 * kPage, 12288);
        load("thomson.mo6_pro128_basico_2", kSoftware + 2 * kPage, 16384);
        load("thomson.mo6_pro128_basico_3", kSoftware + 3 * kPage, 16384);
        load("thomson.mo6_pro128_pro128_0", kMonitor + 0 * kBios, 4096);
        load("thomson.mo6_pro128_pro128_1", kMonitor + 1 * kBios, 4096);
        break;
      default:
        break;
      }
    } else if (machine_->mo()) {
      const bool exported = model_ == Model::Mo5e;
      if (!exported || !load("thomson.mo5e", 0xc000, 0x4000, true)) {
        load(exported ? "thomson.basic_e" : "thomson.basic", 0xc000, 0x3000);
        load(exported ? "thomson.monitor_e" : "thomson.mo5", 0xf000, 0x1000);
      }
    } else {
      load(model_ == Model::To7 ? "thomson.to7" : "thomson.to770", 0xe800, 0x1800);
    }
    machine_->game_mouse_ = machine_->enhanced() && !machine_->mo() && params.sync_settings.get_bool("game_mouse");
    accelerate_ = params.sync_settings.get_bool("accelerate_loaders");
    slots_.push_back({"cartridge", "Cartridge", {machine_->mo() ? "m5" : "m7", "bin", "rom"}});
    slots_.push_back({"tape", "Cassette", {"k7", "k5", "wav", "csw"}});
    const bool external = machine_->enhanced() && machine_->mo() && params.sync_settings.get_bool("cd90_351");
    const bool internal = machine_->enhanced() && !machine_->mo();
    if (external) {
      load("thomson.cd351_0", thomson::Machine::kMonitor + 0x2000 + 0 * 0x800, 0x7c0);
      load("thomson.cd351_1", thomson::Machine::kMonitor + 0x2000 + 1 * 0x800, 0x7c0);
      load("thomson.cd351_2", thomson::Machine::kMonitor + 0x2000 + 2 * 0x800, 0x7c0);
      load("thomson.cd351_3", thomson::Machine::kMonitor + 0x2000 + 3 * 0x800, 0x7c0);
    }
    if (internal || external ||
        ((!machine_->enhanced() || machine_->mo()) && params.sync_settings.get_bool("cd90_640"))) {
      machine_->disk_.enabled_ = true;
      if (internal || external) {
        machine_->disk_.custom_ = model_ != Model::To9;
        for (auto& drive : machine_->disk_.drives_) {
          drive.configure_timing(1000000);
          drive.set_profile({80, 2, 300, 200, 6, 0});
        }
      } else {
        load("thomson.cd90", machine_->mo() ? 0xa000 : 0xe000, 0x7c0);
      }
      slots_.push_back({"drive_1", "Drive 1", devices::with_flux_extensions({"fd", "sap"})});
      slots_.push_back({"drive_2", "Drive 2", devices::with_flux_extensions({"fd", "sap"})});
    }
    for (const auto* control :
         {"Play Tape", "Stop Tape", "RTZ Tape", "Next Tape Block", "Prev Tape Block", "Record Tape"}) {
      transport_.push_back(controller_.add_button(control, "Tape"));
    }
  }

  const ControllerDefinition& controller() const override { return controller_; }
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    const bool power = input.pressed(power_);
    const bool reset = input.pressed(reset_);
    if ((power && !power_held_) || (reset && !reset_held_)) {
      machine_->reset(power);
    }
    power_held_ = power;
    reset_held_ = reset;
    keyboard_.sample(input, *machine_);
    for (std::size_t i = 0; i < transport_.size(); ++i) {
      const bool pressed = input.pressed(transport_[i]);
      if (pressed && !held_[i]) {
        if (i < 2) {
          machine_->playing_ = i == 0;
          if (i == 1) {
            machine_->stop_recording();
          }
        } else if (i == 2) {
          machine_->seek(0);
        } else if (i == 3) {
          seek(kTape, machine_->block_ + 1);
        } else if (i == 4 && machine_->block_ != 0) {
          machine_->seek(machine_->block_ - 1);
        } else if (i == 5) {
          machine_->start_recording();
        }
      }
      held_[i] = pressed;
    }
    // Fast-forward complete fields while the monitor is reading. Keep every
    // 6809 instruction and every edge, including custom decoding in the ROM.
    machine_->input_read_ = false;
    int fields = 1;
    while (accelerate_ && machine_->motor() && fields < 16 && machine_->cpu_.PC >= 0xe800) {
      machine_->execute_frame(false);
      ++fields;
    }
    machine_->execute_frame(flags.render_video);
    audio_ = flags.render_audio ? machine_->audio_ : std::span<const std::int16_t>{};
    ++counters_.frame;
    counters_.is_lag = !machine_->input_read_;
    if (counters_.is_lag) {
      ++counters_.lag_count;
    }
    return {counters_.is_lag, static_cast<std::uint64_t>(fields * thomson::Machine::kFrameCycles)};
  }

  VideoView video() const override {
    const auto& monitor = machine_->monitor_;
    return {monitor.picture().data(), monitor.width(), monitor.height(), monitor.width(), 320, 240, 2};
  }
  AudioView audio() const override { return {audio_}; }
  Rational refresh_rate() const override { return {50, 1}; }
  FrameCounters counters() const override { return counters_; }
  void reset_counters() override { counters_ = {}; }
  void put_settings(const SettingsValues&) override {}

  void sync_state(StateArchive& ar) override {
    ar.section("thomson", 2, [&] {
      ar.sync("frame", counters_.frame);
      ar.sync("lag_count", counters_.lag_count);
      ar.sync("is_lag", counters_.is_lag);
      ar.sync("power", power_held_);
      ar.sync("reset", reset_held_);
      const auto previous = carts_.current();
      carts_.sync_state(ar, "thomson/cartridge");
      if (ar.is_reading() && previous != carts_.current()) {
        load_cartridge();
      }
      // (five transport buttons before version 2, which added Record Tape)
      ar.sync_array("transport", ar.section_version() >= 2 ? std::span(held_) : std::span(held_).first(5));
      tapes_.sync_state(ar, "thomson/tape");
      if (ar.is_reading()) {
        mount_tape();
      }
      if (machine_->disk_.enabled_) {
        for (std::size_t drive = 0; drive < disks_.size(); ++drive) {
          auto& queue = disks_[drive];
          queue.sync_state(ar, "thomson/disk" + std::to_string(drive));
          if (ar.is_reading()) {
            mount_disk(drive);
          }
          for (auto& entry : queue.entries()) {
            entry.value.disk_->sync_writes(ar);
            if (machine_->disk_.custom_ && entry.value.writes_) {
              entry.value.writes_->sync_state(ar);
            }
          }
        }
      }
      machine_->sync_state(ar);
    });
  }

private:
  void* query_service(ServiceId id) override {
    switch (id) {
    case ServiceId::MemoryDomains:
      return static_cast<MemoryDomains*>(this);
    case ServiceId::DriveLight:
      return static_cast<DriveLight*>(this);
    case ServiceId::DriveActivity:
      return machine_->disk_.enabled_ ? static_cast<DriveActivity*>(this) : nullptr;
    case ServiceId::TapeDeck:
      return static_cast<TapeDeckStatus*>(this);
    case ServiceId::MediaBay:
      return static_cast<MediaBay*>(this);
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
    default:
      return nullptr;
    }
  }

  std::vector<KeyboardRow> keyboard_layout() const override { return keyboard_.layout(); }
  KeyboardStyle keyboard_style() const override { return {machine_->mo() ? "mo5" : "to7"}; }

  std::span<const MediaSlot> slots() const override { return slots_; }
  std::size_t add(std::size_t slot, std::vector<std::uint8_t> image, std::string name) override {
    if (disk_slot(slot)) {
      const auto hash = fnv1a64(std::as_bytes(std::span(image)));
      auto& queue = disks_[slot - kFirstDrive];
      const auto index = queue.add(
          std::move(name), hash, thomson::DiskImage(std::move(image), machine_->disk_.custom_ || model_ == Model::To9));
      if (!queue.current()) {
        select(slot, index);
      }
      return index;
    }
    if (slot == kTape) {
      const auto hash = fnv1a64(std::as_bytes(std::span(image)));
      const bool waveform =
          name.ends_with(".wav") || name.ends_with(".WAV") || name.ends_with(".csw") || name.ends_with(".CSW");
      auto tape = std::make_shared<thomson::Machine::Tape>(thomson::cassette(image, machine_->mo(), waveform));
      const auto index = tapes_.add(std::move(name), hash, std::move(tape));
      if (!tapes_.current()) {
        select(slot, index);
      }
      return index;
    }
    if (slot != 0 || image.empty() || image.size() > 65536 || (image.size() > 16384 && image.size() % 16384 != 0)) {
      throw std::runtime_error("Expected a Thomson cartridge with up to four 16 KiB banks.");
    }
    const auto hash = fnv1a64(std::as_bytes(std::span(image)));
    const auto index = carts_.add(std::move(name), hash, std::move(image));
    if (!carts_.current()) {
      select(slot, index);
    }
    return index;
  }
  void load_cartridge() {
    const auto* entry = carts_.current_entry();
    machine_->cartridge(entry ? std::span(entry->value) : std::span<const std::uint8_t>{});
  }
  void select(std::size_t slot, std::optional<std::size_t> index) override {
    if (slot == kTape) {
      tapes_.set_current(index);
      mount_tape();
      return;
    }
    if (disk_slot(slot)) {
      disks_[slot - kFirstDrive].set_current(index);
      mount_disk(slot - kFirstDrive);
      return;
    }
    carts_.set_current(index);
    load_cartridge();
    machine_->reset(true);
  }
  void remove(std::size_t slot, std::size_t index) override {
    if (slot == kTape) {
      if (tapes_.current() == index) {
        select(slot, std::nullopt);
      }
      tapes_.remove(index);
      return;
    }
    if (disk_slot(slot)) {
      auto& queue = disks_[slot - kFirstDrive];
      if (queue.current() == index) {
        select(slot, std::nullopt);
      }
      queue.remove(index);
      return;
    }
    if (carts_.current() == index) {
      select(slot, std::nullopt);
    }
    carts_.remove(index);
  }
  std::vector<std::string> queue(std::size_t slot) const override {
    if (disk_slot(slot)) {
      return disks_[slot - kFirstDrive].names();
    }
    return slot == kTape ? tapes_.names() : carts_.names();
  }
  std::optional<std::size_t> current(std::size_t slot) const override {
    if (disk_slot(slot)) {
      return disks_[slot - kFirstDrive].current();
    }
    return slot == kTape ? tapes_.current() : carts_.current();
  }

  static constexpr std::size_t kFirstDrive = 2;
  std::array<MediaQueue<thomson::DiskImage>, 2> disks_;
  bool disk_slot(std::size_t slot) const { return slot >= kFirstDrive && slot < slots_.size(); }
  void mount_disk(std::size_t drive) {
    const auto* entry = disks_[drive].current_entry();
    machine_->disk_.mount(drive, entry ? entry->value.disk_ : nullptr, entry ? entry->value.writes_ : nullptr);
  }
  std::optional<bool> write_protected(std::size_t slot) const override {
    if (disk_slot(slot)) {
      const auto& disk = machine_->disk_.drives_[slot - kFirstDrive].disk;
      if (disk) {
        return disk->write_protected;
      }
    }
    return std::nullopt;
  }
  bool set_write_protected(std::size_t slot, bool protect) override {
    if (!write_protected(slot).has_value()) {
      return false;
    }
    machine_->disk_.drives_[slot - kFirstDrive].disk->write_protected = protect;
    return true;
  }
  std::optional<std::vector<std::uint8_t>> merge_files(std::size_t slot,
                                                       std::span<const NamedFile> files) const override {
    return disk_slot(slot) ? devices::merge_flux_streams(files) : std::nullopt;
  }
  std::optional<Written> written(std::size_t slot, std::size_t index) const override {
    if (slot == kTape && tapes_.current() == index && !machine_->recorded_tape().periods.empty()) {
      return Written{devices::write_csw({machine_->recorded_tape()}), "csw"};
    }
    if (disk_slot(slot)) {
      const auto& entries = disks_[slot - kFirstDrive].entries();
      if (index < entries.size()) {
        return entries[index].value.written(entries[index].name);
      }
    }
    return std::nullopt;
  }
  bool light_on() const override {
    return machine_->motor() || machine_->disk_.drives_[0].motor_on || machine_->disk_.drives_[1].motor_on;
  }
  std::string light_label() const override { return machine_->motor() ? "Tape" : "Disk"; }
  std::vector<DriveActivity::Drive> drives() const override {
    std::vector<DriveActivity::Drive> result;
    for (const auto& drive : machine_->disk_.drives_) {
      auto& activity = result.emplace_back();
      activity.kind = machine_->disk_.custom_ || model_ == Model::To9 ? "3.5inch" : "5.25inch";
      activity.motor = drive.motor_on;
      activity.disk = drive.disk != nullptr;
      activity.steps = drive.steps_taken;
      activity.cylinder = drive.current_cylinder();
      activity.step_ms = 6;
    }
    return result;
  }
  void mount_tape() {
    const auto* entry = tapes_.current_entry();
    machine_->tape_ = entry ? entry->value : nullptr;
    machine_->seek(0);
    machine_->playing_ = true;
    tape_length_ = 0;
    if (entry) {
      for (const auto& block : *entry->value) {
        for (int period : block.periods) {
          tape_length_ += period;
        }
      }
    }
  }
  bool seek(std::size_t slot, std::size_t position) override {
    if (slot != kTape || !loaded() || position >= machine_->tape_->size()) {
      return false;
    }
    machine_->seek(position);
    return true;
  }
  std::optional<std::size_t> position(std::size_t slot) const override {
    return slot == kTape && current_block() >= 0 ? std::optional(machine_->block_) : std::nullopt;
  }
  std::size_t media_slot() const override { return kTape; }
  bool loaded() const override { return machine_->tape_ != nullptr; }
  bool playing() const override { return machine_->motor(); }
  int current_block() const override {
    return loaded() && machine_->block_ < machine_->tape_->size() ? static_cast<int>(machine_->block_) : -1;
  }
  std::vector<std::string> blocks() const override {
    std::vector<std::string> names;
    if (loaded()) {
      for (const auto& block : *machine_->tape_) {
        names.push_back(block.info.empty() ? "Data" : block.info.front().second);
      }
    }
    return names;
  }
  double position_seconds() const override { return static_cast<double>(machine_->tape_position()) / 7000000.0; }
  double length_seconds() const override { return static_cast<double>(tape_length_) / 3500000.0; }
  Controls controls() const override {
    return {"Play Tape", "Stop Tape", "RTZ Tape", "Next Tape Block", "Prev Tape Block", "Record Tape"};
  }
  bool tape_recording() const override { return machine_->tape_recording(); }
  std::optional<BlankTape> blank_tape() const override { return BlankTape{devices::write_csw({}), "csw"}; }

  static constexpr std::size_t kTape = 1;
  bool accelerate_ = false;
  std::int64_t tape_length_ = 0;
  std::vector<std::size_t> transport_;
  std::array<bool, 6> held_{};
  MediaQueue<std::shared_ptr<thomson::Machine::Tape>> tapes_;
  Model model_;
  ControllerDefinition controller_{"Thomson"};
  thomson::Keyboard keyboard_;
  std::size_t power_ = controller_.add_button("Power", "Console");
  std::size_t reset_ = controller_.add_button("Reset", "Console");
  bool power_held_ = false, reset_held_ = false;
  FrameCounters counters_;
  std::span<const std::int16_t> audio_;
  std::vector<MediaSlot> slots_;
  MediaQueue<std::vector<std::uint8_t>> carts_;

  // ---- Debuggable, Disassembler, Tracer and ExecHooks ----

  [[nodiscard]] std::vector<RegisterValue> registers() const override {
    const auto& c = machine_->cpu_;
    return {{"A", c.A, 8},  {"B", c.B, 8},  {"D", c.d(), 16}, {"X", c.X, 16},  {"Y", c.Y, 16},
            {"U", c.U, 16}, {"S", c.S, 16}, {"PC", c.PC, 16}, {"DP", c.DP, 8}, {"CC", c.CC, 8}};
  }
  bool set_register(std::string_view name, std::uint64_t value) override {
    auto& c = machine_->cpu_;
    const auto v8 = static_cast<std::uint8_t>(value);
    const auto v16 = static_cast<std::uint16_t>(value);
    if (name == "A") {
      c.A = v8;
      return true;
    }
    if (name == "B") {
      c.B = v8;
      return true;
    }
    if (name == "D") {
      c.set_d(v16);
      return true;
    }
    if (name == "X") {
      c.X = v16;
      return true;
    }
    if (name == "Y") {
      c.Y = v16;
      return true;
    }
    if (name == "U") {
      c.U = v16;
      return true;
    }
    if (name == "S") {
      c.S = v16;
      return true;
    }
    if (name == "PC") {
      c.PC = v16;
      return true;
    }
    if (name == "DP") {
      c.DP = v8;
      return true;
    }
    if (name == "CC") {
      c.CC = v8;
      return true;
    }
    return false;
  }
  [[nodiscard]] std::uint64_t total_cycles() const override { return static_cast<std::uint64_t>(machine_->ticks()); }

  [[nodiscard]] std::string cpu_name() const override { return "6809"; }
  [[nodiscard]] std::string pc_register() const override { return "PC"; }
  [[nodiscard]] Disassembly disassemble(std::uint64_t address) const override {
    auto d = devices::disassemble_m6809(static_cast<std::uint16_t>(address), peek());
    return {std::move(d.text), d.length};
  }
  [[nodiscard]] std::string trace_header() const override {
    return "6809: PC, opcode, registers (A, B, X, Y, U, S, DP, CC), cycles";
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
    port_hook_ = std::move(hook);
    hook_cpu();
    return true;
  }
  // The CPU's data reads and writes: the debugger's Read and Write watchpoints.
  bool set_ram_access_hook(std::function<void(std::uint64_t address, bool write)> hook) override {
    mem_hook_ = std::move(hook);
    hook_cpu();
    return true;
  }
  void hook_cpu() {
    auto& m = *machine_;
    m.mem_access_hook_ = mem_hook_;
    if (port_hook_) {
      m.io_write_hook_ = [this](std::uint16_t a, std::uint8_t v) { port_hook_(a, v); };
    } else {
      m.io_write_hook_ = nullptr;
    }
    if (!trace_sink_ && !exec_hook_ && !step_hook_) {
      m.step_hook_ = nullptr;
      return;
    }
    m.step_hook_ = [this](std::uint16_t pc, bool interrupt) {
      if (trace_sink_) {
        if (interrupt) {
          trace_sink_({"====IRQ====", {}});
        }
        const auto& c = machine_->cpu_;
        const auto d = devices::disassemble_m6809(pc, peek());
        std::string flags = "efhinzvc";
        for (int i = 0; i < 8; ++i) {
          if ((c.CC & (0x80 >> i)) != 0) {
            flags[static_cast<std::size_t>(i)] = static_cast<char>(flags[static_cast<std::size_t>(i)] - 32);
          }
        }
        trace_sink_({"$" + hex(pc, 4) + "  " + d.text,
                     "A:" + hex(c.A, 2) + " B:" + hex(c.B, 2) + " X:" + hex(c.X, 4) + " Y:" + hex(c.Y, 4) +
                         " U:" + hex(c.U, 4) + " S:" + hex(c.S, 4) + " DP:" + hex(c.DP, 2) + " CC:" + flags +
                         " Cy:" + std::to_string(machine_->ticks())});
      }
      if (exec_hook_) {
        exec_hook_(pc);
      }
      if (step_hook_) {
        step_hook_({pc, machine_->cpu_.S, interrupt});
      }
    };
  }
  [[nodiscard]] std::function<std::uint8_t(std::uint16_t)> peek() const {
    return [m = machine_.get()](std::uint16_t a) { return m->peek(a); };
  }

  // ---- MemoryDomains ----

  [[nodiscard]] std::span<MemoryDomain* const> domains() override {
    if (domain_ptrs_.empty()) {
      ram_domain_.rebind(machine_->installed_ram());
      domain_ptrs_ = {&ram_domain_, &bus_domain_};
    }
    return domain_ptrs_;
  }
  [[nodiscard]] MemoryDomain* main_memory() override { return domains()[0]; }

  std::unique_ptr<thomson::Machine> machine_;
  std::function<void(const TraceLine&)> trace_sink_;
  std::function<void(std::uint64_t)> exec_hook_;
  std::function<void(const Step&)> step_hook_;
  std::function<void(std::uint64_t, std::uint8_t)> port_hook_;
  std::function<void(std::uint64_t, bool)> mem_hook_;

  ByteSpanDomain ram_domain_{"RAM", {}};
  class BusDomain final : public MemoryDomain {
  public:
    explicit BusDomain(const std::unique_ptr<thomson::Machine>& m) : m_(m) {}
    [[nodiscard]] std::string_view name() const override { return "System Bus"; }
    [[nodiscard]] std::uint64_t size() const override { return 0x10000; }
    [[nodiscard]] Endian endian() const override { return Endian::Big; }
    [[nodiscard]] std::uint8_t peek(std::uint64_t address) const override {
      return m_->peek(static_cast<std::uint16_t>(address));
    }
    void poke(std::uint64_t address, std::uint8_t value) override {
      m_->poke_ram(static_cast<std::uint16_t>(address), value);
    }

  private:
    const std::unique_ptr<thomson::Machine>& m_;
  };
  BusDomain bus_domain_{machine_};
  std::vector<MemoryDomain*> domain_ptrs_;
};

class ThomsonFactory final : public CoreFactory {
public:
  // The machine's presets (docs/machine-configuration.md): each model, then its common expansions.
  [[nodiscard]] std::vector<emu::MachinePreset> presets() const override {
    auto presets = emu::model_presets(sync_schema(), "model", "Thomson ");
    for (auto& preset : presets) {
      if (preset.id == "pc-128") {
        preset.label = "Olivetti Prodest PC 128";
        preset.description = "The Olivetti Prodest PC 128.";
      }
    }
    return presets;
  }

  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"thomson",
                                "Thomson",
                                "Thomson",
                                "Thomson",
                                "Vitrine contributors",
                                "Thomson TO7, TO7/70, TO8, TO8D, TO9, TO9+, MO5, MO5E, MO6 and MO5 NR home computers "
                                "and the Olivetti Prodest PC 128.",
                                "Thomson", 1982};
    return kInfo;
  }
  [[nodiscard]] std::span<const vitrine::emu::ModelParts> parts() const override {
    static constexpr vitrine::emu::ModelParts kParts[] = {
        {"", "Motorola 6809E, 1 MHz", "Thomson gate array", "6-bit DAC, beeper", "48K", "cassette, cartridge, disk"},
        {"TO7", "Motorola 6809, 1 MHz", "discrete logic", "", "8K", ""},
        {"TO8|TO8D|TO9+", "", "", "", "512K", "3.5-inch disk, cassette, cartridge"},
        {"TO9", "", "", "", "128K", "3.5-inch disk, cassette, cartridge"},
        {"MO6|PC 128|MO5 NR", "", "", "", "128K", ""},
    };
    return kParts;
  }
  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema schema = [] {
      SettingsSchema settings;
      settings.add_enum("model", "Model", "Choose a Thomson computer.", "TO7",
                        {{"TO7", "TO7"},
                         {"TO7/70", "TO7/70"},
                         {"MO5", "MO5"},
                         {"MO5E", "MO5E"},
                         {"TO8", "TO8"},
                         {"TO8D", "TO8D"},
                         {"TO9", "TO9"},
                         {"TO9+", "TO9+"},
                         {"MO6", "MO6"},
                         {"MO5 NR", "MO5 NR"},
                         {"PC 128", "PC 128"}});
      settings.add_bool("cd90_351", "CD 90-351",
                        "Use two 3.5-inch drives on the MO6, MO5 NR or PC 128. Takes priority over the CD 90-640.",
                        false);
      settings.add_bool("game_mouse", "Game port mouse",
                        "Replace both joysticks with a mouse on the TO8, TO8D, TO9 or TO9+.", false);
      settings.add_bool("cd90_640", "CD 90-640", "Connect two 5.25-inch drives to a TO7, TO7/70 or MO computer.",
                        false);
      settings.add_bool("accelerate_loaders", "Fast cassette loading", "Fast-forward while the ROM reads the tape.",
                        true);
      settings.add_bool("extension", "TO memory expansion",
                        "Add 16 KiB to the TO7 or 64 KiB to the TO7/70. The MO5 and MO5E have their own memory layout.",
                        true);
      return settings;
    }();
    return schema;
  }
  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema schema;
    return schema;
  }
  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> images = {
        {"thomson.to7",
         "TO7 monitor",
         true,
         {{"23a2f84b03c01d385cc1923c8ece95c43756297a", 6144, "to7_to7.rom", KnownDump::Status::Ideal}}},
        {"thomson.to770",
         "TO7/70 monitor",
         false,
         {{"cd34474c0bcc758f6d71c90fbd40cef379d61374", 6144, "to770_to770.rom", KnownDump::Status::Ideal}}},
        {"thomson.mo5",
         "MO5 monitor",
         false,
         {{"36ce2d3df1866ec2fe368c1c28757e2f5401cf44", 4096, "mo5_mo5.rom", KnownDump::Status::Ideal}}},
        {"thomson.basic",
         "MO5 BASIC",
         false,
         {{"512dd40fb45bc2b51a24c84b3723a32bc8e80c06", 12288, "mo5_basic5.rom", KnownDump::Status::Ideal}}},
        {"thomson.mo5e",
         "MO5E BASIC and monitor",
         false,
         {{"0f60c8ad391c48b2e7d02b646509586ad34b7417", 16384, "mo5e_mo5e.bin", KnownDump::Status::Ideal}}},
        {"thomson.monitor_e",
         "MO5E monitor",
         false,
         {{"f17a7a59baf2819ec80991b34b204795536a5e01", 4096, "mo5_mo5e_mo5e.rom", KnownDump::Status::Ideal}}},
        {"thomson.basic_e",
         "MO5E BASIC",
         false,
         {{"b37e2b1afbfba368c19be87b3bf61dfe6ad8b0bb", 12288, "mo5_mo5e_basic5e.rom", KnownDump::Status::Ideal}}},
        {"thomson.mo5nr_basicn_0",
         "MO5 NR BASIC bank 0",
         false,
         {{"62fbfd6d4ca837f6cb8ed37f828eca97f80e6200", 12288, "mo5nr_basicn-0.rom", KnownDump::Status::Ideal}}},
        {"thomson.mo5nr_basicn_1",
         "MO5 NR BASIC bank 1",
         false,
         {{"1bd961314e16e460d37a65f5e7f4acf5604fbb17", 12288, "mo5nr_basicn-1.rom", KnownDump::Status::Ideal}}},
        {"thomson.mo5nr_basicn_2",
         "MO5 NR BASIC bank 2",
         false,
         {{"ea3220bbae991e08259d38a7ea24533b2bb86418", 16384, "mo5nr_basicn-2.rom", KnownDump::Status::Ideal}}},
        {"thomson.mo5nr_basicn_3",
         "MO5 NR BASIC bank 3",
         false,
         {{"c38b0be404d8af6f409a1b52cb79a4e10fc33177", 16384, "mo5nr_basicn-3.rom", KnownDump::Status::Ideal}}},
        {"thomson.mo5nr_mo5nr_0",
         "MO5 NR monitor bank 0",
         false,
         {{"7429cc0c15475398b5ab514cb3d3efdc71cf082f", 4096, "mo5nr_mo5nr-0.rom", KnownDump::Status::Ideal}}},
        {"thomson.mo5nr_mo5nr_1",
         "MO5 NR monitor bank 1",
         false,
         {{"2ff6480ce9e30acc4c89b6113d7c8ea6095d90a5", 4096, "mo5nr_mo5nr-1.rom", KnownDump::Status::Ideal}}},
        {"thomson.mo6_basic6_0",
         "MO6 BASIC bank 0",
         false,
         {{"fccbf69cbc6deba45a767a26cd6454cf0eedfc2b", 12288, "mo6_basic6-0.rom", KnownDump::Status::Ideal}}},
        {"thomson.mo6_basic6_1",
         "MO6 BASIC bank 1",
         false,
         {{"47487d2bc4c9a9c09c733bd89c49693c52e262de", 12288, "mo6_basic6-1.rom", KnownDump::Status::Ideal}}},
        {"thomson.mo6_basic6_2",
         "MO6 BASIC bank 2",
         false,
         {{"c0231fdb3bcccbbb10c1f93cc529fc3b96dd3f4d", 16384, "mo6_basic6-2.rom", KnownDump::Status::Ideal}}},
        {"thomson.mo6_basic6_3",
         "MO6 BASIC bank 3",
         false,
         {{"301b6366269181b74cb5d7ccdf5455b7290ae99b", 16384, "mo6_basic6-3.rom", KnownDump::Status::Ideal}}},
        {"thomson.mo6_mo6_0",
         "MO6 monitor bank 0",
         false,
         {{"b57fcda69c95f0c97c5cb0605d17c49a0c630300", 4096, "mo6_mo6-0.rom", KnownDump::Status::Ideal}}},
        {"thomson.mo6_mo6_1",
         "MO6 monitor bank 1",
         false,
         {{"24e2232f582ce04f260acd8e9ec710468a81505c", 4096, "mo6_mo6-1.rom", KnownDump::Status::Ideal}}},
        {"thomson.mo6_pro128_basico_0",
         "PC 128 BASIC bank 0",
         false,
         {{"d6b77e694fa85e1114293448e5a64f6e2cf46c22", 12288, "mo6_pro128_basico-0.rom", KnownDump::Status::Ideal}}},
        {"thomson.mo6_pro128_basico_1",
         "PC 128 BASIC bank 1",
         false,
         {{"51db1cd03b3891e212a24aa6563b09968930d897", 12288, "mo6_pro128_basico-1.rom", KnownDump::Status::Ideal}}},
        {"thomson.mo6_pro128_basico_2",
         "PC 128 BASIC bank 2",
         false,
         {{"617d4e4979842bea2c21ef7f8c50f3b08b15239a", 16384, "mo6_pro128_basico-2.rom", KnownDump::Status::Ideal}}},
        {"thomson.mo6_pro128_basico_3",
         "PC 128 BASIC bank 3",
         false,
         {{"3e94e182bacbb55bb07be2af4c76c0b0df47b3bf", 16384, "mo6_pro128_basico-3.rom", KnownDump::Status::Ideal}}},
        {"thomson.mo6_pro128_pro128_0",
         "PC 128 monitor bank 0",
         false,
         {{"2685cca841f405a37ef48b0115f90c865ce79d0f", 4096, "mo6_pro128_pro128-0.rom", KnownDump::Status::Ideal}}},
        {"thomson.mo6_pro128_pro128_1",
         "PC 128 monitor bank 1",
         false,
         {{"269f2eb3e3452014b8d1f0f9e1c63fe56375a863", 4096, "mo6_pro128_pro128-1.rom", KnownDump::Status::Ideal}}},
        {"thomson.to8_basic8_0",
         "TO8 BASIC bank 0",
         false,
         {{"281e535ed9b0f76e620253e9103292b8ff623d02", 16384, "to8_basic8-0.rom", KnownDump::Status::Ideal}}},
        {"thomson.to8_basic8_1",
         "TO8 BASIC bank 1",
         false,
         {{"ca8941a10db6cc069bf84c773f5e7d7d2c18449e", 16384, "to8_basic8-1.rom", KnownDump::Status::Ideal}}},
        {"thomson.to8_basic8_2",
         "TO8 BASIC bank 2",
         false,
         {{"93815ca78d3532192aaa56cbf65b68b0f10f1b8a", 16384, "to8_basic8-2.rom", KnownDump::Status::Ideal}}},
        {"thomson.to8_basic8_3",
         "TO8 BASIC bank 3",
         false,
         {{"3208e0d7d90241a327ed24e4921303f16e167bd5", 16384, "to8_basic8-3.rom", KnownDump::Status::Ideal}}},
        {"thomson.to8_to8_0",
         "TO8 monitor bank 0",
         false,
         {{"0a4952f0ca002d82ac83755e1f694d56399413b2", 8192, "to8_to8-0.rom", KnownDump::Status::Ideal}}},
        {"thomson.to8_to8_1",
         "TO8 monitor bank 1",
         false,
         {{"a4a55a6e2c74bca15951158c5164970e922fc1c1", 8192, "to8_to8-1.rom", KnownDump::Status::Ideal}}},
        {"thomson.to8_to8d_to8d_0",
         "TO8D monitor bank 0",
         false,
         {{"6705100cd337fffb26ce999302b55fb71557b128", 8192, "to8_to8d_to8d-0.rom", KnownDump::Status::Ideal}}},
        {"thomson.to8_to8d_to8d_1",
         "TO8D monitor bank 1",
         false,
         {{"8521613ac00e04dd94b69e771aeaefbf4fe97bf7", 8192, "to8_to8d_to8d-1.rom", KnownDump::Status::Ideal}}},
        {"thomson.to9p_basicp_0",
         "TO9+ BASIC bank 0",
         false,
         {{"281e535ed9b0f76e620253e9103292b8ff623d02", 16384, "to9p_basicp-0.rom", KnownDump::Status::Ideal}}},
        {"thomson.to9p_basicp_1",
         "TO9+ BASIC bank 1",
         false,
         {{"ca8941a10db6cc069bf84c773f5e7d7d2c18449e", 16384, "to9p_basicp-1.rom", KnownDump::Status::Ideal}}},
        {"thomson.to9p_basicp_2",
         "TO9+ BASIC bank 2",
         false,
         {{"93815ca78d3532192aaa56cbf65b68b0f10f1b8a", 16384, "to9p_basicp-2.rom", KnownDump::Status::Ideal}}},
        {"thomson.to9p_basicp_3",
         "TO9+ BASIC bank 3",
         false,
         {{"b667ad09a1181f65059a2cbb4c95421bc544a334", 16384, "to9p_basicp-3.rom", KnownDump::Status::Ideal}}},
        {"thomson.to9p_to9p_0",
         "TO9+ monitor bank 0",
         false,
         {{"b30e06127d6e99d4ac5a5bb67881df27bbd9a7e5", 8192, "to9p_to9p-0.rom", KnownDump::Status::Ideal}}},
        {"thomson.to9p_to9p_1",
         "TO9+ monitor bank 1",
         false,
         {{"7eacbd796e76bc72b872f9700c9b90414899ea0f", 8192, "to9p_to9p-1.rom", KnownDump::Status::Ideal}}},
        {"thomson.to9_basic9_0",
         "TO9 BASIC bank 0",
         false,
         {{"4b2a8b30cf437858ce978ba7b0dfa2bbd57eb38a", 16384, "to9_basic9-0.rom", KnownDump::Status::Ideal}}},
        {"thomson.to9_basic9_1",
         "TO9 BASIC bank 1",
         false,
         {{"5e58a29c2d117fcdb1f5e7ca31dbfffa0f9218f2", 16384, "to9_basic9-1.rom", KnownDump::Status::Ideal}}},
        {"thomson.to9_basic9_2",
         "TO9 BASIC bank 2",
         false,
         {{"93815ca78d3532192aaa56cbf65b68b0f10f1b8a", 16384, "to9_basic9-2.rom", KnownDump::Status::Ideal}}},
        {"thomson.to9_basic9_3",
         "TO9 BASIC bank 3",
         false,
         {{"0e832670c185694d9abbcebcc3ad90e94eed585d", 16384, "to9_basic9-3.rom", KnownDump::Status::Ideal}}},
        {"thomson.to9_soft9_0a",
         "TO9 software bank 4",
         false,
         {{"f32fc39b95890c00571e9f3fbcc2d8e0596fc4a1", 16384, "to9_soft9-0a.rom", KnownDump::Status::Ideal}}},
        {"thomson.to9_soft9_0b",
         "TO9 software bank 6",
         false,
         {{"f3604e500329ec0489b05dbab05530322e9463c5", 16384, "to9_soft9-0b.rom", KnownDump::Status::Ideal}}},
        {"thomson.to9_soft9_1a",
         "TO9 software bank 5",
         false,
         {{"b97e6b7389398e5706624973c11ee7ddba323ce1", 16384, "to9_soft9-1a.rom", KnownDump::Status::Ideal}}},
        {"thomson.to9_soft9_1b",
         "TO9 software bank 7",
         false,
         {{"0d8e3f1ca347026e906c3d00a0371e8238c44a60", 16384, "to9_soft9-1b.rom", KnownDump::Status::Ideal}}},
        {"thomson.to9_to9",
         "TO9 monitor bank 0",
         false,
         {{"9e99e6ae0285950f007b19161de642a4031fe46e", 8192, "to9_to9.rom", KnownDump::Status::Ideal}}},
        {"thomson.cd351_0",
         "CD 90-351 bank 0",
         false,
         {{"bab5395ed8bc7c06f9897897f836054e6546e8e8", 1984, "cd90_351_cd-351-0.rom", KnownDump::Status::Ideal}}},
        {"thomson.cd351_1",
         "CD 90-351 bank 1",
         false,
         {{"dcf992c96e7556b2faee6bacd3f744e56998e6ea", 1984, "cd90_351_cd-351-1.rom", KnownDump::Status::Ideal}}},
        {"thomson.cd351_2",
         "CD 90-351 bank 2",
         false,
         {{"179e10107d5be91e684069dee80f94847b83201f", 1984, "cd90_351_cd-351-2.rom", KnownDump::Status::Ideal}}},
        {"thomson.cd351_3",
         "CD 90-351 bank 3",
         false,
         {{"7118636fb5c597c78c2fce17b02aed5e4ba38635", 1984, "cd90_351_cd-351-3.rom", KnownDump::Status::Ideal}}},
        {"thomson.cd90",
         "CD 90-640",
         false,
         {{"5c72566c22d8160ef0c75959e1863a1309bbbe49", 1984, "cd90_640_cd90-640.rom", KnownDump::Status::Ideal}}},

    };
    return images;
  }
  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Thomson>(params);
  }
  std::map<std::string, std::string> default_bindings() const override { return thomson::Keyboard::bindings(); }
};
} // namespace

const emu::CoreFactory& thomson_factory() {
  static const ThomsonFactory factory;
  return factory;
}
} // namespace vitrine::cores
