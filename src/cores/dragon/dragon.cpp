// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Dragon 32 and 64, the Color Computers and their relatives (see docs/dragon.md). The machine is in machine.h; this is the core around it: settings,
// the controller, the firmware, the media slots and the services.

#include "cores/dragon/dragon.h"

#include "common/hash.h"
#include "cores/dragon/keyboard.h"
#include "cores/dragon/machine.h"
#include "devices/cpu/m6809/m6809_disassembler.h"
#include "devices/storage/floppy/analysis/disk_info.h"
#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/formats/flux/flux_tools.h"
#include "devices/storage/floppy/formats/jvc_vdk/jvc_vdk.h"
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
using dragon::Model;

constexpr std::array<const char*, 9> kTapeControls = {"Play Tape",       "Stop Tape",        "RTZ Tape",
                                                      "Record Tape",     "Insert Next Tape", "Insert Previous Tape",
                                                      "Next Tape Block", "Prev Tape Block",  "Get Tape Status"};

// ---- settings ----

const SettingsSchema& sync_schema_instance() {
  static const SettingsSchema schema = [] {
    SettingsSchema s;
    s.add_enum("model", "Model",
               "The machine to emulate. The Dragon 32 (1982) has 32K; the Dragon 64 (1983) has 64K, a second BASIC "
               "for its all-RAM mode (EXEC from the first) and a serial port. The Tandy Color Computer 2 is the "
               "American machine the Dragon was built from: NTSC (60 Hz, its artefact colours), 64K, Color and "
               "Extended BASIC, its own keyboard wiring. The Color Computer 3 (1986) is its successor: the GIME "
               "chip (an MMU, the palette, 640-pixel graphics and 80-column text, and the older chips' modes for "
               "their software), Super Extended BASIC in 32K of ROM, 128K or 512K of RAM; the PAL version runs at "
               "50 Hz. The Dragon 200 is Eurohard's Dragon 64 in a new case, and the 200-E its version for Spain, "
               "with lower case, accents and N with a tilde. The Tano Dragon is the Dragon 64 sold in America (NTSC). "
               "The Dragon Professional is the prototype known as the Alpha: a Dragon 64 with disk drives and a sound "
               "chip built in, which starts OS-9 from its boot ROM. The others are Color Computers made in Brazil "
               "(Prologica's CP 400s, Dynacom's MX-1600, the Color 64 and the CD-6809) and Mexico (the Micro-SEP), "
               "with BASICs of their own.",
               "Dragon32",
               {{"Dragon32", "Dragon 32"}, {"Dragon64", "Dragon 64"}, {"CoCo", "Tandy Color Computer 2"},
                {"CoCo3", "Tandy Color Computer 3 (NTSC)"}, {"CoCo3PAL", "Tandy Color Computer 3 (PAL)"},
                {"Dragon200", "Eurohard Dragon 200"}, {"Dragon200E", "Eurohard Dragon 200-E (Spanish)"},
                {"TanoDragon", "Tano Dragon (NTSC)"}, {"DragonPro", "Dragon Professional (Alpha)"},
                {"CP400", "Prol\xC3\xB3gica CP 400 Color"}, {"CP400II", "Prol\xC3\xB3gica CP 400 Color II"},
                {"MX1600", "Dynacom MX-1600"}, {"LZColor64", "LZ Color 64"}, {"CD6809", "Codimex CD-6809"},
                {"MicroSep", "Micro-SEP 1600"}});
    s.add_enum("ram", "RAM (CoCo 3)",
               "The Color Computer 3's RAM: 128K as shipped, or the 512K a later machine or an upgrade has. The "
               "GIME's MMU maps it in 8K blocks. The other machines' RAM is fixed by the model.",
               "128K", {{"128K", "128K"}, {"512K", "512K"}});
    s.add_enum(
        "dos", "Disk system",
        "The disk cartridge in the cartridge port: Dragon Data's DragonDOS (1.0), "
        "SuperDOS (E6, a corrected DragonDOS that most later software prefers), Tandy's Disk BASIC (RS-DOS "
        "1.1, the CoCos'), or none (tape only, and BASIC's whole memory free). A Dragon takes DragonDOS or "
        "SuperDOS, a CoCo RS-DOS (a CP 400 its maker's own version, Basic Disco, and a CD-6809 Codimex's). A "
        "ROM cartridge put in takes the DOS cartridge's place. The Dragon Professional's drives are built in, "
        "and it takes none of them.",
        "DragonDOS",
        {{"DragonDOS", "DragonDOS 1.0"}, {"SuperDOS", "SuperDOS E6"}, {"RSDOS", "RS-DOS 1.1"}, {"None", "None"}});
    s.add_enum("disk_drives", "Disk drives",
               "The drives fitted to a DOS cartridge or the Professional's built-in controller: two or four.", "2",
               {{"2", "Two"}, {"4", "Four"}});
    s.add_bool("auto_tape", "Auto start/stop tape",
               "Start the tape when the machine closes the cassette motor relay, and stop it when it opens it, as a "
               "recorder plugged into the motor socket does.",
               true);
    s.add_bool("accelerate_loaders", "Accelerate loaders",
               "BASIC's tape routines (a bit, a byte) run at once, outside the CPU, and the tape moves on by the time "
               "they would have taken (XRoar's fast loading): CLOAD and CLOADM in a fraction of the time, the bytes "
               "the same. Only the ROM's own routines; a game's own loader runs as ever. It changes emulation, so "
               "movies and states record it.",
               true);
    s.add_bool("printer", "Printer",
               "A printer on the Dragon's Centronics port, the Dragon 64's ACIA, or the CoCo's bit-banged serial "
               "port, printing to a file (the GUI keeps each print job in userdata/printer; the CLI's --printer names "
               "the file). LLIST and PRINT #-2 go to it, on a CoCo at 600 baud.",
               false);
    return s;
  }();
  return schema;
}

const SettingsSchema& settings_schema_instance() {
  static const SettingsSchema schema = [] {
    SettingsSchema s;
    s.add_int("volume", "Volume", "The sound's volume: the 6-bit DAC, the single-bit sound and the tape.", 75, 0, 100);
    s.add_enum("palette", "Colours",
               "The VDG's colours: as measured on a real Dragon 64 (XRoar's), or the data sheet's typical values.",
               "Dragon64", {{"Dragon64", "Measured (Dragon 64)"}, {"Ideal", "Data sheet"}});
    s.add_enum("signal", "Picture",
               "How the picture reaches the screen: clean (each colour as the video chip makes it, as XRoar shows a "
               "PAL Dragon), RGB to a monitor (the CoCo 3's CM-8, or the same picture clean), or through the "
               "modulator to a TV, a composite signal decoded as a TV decodes it (the luma's detail bleeding into "
               "colour, the colours softened, PAL's delay line). On Auto a Dragon is clean, a CoCo 2 composite (as "
               "most were) and a CoCo 3 RGB.",
               "Auto", {{"Auto", "Auto (a Dragon clean, a CoCo 2 composite, a CoCo 3 RGB)"},
                        {"RGB", "RGB (a CM-8 monitor)"}, {"Clean", "Clean"},
                        {"Composite", "TV (composite, through the modulator)"}});
    s.add_enum("artefact", "Artefact colours (CoCo)",
               "On an NTSC CoCo the high-resolution graphics' patterns show as colours on a TV: pixel pairs 00, 01, 10, "
               "11 as black, blue, red, white, or (the machine having powered up in the other phase, as a real one "
               "does at random) black, red, blue, white. Most games expect the first (XRoar's default).",
               "KBRW", {{"KBRW", "Black, blue, red, white"}, {"KRBW", "Black, red, blue, white"}});
    return s;
  }();
  return schema;
}

