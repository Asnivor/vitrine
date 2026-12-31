// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
#include "cores/psx/psx.h"

#include "common/zip_reader.h"
#include "cores/psx/board.h"
#include "cores/psx/controls.h"
#include "cores/psx/disc_id.h"
#include "cores/shared/cartridge_batteries.h"
#include "cores/shared/disc_slot.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/psx_card_file.h"
#include "cores/shared/slot_bay.h"

#include <algorithm>
#include <array>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace vitrine::cores {
namespace psx {
using namespace vitrine::emu;

namespace {

const Model& selected_model(const CoreCreateParams& params) {
  const auto& id = params.sync_settings.get_string("model");
  for (const auto& model : kModels) {
    if (id == model.id) {
      return model;
    }
  }
  throw std::runtime_error("Unknown PlayStation model: " + id);
}

std::span<const FirmwareRequirement> bios_images() {
  static const FirmwareRequirement kFirmware[] = {
      {"psx.30a", "PlayStation BIOS 3.0A", true,
       {{"0555c6fae8906f3f09baf5988f00e55f88e9f30b", Board::kRomBytes, "ps-30a.bin"},
        {"8aed56950e57bbe4c2dbbe22934a3b2cc72d078b", 1563534, "psu.zip"},
        {"b1670810e052f55221e24142eec86059c890407f", 527832, "psa.zip"}}},
      {"psx.10j", "PlayStation BIOS 1.0J", false,
       {{"343883a7b555646da8cee54aadd2795b6e7dd070", Board::kRomBytes, "ps-10j.bin"},
        {"d89d41f429d53e0d9ae36302c256abd9a609002f", 2348152, "psj.zip"}}},
      {"psx.11j", "PlayStation BIOS 1.1J", false,
       {{"b06f4a861f74270be819aa2a07db8d0563a7cc4e", Board::kRomBytes, "ps-11j.bin"},
        {"d89d41f429d53e0d9ae36302c256abd9a609002f", 2348152, "psj.zip"}}},
      {"psx.20a", "PlayStation BIOS 2.0A", false,
       {{"649895efd79d14790eabb362e94eb0622093dfb9", Board::kRomBytes, "ps-20a.bin"},
        {"8aed56950e57bbe4c2dbbe22934a3b2cc72d078b", 1563534, "psu.zip"}}},
      {"psx.20e", "PlayStation BIOS 2.0E", false,
       {{"20b98f3d80f11cbf5a7bfd0779b0e63760ecc62c", Board::kRomBytes, "ps-20e.bin"},
        {"b7b74eb6e2e25c65ffcf4bb09283bc7aecb6d05a", 1845124, "pse.zip"}}},
      {"psx.21a", "PlayStation BIOS 2.1A", false,
       {{"ca7af30b50d9756cbd764640126c454cff658479", Board::kRomBytes, "ps-21a.bin"},
        {"8aed56950e57bbe4c2dbbe22934a3b2cc72d078b", 1563534, "psu.zip"}}},
      {"psx.21e", "PlayStation BIOS 2.1E", false,
       {{"76cf6b1b2a7c571a6ad07f2bac0db6cd8f71e2cc", Board::kRomBytes, "ps-21e.bin"},
        {"b7b74eb6e2e25c65ffcf4bb09283bc7aecb6d05a", 1845124, "pse.zip"}}},
      {"psx.21j", "PlayStation BIOS 2.1J", false,
       {{"e38466a4ba8005fba7e9e3c7b9efeba7205bee3f", Board::kRomBytes, "ps-21j.bin"},
        {"d89d41f429d53e0d9ae36302c256abd9a609002f", 2348152, "psj.zip"}}},
      {"psx.22a", "PlayStation BIOS 2.2A", false,
       {{"10155d8d6e6e832d6ea66db9bc098321fb5e8ebf", Board::kRomBytes, "ps-22a.bin"},
        {"8aed56950e57bbe4c2dbbe22934a3b2cc72d078b", 1563534, "psu.zip"}}},
      {"psx.22d", "PlayStation BIOS 2.2D", false,
       {{"73107d468fc7cb1d2c5b18b269715dd889ecef06", Board::kRomBytes, "ps-22d.bin"},
        {"d89d41f429d53e0d9ae36302c256abd9a609002f", 2348152, "psj.zip"}}},
      {"psx.22e", "PlayStation BIOS 2.2E", false,
       {{"b6a11579caef3875504fcf3831b8e3922746df2c", Board::kRomBytes, "ps-22e.bin"},
        {"b7b74eb6e2e25c65ffcf4bb09283bc7aecb6d05a", 1845124, "pse.zip"}}},
      {"psx.22j", "PlayStation BIOS 2.2J", false,
       {{"ffa7f9a7fb19d773a0c3985a541c8e5623d2c30d", Board::kRomBytes, "ps-22j.bin"},
        {"d89d41f429d53e0d9ae36302c256abd9a609002f", 2348152, "psj.zip"}}},
      {"psx.30e", "PlayStation BIOS 3.0E", false,
       {{"f6bc2d1f5eb6593de7d089c425ac681d6fffd3f0", Board::kRomBytes, "ps-30e.bin"},
        {"b7b74eb6e2e25c65ffcf4bb09283bc7aecb6d05a", 1845124, "pse.zip"}}},
      {"psx.30j", "PlayStation BIOS 3.0J", false,
       {{"b05def971d8ec59f346f2d9ac21fb742e3eb6917", Board::kRomBytes, "ps-30j.bin"},
        {"d89d41f429d53e0d9ae36302c256abd9a609002f", 2348152, "psj.zip"}}},
      {"psx.40j", "PlayStation BIOS 4.0J", false,
       {{"77b10118d21ac7ffa9b35f9c4fd814da240eb3e9", Board::kRomBytes, "ps-40j.bin"},
        {"d89d41f429d53e0d9ae36302c256abd9a609002f", 2348152, "psj.zip"}}},
      {"psx.41a", "PlayStation BIOS 4.1A", false,
       {{"14df4f6c1e367ce097c11deae21566b4fe5647a9", Board::kRomBytes, "ps-41a.bin"},
        {"8aed56950e57bbe4c2dbbe22934a3b2cc72d078b", 1563534, "psu.zip"},
        {"b1670810e052f55221e24142eec86059c890407f", 527832, "psa.zip"}}},
      {"psx.41e", "PlayStation BIOS 4.1E", false,
       {{"8d5de56a79954f29e9006929ba3fed9b6a418c1d", Board::kRomBytes, "ps-41e.bin"},
        {"b7b74eb6e2e25c65ffcf4bb09283bc7aecb6d05a", 1845124, "pse.zip"}}},
      {"psx.41w", "PlayStation BIOS 4.1W", false,
       {{"1b0dbdb23da9dc0776aac58d0755dc80fea20975", Board::kRomBytes, "ps-41a,w.bin"},
        {"d89d41f429d53e0d9ae36302c256abd9a609002f", 2348152, "psj.zip"}}},
      {"psx.43j", "PlayStation BIOS 4.3J", false,
       {{"339a48f4fcf63e10b5b867b8c93cfd40945faf6c", Board::kRomBytes, "psone-43j.bin"},
        {"d89d41f429d53e0d9ae36302c256abd9a609002f", 2348152, "psj.zip"}}},
      {"psx.44e", "PlayStation BIOS 4.4E", false,
       {{"beb0ac693c0dc26daf5665b3314db81480fa5c7c", Board::kRomBytes, "psone-44e.bin"},
        {"b7b74eb6e2e25c65ffcf4bb09283bc7aecb6d05a", 1845124, "pse.zip"}}},
      {"psx.45a", "PlayStation BIOS 4.5A", false,
       {{"dcffe16bd90a723499ad46c641424981338d8378", Board::kRomBytes, "psone-45a.bin"},
        {"8aed56950e57bbe4c2dbbe22934a3b2cc72d078b", 1563534, "psu.zip"}}},
      {"psx.45e", "PlayStation BIOS 4.5E", false,
       {{"dbc7339e5d85827c095764fc077b41f78fd2ecae", Board::kRomBytes, "psone-45e.bin"},
        {"b7b74eb6e2e25c65ffcf4bb09283bc7aecb6d05a", 1845124, "pse.zip"}}},
  };
  return kFirmware;
}

std::vector<std::byte> firmware_bytes(const CoreCreateParams& params, const Model& model) {
  const auto& dumps = std::ranges::find(bios_images(), model.firmware, &FirmwareRequirement::id)->known_dumps;
  const auto& file = dumps.front().label;
  const auto bytes = params.firmware ? params.firmware(model.firmware) : std::nullopt;
  if (bytes) {
    const auto raw = std::as_bytes(std::span(*bytes));
    if (raw.size() == Board::kRomBytes) {
      return {raw.begin(), raw.end()};
    }
    if (raw.size() > 4 && (*bytes)[0] == 'P' && (*bytes)[1] == 'K') {
      ZipReader set(raw);
      auto member = set.read(file);
      if (member && member->size() == Board::kRomBytes) {
        return std::move(*member);
      }
    }
  }
  throw std::runtime_error(std::string(model.label) + " needs 512K BIOS firmware, " + file + " or " +
                           dumps[1].label + ".");
}

// The subchannel file that LibCrypt checks, from the user's firmware folder. Only European games have it.
std::vector<std::uint8_t> protected_subcode(const FirmwareProvider& find, const Cdrom::Disc& disc,
                                            std::string_view name) {
  const auto id = disc_id(disc);
  if (!find || id.serial.size() < 3 || id.serial[2] != 'E') {
    return {};
  }
  const auto image = name.substr(0, std::min(name.rfind('.'), name.size()));
  auto names = std::string(kSubcodeFirmware) + id.serial + ' ' + id.date + '|';
  names.append(image).append("|").append(id.serial);
  return find(names).value_or(std::vector<std::uint8_t>{});
}

Modchip selected_chip(const CoreCreateParams& params) {
  const auto& chip = params.sync_settings.get_string("modchip");
  return chip == "permanent" ? Modchip::Permanent : chip == "stealth" ? Modchip::Stealth : Modchip::None;
}

class Debug final : public CpuDebug {
public:
  explicit Debug(Board& board) : board_(board) {}

