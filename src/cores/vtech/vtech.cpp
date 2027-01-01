// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0
//               src/mame/vtech/vtech1.cpp (the models, memory maps, latch, keyboard read, video wiring and .vz loader)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later.

// The VTech Laser 110/200/210/310 and Dick Smith VZ-200/VZ-300 (docs/vtech.md). The machine is in machine.h; this
// is the core around it: the settings, the controller, the firmware, the media and the debug services.

#include "cores/vtech/vtech.h"

#include "common/hash.h"
#include "cores/vtech/keyboard.h"
#include "cores/vtech/machine.h"
#include "cores/vtech/tape.h"
#include "devices/cpu/z80/z80_disassembler.h"
#include "devices/cpu/z80/z80_trace.h"
#include "devices/storage/program/vz/vz.h"
#include "devices/storage/tape/formats/tape_formats.h"
#include "devices/video/tv_decoder/tv_decoder.h"
#include "emu/media_queue.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace vitrine::cores {

namespace {

using namespace vitrine::emu;
using vtech::Model;

constexpr std::array<const char*, 9> kTapeControls = {"Play Tape",       "Stop Tape",        "RTZ Tape",
                                                      "Record Tape",     "Insert Next Tape", "Insert Previous Tape",
                                                      "Next Tape Block", "Prev Tape Block",  "Get Tape Status"};

const SettingsSchema& sync_schema_instance() {
  static const SettingsSchema schema = [] {
    SettingsSchema s;
    s.add_enum("model", "Model",
               "The machine to emulate. The Laser 200 and the Dick Smith VZ-200 (Oceania) are the default; the Laser "
               "110 is its monochrome predecessor; the Laser 210 adds 6K of RAM; the Laser 310/VZ-300 has a 16K ROM, "
               "16K of RAM and the VZ-300's PAL crystal.",
               "Laser200",
               {{"Laser110", "Laser 110"},
                {"Laser200", "Laser 200"},
                {"Laser210", "Laser 210"},
                {"VZ200", "VZ-200 (Dick Smith, Oceania)"},
                {"Laser310", "Laser 310 / VZ-300"}});
    s.add_enum("memexp", "Memory expansion",
               "The module in the 44-pin expansion slot: none, the 16K module for this machine, or the 64K module "
               "with its 16K fixed and 16K banked windows (I/O port &70 picks the bank).",
               "None", {{"None", "None"}, {"16K", "16K"}, {"64K", "64K (banked)"}});
    s.add_enum("rom", "Laser 310 ROM",
               "The Laser 310's BASIC: version 2.0 as shipped, or the 2.1 hack that fixes some of it.",
               "V20", {{"V20", "BASIC V2.0"}, {"V21", "BASIC V2.1 (hack)"}});
    s.add_bool("joystick", "Joystick interface",
               "The Laser JS 20 / Dick Smith X-7315 joystick interface in the I/O slot: two joysticks read at ports "
               "&20-&2F.",
               false);
    s.add_bool("disk", "Disk controller",
               "The Laser DD 20 / Dick Smith X-7304 disk controller: its VZ DOS ROM at &4000 and its controller at "
               "ports &10-&13, with two drives.",
               false);
    return s;
  }();
  return schema;
}

const SettingsSchema& settings_schema_instance() {
  static const SettingsSchema schema = [] {
    SettingsSchema s;
    s.add_int("volume", "Volume", "The speaker's volume.", 75, 0, 100);
    s.add_enum("signal", "Picture",
               "How the MC6847 picture reaches the screen: clean, or through a composite PAL television decoder.",
               "Clean", {{"Clean", "Clean"}, {"Composite", "Composite"}});
    return s;
  }();
  return schema;
}

Model model_of(const std::string& value) {
  if (value == "Laser110") return Model::Laser110;
  if (value == "Laser210") return Model::Laser210;
  if (value == "VZ200") return Model::VZ200;
  if (value == "Laser310") return Model::Laser310;
  return Model::Laser200;
}

std::string hex(std::uint64_t value, int digits) {
  char buf[24];
  std::snprintf(buf, sizeof buf, "%0*llX", digits, static_cast<unsigned long long>(value));
  return buf;
}

std::string lower_ext(const std::string& name) {
  const auto dot = name.find_last_of('.');
  std::string ext = dot == std::string::npos ? std::string() : name.substr(dot + 1);
  for (auto& c : ext) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return ext;
}

class VTech final : public Core,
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
  explicit VTech(const CoreCreateParams& params) : controller_def_("VTech Controller") {
    const auto& sync = params.sync_settings;
    model_ = model_of(sync.get_string("model"));
    const auto firmware = [&](std::string_view id, const char* what) {
      auto rom = params.firmware ? params.firmware(id) : std::nullopt;
      if (!rom) {
        throw std::runtime_error(std::string("The ") + what + " is missing (" + std::string(id) +
                                 "): see the firmware manager.");
      }
      return std::move(*rom);
    };
    vtech::Config config;
    config.model = model_;
    switch (model_) {
    case Model::Laser110:
      config.rom = firmware("vtech.laser110_u09", "Laser 110 BASIC ROM (low)");
      append_rom(config.rom, firmware("vtech.laser110_u10", "Laser 110 BASIC ROM (high)"));
      break;
    case Model::Laser210:
      config.rom = firmware("vtech.laser210_u09", "Laser 210 BASIC ROM (low)");
      append_rom(config.rom, firmware("vtech.laser210_u10", "Laser 210 BASIC ROM (high)"));
      break;
    case Model::VZ200:
      // MAME's VZ-200: the Enhanced BASIC V1.01 at &0000 with BASIC V2.0's second half at &2000.
      config.rom = firmware("vtech.vz200_u9", "VZ-200 Enhanced BASIC ROM");
      config.rom.resize(0x2000, 0xFF);
      append_rom(config.rom, firmware("vtech.laser210_u10", "VZ-200 BASIC ROM (high)"));
      break;
    case Model::Laser310:
      config.rom = sync.get_string("rom") == "V21" ? firmware("vtech.laser310_v21", "Laser 310 BASIC V2.1 ROM")
                                                   : firmware("vtech.laser310_v20", "Laser 310 BASIC V2.0 ROM");
      break;
    default:
      config.rom = firmware("vtech.laser200_u09", "Laser 200 BASIC ROM (low)");
      append_rom(config.rom, firmware("vtech.laser200_u10", "Laser 200 BASIC ROM (high)"));
      break;
    }
    config.rom.resize(0x4000, 0xFF);
    const auto memexp = sync.get_string("memexp");
    config.memexp = memexp == "16K" ? vtech::MemExp::K16 : memexp == "64K" ? vtech::MemExp::K64 : vtech::MemExp::None;
    config.joystick = sync.get_bool("joystick");
    config.disk = sync.get_bool("disk");
    if (config.disk) {
      config.disk_rom = firmware("vtech.vzdos", "VZ DOS ROM");
      config.disk_rom.resize(0x2000, 0xFF);
    }
    machine_ = std::make_unique<vtech::Machine>(config);
    build_controller();
    tape_slot_ = media_slots_.size();
    media_slots_.push_back({"tape", "Tape", {"cas", "cvz", "wav", "csw"}});
    snapshot_slot_ = media_slots_.size();
    media_slots_.push_back({"snapshot", "Snapshot (.vz)", {"vz"}, false});
    if (machine_->config().disk) {
      for (int d = 0; d < vtech::Disk::kDrives; ++d) {
        drive_slot_[static_cast<std::size_t>(d)] = media_slots_.size();
        media_slots_.push_back({d == 0 ? "drive_1" : "drive_2", d == 0 ? "Drive 1" : "Drive 2", {"dsk", "dvz"}});
      }
    }
    put_settings(params.settings);
  }