// A ROM a machine has: its firmware id and what a message calls it.
struct RomName {
  const char* id = nullptr;
  const char* what = "";
};
// What each model is built from: its ROM at &8000 (or that ROM's two halves), the second one, and its disk
// cartridge's when that isn't Tandy's.
struct ModelSetup {
  Model model;
  const char* value;  // the model setting's
  int ram_kb;
  RomName rom0;
  RomName rom0_high;  // the 8K at &A000, when the ROM is two chips
  RomName rom1;
  RomName disk{"coco.disk11", "Disk BASIC 1.1 (RS-DOS) ROM"};
};
constexpr RomName kLateBasic{"dragon.alpha_ba", "Dragon 64 BASIC (32K mode, the later version) ROM"};
constexpr RomName kDragon64Second{"dragon.d64_2", "Dragon 64 BASIC (64K mode) ROM"};
constexpr RomName kCp400Basic{"coco.cp400", "CP 400 BASIC ROM"};
constexpr RomName kCp450Disk{"coco.cp450", "CP 450 Basic Disco ROM"};
constexpr ModelSetup kModels[] = {
    {Model::Dragon32, "Dragon32", 32, {"dragon.d32", "Dragon 32 BASIC ROM"}, {}, {}},
    {Model::Dragon64, "Dragon64", 64, {"dragon.d64_1", "Dragon 64 BASIC (32K mode) ROM"}, {}, kDragon64Second},
    {Model::CoCo, "CoCo", 64, {"coco.extbas11", "Extended Color BASIC 1.1 ROM"},
     {"coco.bas12", "Color BASIC 1.2 ROM"}, {}},
    {Model::CoCo3, "CoCo3", 128, {"coco3.coco3", "Color Computer 3 (Super Extended BASIC) ROM"}, {}, {}},
    {Model::CoCo3PAL, "CoCo3PAL", 128, {"coco3.coco3p", "Color Computer 3 PAL (Super Extended BASIC) ROM"}, {}, {}},
    {Model::Dragon200, "Dragon200", 64, kLateBasic, {}, kDragon64Second},
    {Model::Dragon200E, "Dragon200E", 64, {"dragon.d200e_1", "Dragon 200-E BASIC (32K mode) ROM"}, {},
     {"dragon.d200e_2", "Dragon 200-E BASIC (64K mode) ROM"}},
    {Model::TanoDragon, "TanoDragon", 64, kLateBasic, {}, kDragon64Second},
    {Model::DragonPro, "DragonPro", 64, kLateBasic, {}, {"dragon.alpha_boot", "Dragon Professional boot ROM"}},
    {Model::CP400, "CP400", 64, kCp400Basic, {}, {}, kCp450Disk},
    {Model::CP400II, "CP400II", 64, kCp400Basic, {}, {}, kCp450Disk},
    {Model::MX1600, "MX1600", 64, {"coco.mx1600_ext", "MX-1600 Extended BASIC ROM"},
     {"coco.mx1600_bas", "MX-1600 BASIC ROM"}, {}},
    {Model::LZColor64, "LZColor64", 64, {"coco.lz64_ext", "Color 64 Extended BASIC ROM"},
     {"coco.lz64_bas", "Color 64 BASIC ROM"}, {}},
    {Model::CD6809, "CD6809", 64, {"coco.cd6809_ext", "CD-6809 Extended BASIC ROM"},
     {"coco.cd6809_bas", "CD-6809 BASIC ROM"}, {}, {"coco.cd6809_disk", "CD-6809 Disk BASIC ROM"}},
    {Model::MicroSep, "MicroSep", 64, {"coco.ms1600", "Micro-SEP 1600 BASIC ROM"}, {}, {}},
};

const ModelSetup& setup_of(std::string_view value) {
  for (const auto& setup : kModels) {
    if (value == setup.value) {
      return setup;
    }
  }
  return kModels[0];
}

using dragon::is_coco3;
using dragon::is_coco_board;
// The Color Computer's keyboard wiring, its disk controller and its cartridges.
bool is_coco_family(Model m) { return is_coco_board(m) || is_coco3(m); }

std::string hex(std::uint64_t v, int digits) {
  char buf[24];
  std::snprintf(buf, sizeof buf, "%0*llX", digits, static_cast<unsigned long long>(v));
  return buf;
}

std::string lower_ext(const std::string& name) {
  const auto dot = name.find_last_of('.');
  std::string e = dot == std::string::npos ? std::string() : name.substr(dot + 1);
  for (auto& c : e) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return e;
}

// A cartridge in the port: its ROM, and whether it starts itself (CART tied to Q).
struct Cartridge {
  std::vector<std::uint8_t> rom;
};

