// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Tandy TRS-80 MC-10, the Matra & Hachette Alice, and the Alice 32 and Alice 90 (see docs/mc10.md). The
// machine is in machine.h; this is the core around it: settings, the controller, the firmware, the media slot
// and the services.

#include "cores/mc10/mc10.h"

#include "common/hash.h"
#include "cores/mc10/keyboard.h"
#include "cores/mc10/machine.h"
#include "cores/mc10/tape.h"
#include "devices/cpu/m6801/m6801_disassembler.h"
#include "devices/storage/tape/formats/tape_formats.h"
#include "devices/video/tv_decoder/tv_decoder.h"
#include "emu/media_queue.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <functional>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace vitrine::cores {

namespace {

using namespace vitrine::emu;
using mc10::Model;

constexpr std::array<const char*, 6> kTapeControls = {"Play Tape", "Stop Tape", "Rewind Tape",
                                                      "Next Tape Block", "Previous Tape Block", "Record Tape"};

// ---- settings ----

const SettingsSchema& sync_schema_instance() {
  static const SettingsSchema schema = [] {
    SettingsSchema s;
    s.add_enum("model", "Model",
               "The machine to emulate: Tandy's TRS-80 MC-10 (NTSC, 60 Hz, QWERTY keyboard), its French cousin "
               "the Matra & Hachette Alice (its French BASIC ROM, AZERTY keyboard and 50 Hz PAL/SECAM timing), or "
               "the later Alice 32 and Alice 90 (16K BASIC ROM, EF9345 video controller, AZERTY keyboard and "
               "50 Hz PAL timing).",
               "MC10",
               {{"MC10", "TRS-80 MC-10"},
                {"Alice", "Matra Alice"},
                {"Alice32", "Matra Alice 32"},
                {"Alice90", "Matra Alice 90"}});
    s.add_enum("ram", "RAM",
               "The RAM fitted: the MC-10's internal 4K or 20K with the 16K RAM pack; the Alice 32's 8K or 24K "
               "with the 16K extension; the Alice 90's 32K.",
               "4K",
               {{"4K", "4K (MC-10 / Alice internal)"},
                {"20K", "20K (MC-10 / Alice with the 16K RAM pack)"},
                {"8K", "8K (Alice 32)"},
                {"24K", "24K (Alice 32 with the 16K extension)"},
                {"32K", "32K (Alice 90)"}});
    s.add_bool("accelerate_loaders", "Accelerate loaders",
               "The BASIC ROM's tape routines run outside the CPU and the tape moves on by the time they would "
               "have taken: CLOAD loads in a fraction of the time, the bytes the same. Only the ROM's own routines; "
               "a program's own loader runs as ever. It changes emulation, so movies and states record it.",
               true);
    s.add_bool("printer", "Serial printer",
               "A 600-baud serial printer on P2: P2 bit 0 carries the bits and P2 bit 3 reports the printer ready "
               "(MAME's OTS line). What BASIC prints is written to a file. Programs that do not print are unchanged.",
               false);
    return s;
  }();
  return schema;
}

const SettingsSchema& settings_schema_instance() {
  static const SettingsSchema schema = [] {
    SettingsSchema s;
    s.add_int("volume", "Volume", "The 1-bit sound output's volume.", 75, 0, 100);
    s.add_enum("signal", "Signal",
               "The MC-10/Alice's MC6847 picture as clean colours, or as a TV shows its composite signal "
               "(colour smears a little and fine detail fringes).",
               "Clean", {{"Clean", "Clean"}, {"Composite", "Composite (a TV)"}});
    return s;
  }();
  return schema;
}

Model model_of(const std::string& value) {
  if (value == "Alice") {
    return Model::Alice;
  }
  if (value == "Alice32") {
    return Model::Alice32;
  }
  if (value == "Alice90") {
    return Model::Alice90;
  }
  return Model::Mc10;
}

int ram_kb_for(Model model, const std::string& ram) {
  switch (model) {
  case Model::Alice32:
    return ram == "24K" ? 24 : 8;
  case Model::Alice90:
    return 32;
  case Model::Mc10:
  case Model::Alice:
  default:
    return ram == "20K" ? 20 : 4;
  }
}

std::string hex(std::uint64_t v, int digits) {
  char buf[24];
  std::snprintf(buf, sizeof buf, "%0*llX", digits, static_cast<unsigned long long>(v));
  return buf;
}

std::string lower_ext(const std::string& name) {
  const auto dot = name.find_last_of('.');
  std::string e = dot == std::string::npos ? std::string() : name.substr(dot + 1);
  for (auto& c : e) {
    c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  }
  return e;
}

// A memory domain over the CPU's 64K view (peek has no side effects; pokes go to RAM).
class BusDomain final : public MemoryDomain {
public:
  mc10::Machine* machine = nullptr;
  [[nodiscard]] std::string_view name() const override { return "System Bus"; }
  [[nodiscard]] std::uint64_t size() const override { return 0x10000; }
  [[nodiscard]] Endian endian() const override { return Endian::Big; }
  [[nodiscard]] std::uint8_t peek(std::uint64_t address) const override {
    return machine->peek(static_cast<std::uint16_t>(address));
  }
  void poke(std::uint64_t address, std::uint8_t value) override {
    machine->poke_ram(static_cast<std::uint16_t>(address), value);
  }
};

class Mc10Core final : public Core,
                       private MemoryDomains,
                       private MediaBay,
                       private TapeDeckStatus,
                       private DriveLight,
                       private OnScreenKeyboard,
                       private Debuggable,
                       private Disassembler,
                       private Tracer,
                       private ExecHooks,
                       private emu::Printer {
public:
  explicit Mc10Core(const CoreCreateParams& params) : controller_def_("MC-10 Controller") {
    const auto& sync = params.sync_settings;
    model_ = model_of(sync.get_string("model"));
    const bool ef9345 = mc10::uses_ef9345(model_);
    const char* rom_id = ef9345 ? "mc10.alice32" : model_ == Model::Alice ? "mc10.alice" : "mc10.mc10";
    const char* machine_name =
        ef9345 ? "Matra Alice 32/90" : model_ == Model::Alice ? "Matra Alice" : "TRS-80 MC-10";
    auto rom = params.firmware ? params.firmware(rom_id) : std::nullopt;
    if (!rom) {
      throw std::runtime_error(std::string("The ") + machine_name + " BASIC ROM is missing (" + rom_id +
                               "): see the firmware manager.");
    }
    if (rom->size() != mc10::rom_size(model_)) {
      throw std::runtime_error(std::string("The ") + machine_name + " BASIC ROM must be " +
                               (ef9345 ? "16K" : "8K"));
    }
    base_.model = model_;
    base_.rom = std::move(*rom);
    if (ef9345) {
      auto charset = params.firmware ? params.firmware("mc10.alice32.charset") : std::nullopt;
      if (!charset) {
        throw std::runtime_error("The Matra Alice 32/90 EF9345 character ROM is missing (mc10.alice32.charset): "
                                 "see the firmware manager.");
      }
      if (charset->size() != 0x2000) {
        throw std::runtime_error("The Matra Alice 32/90 EF9345 character ROM must be 8K");
      }
      base_.charset = std::move(*charset);
    }
    base_.ram_kb = ram_kb_for(model_, sync.get_string("ram"));
    base_.accelerate_loaders = sync.get_bool("accelerate_loaders");
    base_.printer = sync.get_bool("printer");
    machine_ = std::make_unique<mc10::Machine>(base_);
    bus_domain_.machine = machine_.get();
    build_controller();
    tape_slot_ = media_slots_.size();
    media_slots_.push_back({"tape", "Tape", {"cas", "c10", "k7", "wav", "csw"}});
    put_settings(params.settings);
  }

  // ---- Core ----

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
    return {counters_.is_lag, static_cast<std::uint64_t>(m.last_frame_ticks() / mc10::Machine::kCpuTicks)};
  }