  [[nodiscard]] const ControllerDefinition& controller() const override { return controller_def_; }

  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    poll_input(input);
    auto& m = *machine_;
    m.input_read = false;
    m.execute_frame(flags.render_video);
    if (composite_ && flags.render_video) {
      decode_composite();
    }
    audio_ = m.end_audio_frame();
    if (!flags.render_audio) {
      audio_ = {};
    }
    ++counters_.frame;
    counters_.is_lag = !m.input_read;
    if (counters_.is_lag) {
      ++counters_.lag_count;
    }
    return {counters_.is_lag, static_cast<std::uint64_t>(m.last_frame_cycles())};
  }

  [[nodiscard]] VideoView video() const override {
    const auto& picture = composite_ ? decoded_ : machine_->picture();
    return {picture.data(), vtech::Machine::kPictureWidth, vtech::Machine::kPictureHeight,
            vtech::Machine::kPictureWidth, 747, 2 * vtech::Machine::kPictureHeight, 1};
  }
  [[nodiscard]] AudioView audio() const override { return {audio_}; }
  [[nodiscard]] Rational refresh_rate() const override {
    return Rational{static_cast<std::uint64_t>(machine_->tick_hz()),
                    static_cast<std::uint64_t>(vtech::Machine::kFrameTicks)};
  }
  [[nodiscard]] FrameCounters counters() const override { return counters_; }
  void reset_counters() override { counters_ = {}; }

  void put_settings(const SettingsValues& s) override {
    volume_ = static_cast<int>(s.get_int("volume"));
    machine_->set_volume(volume_);
    composite_ = s.get_string("signal") == "Composite";
    devices::TvDecoder::Params p;
    p.standard = devices::TvDecoder::Standard::Pal;
    p.input = devices::TvDecoder::Input::Composite;
    p.subcarrier_num = 29;
    p.subcarrier_den = 93;
    p.pixel_hz = static_cast<double>(machine_->tick_hz());
    p.luma_hz = 3'000'000.0;
    p.chroma_hz = 800'000.0;
    p.chroma_scale = 1.0f;
    decoder_.set_params(p);
    if (composite_) {
      decode_composite();
    }
  }

  void sync_state(StateArchive& ar) override {
    ar.section("vtech", 1, [&] {
      ar.section("counters", 1, [&] {
        ar.sync("frame", counters_.frame);
        ar.sync("lag_count", counters_.lag_count);
        ar.sync("is_lag", counters_.is_lag);
      });
      ar.sync_array("held", std::span(held_));
      ar.sync("snapshot_name", snapshot_name_);
      ar.section("media", 1, [&] {
        tapes_.sync_state(ar, "vtech/tape");
        if (ar.is_reading() && tapes_.current() != in_deck_) {
          load_tape();
        }
        for (std::size_t d = 0; d < disks_.size(); ++d) {
          disks_[d].sync_state(ar, "vtech/disk" + std::to_string(d));
          if (ar.is_reading() && disks_[d].current() != in_drive_[d]) {
            load_drive(d);
          }
        }
        for (auto& queue : disks_) {
          for (auto& entry : queue.entries()) {
            entry.value->sync_writes(ar);
          }
        }
      });
      machine_->sync_state(ar);
    });
  }