class Dragon final : public Core,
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
                     private ExecHooks,
                     private CartridgeInfo,
                     private emu::Printer {
public:
  explicit Dragon(const CoreCreateParams& params) : controller_def_("Dragon Controller") {
    const auto& sync = params.sync_settings;
    const ModelSetup& setup = setup_of(sync.get_string("model"));
    model_ = setup.model;
    const auto firmware = [&](std::string_view id, const char* what) {
      auto rom = params.firmware ? params.firmware(id) : std::nullopt;
      if (!rom) {
        throw std::runtime_error(std::string("The ") + what + " is missing (" + std::string(id) +
                                 "): see the firmware manager.");
      }
      return std::move(*rom);
    };
    base_.model = model_;
    base_.ram_kb = setup.ram_kb;
    if (is_coco3(model_) && sync.get_string("ram") == "512K") {
      base_.ram_kb = 512;
    }
    base_.rom0 = firmware(setup.rom0.id, setup.rom0.what);
    if (setup.rom0_high.id != nullptr) {
      // Extended Color BASIC at &8000, Color BASIC at &A000
      base_.rom0.resize(0x2000, 0xFF);
      auto high = firmware(setup.rom0_high.id, setup.rom0_high.what);
      high.resize(0x2000, 0xFF);
      base_.rom0.insert(base_.rom0.end(), high.begin(), high.end());
    }
    if (setup.rom1.id != nullptr) {
      base_.rom1 = firmware(setup.rom1.id, setup.rom1.what);
    }
    if (model_ == Model::Dragon200E) {
      base_.chargen = firmware("dragon.d200e_chars", "Dragon 200-E character ROM");
    }
    if (model_ == Model::MicroSep) {
      // one 32K chip: BASIC in its first half, and its last 4K at &F000 (MAME's ms1600)
      base_.rom0.resize(0x8000, 0xFF);
      base_.upper_rom.assign(base_.rom0.begin() + 0x7000, base_.rom0.end());
      base_.rom0.resize(0x4000);
    }
    // a Dragon takes DragonDOS or SuperDOS, a CoCo RS-DOS (the other machine's choice is taken as its own)
    auto dos = sync.get_string("dos");
    if (is_coco_family(model_) && (dos == "DragonDOS" || dos == "SuperDOS")) dos = "RSDOS";
    if (!is_coco_family(model_) && dos == "RSDOS") dos = "DragonDOS";
    if (model_ == Model::DragonPro) dos = "None";  // (its controller is on the board)
    if (dos == "DragonDOS") {
      dos_rom_ = firmware("dragon.dragondos", "DragonDOS 1.0 ROM");
    } else if (dos == "SuperDOS") {
      dos_rom_ = firmware("dragon.superdos", "SuperDOS E6 ROM");
    } else if (dos == "RSDOS") {
      dos_rom_ = firmware(setup.disk.id, setup.disk.what);
    }
    if (!dos_rom_.empty()) {
      base_.cart = dos == "RSDOS" ? dragon::CartKind::RsDos : dragon::CartKind::DragonDos;
      base_.cart_rom = dos_rom_;
    }
    base_.auto_tape = sync.get_bool("auto_tape");
    base_.accelerate_loaders = sync.get_bool("accelerate_loaders");
    base_.printer = sync.get_bool("printer");
    base_.drives = sync.get_string("disk_drives") == "4" ? 4 : 2;
    machine_ = std::make_unique<dragon::Machine>(base_);
    build_controller();
    tape_slot_ = media_slots_.size();
    media_slots_.push_back({"tape", "Tape", {"cas", "wav", "csw"}});
    cart_slot_ = media_slots_.size();
    media_slots_.push_back({"cartridge", "Cartridge", {"rom", "ccc", "dgn", "bin"}});
    if (machine_->has_dos()) {
      for (int d = 0; d < base_.drives; ++d) {
        drive_slot_[static_cast<std::size_t>(d)] = media_slots_.size();
        const char* id = d == 0 ? "drive_1" : d == 1 ? "drive_2" : d == 2 ? "drive_3" : "drive_4";
        const char* name = d == 0 ? "Drive 1" : d == 1 ? "Drive 2" : d == 2 ? "Drive 3" : "Drive 4";
        media_slots_.push_back({id, name, devices::with_flux_extensions({"vdk", "dsk", "jvc", "td0"})});
      }
    }
    put_settings(params.settings);
  }

  // ---- Core ----

  [[nodiscard]] bool coco3() const { return is_coco3(model_); }
  // a machine whose video is NTSC (its artefacts, its 60 Hz)
  [[nodiscard]] bool ntsc_video() const { return dragon::is_60hz(model_); }
  // the GIME's task registers as one number, for the debugger's registers
  [[nodiscard]] std::uint64_t gime_mmu_value() const {
    std::uint64_t value = 0;
    for (int i = 0; i < 16; ++i) {
      value = (value << 4) | (machine_->gime.peek_register(0x10 + i) & 0x0F);
    }
    return value;
  }

  [[nodiscard]] const ControllerDefinition& controller() const override { return controller_def_; }

  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    poll_input(input);
    auto& m = *machine_;
    m.input_read = false;
    m.execute_frame(flags.render_video);
    audio_ = m.end_audio_frame();
    if (composite_ && flags.render_video) {
      decode_composite();
    }
    if (!flags.render_audio) {
      audio_ = {};
    }
    ++counters_.frame;
    counters_.is_lag = !m.input_read;
    if (counters_.is_lag) {
      ++counters_.lag_count;
    }
    return {counters_.is_lag, static_cast<std::uint64_t>(m.last_frame_ticks() / 16)};
  }

  [[nodiscard]] VideoView video() const override {
    const auto& pic = composite_ ? decoded_ : machine_->picture();
    // pixel aspect: 720 half-pixels at 14.218 MHz are 747 square ones on a PAL screen (whose square pixels come at
    // 14.75 MHz), each line two of the 576-line picture's; on NTSC 617 at 14.32 against 12.27 MHz. The CoCo 3's
    // lines are its dot clock's: 746 square pixels on a PAL machine.
    const int h = machine_->picture_height();
    const int virtual_width =
        model_ == Model::CoCo3PAL ? 746 : ntsc_video() ? 617 : 747;
    return {pic.data(), dragon::Machine::kPictureWidth, h, dragon::Machine::kPictureWidth, virtual_width, 2 * h, 1};
  }
  [[nodiscard]] AudioView audio() const override { return {audio_}; }
  [[nodiscard]] Rational refresh_rate() const override {
    return Rational{static_cast<std::uint64_t>(machine_->tick_hz()),
                    static_cast<std::uint64_t>(machine_->frame_ticks())};
  }
  [[nodiscard]] FrameCounters counters() const override { return counters_; }
  void reset_counters() override { counters_ = {}; }

  void put_settings(const SettingsValues& s) override {
    volume_ = static_cast<int>(s.get_int("volume"));
    machine_->set_volume(volume_);
    machine_->set_palette(s.get_string("palette") == "Ideal" ? 1 : 0);
    const auto& signal = s.get_string("signal");
    const bool ntsc = ntsc_video();
    // a CoCo 3's Auto is its RGB monitor; a CoCo 2's and its clones', the modulator
    composite_ = signal == "Composite" || (signal == "Auto" && is_coco_board(model_));
    artefact_red_blue_ = s.get_string("artefact") == "KRBW";
    devices::TvDecoder::Params p;
    p.standard = ntsc ? devices::TvDecoder::Standard::Ntsc : devices::TvDecoder::Standard::Pal;
    p.input = devices::TvDecoder::Input::Composite;
    // the subcarrier against the VDG's half-pixel clock: PAL 4.43361875 MHz at 14.218 MHz, 29/93 (XRoar's ratio);
    // NTSC 3.579545 MHz at 14.31818 MHz, exactly a quarter (which makes the artefact colours)
    p.subcarrier_num = ntsc ? 1 : 29;
    p.subcarrier_den = ntsc ? 4 : 93;
    p.delay_line = !ntsc;
    p.pixel_hz = static_cast<double>(dragon::Machine::tick_hz_of(model_));
    p.luma_hz = 3'000'000.0;  // through the TV's tuner
    p.chroma_hz = 800'000.0;
    p.chroma_scale = 1.0f;
    decoder_.set_params(p);
  }

  // The frame's picture through the modulator and a TV's decoder.
  void decode_composite() {
    const auto& m = *machine_;
    const auto& c = m.picture_colours();
    constexpr int w = dragon::Machine::kPictureWidth;
    const int h = m.picture_height();
    // the GIME's picture has sixteen palette entries of six bits (sixty-four colours); the VDG's twelve of four
    const int entries = coco3() ? 64 : 16;
    std::array<std::array<float, 3>, 64> yuv{};
    for (int i = 0; i < entries; ++i) {
      const auto e = m.ybr(i);
      // the decoder's U and V as PAL scales them (it divides by 0.493 and 0.877 and applies the JPEG matrix)
      // (NTSC: U and V as usual, scaled to the SONY matrix's I and Q, whose 1.630 is 1.705 times YIQ's 0.956, and
      // by the 2.08 the decoder's chroma loses with the subcarrier at a quarter of the sample rate: measured on a flat
      // field against the clean palette)
      yuv[static_cast<std::size_t>(i)] =
          ntsc_video() ? std::array<float, 3>{e.y, 0.492f * e.b_y * 1.22f, 0.877f * e.r_y * 1.22f}
                       : std::array<float, 3>{e.y, 0.493111f * e.b_y / 1.772f, 0.877283f * e.r_y / 1.402f};
    }
    const auto n = static_cast<std::size_t>(w) * static_cast<std::size_t>(h);
    for (std::size_t i = 0; i < n; ++i) {
      const auto& v = yuv[c[i] & (entries - 1)];
      sig_y_[i] = v[0];
      sig_u_[i] = v[1];
      sig_v_[i] = v[2];
    }
    const auto& p = decoder_.params();
    const double ratio = static_cast<double>(p.subcarrier_num) / p.subcarrier_den;
    const double per_line = std::fmod(dragon::Machine::kLineTicks * ratio, 1.0);
    // NTSC: the line and the frame are whole cycles of the subcarrier, so the phase is the power-up's (the setting)
    const double phase0 = ntsc_video() ? (artefact_red_blue_ ? 0.25 : 0.75)
                                       : std::fmod(static_cast<double>(m.ticks() % 93) * ratio, 1.0);
    decoder_.decode(sig_y_.data(), sig_u_.data(), sig_v_.data(), w, h, w, phase0, per_line,
                    (counters_.frame & 1) != 0, decoded_.data(), w);
  }

  void sync_state(StateArchive& ar) override {
    ar.section("dragon", 1, [&] {
      ar.section("counters", 1, [&] {
        ar.sync("frame", counters_.frame);
        ar.sync("lag_count", counters_.lag_count);
        ar.sync("is_lag", counters_.is_lag);
      });
      ar.sync_array("held", std::span(held_));
      ar.section("media", 1, [&] {
        carts_.sync_state(ar, "dragon/cartridge");
        if (ar.is_reading() && carts_.current() != in_port_) {
          load_cartridge(false);
        }
        tapes_.sync_state(ar, "dragon/tape");
        if (ar.is_reading() && tapes_.current() != in_deck_) {
          load_tape();
        }
        for (std::size_t d = 0; d < static_cast<std::size_t>(base_.drives); ++d) {
          disks_[d].sync_state(ar, "dragon/disk" + std::to_string(d));
          if (ar.is_reading() && disks_[d].current() != in_drive_[d]) {
            load_drive(d);
          }
        }
      });
      machine_->sync_state(ar);
      for (std::size_t d = 0; d < static_cast<std::size_t>(base_.drives); ++d) {
        auto& q = disks_[d];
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
    case ServiceId::DriveActivity: return machine_->has_dos() ? static_cast<DriveActivity*>(this) : nullptr;
    case ServiceId::DiskInfo: return machine_->has_dos() ? static_cast<DiskInfo*>(this) : nullptr;
    case ServiceId::OnScreenKeyboard: return static_cast<OnScreenKeyboard*>(this);
    case ServiceId::Debuggable: return static_cast<Debuggable*>(this);
    case ServiceId::Disassembler: return static_cast<Disassembler*>(this);
    case ServiceId::Tracer: return static_cast<Tracer*>(this);
    case ServiceId::ExecHooks: return static_cast<ExecHooks*>(this);
    case ServiceId::CartridgeInfo: return static_cast<CartridgeInfo*>(this);
    case ServiceId::Printer: return machine_->config().printer ? static_cast<emu::Printer*>(this) : nullptr;
    default: return nullptr;
    }
  }

private:
  // ---- the controller ----

  void build_controller() {
    const auto add_key = [this](const dragon::Key& k) {
      const int row = is_coco_family(model_) ? dragon::coco_row(k.row) : k.row;
      key_buttons_.push_back({controller_def_.add_button(k.control, "Keyboard"), row, k.column});
    };
    for (const auto& k : dragon::keys()) {
      add_key(k);
    }
    if (coco3()) {
      // the CoCo 3's four extra keys, after the others (the control order must not change)
      for (const auto& k : dragon::coco3_keys()) {
        add_key(k);
      }
    } else if (model_ == Model::CP400II) {
      for (const auto& k : dragon::cp400ii_keys()) {
        add_key(k);
      }
    }
    // the two joysticks (each pot driven to its end by a direction), their fire buttons
    for (int p = 0; p < 2; ++p) {
      const std::string n = "P" + std::to_string(p + 1) + " ";
      const std::string cat = p == 0 ? "Right joystick" : "Left joystick";
      for (const char* d : {"Up", "Down", "Left", "Right", "Fire"}) {
        joy_buttons_[static_cast<std::size_t>(p)].push_back(controller_def_.add_button(n + d, cat));
      }
      // the pots themselves, for an analogue stick or a mouse: -127 to 127 (0 centred); a direction button wins
      joy_axes_[static_cast<std::size_t>(p)][0] = controller_def_.add_axis(n + "X", {-127, 127, 0}, cat);
      joy_axes_[static_cast<std::size_t>(p)][1] = controller_def_.add_axis(n + "Y", {-127, 127, 0}, cat);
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
    for (std::size_t t = 0; t < tape_buttons_.size(); ++t) {
      const bool down = input.pressed(tape_buttons_[t]);
      const bool fresh = down && !held_[2 + t];
      held_[2 + t] = down;
      if (!fresh) continue;
      switch (t) {
      case 0: m.deck.play(); break;
      case 1: m.deck.stop(); break;
      case 2: m.deck.rewind(); break;
      case 4:
      case 5:
        if (const auto n = tapes_.neighbour(t == 4)) {
          select(tape_slot_, *n);
        }
        break;
      case 6: m.deck.skip_block(true); break;
      case 7: m.deck.skip_block(false); break;
      case 3: m.deck.record(); break;  // RECORD with PLAY: what CSAVE writes goes onto the tape (decision 20)
      default: break;
      }
    }
    m.clear_keys();
    for (const auto& kb : key_buttons_) {
      if (input.pressed(kb.index)) {
        m.set_key(kb.row, kb.column, true);
      }
    }
    for (std::size_t p = 0; p < 2; ++p) {
      const auto& b = joy_buttons_[p];
      const bool up = input.pressed(b[0]), down = input.pressed(b[1]), left = input.pressed(b[2]),
                 right = input.pressed(b[3]);
      const int ax = std::clamp(input.axis(joy_axes_[p][0]), -127, 127);
      const int ay = std::clamp(input.axis(joy_axes_[p][1]), -127, 127);
      m.joystick[p][0] = static_cast<std::uint8_t>(left ? 0 : right ? 255 : 128 + ax);
      m.joystick[p][1] = static_cast<std::uint8_t>(up ? 0 : down ? 255 : 128 + ay);
      m.fire[p] = input.pressed(b[4]);
    }
  }

  // ---- MediaBay ----

  void load_tape() {
    in_deck_ = tapes_.current();
    if (const auto* e = tapes_.current_entry()) {
      machine_->deck.load(e->value);
    } else {
      machine_->deck.eject();
    }
  }

  void load_drive(std::size_t d) {
    in_drive_[d] = disks_[d].current();
    const auto* e = disks_[d].current_entry();
    machine_->insert_disk(static_cast<int>(d), e != nullptr ? e->value : nullptr);
  }

  // A cartridge in or out means the machine is built anew (the cartridge is part of what it is) and powered on,
  // as it would be: a cartridge goes in with the power off. `power` false while a state is loaded (the state
  // has the machine's contents).
  void load_cartridge(bool power) {
    in_port_ = carts_.current();
    dragon::Config c = base_;
    if (const auto* e = carts_.current_entry()) {
      c.cart = dragon::CartKind::Rom;
      c.cart_rom = e->value.rom;
      c.cart_autorun = true;
    }
    auto& old = *machine_;
    auto next = std::make_unique<dragon::Machine>(c);
    next->set_volume(volume_);
    // the tape and disks stay where they are
    if (const auto* t = tapes_.current_entry()) {
      next->deck.load(t->value);
    }
    (void)old;
    machine_ = std::move(next);
    for (std::size_t d = 0; d < static_cast<std::size_t>(base_.drives); ++d) {
      load_drive(d);
    }
    domain_ptrs_.clear();
    hook_cpu();
    (void)power;
  }

  [[nodiscard]] std::span<const MediaSlot> slots() const override { return media_slots_; }

  [[nodiscard]] int drive_of(std::size_t slot) const {
    for (int d = 0; d < base_.drives; ++d) {
      if (drive_slot_[static_cast<std::size_t>(d)] == slot) return d;
    }
    return -1;
  }

  std::size_t add(std::size_t slot, std::vector<std::uint8_t> image, std::string name) override {
    const auto hash = fnv1a64(std::as_bytes(std::span(image)));
    if (const int d = drive_of(slot); d >= 0) {
      std::shared_ptr<devices::FluxDisk> disk;
      const auto ext = lower_ext(name);
      try {
        if (devices::is_vdk(image)) {
          disk = std::make_shared<devices::FluxDisk>(devices::flux_from_vdk(image));
        } else if (devices::is_known_disk_image(image) && ext != "dsk" && ext != "jvc") {
          disk = std::make_shared<devices::FluxDisk>(devices::load_disk_image(image));
        } else if (devices::is_jvc_size(image)) {
          disk = std::make_shared<devices::FluxDisk>(devices::flux_from_jvc(image));
        } else {
          throw std::runtime_error(name + " is not a disk image the Dragon reads");
        }
      } catch (const devices::DiskFormatError& e) {
        throw std::runtime_error(e.what());
      }
      auto& queue = disks_[static_cast<std::size_t>(d)];
      const auto index = queue.add(std::move(name), hash, std::move(disk));
      if (!queue.current()) select(slot, index);
      return index;
    }
    if (slot == cart_slot_) {
      if (image.empty() || image.size() > 0x4000 + 16) {
        throw std::runtime_error(name + " is not a cartridge ROM (8K or 16K)");
      }
      if (image.size() == 0x2000 + 16 || image.size() == 0x4000 + 16) {
        image.erase(image.begin(), image.begin() + 16);  // a .dgn's header
      }
      const auto index = carts_.add(std::move(name), hash, Cartridge{std::move(image)});
      if (!carts_.current()) select(slot, index);
      return index;
    }
    if (slot != tape_slot_) {
      throw std::out_of_range("no such media slot");
    }
    std::vector<devices::TapeBlock> blocks;
    try {
      const auto ext = lower_ext(name);
      if (ext == "cas" || (devices::is_cas(image) && !devices::is_wav(image) && !devices::is_csw(image))) {
        blocks = devices::read_cas(image);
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
    if (slot == tape_slot_) {
      tapes_.set_current(index);
      load_tape();
      return;
    }
    if (slot == cart_slot_) {
      carts_.set_current(index);
      load_cartridge(true);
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
      if (q.current() == index) select(slot, std::nullopt);
      q.remove(index);
      in_drive_[static_cast<std::size_t>(d)] = q.current();
      return;
    }
    if (slot == cart_slot_) {
      if (carts_.current() == index) select(slot, std::nullopt);
      carts_.remove(index);
      in_port_ = carts_.current();
      return;
    }
    if (slot != tape_slot_) return;
    if (tapes_.current() == index) select(slot, std::nullopt);
    tapes_.remove(index);
    in_deck_ = tapes_.current();
  }

  [[nodiscard]] std::vector<std::string> queue(std::size_t slot) const override {
    if (const int d = drive_of(slot); d >= 0) return disks_[static_cast<std::size_t>(d)].names();
    if (slot == cart_slot_) return carts_.names();
    return slot == tape_slot_ ? tapes_.names() : std::vector<std::string>{};
  }
  [[nodiscard]] std::optional<std::size_t> current(std::size_t slot) const override {
    if (const int d = drive_of(slot); d >= 0) return disks_[static_cast<std::size_t>(d)].current();
    if (slot == cart_slot_) return carts_.current();
    return slot == tape_slot_ ? tapes_.current() : std::nullopt;
  }
  [[nodiscard]] std::optional<bool> write_protected(std::size_t slot) const override {
    const int d = drive_of(slot);
    const auto* e = d >= 0 ? disks_[static_cast<std::size_t>(d)].current_entry() : nullptr;
    return e != nullptr ? std::optional<bool>(e->value->write_protected) : std::nullopt;
  }
  bool set_write_protected(std::size_t slot, bool on) override {
    const int d = drive_of(slot);
    const auto* e = d >= 0 ? disks_[static_cast<std::size_t>(d)].current_entry() : nullptr;
    if (e == nullptr) return false;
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
      if (tapes_.current() != index || !machine_->deck.has_recordings()) return std::nullopt;
      return Written{devices::write_csw(machine_->deck.blocks()), "csw"};
    }
    const int d = drive_of(slot);
    const auto* q = d >= 0 ? &disks_[static_cast<std::size_t>(d)] : nullptr;
    if (q == nullptr || index >= q->entries().size()) return std::nullopt;
    const auto& e = q->entries()[index];
    if (!e.value || !e.value->has_writes()) return std::nullopt;
    if (auto captured = devices::written_capture(*e.value, e.name)) {
      return captured;
    }
    const auto ext = lower_ext(e.name);
    if (ext == "dsk" || ext == "jvc") return devices::checked_disk(*e.value, devices::jvc_from_flux(*e.value), ext, devices::flux_from_jvc);
    return devices::checked_disk(*e.value, devices::vdk_from_flux(*e.value), "vdk", devices::flux_from_vdk);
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
    return BlankTape{devices::write_csw({}), "csw"};  // (as a recording is written back)
  }

  // ---- DriveLight ----

  [[nodiscard]] bool light_on() const override { return machine_->tape_motor() || machine_->fdc_active(); }
  [[nodiscard]] std::string light_label() const override { return machine_->fdc_active() ? "Disk" : "Tape"; }

  // ---- DriveActivity and DiskInfo ----

  [[nodiscard]] std::vector<DriveActivity::Drive> drives() const override {
    std::vector<DriveActivity::Drive> out;
    for (int d = 0; d < base_.drives; ++d) {
      const auto& drive = machine_->drive(d);
      DriveActivity::Drive a;
      a.kind = model_ == Model::DragonPro ? "3.5inch" : "5.25inch";
      a.motor = drive.motor_on;
      a.disk = drive.disk != nullptr;
      a.steps = drive.steps_taken;
      a.step_ms = 6;
      out.push_back(a);
    }
    return out;
  }
  [[nodiscard]] int disk_drives() const override { return base_.drives; }
  [[nodiscard]] DiskInfo::Live disk_live(int drive) const override {
    if (drive < 0 || drive >= base_.drives)
      return DiskInfo::Live{};
    const auto& d = machine_->drive(drive);
    return DiskInfo::Live{d.current_cylinder(), d.motor_on};
  }
  [[nodiscard]] std::optional<DiskInfo::Report> disk_report(int drive) const override {
    if (drive < 0 || drive >= base_.drives)
      return std::nullopt;
    const auto d = static_cast<std::size_t>(drive);
    const devices::FluxDisk* disk = machine_->drive(drive).disk.get();
    if (disk == nullptr) return std::nullopt;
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

  // ---- CartridgeInfo ----

  [[nodiscard]] std::optional<CartridgeInfo::Report> cartridge_report() const override {
    if (const auto* e = carts_.current_entry()) {
      return CartridgeInfo::Report{e->name, "ROM (autostarting)", std::to_string(e->value.rom.size() / 1024) + "K", "",
                                   false};
    }
    if (machine_->dragondos() || machine_->rsdos()) {
      return CartridgeInfo::Report{"Disk cartridge", machine_->rsdos() ? "RS-DOS (WD1793)" : "DragonDOS (WD2797)", "8K", "",
                                   false};
    }
    return std::nullopt;
  }
  [[nodiscard]] CartridgeInfo::Live cartridge_live() const override { return {}; }

  // ---- Printer ----

  [[nodiscard]] std::span<const std::uint8_t> printed() const override { return machine_->printed; }

  // ---- OnScreenKeyboard ----

  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override {
    using Look = dragon::KeyboardLook;
    return dragon::keyboard_rows(coco3()                      ? Look::CoCo3
                                 : model_ == Model::Dragon200E ? Look::Spanish
                                 : model_ == Model::CP400II    ? Look::CP400II
                                                               : Look::Dragon);
  }
  [[nodiscard]] KeyboardStyle keyboard_style() const override {
    if (coco3()) {
      return {"coco3"};
    }
    if (model_ == Model::DragonPro) {
      return {"dragonpro"};
    }
    return {model_ == Model::CP400 || model_ == Model::CP400II ? "cp400" : "dragon"};
  }

  // ---- Debuggable, Disassembler, Tracer and ExecHooks ----

  [[nodiscard]] std::vector<RegisterValue> registers() const override {
    const auto& c = machine_->cpu;
    return {{"A", c.A, 8},  {"B", c.B, 8},   {"D", c.d(), 16},   {"X", c.X, 16}, {"Y", c.Y, 16},
            {"U", c.U, 16}, {"S", c.S, 16},  {"PC", c.PC, 16},   {"DP", c.DP, 8}, {"CC", c.CC, 8},
            {coco3() ? "MMU" : "SAM", coco3() ? gime_mmu_value() : machine_->sam.register_value(), 16}};
  }
  bool set_register(std::string_view name, std::uint64_t value) override {
    auto& c = machine_->cpu;
    const auto v8 = static_cast<std::uint8_t>(value);
    const auto v16 = static_cast<std::uint16_t>(value);
    if (name == "A") { c.A = v8; return true; }
    if (name == "B") { c.B = v8; return true; }
    if (name == "D") { c.set_d(v16); return true; }
    if (name == "X") { c.X = v16; return true; }
    if (name == "Y") { c.Y = v16; return true; }
    if (name == "U") { c.U = v16; return true; }
    if (name == "S") { c.S = v16; return true; }
    if (name == "PC") { c.PC = v16; return true; }
    if (name == "DP") { c.DP = v8; return true; }
    if (name == "CC") { c.CC = v8; return true; }
    return false;
  }
  [[nodiscard]] std::uint64_t total_cycles() const override {
    return static_cast<std::uint64_t>(machine_->ticks() / 16);
  }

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
        if (interrupt) trace_sink_({"====IRQ====", {}});
        const auto& c = machine_->cpu;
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
                         " Cy:" + std::to_string(machine_->ticks() / 16)});
      }
      if (exec_hook_) exec_hook_(pc);
      if (step_hook_) step_hook_({pc, machine_->cpu.S, interrupt});
    };
  }
  [[nodiscard]] std::function<std::uint8_t(std::uint16_t)> peek() const {
    return [m = machine_.get()](std::uint16_t a) { return m->peek(a); };
  }

  // ---- MemoryDomains ----

  [[nodiscard]] std::span<MemoryDomain* const> domains() override {
    if (domain_ptrs_.empty()) {
      ram_domain_.rebind(std::span(machine_->ram[0]));
      rom_domain_.rebind(std::span(const_cast<std::vector<std::uint8_t>&>(machine_->config().rom0)));
      domain_ptrs_ = {&ram_domain_, &bus_domain_, &rom_domain_};
    }
    return domain_ptrs_;
  }
  [[nodiscard]] MemoryDomain* main_memory() override { return domains()[0]; }

  std::unique_ptr<dragon::Machine> machine_;
  // the composite picture (set aside here: run_frame allocates nothing)
  bool composite_ = false;
  bool artefact_red_blue_ = false;
  devices::TvDecoder decoder_;
  std::vector<float> sig_y_ = std::vector<float>(dragon::Machine::kPictureWidth * dragon::Machine::kPictureHeight),
                     sig_u_ = sig_y_, sig_v_ = sig_y_;
  std::vector<std::uint32_t> decoded_ = std::vector<std::uint32_t>(sig_y_.size(), 0xFF000000u);
  dragon::Config base_;
  std::vector<std::uint8_t> dos_rom_;
  Model model_ = Model::Dragon32;
  int volume_ = 75;
  FrameCounters counters_;
  std::span<const std::int16_t> audio_;

  ControllerDefinition controller_def_;
  struct KeyButton {
    std::size_t index;
    int row, column;
  };
  std::vector<KeyButton> key_buttons_;
  std::array<std::vector<std::size_t>, 2> joy_buttons_;
  std::array<std::array<std::size_t, 2>, 2> joy_axes_{};
  std::size_t btn_reset_ = 0, btn_power_ = 0;
  std::array<bool, 11> held_{};  // power, reset, 9 tape

  std::vector<std::size_t> tape_buttons_;
  std::vector<MediaSlot> media_slots_;
  std::size_t tape_slot_ = 0, cart_slot_ = 1;
  MediaQueue<std::vector<devices::TapeBlock>> tapes_;
  std::optional<std::size_t> in_deck_;
  MediaQueue<Cartridge> carts_;
  std::optional<std::size_t> in_port_;
  std::array<std::size_t, 4> drive_slot_{~std::size_t{0}, ~std::size_t{0}, ~std::size_t{0}, ~std::size_t{0}};
  std::array<MediaQueue<std::shared_ptr<devices::FluxDisk>>, 4> disks_;
  std::array<std::optional<std::size_t>, 4> in_drive_;
  mutable std::array<const devices::FluxDisk*, 4> report_disk_{};
  mutable std::array<std::uint64_t, 4> report_changes_{};
  mutable std::array<std::optional<DiskInfo::Report>, 4> report_{};

  std::function<void(const TraceLine&)> trace_sink_;
  std::function<void(std::uint64_t)> exec_hook_;
  std::function<void(const Step&)> step_hook_;
  std::function<void(std::uint64_t, std::uint8_t)> port_hook_;
  std::function<void(std::uint64_t, bool)> mem_hook_;

  ByteSpanDomain ram_domain_{"RAM", {}};
  ByteSpanDomain rom_domain_{"BASIC ROM", {}, false};
  // The 6809's view as the SAM maps it now: RAM, the ROMs, the cartridge and the I/O registers, read without side
  // effects; writes go to RAM only.
  class BusDomain final : public MemoryDomain {
  public:
    explicit BusDomain(const std::unique_ptr<dragon::Machine>& m) : m_(m) {}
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
    const std::unique_ptr<dragon::Machine>& m_;
  };
  BusDomain bus_domain_{machine_};
  std::vector<MemoryDomain*> domain_ptrs_;
};