  std::vector<RegisterValue> registers() const override {
    const auto& cpu = board_.cpu();
    std::vector<RegisterValue> registers;
    for (unsigned i = 0; i < 32; ++i) {
      registers.push_back({"R" + std::to_string(i), cpu.reg(i), 32});
    }
    registers.push_back({"PC", cpu.pc(), 32});
    registers.push_back({"HI", cpu.hi(), 32});
    registers.push_back({"LO", cpu.lo(), 32});
    registers.push_back({"SR", cpu.control(cpu.kStatus), 32});
    registers.push_back({"CAUSE", cpu.control(cpu.kCause), 32});
    registers.push_back({"EPC", cpu.control(cpu.kEpc), 32});
    const auto& gpu = board_.gpu();
    registers.push_back({"GPUSTAT", gpu.status(), 32});
    registers.push_back({"DisplayStart", gpu.display_start(), 19});
    registers.push_back({"HorizontalRange", gpu.horizontal(), 24});
    registers.push_back({"VerticalRange", gpu.vertical(), 20});
    const auto& drive = board_.drive();
    registers.push_back({"CdCommand", drive.command(), 8});
    registers.push_back({"CdStatus", drive.status(), 8});
    registers.push_back({"CdMode", drive.mode(), 8});
    registers.push_back({"CdInterrupt", drive.interrupt(), 8});
    registers.push_back({"CdPosition", static_cast<unsigned>(drive.position()), 32});
    return registers;
  }