protected:
  [[nodiscard]] void* query_service(ServiceId id) override {
    switch (id) {
    case ServiceId::MemoryDomains: return static_cast<MemoryDomains*>(this);
    case ServiceId::MediaBay: return static_cast<MediaBay*>(this);
    case ServiceId::TapeDeck: return static_cast<TapeDeckStatus*>(this);
    case ServiceId::DriveLight: return static_cast<DriveLight*>(this);
    case ServiceId::DriveActivity: return machine_->config().disk ? static_cast<DriveActivity*>(this) : nullptr;
    case ServiceId::DiskInfo: return machine_->config().disk ? static_cast<DiskInfo*>(this) : nullptr;
    case ServiceId::OnScreenKeyboard: return static_cast<OnScreenKeyboard*>(this);
    case ServiceId::Debuggable: return static_cast<Debuggable*>(this);
    case ServiceId::Disassembler: return static_cast<Disassembler*>(this);
    case ServiceId::Tracer: return static_cast<Tracer*>(this);
    case ServiceId::ExecHooks: return static_cast<ExecHooks*>(this);
    default: return nullptr;
    }
  }

private:
  void decode_composite() {
    constexpr int kWidth = vtech::Machine::kPictureWidth;
    constexpr int kHeight = vtech::Machine::kPictureHeight;
    const auto& colours = machine_->picture_colours();
    std::array<std::array<float, 3>, 16> yuv{};
    for (int i = 0; i < 16; ++i) {
      const auto e = machine_->ybr(i);
      yuv[static_cast<std::size_t>(i)] =
          std::array<float, 3>{e.y, 0.493111f * e.b_y / 1.772f, 0.877283f * e.r_y / 1.402f};
    }
    const auto n = static_cast<std::size_t>(kWidth) * kHeight;
    for (std::size_t i = 0; i < n; ++i) {
      const auto& v = yuv[colours[i] & 0x0Fu];
      sig_y_[i] = v[0];
      sig_u_[i] = v[1];
      sig_v_[i] = v[2];
    }
    const auto& p = decoder_.params();
    const double ratio = static_cast<double>(p.subcarrier_num) / p.subcarrier_den;
    const double per_line = std::fmod(static_cast<double>(vtech::Machine::kLineTicks) * ratio, 1.0);
    const double phase0 = std::fmod(static_cast<double>(machine_->ticks()) * ratio, 1.0);
    decoder_.decode(sig_y_.data(), sig_u_.data(), sig_v_.data(), kWidth, kHeight, kWidth, phase0, per_line,
                    (counters_.frame & 1) != 0, decoded_.data(), kWidth);
  }

  void append_rom(std::vector<std::uint8_t>& rom, std::vector<std::uint8_t> high) {
    high.resize(0x2000, 0xFF);
    rom.resize(0x2000, 0xFF);
    rom.insert(rom.end(), high.begin(), high.end());
  }

  void build_controller() {
    for (const auto& key : vtech::keys()) {
      key_buttons_.push_back({controller_def_.add_button(key.control, "Keyboard"), key.row, key.column});
    }
    if (machine_->config().joystick) {
      for (int p = 0; p < 2; ++p) {
        const std::string name = "P" + std::to_string(p + 1) + " ";
        const std::string category = p == 0 ? "Joystick 1" : "Joystick 2";
        for (const char* direction : {"Up", "Down", "Left", "Right", "Fire", "Fire 2"}) {
          joy_buttons_[static_cast<std::size_t>(p)].push_back(controller_def_.add_button(name + direction, category));
        }
      }
    }
    btn_reset_ = controller_def_.add_button("Reset", "Power");
    btn_power_ = controller_def_.add_button("Power", "Power");
    for (const char* control : kTapeControls) {
      tape_buttons_.push_back(controller_def_.add_button(control, "Cassette"));
    }
  }

  void poll_input(const InputFrame& input) {
    auto& m = *machine_;
    const bool power = input.pressed(btn_power_);
    if (power && !held_[0]) {
      m.power_on();
    }
    held_[0] = power;
    const bool reset = input.pressed(btn_reset_);
    if (reset && !held_[1]) {
      m.reset_button();
    }
    held_[1] = reset;
    for (std::size_t t = 0; t < tape_buttons_.size(); ++t) {
      const bool down = input.pressed(tape_buttons_[t]);
      const bool fresh = down && !held_[2 + t];
      held_[2 + t] = down;
      if (!fresh) continue;
      switch (t) {
      case 0: m.deck.play(); break;
      case 1: m.deck.stop(); break;
      case 2: m.deck.rewind(); break;
      case 3: m.deck.record(); break;
      case 4:
      case 5:
        if (const auto n = tapes_.neighbour(t == 4)) {
          select(tape_slot_, *n);
        }
        break;
      case 6: m.deck.skip_block(true); break;
      case 7: m.deck.skip_block(false); break;
      default: break;
      }
    }
    m.clear_keys();
    for (const auto& key : key_buttons_) {
      if (input.pressed(key.index)) {
        m.set_key(key.row, key.column, true);
      }
    }
    if (machine_->config().joystick) {
      for (std::size_t p = 0; p < 2; ++p) {
        const auto& b = joy_buttons_[p];
        m.set_joystick(static_cast<int>(p), input.pressed(b[0]), input.pressed(b[1]), input.pressed(b[2]),
                       input.pressed(b[3]), input.pressed(b[4]), input.pressed(b[5]));
      }
    }
  }

  void load_tape() {
    in_deck_ = tapes_.current();
    if (const auto* entry = tapes_.current_entry()) {
      machine_->deck.load(entry->value);
    } else {
      machine_->deck.eject();
    }
  }

  void load_drive(std::size_t d) {
    in_drive_[d] = disks_[d].current();
    const auto* entry = disks_[d].current_entry();
    machine_->disk.set_image(static_cast<int>(d), entry != nullptr ? entry->value : nullptr);
  }

  [[nodiscard]] int drive_of(std::size_t slot) const {
    for (int d = 0; d < vtech::Disk::kDrives; ++d) {
      if (drive_slot_[static_cast<std::size_t>(d)] == slot) return d;
    }
    return -1;
  }

  [[nodiscard]] std::span<const MediaSlot> slots() const override { return media_slots_; }

  std::size_t add(std::size_t slot, std::vector<std::uint8_t> image, std::string name) override {
    const auto hash = fnv1a64(std::as_bytes(std::span(image)));
    if (slot == snapshot_slot_) {
      load_snapshot(image, name);
      snapshot_name_ = name;
      return 0;
    }
    if (const int d = drive_of(slot); d >= 0) {
      auto disk = std::make_shared<vtech::DiskImage>(vtech::DiskImage::from_dsk(image));
      const auto index = disks_[static_cast<std::size_t>(d)].add(std::move(name), hash, std::move(disk));
      if (!disks_[static_cast<std::size_t>(d)].current()) select(slot, index);
      return index;
    }
    if (slot != tape_slot_) {
      throw std::out_of_range("no such media slot");
    }
    std::vector<devices::TapeBlock> blocks;
    try {
      const auto ext = lower_ext(name);
      if (ext == "cas" || ext == "cvz" || vtech::is_cvz(image)) {
        blocks = vtech::read_vtech_tape(image, name);
      } else {
        blocks = devices::read_tape(image);
      }
    } catch (const devices::TapeFormatError& e) {
      throw std::runtime_error(e.what());
    }
    const auto index = tapes_.add(std::move(name), hash, std::move(blocks));
    if (!tapes_.current()) select(slot, index);
    return index;
  }

  void select(std::size_t slot, std::optional<std::size_t> index) override {
    if (slot == snapshot_slot_) {
      if (!index) snapshot_name_.clear();
      return;
    }
    if (slot == tape_slot_) {
      tapes_.set_current(index);
      load_tape();
      return;
    }
    if (const int d = drive_of(slot); d >= 0) {
      disks_[static_cast<std::size_t>(d)].set_current(index);
      load_drive(static_cast<std::size_t>(d));
    }
  }

  void remove(std::size_t slot, std::size_t index) override {
    if (slot == snapshot_slot_) {
      snapshot_name_.clear();
      return;
    }
    if (const int d = drive_of(slot); d >= 0) {
      auto& queue = disks_[static_cast<std::size_t>(d)];
      if (queue.current() == index) select(slot, std::nullopt);
      queue.remove(index);
      in_drive_[static_cast<std::size_t>(d)] = queue.current();
      return;
    }
    if (slot != tape_slot_) return;
    if (tapes_.current() == index) select(slot, std::nullopt);
    tapes_.remove(index);
    in_deck_ = tapes_.current();
  }

  [[nodiscard]] std::vector<std::string> queue(std::size_t slot) const override {
    if (slot == snapshot_slot_) {
      return snapshot_name_.empty() ? std::vector<std::string>{} : std::vector<std::string>{snapshot_name_};
    }
    if (const int d = drive_of(slot); d >= 0) return disks_[static_cast<std::size_t>(d)].names();
    return slot == tape_slot_ ? tapes_.names() : std::vector<std::string>{};
  }
  [[nodiscard]] std::optional<std::size_t> current(std::size_t slot) const override {
    if (slot == snapshot_slot_) return snapshot_name_.empty() ? std::nullopt : std::optional<std::size_t>(0);
    if (const int d = drive_of(slot); d >= 0) return disks_[static_cast<std::size_t>(d)].current();
    return slot == tape_slot_ ? tapes_.current() : std::nullopt;
  }
  [[nodiscard]] std::optional<bool> write_protected(std::size_t slot) const override {
    const int d = drive_of(slot);
    const auto* entry = d >= 0 ? disks_[static_cast<std::size_t>(d)].current_entry() : nullptr;
    return entry != nullptr ? std::optional<bool>(entry->value->write_protected) : std::nullopt;
  }
  bool set_write_protected(std::size_t slot, bool on) override {
    const int d = drive_of(slot);
    const auto* entry = d >= 0 ? disks_[static_cast<std::size_t>(d)].current_entry() : nullptr;
    if (entry == nullptr) return false;
    entry->value->write_protected = on;
    return true;
  }
  [[nodiscard]] std::optional<Written> written(std::size_t slot, std::size_t index) const override {
    if (const int d = drive_of(slot); d >= 0) {
      const auto& queue = disks_[static_cast<std::size_t>(d)];
      if (index >= queue.entries().size() || queue.entries()[index].value == nullptr ||
          !queue.entries()[index].value->has_writes()) {
        return std::nullopt;
      }
      return Written{queue.entries()[index].value->to_dsk(), "dsk"};
    }
    if (slot == tape_slot_) {
      if (tapes_.current() != index || !machine_->deck.has_recordings()) return std::nullopt;
      return Written{devices::write_csw(machine_->deck.blocks()), "csw"};
    }
    return std::nullopt;
  }
  bool seek(std::size_t slot, std::size_t position) override {
    if (slot != tape_slot_ || position >= machine_->deck.blocks().size()) return false;
    machine_->deck.set_current_block(static_cast<int>(position));
    return true;
  }
  [[nodiscard]] std::optional<std::size_t> position(std::size_t slot) const override {
    return slot == tape_slot_ && machine_->deck.loaded()
               ? std::optional<std::size_t>(static_cast<std::size_t>(machine_->deck.current_block()))
               : std::nullopt;
  }

  // ---- a .vz snapshot (MAME's quickload) ----
  void load_snapshot(std::span<const std::uint8_t> image, const std::string& name) {
    const auto program = devices::read_vz(image, name);
    const auto start = program.start;
    const auto size = program.data.size();
    for (std::size_t i = 0; i < size; ++i) {
      const auto address = static_cast<std::uint16_t>(start + i);
      machine_->poke_ram(address, program.data[i]);
      if (machine_->peek(address) != program.data[i]) {
        throw std::runtime_error(name + " needs more RAM at &" + hex(address, 4) +
                                 ": fit a memory expansion for this machine");
      }
    }
    const auto end = static_cast<std::uint16_t>(start + size);
    const auto poke_word = [&](std::uint16_t address, std::uint16_t value) {
      machine_->poke_ram(address, static_cast<std::uint8_t>(value & 0xFF));
      machine_->poke_ram(static_cast<std::uint16_t>(address + 1), static_cast<std::uint8_t>(value >> 8));
    };
    if (program.basic) {
      // BASIC: point the program and variable tables at the snapshot's program.
      poke_word(0x78A4, start);
      poke_word(0x78F9, end);
      poke_word(0x78FB, end);
      poke_word(0x78FD, end);
    } else {
      // Machine code: the USR address, and start it.
      poke_word(0x788E, start);
      machine_->cpu.RegPC = start;
    }
  }

  // ---- TapeDeckStatus ----

  [[nodiscard]] std::size_t media_slot() const override { return tape_slot_; }
  [[nodiscard]] bool loaded() const override { return machine_->deck.loaded(); }
  [[nodiscard]] bool playing() const override { return machine_->deck.playing(); }
  [[nodiscard]] int current_block() const override { return machine_->deck.current_block(); }
  [[nodiscard]] std::vector<std::string> blocks() const override {
    std::vector<std::string> out;
    for (const auto& block : machine_->deck.blocks()) {
      std::string name = devices::tape_block_type_name(block.type);
      for (const auto& [kind, value] : block.info) {
        if (kind == devices::TapeInfo::Program) name += ": " + value;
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
    return {"Play Tape", "Stop Tape", "RTZ Tape", "Next Tape Block", "Prev Tape Block", "Record Tape"};
  }
  [[nodiscard]] bool tape_recording() const override { return machine_->deck.recording(); }
  [[nodiscard]] std::optional<BlankTape> blank_tape() const override {
    return BlankTape{devices::write_csw({}), "csw"};
  }

  // ---- DriveLight ----

  [[nodiscard]] bool disk_motor() const { return machine_->disk.motor(0) || machine_->disk.motor(1); }
  [[nodiscard]] bool light_on() const override { return machine_->tape_motor() || disk_motor(); }
  [[nodiscard]] std::string light_label() const override { return disk_motor() ? "Disk" : "Tape"; }

  // ---- DriveActivity and DiskInfo ----

  [[nodiscard]] std::vector<DriveActivity::Drive> drives() const override {
    std::vector<DriveActivity::Drive> out;
    for (int d = 0; d < vtech::Disk::kDrives; ++d) {
      DriveActivity::Drive drive;
      drive.kind = "5.25inch";
      drive.motor = machine_->disk.motor(d);
      drive.disk = machine_->disk.has_drive(d);
      drive.steps = machine_->disk.steps(d);
      drive.step_ms = 6;
      out.push_back(drive);
    }
    return out;
  }
  [[nodiscard]] int disk_drives() const override { return vtech::Disk::kDrives; }
  [[nodiscard]] DiskInfo::Live disk_live(int drive) const override {
    return {machine_->disk.cylinder(drive), machine_->disk.motor(drive)};
  }
  [[nodiscard]] std::optional<DiskInfo::Report> disk_report(int drive) const override {
    if (!machine_->disk.has_drive(drive)) return std::nullopt;
    DiskInfo::Report report;
    report.name = "VZ DOS disk";
    report.cylinders = vtech::DiskImage::kTracks;
    report.sides = 1;
    report.layout = "16 sectors of 128 bytes";
    report.filesystem = "VZ DOS";
    return report;
  }

  // ---- OnScreenKeyboard ----

  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return vtech::keyboard_rows(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"vtech"}; }

  // ---- Debuggable, Disassembler, Tracer and ExecHooks ----

  [[nodiscard]] std::vector<RegisterValue> registers() const override {
    const auto& c = machine_->cpu;
    using C = vtech::Cpu;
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
            {"R", c.Regs[C::R], 8},
            {"Latch", machine_->latch_value(), 8},
            {"Bank", machine_->bank(), 8}};
  }
  bool set_register(std::string_view name, std::uint64_t value) override {
    auto& c = machine_->cpu;
    using C = vtech::Cpu;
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
  [[nodiscard]] std::uint64_t total_cycles() const override { return static_cast<std::uint64_t>(machine_->cycles()); }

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
        if (trace_sink_) trace_sink_({event, {}});
        interrupt_taken_ = true;
        return;
      }
      const auto pc = machine_->cpu.reg16(vtech::Cpu::PCl, vtech::Cpu::PCh);
      if (trace_sink_) {
        trace_sink_({devices::z80_trace_disassembly(pc, peek()), devices::z80_trace_registers(machine_->cpu)});
      }
      if (exec_hook_) exec_hook_(pc);
      if (step_hook_) {
        step_hook_({pc, machine_->cpu.reg16(vtech::Cpu::SPl, vtech::Cpu::SPh), interrupt_taken_});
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
      ram_domain_.rebind(machine_->base_ram());
      expansion_domain_.rebind(machine_->expansion_ram());
      vram_domain_.rebind(machine_->video_ram());
      rom_domain_.rebind(std::span(const_cast<std::vector<std::uint8_t>&>(machine_->config().rom)));
      domain_ptrs_ = {&ram_domain_, &expansion_domain_, &vram_domain_, &bus_domain_, &rom_domain_};
      if (machine_->expansion_ram().empty()) {
        domain_ptrs_.erase(domain_ptrs_.begin() + 1);
      }
    }
    return domain_ptrs_;
  }
  [[nodiscard]] MemoryDomain* main_memory() override { return domains()[0]; }

  class BusDomain final : public MemoryDomain {
  public:
    explicit BusDomain(const std::unique_ptr<vtech::Machine>& machine) : machine_(machine) {}
    [[nodiscard]] std::string_view name() const override { return "System Bus"; }
    [[nodiscard]] std::uint64_t size() const override { return 0x10000; }
    [[nodiscard]] std::uint8_t peek(std::uint64_t address) const override {
      return machine_->peek(static_cast<std::uint16_t>(address));
    }
    void poke(std::uint64_t address, std::uint8_t value) override {
      machine_->poke_ram(static_cast<std::uint16_t>(address), value);
    }

  private:
    const std::unique_ptr<vtech::Machine>& machine_;
  };

  std::unique_ptr<vtech::Machine> machine_;
  Model model_ = Model::Laser200;
  int volume_ = 75;
  bool composite_ = false;
  devices::TvDecoder decoder_;
  std::vector<float> sig_y_ = std::vector<float>(static_cast<std::size_t>(vtech::Machine::kPictureWidth) *
                                                 vtech::Machine::kPictureHeight),
                     sig_u_ = sig_y_, sig_v_ = sig_y_;
  std::vector<std::uint32_t> decoded_ = std::vector<std::uint32_t>(
      static_cast<std::size_t>(vtech::Machine::kPictureWidth) * vtech::Machine::kPictureHeight, 0xFF000000u);
  FrameCounters counters_;
  std::span<const std::int16_t> audio_;

  ControllerDefinition controller_def_;
  struct KeyButton {
    std::size_t index;
    int row, column;
  };
  std::vector<KeyButton> key_buttons_;
  std::array<std::vector<std::size_t>, 2> joy_buttons_;
  std::size_t btn_reset_ = 0, btn_power_ = 0;
  std::array<bool, 11> held_{};

  std::vector<std::size_t> tape_buttons_;
  std::vector<MediaSlot> media_slots_;
  std::size_t tape_slot_ = 0, snapshot_slot_ = 0;
  MediaQueue<std::vector<devices::TapeBlock>> tapes_;
  std::optional<std::size_t> in_deck_;
  std::string snapshot_name_;
  std::array<std::size_t, 2> drive_slot_{~std::size_t{0}, ~std::size_t{0}};
  std::array<MediaQueue<std::shared_ptr<vtech::DiskImage>>, 2> disks_;
  std::array<std::optional<std::size_t>, 2> in_drive_;

  std::function<void(const TraceLine&)> trace_sink_;
  std::function<void(std::uint64_t)> exec_hook_;
  std::function<void(const Step&)> step_hook_;
  std::function<void(std::uint64_t, std::uint8_t)> port_write_hook_;
  std::function<void(std::uint64_t, bool)> ram_access_hook_;
  bool interrupt_taken_ = false;

  ByteSpanDomain ram_domain_{"RAM", {}};
  ByteSpanDomain expansion_domain_{"Expansion RAM", {}};
  ByteSpanDomain vram_domain_{"Video RAM", {}};
  ByteSpanDomain rom_domain_{"BASIC ROM", {}, false};
  BusDomain bus_domain_{machine_};
  std::vector<MemoryDomain*> domain_ptrs_;
};