class DragonFactory final : public CoreFactory {
public:
  // The models, and the setups their owners commonly had (docs/machine-configuration.md §4).
  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    const auto s = [](const char* v) { return SettingValue(std::string(v)); };
    return {
        {"dragon32", "Dragon 32", "The Dragon 32 with DragonDOS.", {{"model", s("Dragon32")}}},
        {"dragon32-tape",
         "Dragon 32 without a disk",
         "The Dragon 32 on cassette alone.",
         {{"model", s("Dragon32")}, {"dos", s("None")}}},
        {"dragon64", "Dragon 64", "The Dragon 64 with its serial port and 64K.", {{"model", s("Dragon64")}}},
        {"coco", "TRS-80 Color Computer 2", "Tandy's Color Computer 2.", {{"model", s("CoCo")}}},
        {"coco3", "Color Computer 3", "The CoCo 3 with its GIME and 128K (NTSC).", {{"model", s("CoCo3")}}},
        {"coco3-512k",
         "Color Computer 3 with 512K",
         "The CoCo 3 with the 512K upgrade most owners fitted.",
         {{"model", s("CoCo3")}, {"ram", s("512K")}}},
        {"coco3pal", "Color Computer 3 (PAL)", "The PAL CoCo 3.", {{"model", s("CoCo3PAL")}}},
        {"dragon200", "Dragon 200", "Eurohard's Dragon 64 in its new case.", {{"model", s("Dragon200")}}},
        {"dragon200e", "Dragon 200-E", "The Spanish Dragon 200, with lower case and accents.",
         {{"model", s("Dragon200E")}}},
        {"tanodragon", "Tano Dragon", "The Dragon 64 as sold in America (NTSC).", {{"model", s("TanoDragon")}}},
        {"dragonpro", "Dragon Professional", "The Alpha prototype, starting OS-9 from its own drives.",
         {{"model", s("DragonPro")}}},
        {"cp400", "CP 400 Color", "Prol\xC3\xB3gica's Color Computer, from Brazil, with a CP 450 disk system.",
         {{"model", s("CP400")}}},
        {"cp400ii", "CP 400 Color II", "The CP 400 with a typewriter's keyboard and four more keys.",
         {{"model", s("CP400II")}}},
        {"mx1600", "MX-1600", "Dynacom's Color Computer, from Brazil.", {{"model", s("MX1600")}}},
        {"lzcolor64", "LZ Color 64", "LZ Equipamentos's Color Computer, from Brazil.", {{"model", s("LZColor64")}}},
        {"cd6809", "CD-6809", "Codimex's Color Computer, from Brazil.", {{"model", s("CD6809")}}},
        {"microsep", "Micro-SEP 1600", "The Color Computer of Mexico's schools.", {{"model", s("MicroSep")}}},
    };
  }

  [[nodiscard]] const CoreInfo& info() const override {
    static const CoreInfo kInfo{
        "dragon",
        "Dragon",
        "Dragon",
        "Dragon",
        "Vitrine contributors",
        "The Dragon 32 and 64, made in Wales, and the Tandy Color Computer 2 and 3, which have a similar 6809 design. "
        "The CoCo 3 comes in NTSC and PAL versions with 640-pixel graphics and 80-column text. Also the Spanish Dragon "
        "200s, the American Tano Dragon, the Dragon Professional (Alpha) prototype, and Color Computers from Brazil "
        "and Mexico.",
        "Dragon Data",
        1982};
    return kInfo;
  }
  [[nodiscard]] std::span<const vitrine::emu::ModelParts> parts() const override {
    static constexpr vitrine::emu::ModelParts kParts[] = {
        {"", "Motorola 6809E, 0.89 MHz", "Motorola MC6847", "6-bit DAC", "32K",
         "cassette, 5.25-inch disk (WD2797), cartridge"},
        {"Dragon64", "", "", "", "64K", ""},
        {"CoCo", "", "", "", "64K", "cassette, 5.25-inch disk (WD1793), cartridge"},
        {"CoCo3|CoCo3PAL", "Motorola 68B09E, 1.79 MHz", "Tandy GIME", "", "128K to 512K",
         "cassette, 5.25-inch disk (WD1773), cartridge"},
        {"Dragon200|Dragon200E|TanoDragon", "", "", "", "64K", ""},
        {"DragonPro", "", "", "6-bit DAC, AY-3-8912", "64K", "3.5-inch disk (WD2797), cassette, cartridge"},
        {"CP400|CP400II|MX1600|LZColor64|CD6809|MicroSep", "", "", "", "64K",
         "cassette, 5.25-inch disk (WD1793), cartridge"},
    };
    return kParts;
  }
  [[nodiscard]] const SettingsSchema& sync_schema() const override { return sync_schema_instance(); }
  [[nodiscard]] const SettingsSchema& settings_schema() const override { return settings_schema_instance(); }
  [[nodiscard]] std::span<const FirmwareRequirement> firmware() const override {
    using S = KnownDump::Status;
    static const std::vector<FirmwareRequirement> kFirmware = {
        {"dragon.d32", "Dragon 32 BASIC", true, {{"f2dab125673e653995a83bf6b793e3390ec7f65a", 16384, "d32.rom", S::Ideal}}},
        {"dragon.d64_1", "Dragon 64 BASIC (32K mode)", false,
         {{"f119506eaa3b4b70b9aa0dd83761e8cbe043d042", 16384, "d64_1.rom", S::Ideal}}},
        {"dragon.d64_2", "Dragon 64 BASIC (64K mode)", false,
         {{"e3c8986bb1d44269c4587b04f1ca27a70b0aaa2e", 16384, "d64_2.rom", S::Ideal}}},
        {"dragon.dragondos", "DragonDOS 1.0", true, {{"a8918c71d319237c1e3155bb38620acb114a80bc", 8192, "ddos10.rom", S::Ideal}}},
        {"dragon.superdos", "SuperDOS E6", false, {{"ef157016386ed463374de6bac84d1f8ce654ed80", 8192, "sdose6.rom", S::Ideal}}},
        {"coco.bas12", "Color BASIC 1.2 (Tandy Color Computer)", false,
         {{"0f14dc46c647510eb0b7bd3f53e33da07907d04f", 8192, "bas12.rom", S::Ideal}}},
        {"coco.extbas11", "Extended Color BASIC 1.1 (Tandy Color Computer)", false,
         {{"ad927fb4f30746d820cb8b860ebb585e7f095dea", 8192, "extbas11.rom", S::Ideal}}},
        {"coco.disk11", "Disk BASIC 1.1 (RS-DOS, Tandy Color Computer)", false,
         {{"10bdc5aa2d7d7f205f67b47b19003a4bd89defd1", 8192, "disk11.rom", S::Ideal}}},
        {"coco3.coco3", "Color Computer 3 Super Extended BASIC (NTSC)", false,
         {{"e0d82953fb6fd03768604933df1ce8bc51fc427d", 32768, "coco3.rom", S::Ideal}}},
        {"coco3.coco3p", "Color Computer 3 Super Extended BASIC (PAL)", false,
         {{"631e383068b1f52a8f419f4114b69501b21cf379", 32768, "coco3p.rom", S::Ideal}}},
        {"dragon.alpha_ba", "Dragon 64 BASIC, 32K mode, later version (Dragon 200, Tano Dragon, Dragon Professional)",
         false,
         {{"1983b4fb398e3dd9668d424c666c5a0b3f1e2b69", 16384, "alpha_ba.rom", S::Ideal}}},
        {"dragon.d200e_1", "Dragon 200-E BASIC (32K mode)", false,
         {{"628543ee8b47a56df2b2175cfb763c0051517b90", 16384, "d200e_1.rom", S::Ideal}}},
        {"dragon.d200e_2", "Dragon 200-E BASIC (64K mode)", false,
         {{"c25632f3c2cfd1af3ee26b2f233a1ce1eccc365d", 16384, "d200e_2.rom", S::Ideal}}},
        {"dragon.d200e_chars", "Dragon 200-E character generator", false,
         {{"da5b756ba2a9c9ecebaa7daa8ba8bfd984d56a6f", 4096, "d200e_chars.rom", S::Ideal}}},
        {"dragon.alpha_boot", "Dragon Professional (Alpha) boot ROM", false,
         {{"4a5851aa66eb426e9bb0bba196f1e02d48156068", 8192, "alpha_bt_10.rom", S::Ideal},
          {"69ea376dbc7418f69e9e809b448d22a4de012344", 8192, "alpha_bt_04.rom", S::Acceptable}}},
        {"coco.cp400", "Prologica CP 400 BASIC", false,
         {{"292c545da3c77978e043b00a3dbc317201d18c3b", 16384, "cp400bas.rom", S::Ideal}}},
        {"coco.cp450", "Prologica CP 450 Basic Disco 1.0", false,
         {{"827697fa5b755f5dc1efb054cdbbeb04e405405b", 8192, "cp450dsk.rom", S::Ideal}}},
        {"coco.mx1600_bas", "Dynacom MX-1600 BASIC", false,
         {{"70a464edf3a654ed4ffe687e6dee4f0d2acc758b", 8192, "mx1600bas.rom", S::Ideal}}},
        {"coco.mx1600_ext", "Dynacom MX-1600 Extended BASIC", false,
         {{"9079a477c3f22e46cebb1e68b61df5bd607c71a4", 8192, "mx1600extbas.rom", S::Ideal}}},
        {"coco.lz64_bas", "LZ Color 64 BASIC", false,
         {{"ad1beef9d6f095ada69f91d0b8ad75985172d86f", 8192, "lzcolor64bas.rom", S::Ideal}}},
        {"coco.lz64_ext", "LZ Color 64 Extended BASIC", false,
         {{"7252de9df405ade453282e992eb1f1910adc8e50", 8192, "lzcolor64extbas.rom", S::Ideal}}},
        {"coco.cd6809_bas", "Codimex CD-6809 BASIC (1984)", false,
         {{"5cb5f1ffc983a85ba92af68b1d571b270f6db559", 8192, "cd6809bas84.rom", S::Ideal},
          {"c0fd689119e2619ec226a2d67aeeb32070c14e38", 8192, "cd6809bas83.rom", S::Acceptable}}},
        {"coco.cd6809_ext", "Codimex CD-6809 Extended BASIC (1984)", false,
         {{"d572ce4497c115af53d2b0feeb52d3c7a7fec175", 8192, "cd6809extbas84.rom", S::Ideal},
          {"0cd4a3d9e4af1d0176964e35e3d15a9fa0e68ac4", 8192, "cd6809extbas83.rom", S::Acceptable}}},
        {"coco.cd6809_disk", "Codimex CD-6809 Disk BASIC", false,
         {{"9b2eec25188bed4326b84739a666435884e4ddf4", 8192, "cd6809dsk.rom", S::Ideal}}},
        {"coco.ms1600", "Micro-SEP 1600 BASIC", false,
         {{"6e709b8b44aa34a3235a889eb1c3615c0235c3d0", 32768, "ms1600.rom", S::Ideal}}},
    };
    return kFirmware;
  }
  [[nodiscard]] std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Dragon>(params);
  }
  [[nodiscard]] std::vector<std::string> per_model_sync_keys() const override { return {"dos", "ram"}; }
  [[nodiscard]] std::map<std::string, SettingValue> model_sync_defaults(std::string_view model) const override {
    std::map<std::string, SettingValue> defaults;
    const Model machine = setup_of(model).model;
    if (is_coco_family(machine)) {
      defaults.emplace("dos", SettingValue{std::string("RSDOS")});
    } else if (machine == Model::DragonPro) {
      defaults.emplace("dos", SettingValue{std::string("None")});
    }
    if (model == "CoCo3" || model == "CoCo3PAL") {
      defaults.emplace("ram", SettingValue{std::string("128K")});
    }
    return defaults;
  }
  [[nodiscard]] std::map<std::string, std::string> default_bindings() const override {
    // where the Dragon's keys sit on a UK PC keyboard
    std::map<std::string, std::string> b{
        {"Key F1", "F1"},
        {"Key F2", "F2"},
        {"Key Colon", "'"},
        {"Key SemiColon", ";"},
        {"Key Comma", ","},
        {"Key Minus", "-"},
        {"Key Period", "."},
        {"Key Slash", "/"},
        {"Key At", "["},
        {"Key Up", "Up"},
        {"Key Down", "Down"},
        {"Key Left", "Left"},
        {"Key Right", "Right"},
        {"Key SPACE", "Space"},
        {"Key ENTER", "Return"},
        {"Key CLEAR", "Home, Delete"},
        {"Key BREAK", "Escape, End"},
        {"Key SHIFT", "Left Shift, Right Shift"},
        {"Key ALT", "Left Alt"},
        {"Key CTRL", "Left Ctrl"},
        {"Key PA1", "Right Alt"},
        {"Key PA2", "PageUp"},
        {"Key PA3", "PageDown"},
        {"P1 Fire", "Pad1 A"},
        {"P2 Fire", "Pad2 A"},
    };
    for (int p = 1; p <= 2; ++p) {
      const auto pad = "Pad" + std::to_string(p) + " ";
      const auto n = "P" + std::to_string(p) + " ";
      b[n + "Up"] = pad + "Up, " + pad + "LStickUp";
      b[n + "Down"] = pad + "Down, " + pad + "LStickDown";
      b[n + "Left"] = pad + "Left, " + pad + "LStickLeft";
      b[n + "Right"] = pad + "Right, " + pad + "LStickRight";
    }
    for (char c = '0'; c <= '9'; ++c) b[std::string("Key ") + c] = std::string(1, c);
    for (char c = 'A'; c <= 'Z'; ++c) b[std::string("Key ") + c] = std::string(1, c);
    return b;
  }
};

} // namespace

const emu::CoreFactory& dragon_factory() {
  static const DragonFactory factory;
  return factory;
}

} // namespace vitrine::cores