  bool set_register(std::string_view name, std::uint64_t value) override {
    if (name == "PC") {
      board_.cpu().set_pc(static_cast<unsigned>(value));
      return true;
    }
    for (unsigned i = 1; i < 32; ++i) {
      if (name == "R" + std::to_string(i)) {
        board_.cpu().set_register(i, static_cast<unsigned>(value));
        return true;
      }
    }
    return false;
  }

  std::uint64_t total_cycles() const override { return board_.cpu().clock(); }
  std::string cpu_name() const override { return "R3000A"; }
  std::string pc_register() const override { return "PC"; }
  Disassembly disassemble(std::uint64_t address) const override {
    const auto pc = static_cast<unsigned>(address) & ~3u;
    return {devices::R3000::disassemble(pc, board_.peek(pc)), 4};
  }
  std::string trace_header() const override { return "PC, opcode, instruction, registers, CY"; }

private:
  unsigned stack_pointer() const override { return board_.cpu().reg(29); }
  std::string trace_instruction(unsigned pc) const override {
    const auto word = board_.peek(pc);
    return hex(pc, 8) + "  " + hex(word, 8) + "  " + devices::R3000::disassemble(pc, word);
  }
  std::string trace_registers() const override {
    std::string line;
    for (unsigned i = 1; i < 32; ++i) {
      line += "R" + std::to_string(i) + "=" + hex(board_.cpu().reg(i), 8) + " ";
    }
    return line;
  }
  Board& board_;
};

// The debug bus never consumes a FIFO word or clears a timer flag.
class Domain final : public MemoryDomain {
public:
  Domain(Board& board, std::string_view name, unsigned base, std::uint64_t bytes, bool writable = true)
      : board_(board), name_(name), base_(base), bytes_(bytes), writable_(writable) {}

