// SPDX-License-Identifier: MIT AND GPL-3.0-or-later
// Copyright (c) BizHawk team
// Derived from: BizHawk src/BizHawk.Emulation.Cores/Computers/SinclairSpectrum/ (ZXSpectrum.cs, ZXSpectrum.Controllers.cs,
//               ZXSpectrum.ISettable.cs, ZXSpectrum.IEmulator.cs, ZXSpectrum.IStatable.cs, ZXSpectrum.IMemoryDomains.cs)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#include "cores/zxspectrum/zx_spectrum.h"

#include "common/hash.h"
#include "cores/zxspectrum/machine/spectrum_base.h"
#include "devices/cpu/z80/z80_trace.h"
#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/tape/formats/tape_formats.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <stdexcept>
#include <string>

namespace vitrine::cores {

namespace {

using namespace vitrine::emu;
using zx::MachineType;

struct ModelInfo {
  const char* value;  // ZXHawk's MachineType name, kept for movie and settings compatibility
  const char* label;
  MachineType type;
  const char* firmware;
};

constexpr std::array<ModelInfo, 7> kModels{{
    {"ZXSpectrum16", "ZX Spectrum 16K", MachineType::ZX16, "zx.rom48"},
    {"ZXSpectrum48", "ZX Spectrum 48K / 48K+", MachineType::ZX48, "zx.rom48"},
    {"ZXSpectrum128", "ZX Spectrum 128", MachineType::ZX128, "zx.rom128"},
    {"ZXSpectrum128Plus2", "ZX Spectrum +2", MachineType::ZX128Plus2, "zx.romplus2"},
    {"ZXSpectrum128Plus2a", "ZX Spectrum +2A", MachineType::ZX128Plus2a, "zx.romplus2a"},
    {"ZXSpectrum128Plus3", "ZX Spectrum +3", MachineType::ZX128Plus3, "zx.romplus2a"},
    {"Pentagon128", "Pentagon 128", MachineType::Pentagon128, "zx.rompentagon"},
}};

const ModelInfo& model_info(const std::string& value) {
  for (const auto& m : kModels) {
    if (value == m.value) {
      return m;
    }
  }
  throw std::invalid_argument("unknown Spectrum model " + value);
}

std::vector<SettingOption> joystick_options() {
  return {{"NULL", "None"},
          {"Kempston", "Kempston"},
          {"SinclairLEFT", "Sinclair 1 (keys 1-5)"},
          {"SinclairRIGHT", "Sinclair 2 (keys 6-0)"},
          {"Cursor", "Cursor (keys 5-8, 0)"}};
}

zx::JoystickType joystick_type(const std::string& v) {
  if (v == "Kempston") {
    return zx::JoystickType::Kempston;
  }
  if (v == "SinclairLEFT") {
    return zx::JoystickType::SinclairLeft;
  }
  if (v == "SinclairRIGHT") {
    return zx::JoystickType::SinclairRight;
  }
  if (v == "Cursor") {
    return zx::JoystickType::Cursor;
  }
  return zx::JoystickType::Null;
}

const SettingsSchema& sync_schema_instance() {
  static const SettingsSchema schema = [] {
    SettingsSchema s;
    std::vector<SettingOption> models;
    for (const auto& m : kModels) {
      models.push_back({m.value, m.label});
    }
    s.add_enum("machine", "Spectrum model", "The model of Spectrum to emulate.", "ZXSpectrum48", models);
    s.add_enum("border", "Border type", "How much of the border to show.", "Full",
               {{"Full", "Full"}, {"Medium", "Medium"}, {"Small", "Small"}, {"None", "None"}, {"Widescreen", "Widescreen (no top or bottom)"}});
    s.add_enum("joystick1", "Joystick 1", "The joystick on P1's controls. Each joystick type should be used once.", "Kempston",
               joystick_options());
    s.add_enum("joystick2", "Joystick 2", "The joystick on P2's controls.", "SinclairLEFT", joystick_options());
    s.add_enum("joystick3", "Joystick 3", "The joystick on P3's controls.", "SinclairRIGHT", joystick_options());
    s.add_bool("auto_load_tape", "Auto-load/stop tape",
               "Start the tape when the machine is seen loading, and stop it when it stops.", true);
    s.add_enum("pentagon_drive", "Pentagon disk drive",
               "The Beta 128 drive on the Pentagon. Both spin at 300 rpm; this changes spin-up and stepping.", "Drive35Inch",
               {{"Drive35Inch", "3.5\""}, {"Drive525Inch", "5.25\""}});
    return s;
  }();
  return schema;
}

const SettingsSchema& settings_schema_instance() {
  static const SettingsSchema schema = [] {
    SettingsSchema s;
    s.add_enum("ay_pan", "AY panning", "How the AY's three channels are placed in stereo.", "ABC",
               {{"MONO", "Mono"}, {"ABC", "ABC"}, {"ACB", "ACB"}, {"BAC", "BAC"}, {"BCA", "BCA"}, {"CAB", "CAB"}, {"CBA", "CBA"}});
    s.add_int("tape_volume", "Tape volume", "The tape's sound while loading.", 50, 0, 100);
    s.add_int("ear_volume", "Beeper volume", "The Spectrum's own beeper.", 90, 0, 100);
    s.add_int("ay_volume", "AY volume", "The AY-3-8912 sound chip.", 75, 0, 100);
    s.add_bool("gigascreen_blend", "Gigascreen frame blending",
               "Average each frame with the one before, as a TV's persistence does. Programs that alternate two "
               "pictures every frame for extra colours (gigascreen) then look as intended. Display only.",
               true);
    s.add_enum("osd", "Messages", "Which of the machine's messages to show.", "Medium",
               {{"Full", "All"}, {"Medium", "Device messages"}, {"None", "None"}});
    return s;
  }();
  return schema;
}

// ZXHawk's controller, in its order and with its names (movies and Lua refer to these).
ControllerDefinition make_controller(const SettingsValues& sync) {
  ControllerDefinition def("ZXSpectrum Controller");
  for (int p = 1; p <= 3; ++p) {
    const auto cat = "J" + std::to_string(p) + " (" + sync.get_string("joystick" + std::to_string(p)) + ")";
    for (const char* b : {"Up", "Down", "Left", "Right", "Button"}) {
      def.add_button("P" + std::to_string(p) + " " + b, cat);
    }
  }
  for (const char* k :
       {"Key True Video", "Key Inv Video", "Key 1", "Key 2", "Key 3", "Key 4", "Key 5", "Key 6", "Key 7", "Key 8", "Key 9", "Key 0",
        "Key Break", "Key Delete", "Key Graph", "Key Q", "Key W", "Key E", "Key R", "Key T", "Key Y", "Key U", "Key I", "Key O",
        "Key P", "Key Extend Mode", "Key Edit", "Key A", "Key S", "Key D", "Key F", "Key G", "Key H", "Key J", "Key K", "Key L",
        "Key Return", "Key Caps Shift", "Key Caps Lock", "Key Z", "Key X", "Key C", "Key V", "Key B", "Key N", "Key M",
        "Key Period", "Key Symbol Shift", "Key Semi-Colon", "Key Quote", "Key Left Cursor", "Key Right Cursor", "Key Space",
        "Key Up Cursor", "Key Down Cursor", "Key Comma"}) {
    def.add_button(k, "Keyboard");
  }
  def.add_button("Reset", "Power");
  def.add_button("Power", "Power");
  for (const char* t : {"Play Tape", "Stop Tape", "RTZ Tape", "Record Tape", "Insert Next Tape", "Insert Previous Tape",
                        "Next Tape Block", "Prev Tape Block", "Get Tape Status"}) {
    def.add_button(t, "Datacorder");
  }
  for (const char* d : {"Insert Next Disk", "Insert Previous Disk", "Get Disk Status"}) {
    def.add_button(d, "+3 Disk Drive");
  }
  return def;
}

// A memory domain over the system bus, as the CPU sees it (paging included).
class BusDomain final : public MemoryDomain {
public:
  explicit BusDomain(zx::SpectrumBase& m) : m_(m) {}
  [[nodiscard]] std::string_view name() const override { return "System Bus"; }
  [[nodiscard]] std::uint64_t size() const override { return 0x10000; }
  [[nodiscard]] std::uint8_t peek(std::uint64_t a) const override { return m_.read_bus(static_cast<std::uint16_t>(a)); }
  void poke(std::uint64_t a, std::uint8_t v) override { m_.write_bus(static_cast<std::uint16_t>(a), v); }

private:
  zx::SpectrumBase& m_;
};

class ZxSpectrum final : public Core,
                         private MemoryDomains,
                         private Debuggable,
                         private MediaBay,
                         private TapeDeckStatus,
                         private DriveLight,
                         private Disassembler,
                         private Tracer,
                         private ExecHooks,
                         private OnScreenKeyboard {
public:
  explicit ZxSpectrum(const CoreCreateParams& params) : controller_def_(make_controller(params.sync_settings)) {
    const auto& sync = params.sync_settings;
    const auto& model = model_info(sync.get_string("machine"));
    zx::MachineConfig config;
    config.type = model.type;
    const auto& border = sync.get_string("border");
    config.border = border == "Medium"       ? zx::BorderType::Medium
                    : border == "Small"      ? zx::BorderType::Small
                    : border == "None"       ? zx::BorderType::None
                    : border == "Widescreen" ? zx::BorderType::Widescreen
                                             : zx::BorderType::Full;
    for (int j = 0; j < 3; ++j) {
      config.joysticks[static_cast<std::size_t>(j)] = joystick_type(sync.get_string("joystick" + std::to_string(j + 1)));
    }
    config.auto_load_tape = sync.get_bool("auto_load_tape");
    config.pentagon_525_drive = sync.get_string("pentagon_drive") == "Drive525Inch";
    config.message = [this](std::string_view m) {
      if (osd_ != "None" && message_) {
        message_(m);
      }
    };
    message_ = params.message;

    // Firmware first, so a missing ROM fails before anything else is built.
    std::vector<std::uint8_t> rom = need(params, model.firmware);
    if (model.type == MachineType::Pentagon128) {
      const auto trdos = need(params, "zx.romtrdos");
      rom.insert(rom.end(), trdos.begin(), trdos.end());
    }

    machine_ = zx::make_machine(config);
    machine_->init_rom(rom);
    resolve_controls();
    put_settings(params.settings);
    machine_->hard_reset();
    has_disk_ = model.type == MachineType::ZX128Plus3 || model.type == MachineType::Pentagon128;
    media_slots_.push_back({"tape", "Tape", {"tzx", "tap", "pzx", "csw", "wav", "cdt"}});
    if (model.type == MachineType::ZX128Plus3) {
      media_slots_.push_back({"disk", "Disk", {"dsk", "udi", "fdi", "ipf", "scp", "hfe", "raw", "ctr"}});
    } else if (model.type == MachineType::Pentagon128) {
      media_slots_.push_back({"disk", "Disk", {"trd", "scl", "udi", "fdi", "ipf", "scp", "hfe", "raw", "ctr"}});
    }
    media_slots_.push_back({"snapshot", "Snapshot", {"sna", "z80"}});
    snapshot_slot_ = media_slots_.size() - 1;
    clock_ = machine_->ula().clock_speed;
    frame_length_ = machine_->ula().frame_length();
  }

  // ---- Core ----

  [[nodiscard]] const ControllerDefinition& controller() const override { return controller_def_; }

  FrameResult run_frame(const InputFrame& input, RunFlags) override {
    // The machine always renders and always makes its sound (as ZXHawk under deterministic
    // emulation): both are part of its state, so they must not depend on the host's flags.
    const auto before = machine_->cpu().TotalExecutedCycles;
    machine_->execute_frame(input, controls_);
    machine_->ula().produce_output(blend_);
    counters_.is_lag = !machine_->input_read();
    if (counters_.is_lag) {
      ++counters_.lag_count;
    }
    ++counters_.frame;
    return {counters_.is_lag, static_cast<std::uint64_t>(machine_->cpu().TotalExecutedCycles - before)};
  }

  [[nodiscard]] VideoView video() const override {
    const auto& u = machine_->ula();
    return {u.output().data(), u.output_width(), u.output_height(), u.output_width(), u.output_width(), u.output_height()};
  }
  [[nodiscard]] AudioView audio() const override { return {machine_->audio()}; }
  [[nodiscard]] Rational refresh_rate() const override {
    return Rational{static_cast<std::uint64_t>(clock_), static_cast<std::uint64_t>(frame_length_)};
  }
  [[nodiscard]] FrameCounters counters() const override { return counters_; }
  void reset_counters() override {
    counters_ = {};
    machine_->frame_count = 0;
  }

  void sync_state(StateArchive& ar) override {
    ar.section("ZXSpectrum", 1, [&] {
      ar.section("counters", 1, [&] {
        ar.sync("frame", counters_.frame);
        ar.sync("lag_count", counters_.lag_count);
        ar.sync("is_lag", counters_.is_lag);
      });
      // The inserted media is not in the state; which media it was is.
      ar.section("media", 1, [&] {
        auto tape = tape_hash_;
        auto disk = disk_hash_;
        ar.sync("tape_hash", tape);
        ar.sync("disk_hash", disk);
        if (ar.is_reading()) {
          if (tape != tape_hash_) {
            throw StateError("state: zxspectrum: the state was saved with a different tape inserted");
          }
          if (disk != disk_hash_) {
            throw StateError("state: zxspectrum: the state was saved with a different disk inserted");
          }
        }
      });
      machine_->cpu().sync_state(ar);
      machine_->sync_state(ar);
      if (auto* d = machine_->disk(); d != nullptr && d->disk() != nullptr) {
        d->disk()->sync_writes(ar);
      }
    });
  }

  void put_settings(const SettingsValues& s) override {
    machine_->set_volumes(static_cast<int>(s.get_int("ear_volume")), static_cast<int>(s.get_int("tape_volume")),
                          static_cast<int>(s.get_int("ay_volume")));
    const auto& pan = s.get_string("ay_pan");
    using P = devices::Ay3891x::Pan;
    machine_->set_ay_pan(pan == "MONO"  ? P::Mono
                         : pan == "ACB" ? P::ACB
                         : pan == "BAC" ? P::BAC
                         : pan == "BCA" ? P::BCA
                         : pan == "CAB" ? P::CAB
                         : pan == "CBA" ? P::CBA
                                        : P::ABC);
    blend_ = s.get_bool("gigascreen_blend");
    osd_ = s.get_string("osd");
  }

protected:
  [[nodiscard]] void* query_service(ServiceId id) override {
    switch (id) {
    case ServiceId::MemoryDomains: return static_cast<MemoryDomains*>(this);
    case ServiceId::Debuggable: return static_cast<Debuggable*>(this);
    case ServiceId::MediaBay: return static_cast<MediaBay*>(this);
    case ServiceId::TapeDeck: return static_cast<TapeDeckStatus*>(this);
    case ServiceId::DriveLight: return static_cast<DriveLight*>(this);
    case ServiceId::Disassembler: return static_cast<Disassembler*>(this);
    case ServiceId::Tracer: return static_cast<Tracer*>(this);
    case ServiceId::ExecHooks: return static_cast<ExecHooks*>(this);
    case ServiceId::OnScreenKeyboard: return static_cast<OnScreenKeyboard*>(this);
    }
    return nullptr;
  }

private:
  static std::vector<std::uint8_t> need(const CoreCreateParams& params, const char* id) {
    std::optional<std::vector<std::uint8_t>> rom;
    if (params.firmware) {
      rom = params.firmware(id);
    }
    if (!rom) {
      throw std::runtime_error(std::string("the firmware ") + id + " is missing");
    }
    return std::move(*rom);
  }

  void resolve_controls() {
    auto index = [&](std::string_view name) -> int {
      const auto buttons = controller_def_.buttons();
      for (std::size_t i = 0; i < buttons.size(); ++i) {
        if (buttons[i].name == name) {
          return static_cast<int>(i);
        }
      }
      return -1;
    };
    for (std::size_t i = 0; i < zx::Keyboard::kMatrix.size(); ++i) {
      controls_.matrix[i] = index(zx::Keyboard::kMatrix[i]);
    }
    for (const auto& b : controller_def_.buttons()) {
      if (b.name.starts_with("Key ") && zx::Keyboard::matrix_index(b.name) < 0) {
        controls_.extended.emplace_back(index(b.name), b.name);
      }
    }
    const auto joys = machine_->joysticks();
    for (std::size_t j = 0; j < joys.size(); ++j) {
      const auto& names = joys[j].buttons();
      for (std::size_t b = 0; b < names.size(); ++b) {
        controls_.joystick[j][b] = index(names[b]);
      }
    }
    controls_.play = index("Play Tape");
    controls_.stop = index("Stop Tape");
    controls_.rtz = index("RTZ Tape");
    controls_.next_block = index("Next Tape Block");
    controls_.prev_block = index("Prev Tape Block");
    controls_.tape_status = index("Get Tape Status");
    controls_.power = index("Power");
    controls_.reset = index("Reset");
    controls_.disk_status = index("Get Disk Status");
  }

  // ---- MemoryDomains ----

  [[nodiscard]] std::span<MemoryDomain* const> domains() override {
    if (domain_ptrs_.empty()) {
      auto& m = *machine_;
      auto add = [&](std::string name, std::span<std::uint8_t> bytes, bool writable = true) {
        owned_.push_back(std::make_unique<ByteSpanDomain>(std::move(name), bytes, writable));
      };
      switch (m.type()) {
      case MachineType::ZX16:
        add("ROM - 48K BASIC", m.rom[0], false);
        add("RAM - BANK 0 (Screen)", m.ram[0]);
        break;
      case MachineType::ZX48:
        add("ROM - 48K BASIC", m.rom[0], false);
        add("RAM - BANK 0 (Screen)", m.ram[0]);
        add("RAM - BANK 1", m.ram[1]);
        add("RAM - BANK 2", m.ram[2]);
        break;
      default: {
        const bool plus3 = m.type() == MachineType::ZX128Plus2a || m.type() == MachineType::ZX128Plus3;
        add("ROM - 128K Editor & Menu", m.rom[0], false);
        if (plus3) {
          add("ROM - 128K Syntax Checker", m.rom[1], false);
          add("ROM - +3DOS", m.rom[2], false);
          add("ROM - 48K BASIC", m.rom[3], false);
        } else {
          add("ROM - 48K BASIC", m.rom[1], false);
          if (m.type() == MachineType::Pentagon128) {
            add("ROM - TR-DOS", m.rom[2], false);
          }
        }
        add("RAM - BANK 5 (Screen)", m.ram[5]);
        add("RAM - BANK 2", m.ram[2]);
        add("RAM - BANK 0", m.ram[0]);
        add("RAM - BANK 1", m.ram[1]);
        add("RAM - BANK 3", m.ram[3]);
        add("RAM - BANK 4", m.ram[4]);
        add("RAM - BANK 6", m.ram[6]);
        add("RAM - BANK 7 (Shadow Screen)", m.ram[7]);
        break;
      }
      }
      owned_.push_back(std::make_unique<BusDomain>(m));
      for (auto& d : owned_) {
        domain_ptrs_.push_back(d.get());
      }
    }
    return domain_ptrs_;
  }
  [[nodiscard]] MemoryDomain* main_memory() override { return domains().back(); }  // the system bus

  // ---- Debuggable ----

  [[nodiscard]] std::vector<RegisterValue> registers() const override {
    const auto& c = machine_->cpu();
    using C = zx::Cpu;
    auto r16 = [&](std::uint16_t lo, std::uint16_t hi) -> std::uint64_t { return c.reg16(lo, hi); };
    return {{"A", c.Regs[C::A], 8},           {"F", c.Regs[C::F], 8},           {"AF", r16(C::F, C::A), 16},
            {"BC", r16(C::C, C::B), 16},      {"DE", r16(C::E, C::D), 16},      {"HL", r16(C::L, C::H), 16},
            {"IX", r16(C::Ixl, C::Ixh), 16},  {"IY", r16(C::Iyl, C::Iyh), 16},  {"SP", r16(C::SPl, C::SPh), 16},
            {"PC", r16(C::PCl, C::PCh), 16},  {"I", c.Regs[C::I], 8},           {"R", c.Regs[C::R], 8},
            {"Shadow AF", r16(C::F_s, C::A_s), 16}, {"Shadow BC", r16(C::C_s, C::B_s), 16},
            {"Shadow DE", r16(C::E_s, C::D_s), 16}, {"Shadow HL", r16(C::L_s, C::H_s), 16}};
  }
  bool set_register(std::string_view name, std::uint64_t value) override {
    auto& c = machine_->cpu();
    using C = zx::Cpu;
    const auto v16 = static_cast<std::uint16_t>(value);
    const auto v8 = static_cast<std::uint16_t>(value & 0xFF);
    if (name == "A") { c.Regs[C::A] = v8; return true; }
    if (name == "F") { c.Regs[C::F] = v8; return true; }
    if (name == "AF") { c.set_reg16(C::F, C::A, v16); return true; }
    if (name == "BC") { c.set_reg16(C::C, C::B, v16); return true; }
    if (name == "DE") { c.set_reg16(C::E, C::D, v16); return true; }
    if (name == "HL") { c.set_reg16(C::L, C::H, v16); return true; }
    if (name == "IX") { c.set_reg16(C::Ixl, C::Ixh, v16); return true; }
    if (name == "IY") { c.set_reg16(C::Iyl, C::Iyh, v16); return true; }
    if (name == "SP") { c.set_reg16(C::SPl, C::SPh, v16); return true; }
    if (name == "PC") { c.set_reg16(C::PCl, C::PCh, v16); return true; }
    if (name == "I") { c.Regs[C::I] = v8; return true; }
    if (name == "R") { c.Regs[C::R] = v8; return true; }
    return false;
  }
  [[nodiscard]] std::uint64_t total_cycles() const override {
    return static_cast<std::uint64_t>(machine_->cpu().TotalExecutedCycles);
  }

  // ---- MediaBay ----

  [[nodiscard]] std::span<const MediaSlot> slots() const override { return media_slots_; }

  void insert(std::size_t slot, std::vector<std::uint8_t> image, std::string name) override {
    if (slot >= media_slots_.size()) {
      throw std::out_of_range("no such media slot");
    }
    const auto hash = fnv1a64(std::as_bytes(std::span(image)));
    if (slot == snapshot_slot_) {
      // Applied at once: the machine's state is the snapshot's from here on, so (unlike a tape)
      // nothing of it needs checking in later savestates.
      std::string ext = name.size() >= 4 ? name.substr(name.size() - 4) : "";
      std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
      try {
        machine_->apply_snapshot(ext == ".sna" ? zx::read_sna(image) : zx::read_z80(image));
      } catch (const zx::SnapshotError& e) {
        throw std::runtime_error(e.what());
      }
      snapshot_name_ = std::move(name);
      machine_->message("Snapshot loaded: " + *snapshot_name_);
      return;
    }
    if (slot == 0) {
      try {
        machine_->insert_tape(devices::read_tape(image));
      } catch (const devices::TapeFormatError& e) {
        throw std::runtime_error(e.what());
      }
      tape_hash_ = hash;
      tape_name_ = std::move(name);
      machine_->message("Tape inserted: " + *tape_name_);
      return;
    }
    const bool trdos = devices::is_trd(image) || devices::is_scl(image);
    if (trdos && machine_->type() != MachineType::Pentagon128) {
      throw std::runtime_error("this is a TR-DOS disk: choose the Pentagon 128 model");
    }
    if (!trdos && machine_->type() == MachineType::Pentagon128 && devices::is_cpc_dsk(image)) {
      throw std::runtime_error("this is a +3 disk: choose the ZX Spectrum +3 model");
    }
    std::shared_ptr<devices::FluxDisk> disk;
    try {
      const auto geometry = machine_->type() == MachineType::Pentagon128 ? devices::DiskGeometry::trdos() : devices::DiskGeometry::plus3();
      auto flux = devices::load_disk_image(image, &geometry);
      // The +3's drive has one head: a double-sided image presents side A.
      if (machine_->type() == MachineType::ZX128Plus3 && flux.sides() > 1) {
        flux = flux.extract_side(0);
      }
      disk = std::make_shared<devices::FluxDisk>(std::move(flux));
    } catch (const devices::DiskFormatError& e) {
      throw std::runtime_error(e.what());
    }
    machine_->disk()->insert(std::move(disk));
    disk_hash_ = hash;
    disk_name_ = std::move(name);
    machine_->message("Disk inserted: " + *disk_name_);
  }

  void eject(std::size_t slot) override {
    if (slot == snapshot_slot_) {
      snapshot_name_.reset();
      return;
    }
    if (slot == 0) {
      machine_->eject_tape();
      tape_hash_ = 0;
      tape_name_.reset();
    } else if (slot == 1 && has_disk_) {
      machine_->disk()->eject();
      disk_hash_ = 0;
      disk_name_.reset();
    }
  }

  [[nodiscard]] std::optional<std::string> inserted(std::size_t slot) const override {
    if (slot == snapshot_slot_) {
      return snapshot_name_;
    }
    return slot == 0 ? tape_name_ : slot == 1 && has_disk_ ? disk_name_ : std::nullopt;
  }

  // ---- Disassembler and Tracer ----

  [[nodiscard]] std::string cpu_name() const override { return "Z80"; }
  [[nodiscard]] std::string pc_register() const override { return "PC"; }
  [[nodiscard]] emu::Disassembly disassemble(std::uint64_t address) const override {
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
  // The CPU has one callback before each instruction; the trace and the exec hook share it.
  void hook_cpu() {
    if (!trace_sink_ && !exec_hook_) {
      machine_->cpu().TraceCallback = nullptr;
      return;
    }
    machine_->cpu().TraceCallback = [this](const char* event) {
      if (event != nullptr) {
        if (trace_sink_) {
          trace_sink_({event, {}});
        }
        return;
      }
      const auto& cpu = machine_->cpu();
      const auto pc = cpu.reg16(zx::Cpu::PCl, zx::Cpu::PCh);
      if (trace_sink_) {
        trace_sink_({devices::z80_trace_disassembly(pc, peek()), devices::z80_trace_registers(cpu)});
      }
      if (exec_hook_) {
        exec_hook_(pc);
      }
    };
  }
  // The CPU's view of memory, without side effects (contention, floating bus).
  [[nodiscard]] std::function<std::uint8_t(std::uint16_t)> peek() const {
    return [m = machine_.get()](std::uint16_t a) { return m->read_bus(a); };
  }

  // ---- OnScreenKeyboard ----

  // The 40-key layout of the 16K/48K (and the Pentagon), with the red symbol-shift legends. The
  // 128K family adds a row of its extra keys: a working arrangement, not a picture of its keyboard.
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override {
    const auto key = [](const char* label, const char* alt) { return KeyCap{std::string("Key ") + label, label, alt}; };
    std::vector<KeyboardRow> rows = {
        {{key("1", "!"), key("2", "@"), key("3", "#"), key("4", "$"), key("5", "%"), key("6", "&"), key("7", "'"),
          key("8", "("), key("9", ")"), key("0", "_")}},
        {{key("Q", "<="), key("W", "<>"), key("E", ">="), key("R", "<"), key("T", ">"), key("Y", "AND"), key("U", "OR"),
          key("I", "AT"), key("O", ";"), key("P", "\"")},
         0.5f},
        {{key("A", "STOP"), key("S", "NOT"), key("D", "STEP"), key("F", "TO"), key("G", "THEN"), key("H", "^"),
          key("J", "-"), key("K", "+"), key("L", "="), {"Key Return", "ENTER", "", 1.5f}},
         0.75f},
        {{{"Key Caps Shift", "CAPS SHIFT", "", 1.75f, true}, key("Z", ":"), key("X", "\xC2\xA3"  /* pound */), key("C", "?"),
          key("V", "/"), key("B", "*"), key("N", ","), key("M", "."), {"Key Symbol Shift", "SYMBOL SHIFT", "", 1.5f, true},
          {"Key Space", "BREAK SPACE", "", 1.5f}}},
    };
    const auto type = machine_->type();
    if (type != zx::MachineType::ZX16 && type != zx::MachineType::ZX48 && type != zx::MachineType::Pentagon128) {
      constexpr float w = 1.25f;
      rows.push_back({{{"Key True Video", "TRUE VIDEO", "", w}, {"Key Inv Video", "INV. VIDEO", "", w},
                       {"Key Break", "BREAK", "", w}, {"Key Delete", "DELETE", "", w}, {"Key Graph", "GRAPH", "", w},
                       {"Key Extend Mode", "EXTEND", "", w}, {"Key Edit", "EDIT", "", w},
                       {"Key Caps Lock", "CAPS LOCK", "", w}}});
      rows.push_back({{{"Key Semi-Colon", ";", "", w}, {"Key Quote", "\"", "", w}, {"Key Comma", ",", "", w},
                       {"Key Period", ".", "", w}, {"Key Left Cursor", "\xE2\x86\x90", "", w},
                       {"Key Right Cursor", "\xE2\x86\x92", "", w}, {"Key Up Cursor", "\xE2\x86\x91", "", w},
                       {"Key Down Cursor", "\xE2\x86\x93", "", w}}});
    }
    return rows;
  }

  // ---- DriveLight ----

  [[nodiscard]] bool light_on() const override {
    auto* disk = machine_->disk();
    return machine_->tape().playing() || (disk != nullptr && disk->drive_light());
  }
  [[nodiscard]] std::string light_label() const override {
    auto* disk = machine_->disk();
    return disk != nullptr && disk->drive_light() ? "Disk" : "Tape";
  }

  // ---- TapeDeckStatus ----

  [[nodiscard]] std::size_t media_slot() const override { return 0; }
  [[nodiscard]] bool loaded() const override { return machine_->tape().loaded(); }
  [[nodiscard]] bool playing() const override { return machine_->tape().playing(); }
  [[nodiscard]] int current_block() const override { return machine_->tape().deck().current_block(); }
  [[nodiscard]] std::vector<std::string> blocks() const override {
    std::vector<std::string> out;
    const auto& deck = machine_->tape().deck();
    for (std::size_t i = 0; i < deck.blocks().size(); ++i) {
      const auto& b = deck.blocks()[i];
      out.push_back(describe_block(b));
    }
    return out;
  }
  [[nodiscard]] double position_seconds() const override {
    return static_cast<double>(machine_->tape().deck().elapsed_tstates()) / kTapeClock;
  }
  [[nodiscard]] double length_seconds() const override {
    return static_cast<double>(machine_->tape().deck().length_tstates()) / kTapeClock;
  }
  static constexpr double kTapeClock = 3'500'000.0;  // the tape formats' T-states
  // What the ROM would say about a block ("Program: name", "Bytes: name"), else its kind and first
  // descriptive entry.
  static std::string describe_block(const devices::TapeBlock& b) {
    const auto& d = b.data;
    if (d.size() == 19 && d[0] == 0x00) {
      static constexpr const char* kTypes[] = {"Program", "Number array", "Character array", "Bytes"};
      std::string name(reinterpret_cast<const char*>(d.data() + 2), 10);
      while (!name.empty() && name.back() == ' ') {
        name.pop_back();
      }
      return std::string(d[1] < 4 ? kTypes[d[1]] : "Header") + ": " + name;
    }
    if (!d.empty()) {
      const auto bytes = std::to_string(d.size() >= 2 ? d.size() - 2 : d.size());
      return d[0] == 0xFF ? "Data, " + bytes + " bytes" : std::string(devices::tape_block_type_name(b.type)) + ", " + bytes + " bytes";
    }
    std::string text = devices::tape_block_type_name(b.type);
    for (const auto& [kind, value] : b.info) {
      if (kind != devices::TapeInfo::BlockId) {
        text += " - " + value;
        break;
      }
    }
    return text;
  }

  [[nodiscard]] Controls controls() const override {
    return {"Play Tape", "Stop Tape", "RTZ Tape", "Next Tape Block", "Prev Tape Block"};
  }

  ControllerDefinition controller_def_;
  std::unique_ptr<zx::SpectrumBase> machine_;
  std::function<void(const TraceLine&)> trace_sink_;
  std::function<void(std::uint64_t)> exec_hook_;
  zx::SpectrumBase::Controls controls_;
  FrameCounters counters_;
  int clock_ = 0;
  int frame_length_ = 1;
  bool blend_ = true;
  std::string osd_ = "Medium";
  MessageSink message_;
  bool has_disk_ = false;

  std::vector<MediaSlot> media_slots_;
  std::uint64_t tape_hash_ = 0, disk_hash_ = 0;
  std::optional<std::string> tape_name_, disk_name_, snapshot_name_;
  std::size_t snapshot_slot_ = 0;

  std::vector<std::unique_ptr<MemoryDomain>> owned_;
  std::vector<MemoryDomain*> domain_ptrs_;
};

class ZxSpectrumFactory final : public CoreFactory {
public:
  [[nodiscard]] const CoreInfo& info() const override {
    static const CoreInfo kInfo{"zxspectrum", "ZXSpectrum", "ZX Spectrum", "ZXHawk", "Asnivor, Alyosha (BizHawk); Vitrine contributors",
                                "Sinclair ZX Spectrum 16K, 48K, 128K, +2, +2A and +3, and the Pentagon 128."};
    return kInfo;
  }
  [[nodiscard]] const SettingsSchema& sync_schema() const override { return sync_schema_instance(); }
  [[nodiscard]] const SettingsSchema& settings_schema() const override { return settings_schema_instance(); }

  [[nodiscard]] std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = {
        {"zx.rom48", "ZX Spectrum 48K ROM", true, {{"5ea7c2b824672e914525d1d5c419d71b84a426a2", 16384, "48K ROM", KnownDump::Status::Ideal}}},
        {"zx.rom128", "ZX Spectrum 128 ROM", true, {{"16375d42ea109b47edded7a16028de7fdb3013a1", 32768, "128 ROM", KnownDump::Status::Ideal}}},
        {"zx.romplus2", "ZX Spectrum +2 ROM", true, {{"8cafb292af58617907b9e6b9093d3588a75849b8", 32768, "+2 ROM", KnownDump::Status::Ideal}}},
        {"zx.romplus2a", "ZX Spectrum +2A/+3 ROM", true, {{"929bf1a5e5687ebd8d7245f9b513a596c0ec21a4", 65536, "+2A/+3 ROM v4.1", KnownDump::Status::Ideal}}},
        {"zx.rompentagon", "Pentagon 128 ROM (for the Pentagon model)", false,
         {{"a584272f21dc82c14b7d4f1ed440e23a976e71f0", 32768, "Pentagon 128 ROM", KnownDump::Status::Ideal}}},
        {"zx.romtrdos", "TR-DOS ROM (for the Pentagon model)", false,
         {{"282eb7bc819aad2a12fd954e76f7838a4e1a7929", 16384, "TR-DOS ROM", KnownDump::Status::Ideal}}},
    };
    return kFirmware;
  }

  [[nodiscard]] std::map<std::string, std::string> default_bindings() const override {
    std::map<std::string, std::string> b{
        {"P1 Up", "Pad1 Up, Pad1 LStickUp"},
        {"P1 Down", "Pad1 Down, Pad1 LStickDown"},
        {"P1 Left", "Pad1 Left, Pad1 LStickLeft"},
        {"P1 Right", "Pad1 Right, Pad1 LStickRight"},
        {"P1 Button", "Pad1 A"},
        {"Key Return", "Return"},
        {"Key Space", "Space"},
        {"Key Caps Shift", "Left Shift"},
        {"Key Symbol Shift", "Right Shift, Left Ctrl"},
        {"Key Delete", "Backspace"},
        {"Key Break", "Escape"},
        {"Key Left Cursor", "Left"},
        {"Key Right Cursor", "Right"},
        {"Key Up Cursor", "Up"},
        {"Key Down Cursor", "Down"},
        {"Key Period", "."},
        {"Key Semi-Colon", ";"},
        {"Key Quote", "'"},
    };
    for (char c = '0'; c <= '9'; ++c) {
      b[std::string("Key ") + c] = std::string(1, c);
    }
    for (char c = 'A'; c <= 'Z'; ++c) {
      b[std::string("Key ") + c] = std::string(1, c);
    }
    return b;
  }

  [[nodiscard]] std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<ZxSpectrum>(params);
  }
};

} // namespace

const emu::CoreFactory& zxspectrum_factory() {
  static const ZxSpectrumFactory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