  [[nodiscard]] VideoView video() const override {
    const auto& pic = composite_ && !decoded_.empty() ? decoded_ : machine_->picture();
    const int h = machine_->picture_height();
    if (machine_->uses_ef9345()) {
      const int width = machine_->ef9345_width();
      return {pic.data(), width, h, mc10::Machine::kPictureWidth, width, width * 3 / 4, 1};
    }
    const int virtual_width = machine_->alice() ? 747 : 617;
    return {pic.data(), mc10::Machine::kPictureWidth, h, mc10::Machine::kPictureWidth, virtual_width, 2 * h, 1};
  }
  [[nodiscard]] AudioView audio() const override { return {audio_}; }
  [[nodiscard]] Rational refresh_rate() const override {
    return Rational{static_cast<std::uint64_t>(mc10::Machine::kTickHz),
                    static_cast<std::uint64_t>(machine_->frame_ticks())};
  }
  [[nodiscard]] FrameCounters counters() const override { return counters_; }
  void reset_counters() override { counters_ = {}; }

  [[nodiscard]] std::span<const std::uint8_t> printed() const override { return machine_->printed; }

  void put_settings(const SettingsValues& s) override {
    volume_ = static_cast<int>(s.get_int("volume"));
    machine_->set_volume(volume_);
    composite_ = !machine_->uses_ef9345() && s.get_string("signal") == "Composite";
    if (composite_) {
      const bool ntsc = !machine_->pal_video();
      devices::TvDecoder::Params params;
      params.standard = ntsc ? devices::TvDecoder::Standard::Ntsc : devices::TvDecoder::Standard::Pal;
      params.input = devices::TvDecoder::Input::Composite;
      // the subcarrier against the MC6847's 14.318 MHz dot clock
      params.subcarrier_num = ntsc ? 1 : 29;
      params.subcarrier_den = ntsc ? 4 : 93;
      params.pixel_hz = static_cast<double>(mc10::Machine::kTickHz);
      params.luma_hz = 3'000'000.0;
      params.chroma_hz = 800'000.0;
      params.delay_line = !ntsc;
      params.chroma_scale = 1.0f;
      decoder_.set_params(params);
      const auto size =
          static_cast<std::size_t>(mc10::Machine::kPictureWidth) * static_cast<std::size_t>(machine_->picture_height());
      sig_y_.resize(size);
      sig_u_.resize(size);
      sig_v_.resize(size);
      decoded_.resize(size);
    }
  }