  std::string_view name() const override { return name_; }
  std::uint64_t size() const override { return bytes_; }
  bool writable() const override { return writable_; }

  std::uint8_t peek(std::uint64_t address) const override {
    const auto offset = static_cast<unsigned>(address % bytes_);
    if (name_ == "SPU RAM") {
      return static_cast<std::uint8_t>(board_.spu().ram()[offset / 2] >> ((offset & 1) * 8));
    }
    if (name_ == "VRAM") {
      return static_cast<std::uint8_t>(board_.gpu().vram()[offset / 2] >> ((offset & 1) * 8));
    }
    return static_cast<std::uint8_t>(board_.peek(base_ + offset) >> ((offset & 3) * 8));
  }

  void poke(std::uint64_t address, std::uint8_t value) override {
    const auto offset = static_cast<unsigned>(address % bytes_);
    if (name_ == "VRAM" || name_ == "SPU RAM") {
      auto& word = name_ == "VRAM" ? board_.gpu().vram()[offset / 2] : board_.spu().ram()[offset / 2];
      const unsigned shift = (offset & 1) * 8;
      word = static_cast<std::uint16_t>((word & ~(255u << shift)) | (value << shift));
    } else if (writable_) {
      board_.poke(base_ + offset, value);
    }
  }

private:
  Board& board_;
  std::string_view name_;
  unsigned base_;
  std::uint64_t bytes_;
  bool writable_;
};

class Machine final : public MachineBase, public Vibration {
public:
  explicit Machine(const CoreCreateParams& params)
      : MachineBase("PlayStation", Board::kClock, 566140), model_(selected_model(params)),
        rom_(firmware_bytes(params, model_)), message_(params.message), chip_(selected_chip(params)),
        board_(std::make_unique<Board>(rom_, model_, chip_)) {
    controls_.connect(ports_, controller_, params.sync_settings);
    board_->attach(ports_);
    put_settings(params.settings);
    add_power_buttons();
    bay_.attach(disc_slot_);
    bay_.attach(program_slot_);
    bay_.attach(card1_);
    bay_.attach(card2_);
    disc_slot_.find_subcode([find = params.firmware](const Cdrom::Disc& disc, std::string_view name) {
      return protected_subcode(find, disc, name);
    });
    Ports::format(blank_);
    connect_cards();
    offer<SaveRam>(battery_);
    offer<MediaBay>(bay_);
    offer<Vibration>(*this);
    add_domain(ram_);
    add_domain(bus_);
    add_domain(scratch_);
    add_domain(vram_);
    add_domain(spu_);
    add_domain(bios_);
    add_domain(card1_domain_);
    add_domain(card2_domain_);
    offer_debugger(debug_);
    board_->attach(debug_);
    board_->use_recompiler(recompiler_);
  }

  std::span<const Motors> motors() const override { return motors_; }

  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_frame(input);
    controls_.sample(ports_, input, (board_->gpu().mode() & 8) != 0);
    const auto cycles = static_cast<int>(board_->run_field());
    polled_ = ports_.polled;
    for (std::size_t i = 0; i < motors_.size(); ++i) {
      const Pad& pad = ports_.pads[i];
      motors_[i] = {static_cast<float>(pad.large) / 255.0f, pad.small != 0 ? 1.0f : 0.0f};
    }
    render_audio_ = flags.render_audio;
    if (message_ && board_->drive().protection_missing()) {
      message_("This game is copy-protected (LibCrypt) and will go wrong later on: the disc image lacks the "
               "subchannel data it checks. Put its .sbi or .lsd file beside the image, with the same name, or in "
               "the firmware folder, and insert the disc again.");
      message_ = {}; // once
    }
    advance_clock(cycles);
    return end_frame(flags, cycles);
  }