class VTechFactory final : public CoreFactory {
public:
  // The machine's presets (docs/machine-configuration.md): each model, then its common expansions.
  [[nodiscard]] std::vector<emu::MachinePreset> presets() const override {
    auto presets = emu::model_presets(sync_schema(), "model", "");
    presets.push_back(
        {"vz200-16k",
         "VZ-200 with the 16K module",
         "The Dick Smith VZ-200 with the 16K memory module.",
         {{"model", emu::SettingValue(std::string("VZ200"))}, {"memexp", emu::SettingValue(std::string("16K"))}}});
    presets.push_back({"laser310-disk",
                       "Laser 310 with the disk controller",
                       "The Laser 310 / VZ-300 with the disk controller.",
                       {{"model", emu::SettingValue(std::string("Laser310"))}, {"disk", emu::SettingValue(true)}}});
    return presets;
  }

  [[nodiscard]] const CoreInfo& info() const override {
    static const CoreInfo kInfo{"vtech",
                                "VTech",
                                "VTech Laser 200",
                                "VTech Laser 200 / VZ200",
                                "Vitrine contributors",
                                "The VTech Laser 110/200/210/310 and the Dick Smith VZ-200/VZ200 and VZ-300: Z80 machines with "
                                "the MC6847 video display generator, tape, .vz snapshots and VZ DOS disks.",
                                "VTech", 1983};
    return kInfo;
  }
  [[nodiscard]] std::span<const vitrine::emu::ModelParts> parts() const override {
    static constexpr vitrine::emu::ModelParts kParts[] = {
        {"", "Zilog Z80A, 3.58 MHz", "Motorola MC6847", "beeper", "8K", "cassette, 5.25-inch disk"},
        {"Laser110", "", "", "", "4K", ""},
        {"Laser310", "", "", "", "18K", ""},
    };
    return kParts;
  }
  [[nodiscard]] const SettingsSchema& sync_schema() const override { return sync_schema_instance(); }
  [[nodiscard]] const SettingsSchema& settings_schema() const override { return settings_schema_instance(); }
  [[nodiscard]] std::span<const FirmwareRequirement> firmware() const override {
    using S = KnownDump::Status;
    static const std::vector<FirmwareRequirement> kFirmware = {
        {"vtech.laser200_u09", "Laser 200/VZ-200 BASIC ROM (low 8K)", true,
         {{"6aed8872a0818be8e1b08ecdfd92acbe57a3c96d", 8192, "laser200_vtechv12.u09", S::Ideal}}},
        {"vtech.laser200_u10", "Laser 200/VZ-200 BASIC ROM (high 8K)", true,
         {{"9d8fb3d24f3d4175b485cf081a2d5b98158ab2fb", 8192, "laser200_vtechv12.u10", S::Ideal}}},
        {"vtech.laser110_u09", "Laser 110 BASIC ROM (low 8K)", false,
         {{"6aed8872a0818be8e1b08ecdfd92acbe57a3c96d", 8192, "laser110_vtechv12.u09", S::Ideal}}},
        {"vtech.laser110_u10", "Laser 110 BASIC ROM (high 8K)", false,
         {{"9d8fb3d24f3d4175b485cf081a2d5b98158ab2fb", 8192, "laser110_vtechv12.u10", S::Ideal}}},
        {"vtech.laser210_u09", "Laser 210/VZ-200 BASIC V2.0 ROM (low 8K)", false,
         {{"6e66a309b8e6dc4f5b0b44e1ba5f680467353d66", 8192, "laser210_vtechv20.u09", S::Ideal}}},
        {"vtech.laser210_u10", "Laser 210/VZ-200 BASIC V2.0 ROM (high 8K)", false,
         {{"8f3c8f24f97ebb98f3c88d4e4ba1f91ffd563440", 8192, "laser210_vtechv20.u10", S::Ideal}}},
        {"vtech.vz200_u9", "VZ-200 Enhanced BASIC V1.01 ROM", false,
         {{"eb3f3c8cf0cfa7acd646e89a90a3edf9e556cab6", 8192, "vz200_vz200_v101.u9", S::Ideal}}},
        {"vtech.laser310_v20", "Laser 310/VZ-300 BASIC V2.0 ROM", false,
         {{"f216c266bc09b0dbdbad720796e5ea9bc7d91e53", 16384, "laser310_vtechv20.u12", S::Ideal}}},
        {"vtech.laser310_v21", "Laser 310/VZ-300 BASIC V2.1 ROM", false,
         {{"5ba14a7a2eedca331b033901080fa5d205e245ea", 16384, "laser310_vtechv21.u12", S::Ideal}}},
        {"vtech.vzdos", "VZ DOS disk controller ROM", false,
         {{"59d1cbcfa6c5e1906a32704fbf0d9670f0d1fd8b", 8192, "vtech_fdc_vzdos.rom", S::Ideal}}},
    };
    return kFirmware;
  }
  [[nodiscard]] std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<VTech>(params);
  }
  [[nodiscard]] std::map<std::string, std::string> default_bindings() const override {
    std::map<std::string, std::string> b{
        {"Key Space", "Space"},
        {"Key Return", "Return"},
        {"Key Ctrl", "Left Control, Right Control"},
        {"Key Shift", "Left Shift, Right Shift"},
        {"Key Semicolon", ";"},
        {"Key Colon", "'"},
        {"Key Comma", ","},
        {"Key Period", "."},
        {"Key Minus", "-"},
        {"P1 Fire", "Pad1 A"},
        {"P2 Fire", "Pad2 A"},
        {"P1 Fire 2", "Pad1 B"},
        {"P2 Fire 2", "Pad2 B"},
    };
    for (int p = 1; p <= 2; ++p) {
      const auto pad = "Pad" + std::to_string(p) + " ";
      const auto name = "P" + std::to_string(p) + " ";
      b[name + "Up"] = pad + "Up, " + pad + "LStickUp";
      b[name + "Down"] = pad + "Down, " + pad + "LStickDown";
      b[name + "Left"] = pad + "Left, " + pad + "LStickLeft";
      b[name + "Right"] = pad + "Right, " + pad + "LStickRight";
    }
    for (char c = '0'; c <= '9'; ++c) b[std::string("Key ") + c] = std::string(1, c);
    for (char c = 'A'; c <= 'Z'; ++c) b[std::string("Key ") + c] = std::string(1, c);
    return b;
  }
};

} // namespace

const emu::CoreFactory& vtech_factory() {
  static const VTechFactory factory;
  return factory;
}

} // namespace vitrine::cores