  void decode_composite() {
    const auto& pic = machine_->picture();
    constexpr int w = mc10::Machine::kPictureWidth;
    const int h = machine_->picture_height();
    const auto n = static_cast<std::size_t>(w) * static_cast<std::size_t>(h);
    const bool ntsc = !machine_->pal_video();
    for (std::size_t i = 0; i < n; ++i) {
      const std::uint32_t pixel = pic[i];
      // BT.601 from the MC6847's existing 12-colour palette into Y, B-Y and R-Y
      const float r = static_cast<float>((pixel >> 16) & 0xFFu) / 255.0f;
      const float g = static_cast<float>((pixel >> 8) & 0xFFu) / 255.0f;
      const float b = static_cast<float>(pixel & 0xFFu) / 255.0f;
      const float y = 0.299f * r + 0.587f * g + 0.114f * b;
      const float b_y = b - y;
      const float r_y = r - y;
      sig_y_[i] = y;
      if (ntsc) {
        sig_u_[i] = 0.492f * b_y * 1.22f;
        sig_v_[i] = 0.877f * r_y * 1.22f;
      } else {
        sig_u_[i] = 0.493111f * b_y / 1.772f;
        sig_v_[i] = 0.877283f * r_y / 1.402f;
      }
    }
    const auto& params = decoder_.params();
    const double ratio = static_cast<double>(params.subcarrier_num) / params.subcarrier_den;
    const double per_line = std::fmod(static_cast<double>(mc10::Machine::kLineTicks) * ratio, 1.0);
    const double phase0 = ntsc ? 0.75 : std::fmod(static_cast<double>(machine_->ticks() % 93) * ratio, 1.0);
    decoder_.decode(sig_y_.data(), sig_u_.data(), sig_v_.data(), w, h, w, phase0, per_line, (counters_.frame & 1) != 0,
                    decoded_.data(), w);
  }