  Rational refresh_rate() const override {
    const auto mode = board_->gpu().mode();
    const bool pal = (mode & 8) != 0;
    const auto half_lines = (pal ? 628u : 526u) - ((mode & 32) != 0 ? 1 : 0);
    return {(model_.pal() ? 53'203'425u : 53'693'175u) * 2, (pal ? 3406u : 3413u) * half_lines};
  }

  VideoView video() const override {
    VideoView view{board_->picture(), board_->width(), board_->height(), board_->width(), 640, 480};
    if (crops_borders_) {
      view.used = board_->in_sight();
      view.unframed = board_->drawn();
    }
    return view;
  }

  AudioView audio() const override {
    return render_audio_ ? AudioView{board_->audio()} : AudioView{};
  }

  void put_settings(const SettingsValues& settings) override {
    recompiler_ = settings.get_bool("recompiler");
    board_->use_recompiler(recompiler_);
    crops_borders_ = settings.get_string("borders") == "crop";
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("psx", 2, [&] {
      disc_slot_.sync_state(archive);
      program_slot_.sync_state(archive);
      card1_.sync_state(archive);
      card2_.sync_state(archive);
      battery_.sync_state(archive);
      ports_.sync_state(archive);
      board_->sync_state(archive);
    });
  }

private:
  void connect_cards() {
    battery_.remove();
    for (unsigned i = 0; i < 2; ++i) {
      const auto& source = originals_[i];
      const auto id = "card" + std::to_string(i + 1);
      if (source.empty()) {
        battery_.add(id, ports_.cards[i], blank_);
      } else {
        battery_.add(id + "-" + std::to_string(fnv1a64(std::as_bytes(std::span(source)))), ports_.cards[i], source);
      }
    }
  }

  ImageSlot card_slot(unsigned i) {
    const auto number = std::to_string(i + 1);
    ImageSlot slot({"card" + number, "Memory card " + number, kPsxCardExtensions}, check_psx_card,
                   [this, i](auto bytes, const auto& name, bool restored) {
                     originals_[i] = devices::psx_card_with(bytes, name);
                     connect_cards();
                     if (!restored) {
                       ports_.card_changed(i);
                     }
                   });
    slot.holds_cards({[this, i](auto file, const auto& name) { return psx_card_as_file(file, name, ports_.cards[i]); },
                      [this, i] { return battery_.changed(ports_.cards[i]); },
                      [this, i] { battery_.kept_elsewhere(ports_.cards[i]); },
                      [] { return psx_card_as_file({}, {}, devices::blank_psx_card()); }});
    return slot;
  }

  void power_on() override {
    std::destroy_at(board_.get());
    std::construct_at(board_.get(), rom_, model_, chip_);
    ports_.reset();
    board_->attach(ports_);
    board_->drive().insert(disc_, false, true);
    board_->attach(debug_);
    board_->use_recompiler(recompiler_);
    board_->program(program_ ? &*program_ : nullptr, false);
  }
  void reset_line() override { power_on(); }