  void sync_state(StateArchive& ar) override {
    ar.section("mc10", 1, [&] {
      ar.section("counters", 1, [&] {
        ar.sync("frame", counters_.frame);
        ar.sync("lag_count", counters_.lag_count);
        ar.sync("is_lag", counters_.is_lag);
      });
      ar.sync_array("held", std::span(held_));
      ar.section("media", 1, [&] {
        tapes_.sync_state(ar, "mc10/tape");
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
    case ServiceId::MemoryDomains: return static_cast<MemoryDomains*>(this);
    case ServiceId::MediaBay: return static_cast<MediaBay*>(this);
    case ServiceId::TapeDeck: return static_cast<TapeDeckStatus*>(this);
    case ServiceId::DriveLight: return static_cast<DriveLight*>(this);
    case ServiceId::OnScreenKeyboard: return static_cast<OnScreenKeyboard*>(this);
    case ServiceId::Debuggable: return static_cast<Debuggable*>(this);
    case ServiceId::Disassembler: return static_cast<Disassembler*>(this);
    case ServiceId::Tracer: return static_cast<Tracer*>(this);
    case ServiceId::ExecHooks: return static_cast<ExecHooks*>(this);
    case ServiceId::Printer:
      return machine_->config().printer ? static_cast<emu::Printer*>(this) : nullptr;
    default: return nullptr;
    }
  }

private:
  // ---- the controller ----

  void build_controller() {
    for (const auto& k : mc10::keys(model_)) {
      key_buttons_.push_back({controller_def_.add_button(k.control, "Keyboard"), k.row, k.column});
    }
    btn_reset_ = controller_def_.add_button("Reset", "Power");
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
    const bool reset = input.pressed(btn_reset_);
    if (reset && !held_[1]) {
      m.reset_button();
    }
    held_[1] = reset;
    m.clear_keys();
    for (const auto& kb : key_buttons_) {
      if (input.pressed(kb.index)) {
        m.set_key(kb.row, kb.column, true);
      }
    }
    for (std::size_t t = 0; t < tape_buttons_.size(); ++t) {
      const bool down = input.pressed(tape_buttons_[t]);
      const bool fresh = down && !held_[2 + t];
      held_[2 + t] = down;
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
      machine_->deck.load(e->value);  // the MC-10 has no cassette motor line: the user presses Play Tape
    } else {
      machine_->deck.eject();
    }
  }

  [[nodiscard]] std::span<const MediaSlot> slots() const override { return media_slots_; }

  std::size_t add(std::size_t slot, std::vector<std::uint8_t> image, std::string name) override {
    if (slot != tape_slot_) {
      throw std::out_of_range("no such media slot");
    }
    const auto hash = fnv1a64(std::as_bytes(std::span(image)));
    std::vector<devices::TapeBlock> blocks;
    try {
      const auto ext = lower_ext(name);
      if (ext == "cas" || ext == "c10" || ext == "k7" ||
          (mc10::is_mc10_cas(image) && !devices::is_wav(image) && !devices::is_csw(image))) {
        blocks = mc10::read_mc10_cas(image);
      } else {
        blocks = devices::read_tape(image);
      }
    } catch (const devices::TapeFormatError& e) {
      throw std::runtime_error(e.what());
    }
    const auto index = tapes_.add(std::move(name), hash, std::move(blocks));
    if (!tapes_.current()) {
      select(slot, index);
    }
    return index;
  }

  void select(std::size_t slot, std::optional<std::size_t> index) override {
    if (slot != tape_slot_) {
      return;
    }
    tapes_.set_current(index);
    load_tape();
  }

  void remove(std::size_t slot, std::size_t index) override {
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
    return slot == tape_slot_ ? tapes_.names() : std::vector<std::string>{};
  }
  [[nodiscard]] std::optional<std::size_t> current(std::size_t slot) const override {
    return slot == tape_slot_ ? tapes_.current() : std::nullopt;
  }
  [[nodiscard]] std::optional<Written> written(std::size_t slot, std::size_t index) const override {
    if (slot == tape_slot_ && tapes_.current() == index && machine_->deck.has_recordings()) {
      return Written{devices::write_csw(machine_->deck.blocks()), "csw"};
    }
    return std::nullopt;
  }
  bool seek(std::size_t slot, std::size_t position) override {
    if (slot != tape_slot_ || position >= machine_->deck.blocks().size()) {
      return false;
    }
    machine_->deck.set_current_block(static_cast<int>(position));
    return true;
  }
  [[nodiscard]] std::optional<std::size_t> position(std::size_t slot) const override {
    if (slot != tape_slot_ || !machine_->deck.loaded()) {
      return std::nullopt;
    }
    return static_cast<std::size_t>(machine_->deck.current_block());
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
        if (kind == devices::TapeInfo::Program) {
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
    return {"Play Tape", "Stop Tape", "Rewind Tape", "Next Tape Block", "Previous Tape Block", "Record Tape"};
  }
  [[nodiscard]] bool tape_recording() const override { return machine_->deck.recording(); }
  [[nodiscard]] std::optional<BlankTape> blank_tape() const override {
    return BlankTape{devices::write_csw({}), "csw"};
  }

  // ---- DriveLight ----

  [[nodiscard]] bool light_on() const override { return machine_->tape_motor() || machine_->deck.recording(); }
  [[nodiscard]] std::string light_label() const override { return "Tape"; }

  // ---- OnScreenKeyboard ----

  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return mc10::keyboard_rows(model_); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {model_ == Model::Mc10 ? "mc10" : "alice"}; }

  // ---- Debuggable, Disassembler, Tracer and ExecHooks ----

  [[nodiscard]] std::vector<RegisterValue> registers() const override {
    const auto& c = machine_->cpu;
    return {{"A", c.A, 8}, {"B", c.B, 8}, {"D", c.d(), 16}, {"X", c.X, 16}, {"S", c.S, 16},
            {"PC", c.PC, 16}, {"CC", c.CC, 8},
            {"Latch", machine_->latch(), 8}};
  }
  bool set_register(std::string_view name, std::uint64_t value) override {
    auto& c = machine_->cpu;
    const auto v8 = static_cast<std::uint8_t>(value);
    const auto v16 = static_cast<std::uint16_t>(value);
    if (name == "A") { c.A = v8; return true; }
    if (name == "B") { c.B = v8; return true; }
    if (name == "D") { c.set_d(v16); return true; }
    if (name == "X") { c.X = v16; return true; }
    if (name == "S") { c.S = v16; return true; }
    if (name == "PC") { c.PC = v16; return true; }
    if (name == "CC") { c.CC = v8; return true; }
    return false;
  }
  [[nodiscard]] std::uint64_t total_cycles() const override {
    return static_cast<std::uint64_t>(machine_->ticks() / mc10::Machine::kCpuTicks);
  }

  [[nodiscard]] std::string cpu_name() const override { return "6803"; }
  [[nodiscard]] std::string pc_register() const override { return "PC"; }
  [[nodiscard]] Disassembly disassemble(std::uint64_t address) const override {
    auto d = devices::disassemble_m6801(static_cast<std::uint16_t>(address), peek());
    return {std::move(d.text), d.length};
  }
  [[nodiscard]] std::string trace_header() const override {
    return "6803: PC, opcode, registers (A, B, X, S, CC), cycles";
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
  bool set_ram_access_hook(std::function<void(std::uint64_t address, bool write)> hook) override {
    mem_hook_ = std::move(hook);
    hook_cpu();
    return true;
  }
  void hook_cpu() {
    auto& m = *machine_;
    m.mem_access_hook = mem_hook_;
    if (port_hook_) {
      m.io_write_hook = [this](std::uint16_t a, std::uint8_t v) { port_hook_(a, v); };
    } else {
      m.io_write_hook = nullptr;
    }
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
        const auto d = devices::disassemble_m6801(pc, peek());
        std::string flags = "..hinzvc";
        for (int i = 0; i < 8; ++i) {
          if ((c.CC & (0x80 >> i)) != 0) {
            flags[static_cast<std::size_t>(i)] =
                static_cast<char>(flags[static_cast<std::size_t>(i)] - 32);
          }
        }
        trace_sink_({"$" + hex(pc, 4) + "  " + d.text,
                     "A:" + hex(c.A, 2) + " B:" + hex(c.B, 2) + " X:" + hex(c.X, 4) + " S:" + hex(c.S, 4) +
                         " CC:" + flags + " Cy:" + std::to_string(machine_->ticks() / mc10::Machine::kCpuTicks)});
      }
      if (exec_hook_) {
        exec_hook_(pc);
      }
      if (step_hook_) {
        step_hook_({pc, machine_->cpu.S, interrupt});
      }
    };
  }
  [[nodiscard]] std::function<std::uint8_t(std::uint16_t)> peek() const {
    return [m = machine_.get()](std::uint16_t a) { return m->peek(a); };
  }

  // ---- MemoryDomains ----

  [[nodiscard]] std::span<MemoryDomain* const> domains() override {
    if (domain_ptrs_.empty()) {
      ram_domain_.rebind(std::span(machine_->ram));
      rom_domain_.rebind(std::span(const_cast<std::vector<std::uint8_t>&>(machine_->config().rom)));
      if (machine_->uses_ef9345()) {
        video_ram_domain_.rebind(machine_->ef9345_video_ram());
        charset_domain_.rebind(std::span(const_cast<std::vector<std::uint8_t>&>(machine_->config().charset)));
        domain_ptrs_ = {&ram_domain_, &video_ram_domain_, &rom_domain_, &charset_domain_, &bus_domain_};
      } else {
        domain_ptrs_ = {&ram_domain_, &bus_domain_, &rom_domain_};
      }
    }
    return domain_ptrs_;
  }
  [[nodiscard]] MemoryDomain* main_memory() override { return domains()[0]; }

  std::unique_ptr<mc10::Machine> machine_;
  mc10::Config base_;
  Model model_ = Model::Mc10;
  int volume_ = 75;
  FrameCounters counters_;

  // the TV's decoder (cosmetic: not state)
  bool composite_ = false;
  devices::TvDecoder decoder_;
  std::vector<float> sig_y_, sig_u_, sig_v_;
  std::vector<std::uint32_t> decoded_;
  std::span<const std::int16_t> audio_;

  ControllerDefinition controller_def_;
  struct KeyButton {
    std::size_t index;
    int row, column;
  };
  std::vector<KeyButton> key_buttons_;
  std::size_t btn_reset_ = 0, btn_power_ = 0;
  std::array<bool, 8> held_{};  // power, reset, 6 tape
  std::vector<std::size_t> tape_buttons_;

  std::vector<MediaSlot> media_slots_;
  std::size_t tape_slot_ = 0;
  MediaQueue<std::vector<devices::TapeBlock>> tapes_;
  std::optional<std::size_t> in_deck_;

  std::function<void(const TraceLine&)> trace_sink_;
  std::function<void(std::uint64_t)> exec_hook_;
  std::function<void(const Step&)> step_hook_;
  std::function<void(std::uint64_t, std::uint8_t)> port_hook_;
  std::function<void(std::uint64_t, bool)> mem_hook_;

  ByteSpanDomain ram_domain_{"RAM", {}};
  ByteSpanDomain video_ram_domain_{"Video RAM", {}};
  ByteSpanDomain rom_domain_{"BASIC ROM", {}, false};
  ByteSpanDomain charset_domain_{"Character ROM", {}, false};
  BusDomain bus_domain_;
  std::vector<MemoryDomain*> domain_ptrs_;
};

class Mc10Factory final : public CoreFactory {
public:
  // The machine's presets (docs/machine-configuration.md): each model, then its common expansions.
  [[nodiscard]] std::vector<emu::MachinePreset> presets() const override {
    auto presets = emu::model_presets(sync_schema(), "model", "");
    presets.push_back(
        {"mc10-20k",
         "TRS-80 MC-10 with the 16K RAM pack",
         "The MC-10 with 20K.",
         {{"model", emu::SettingValue(std::string("MC10"))}, {"ram", emu::SettingValue(std::string("20K"))}}});
    return presets;
  }

  [[nodiscard]] const CoreInfo& info() const override {
    static const CoreInfo kInfo{
        "mc10", "", "TRS-80 MC-10 / Matra Alice", "TRS-80 MC-10 & Matra Alice", "Vitrine contributors",
        "Tandy's TRS-80 MC-10, the 4K Micro Color Computer, and its French cousins the Matra & Hachette Alice, "
        "Alice 32 and Alice 90: an MC6803 at 0.89 MHz, the MC6847 or EF9345 video chip's text and graphics, "
        "1-bit sound and cassette tapes.",
        "Tandy", 1983};
    return kInfo;
  }
  [[nodiscard]] std::span<const vitrine::emu::ModelParts> parts() const override {
    static constexpr vitrine::emu::ModelParts kParts[] = {
        {"", "Motorola 6803, 0.89 MHz", "Motorola MC6847", "beeper", "4K", "cassette"},
        {"Alice32", "Motorola 6803, 1 MHz", "Thomson EF9345", "", "16K", ""},
        {"Alice90", "Motorola 6803, 1 MHz", "Thomson EF9345", "", "32K", ""},
    };
    return kParts;
  }
  [[nodiscard]] const SettingsSchema& sync_schema() const override { return sync_schema_instance(); }
  [[nodiscard]] const SettingsSchema& settings_schema() const override { return settings_schema_instance(); }
  [[nodiscard]] std::span<const FirmwareRequirement> firmware() const override {
    using S = KnownDump::Status;
    static const std::vector<FirmwareRequirement> kFirmware = {
        {"mc10.mc10", "TRS-80 MC-10 BASIC ROM", true,
         {{"4afff2b4c120334481aab7b02c3552bf76f1bc43", 8192, "mc10.rom", S::Ideal}}},
        {"mc10.alice", "Matra Alice BASIC ROM", false,
         {{"c2166b91e6396a311f486832012aa43e0d2b19f8", 8192, "alice.rom", S::Ideal}}},
        {"mc10.alice32", "Matra Alice 32/90 BASIC ROM", false,
         {{"f34e61c3cf711fb59ff4f1d4c0d2863dab0ab5d1", 16384, "alice32.rom", S::Ideal}}},
        {"mc10.alice32.charset", "Matra Alice 32/90 EF9345 character ROM", false,
         {{"d0ef530be33bfc296314e7152302d95fdf9520fc", 8192, "charset.rom", S::Ideal}}},
    };
    return kFirmware;
  }
  [[nodiscard]] std::map<std::string, std::string> default_bindings() const override {
    return mc10::default_bindings();
  }
  [[nodiscard]] std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Mc10Core>(params);
  }
};

} // namespace

const emu::CoreFactory& mc10_factory() {
  static const Mc10Factory factory;
  return factory;
}

} // namespace vitrine::cores