  const Model& model_;
  std::vector<std::byte> rom_;
  MessageSink message_;
  Modchip chip_;
  std::array<Motors, 8> motors_{};
  bool render_audio_ = false;
  bool recompiler_ = false;
  bool crops_borders_ = false; // a cosmetic setting
  std::unique_ptr<Board> board_;
  Debug debug_{*board_};
  Ports ports_;
  Controls controls_;
  Ports::Card blank_{};
  std::array<std::vector<std::uint8_t>, 2> originals_;
  CartridgeBatteries battery_{"psx-cards"};
  ImageSlot card1_ = card_slot(0);
  ImageSlot card2_ = card_slot(1);
  ByteSpanDomain card1_domain_{"Memory card 1", ports_.cards[0]};
  ByteSpanDomain card2_domain_{"Memory card 2", ports_.cards[1]};
  std::optional<Program> program_;
  const Cdrom::Disc* disc_ = nullptr;
  DiscSlot disc_slot_{"cdrom", "CD-ROM", [this](const Cdrom::Disc* disc, bool restored) {
    disc_ = disc;
    board_->drive().insert(disc, restored, board_->cpu().clock() == 0);
  }, true};
  ImageSlot program_slot_{
      {"program", "Program", {"exe", "psexe", "cpe"}, false},
      [](auto bytes, const auto&) { static_cast<void>(Program(bytes)); },
      [this](auto bytes, const auto&, bool restored) {
        program_.reset();
        if (!bytes.empty()) {
          program_.emplace(bytes);
        }
        if (!restored && program_ && board_->cpu().clock() != 0) {
          power_on();
        }
        board_->program(program_ ? &*program_ : nullptr, restored);
      }};
  SlotBay bay_;
  Domain ram_{*board_, "Main RAM", 0, 0x200000};
  Domain bus_{*board_, "System Bus", 0, 0x100000000ull};
  Domain scratch_{*board_, "Scratchpad", 0x1f800000, 1024};
  Domain vram_{*board_, "VRAM", 0, 0x100000};
  Domain spu_{*board_, "SPU RAM", 0, 0x80000};
  Domain bios_{*board_, "BIOS", 0x1fc00000, Board::kRomBytes, false};
};

} // namespace

class Factory final : public CoreFactory {
public:
  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"psx", "", "PlayStation", "PlayStation", "Vitrine contributors",
                                "Sony's 1994 CD console and its compact PS one revision.", "Sony", 1994};
    return kInfo;
  }

  std::span<const ModelParts> parts() const override {
    static const auto kParts = [] {
      std::array<ModelParts, std::size(kModels)> parts{};
      for (std::size_t i = 0; i < parts.size(); ++i) {
        const auto& model = kModels[i];
        parts[i] = {model.id, "R3000A, 33.8688 MHz and GTE",
                    model.early_gpu ? "CXD8514Q, NTSC" : model.pal() ? "Sony GPU, PAL" : "Sony GPU, NTSC",
                    "SPU, 24 voices", "2M RAM, 1M VRAM, 512K SPU", "Double-speed CD-ROM"};
      }
      return parts;
    }();
    return kParts;
  }

  std::vector<MachinePreset> presets() const override {
    auto presets = model_presets(sync_schema());
    presets.push_back({"modchip", "SCPH-5501 with a modchip", "For discs without a licence mark, such as homebrew",
                       {{"model", "scph5501"}, {"modchip", "stealth"}}});
    return presets;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSchema = [] {
      SettingsSchema schema;
      std::vector<SettingOption> options;
      for (const auto& model : kModels) {
        options.push_back({model.id, model.label});
      }
      schema.add_enum("model", "Model", "Console and regional BIOS", "scph5501", std::move(options));
      schema.add_enum("modchip", "Modchip",
                      "A chip that lets the console start discs from other regions and copies without a licence mark. "
                      "Some later games refuse to run with a permanent one. It doesn't help with LibCrypt",
                      "none",
                      {{"none", "None"}, {"permanent", "Permanent (early chips)"}, {"stealth", "Stealth"}});
      Controls::settings(schema);
      return schema;
    }();
    return kSchema;
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSchema = [] {
      SettingsSchema schema;
      schema.add_bool("recompiler", "Recompiler",
                      "Translates the console's programs into this computer's own instructions, which is faster. What "
                      "the console does stays the same.",
                      true);
      schema.add_enum("borders", "Borders",
                      "The console leaves a black strip at the left and right of its picture, which a television's "
                      "frame mostly hid. Crop: without them. In a bezel the picture also loses a few lines at the "
                      "top and bottom, as it did behind a television's frame, so that it fills the screen. Show: "
                      "everything that the console sends. Recorded video keeps the whole picture unless Vitrine's "
                      "settings say otherwise.",
                      "crop", {{"crop", "Crop"}, {"show", "Show"}});
      return schema;
    }();
    return kSchema;
  }

  std::span<const FirmwareRequirement> firmware() const override { return bios_images(); }

  std::map<std::string, std::string> default_bindings() const override { return Controls::bindings(); }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Machine>(params);
  }
};

} // namespace psx

const emu::CoreFactory& psx_factory() {
  static const psx::Factory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
