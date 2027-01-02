// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
//
// vAmiga's emulation driven by Vitrine: one vamiga::Emulator, never launched as a thread; its main Amiga is powered on,
// configured and run a frame at a time from here (vAmiga's Amiga::computeFrame, which returns at Agnus's vertical
// sync). See src/cores/amiga/vamiga/README.md for what was vendored and the edits made to it.

#include "cores/amiga/machine.h"

#include "cores/amiga/action_replay.h"
#include "cores/amiga/akiko.h"
#include "cores/amiga/cdtv.h"
#include "cores/amiga/sdmac.h"

// clang-format off
#include "vaconfig.h" // vAmiga's headers expect it first
// clang-format on

#include "Emulator.h"
#include "FloppyDisk.h"
#include "Snapshot.h"
#include "rvlib/Images/ADF/ADFFile.h"
#include "rvlib/Images/DMS/DMSFile.h"
#include "rvlib/Images/EADF/EADFFile.h"
#include "rvlib/Images/EXE/EXEFile.h"
#include "rvlib/Images/HDF/HDFFile.h"
#include "rvlib/Images/IMG/IMGFile.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstring>
#include <exception>
#include <functional>
#include <stdexcept>
#include <string_view>
#include <utility>

namespace vitrine::cores::amiga {

namespace {

// The window shown: 768 hires pixels (1536 super-hires texels) starting 24 hires pixels before the end of horizontal
// blanking, which centres the standard 640-pixel display window (DIW 0x81-0x1C1) as a monitor's picture controls
// would, and stops before the last DMA cycles of the line, where the beam is in horizontal sync.
constexpr int kHBlankEndTexels = static_cast<int>((vamiga::HBLANK_MAX + 1) * 8) - 48; // DMA cycles to texels
// Down, everything between two vertical blankings: 287 lines of PAL's, 243 of NTSC's, which fill the same screen.
constexpr int first_line(bool pal) {
  return static_cast<int>((pal ? vamiga::PAL::VBLANK_MAX : vamiga::NTSC::VBLANK_MAX) + 1);
}
constexpr int long_frame_lines(bool pal) { return pal ? 313 : 263; }
constexpr int standard_rows(bool pal) { return (long_frame_lines(pal) - first_line(pal)) * 2; }
static_assert(standard_rows(true) == Frame::kHeight);
constexpr double kAudioRate = 48000.0;
constexpr std::size_t kMaxAudioFramesPerFrame = 4096;

vamiga::ModelPreset preset_for(Model model) {
  switch (model) {
  case Model::A1000:
    return vamiga::ModelPreset::A1000;
  case Model::A2000:
    return vamiga::ModelPreset::A2000;
  case Model::A500Plus:
    return vamiga::ModelPreset::A500P;
  case Model::A600:
    return vamiga::ModelPreset::A600;
  case Model::A1200:
    return vamiga::ModelPreset::A1200;
  case Model::A4000:
    return vamiga::ModelPreset::A4000;
  case Model::A3000:
    return vamiga::ModelPreset::A3000;
  case Model::CD32:
    return vamiga::ModelPreset::A1200; // the A1200's AGA and 68EC020; Akiko and the CD32's ROM are added
  case Model::CDTV:
    return vamiga::ModelPreset::A500; // an A500's OCS, with a Fat Agnus, the clock, the DMAC and the CDTV's ROM added
  case Model::A500:
  default:
    return vamiga::ModelPreset::A500;
  }
}

std::int16_t to_s16(float sample) {
  const float clamped = std::clamp(sample, -1.0f, 1.0f);
  return static_cast<std::int16_t>(std::lround(clamped * 32767.0f));
}

} // namespace

struct Machine::Impl {
  vamiga::Emulator emulator;
  vamiga::Amiga& amiga = emulator.main;
  std::function<void(std::uint32_t, std::uint32_t, bool)> step_hook; // see Machine::set_step_hook
  std::vector<std::uint32_t> frame =
      std::vector<std::uint32_t>(static_cast<std::size_t>(Frame::kWidth) * Frame::kMaxHeight);
  std::vector<std::int16_t> audio = std::vector<std::int16_t>(kMaxAudioFramesPerFrame * 2);
  std::size_t audio_samples = 0;
  std::array<float, kMaxAudioFramesPerFrame> left{};
  std::array<float, kMaxAudioFramesPerFrame> right{};
  bool interlaced = false;
  Machine::Scan scan;
  // The joystick and mouse buttons as last set, to send vAmiga only the changes.
  std::array<std::array<bool, 5>, 2> joystick{};
  std::array<std::array<bool, 2>, 2> mouse_buttons{};
  std::array<std::array<bool, 2>, 2> joystick_extra{}; // the second and third buttons
  // The CD32's Akiko and the bus entry vAmiga reaches it by (nullptr elsewhere).
  std::unique_ptr<Akiko> akiko;
  vamiga::Memory::VitrineBusDevice akiko_device{};
  // The CDTV's DMAC (a Zorro board), its battery-backed RAM (nullptr elsewhere).
  std::unique_ptr<Cdtv> cdtv;
  bool a570 = false; // the DMAC is an A570's
  vamiga::VitrineBoard::Device cdtv_board{};
  vamiga::Memory::VitrineBusDevice cdtv_nvram{};

  // The Action Replay (nullptr: none).
  std::unique_ptr<ActionReplay> cartridge;
  vamiga::Memory::VitrineCartridge cartridge_bus{};

  // Puts the cartridge's hold on the interrupt lines, or the lack of it, to the processor.
  void cartridge_lines() {
    if (cartridge_bus.nmi != cartridge->interrupts()) {
      cartridge_bus.nmi = cartridge->interrupts();
      amiga.cpu.setIPL(amiga.paula.vitrineIpl());
    }
  }
  static bool cartridge_read(void* context, std::uint32_t address, std::uint16_t& value) {
    auto& impl = *static_cast<Impl*>(context);
    const bool answered = impl.cartridge->read(address & 0xFFFFFF, impl.amiga.cpu.getPC(), value);
    impl.cartridge_lines();
    return answered;
  }
  static bool cartridge_look(void* context, std::uint32_t address, std::uint16_t& value) {
    return static_cast<Impl*>(context)->cartridge->look(address & 0xFFFFFF, value);
  }
  static bool cartridge_write(void* context, std::uint32_t address, std::uint16_t value, bool upper, bool lower) {
    auto& impl = *static_cast<Impl*>(context);
    const bool answered = impl.cartridge->write(address & 0xFFFFFF, impl.amiga.cpu.getPC(), value, upper, lower);
    impl.cartridge_lines();
    return answered;
  }
  static void cartridge_interrupt(void* context) {
    auto& impl = *static_cast<Impl*>(context);
    impl.cartridge->acknowledge();
    impl.cartridge_lines();
  }
  static void cartridge_custom(void* context, std::uint32_t address, std::uint16_t value) {
    static_cast<Impl*>(context)->cartridge->note_register(address, value);
  }
  // The machine's own reset, not the RESET instruction, which the ROM uses itself while it looks for expansion boards.
  void reset_cartridge(bool power) {
    if (cartridge) {
      cartridge->reset(power);
      cartridge_bus.nmi = false;
    }
  }

  // The A3000's Super DMAC with its SCSI bus (nullptr elsewhere).
  std::unique_ptr<Sdmac> sdmac;
  vamiga::Memory::VitrineBusDevice sdmac_device{};

  // vAmiga powers off as it is destroyed, after the devices above, and that resets the machine: the reset must not
  // reach them any more.
  ~Impl() {
    amiga.mem.vitrineSdmacReset = nullptr;
    amiga.mem.vitrineSdmac = nullptr;
    amiga.mem.vitrineCartridge = nullptr;
    amiga.agnus.vitrineLineHook = nullptr;
  }

  // The Super DMAC's time: half the master clock's cycles.
  [[nodiscard]] std::int64_t scsi_clock() const { return amiga.agnus.clock / 2; }
  // The byte of RAM at an address, or null where there is none.
  std::uint8_t* ram_at(std::uint32_t address) {
    vamiga::Memory& memory = amiga.mem;
    const auto& config = memory.getConfig();
    switch (memory.getMemSrc<vamiga::Accessor::CPU>(address)) {
    case vamiga::MemSrc::CHIP:
    case vamiga::MemSrc::CHIP_MIRROR:
      return memory.chip + address % static_cast<std::uint32_t>(config.chipSize);
    case vamiga::MemSrc::FAST:
      return memory.fast + (address - amiga.ramExpansion.getBaseAddr());
    case vamiga::MemSrc::MOBO:
      return memory.mobo + (address - (0x08000000u - static_cast<std::uint32_t>(config.moboSize)));
    case vamiga::MemSrc::ZOR3:
      if (memory.hasZ3Ram() &&
          address - amiga.z3RamExpansion.getBaseAddr() < static_cast<std::uint32_t>(config.z3Size)) {
        return memory.z3 + (address - amiga.z3RamExpansion.getBaseAddr());
      }
      return nullptr;
    default:
      return nullptr;
    }
  }
  static std::uint8_t dma_read(void* context, std::uint32_t address) {
    const std::uint8_t* byte = static_cast<Impl*>(context)->ram_at(address);
    return byte != nullptr ? *byte : 0xFF;
  }
  static void dma_write(void* context, std::uint32_t address, std::uint8_t value) {
    if (std::uint8_t* byte = static_cast<Impl*>(context)->ram_at(address)) {
      *byte = value;
    }
  }
  static void dma_stall(void* context, int cycles) { static_cast<Impl*>(context)->amiga.cpu.vitrineStall(cycles); }
  // INT2 is a level: an access that brings it up is seen at once, and the line hook keeps it up.
  void scsi_interrupt() {
    if (sdmac->irq()) {
      amiga.paula.raiseIrq(vamiga::IrqSource::PORTS);
    }
  }
  static std::uint8_t sdmac_read8(void* context, std::uint32_t address) {
    auto& self = *static_cast<Impl*>(context);
    return self.sdmac->read8(address, self.scsi_clock());
  }
  static std::uint16_t sdmac_read16(void* context, std::uint32_t address) {
    auto& self = *static_cast<Impl*>(context);
    return self.sdmac->read16(address, self.scsi_clock());
  }
  static void sdmac_write8(void* context, std::uint32_t address, std::uint8_t value) {
    auto& self = *static_cast<Impl*>(context);
    self.sdmac->write8(address, value, self.scsi_clock());
    self.scsi_interrupt();
  }
  static void sdmac_write16(void* context, std::uint32_t address, std::uint16_t value) {
    auto& self = *static_cast<Impl*>(context);
    self.sdmac->write16(address, value, self.scsi_clock());
    self.scsi_interrupt();
  }
  static void sdmac_reset(void* context) {
    auto& self = *static_cast<Impl*>(context);
    self.sdmac->reset(self.scsi_clock());
  }

  // Akiko's DMA and command rings live in chip RAM.
  static std::uint8_t chip_read(void* context, std::uint32_t address) {
    auto& self = *static_cast<Impl*>(context);
    const auto size = static_cast<std::uint32_t>(self.amiga.mem.getConfig().chipSize);
    return address < size ? self.amiga.mem.chip[address] : 0xFF;
  }
  static void chip_write(void* context, std::uint32_t address, std::uint8_t value) {
    auto& self = *static_cast<Impl*>(context);
    const auto size = static_cast<std::uint32_t>(self.amiga.mem.getConfig().chipSize);
    if (address < size) {
      self.amiga.mem.chip[address] = value;
    }
  }
  static std::uint8_t akiko_read8(void* context, std::uint32_t address) {
    return static_cast<Impl*>(context)->akiko->read8(address);
  }
  static std::uint16_t akiko_read16(void* context, std::uint32_t address) {
    return static_cast<Impl*>(context)->akiko->read16(address);
  }
  static void akiko_write8(void* context, std::uint32_t address, std::uint8_t value) {
    static_cast<Impl*>(context)->akiko->write8(address, value);
  }
  static void akiko_write16(void* context, std::uint32_t address, std::uint16_t value) {
    static_cast<Impl*>(context)->akiko->write16(address, value);
  }
  static std::uint8_t cdtv_read8(void* context, std::uint32_t address) {
    return static_cast<Impl*>(context)->cdtv->read8(address);
  }
  static std::uint16_t cdtv_read16(void* context, std::uint32_t address) {
    return static_cast<Impl*>(context)->cdtv->read16(address);
  }
  static void cdtv_write8(void* context, std::uint32_t address, std::uint8_t value) {
    static_cast<Impl*>(context)->cdtv->write8(address, value);
  }
  static void cdtv_write16(void* context, std::uint32_t address, std::uint16_t value) {
    static_cast<Impl*>(context)->cdtv->write16(address, value);
  }
  static std::uint8_t nvram_read8(void* context, std::uint32_t address) {
    return static_cast<Impl*>(context)->cdtv->nvram_read8(address);
  }
  static std::uint16_t nvram_read16(void* context, std::uint32_t address) {
    return static_cast<Impl*>(context)->cdtv->nvram_read16(address);
  }
  static void nvram_write8(void* context, std::uint32_t address, std::uint8_t value) {
    static_cast<Impl*>(context)->cdtv->nvram_write8(address, value);
  }
  static void nvram_write16(void* context, std::uint32_t address, std::uint16_t value) {
    static_cast<Impl*>(context)->cdtv->nvram_write16(address, value);
  }
  // Once a line: the drive's time, and its interrupt (INT2, the ports' level) while Akiko or the DMAC asks for it.
  static void line(void* context) {
    auto& self = *static_cast<Impl*>(context);
    if (self.sdmac) {
      self.sdmac->run_to(self.scsi_clock());
      self.scsi_interrupt();
      return;
    }
    if (self.akiko) {
      self.akiko->set_mute((self.amiga.ciaA.vitrineDdra() & 1) != 0 && (self.amiga.ciaA.getPA() & 1) == 0);
    }
    if (self.akiko ? self.akiko->tick_line() : self.cdtv->tick_line()) {
      self.amiga.paula.raiseIrq(vamiga::IrqSource::PORTS);
    }
  }

  void render_frame() {
    const vamiga::Texture& texture = emulator.getTexture();
    const auto* texels = reinterpret_cast<const std::uint32_t*>(texture.pixels.ptr);
    const int texture_width = static_cast<int>(vamiga::Tex::width);
    update_scan();
    if (scan.programmed) {
      render_programmed(texels, texture_width, texture.lof != texture.prevlof, texture.lof ? 0 : 1);
      return;
    }
    interlaced = texture.lof != texture.prevlof;
    // A progressive picture fills both rows of each line; an interlaced one writes its own field's rows only, so the
    // other field stays from the previous frame, as on the monitor.
    const bool both_rows = !interlaced;
    const int field_row = texture.lof ? 0 : 1;
    // A short frame has a line less: the beam never draws it, and the texture still holds an older picture there.
    const bool pal = amiga.agnus.isPAL();
    const int lines = scan.rows / 2;
    const int drawn = lines - (texture.lof ? 0 : 1);
    for (int line = 0; line < lines; ++line) {
      const std::uint32_t* source = texels + static_cast<std::ptrdiff_t>(first_line(pal) + line) * texture_width;
      for (int row = 0; row < 2; ++row) {
        if (!both_rows && row != field_row) {
          continue;
        }
        std::uint32_t* target = frame.data() + static_cast<std::ptrdiff_t>(line * 2 + row) * Frame::kWidth;
        for (int x = 0; x < Frame::kWidth; ++x) {
          // One hires pixel is two super-hires texels; the first of the pair stands for it. vAmiga keeps each 4-bit
          // OCS/ECS channel in the top of its byte (0xF -> 0xF0); the DAC's full scale is 0xFF, so the nibble is
          // repeated into the bottom half (0xF -> 0xFF, 0x5 -> 0x55).
          const std::uint32_t texel = line < drawn ? source[kHBlankEndTexels + x * 2] : 0;
          target[x] = texel | ((texel >> 4) & 0x000F0F0Fu) | 0xFF000000u;
        }
      }
    }
  }

  // The beam the frame was drawn at. Agnus counts DMA cycles: a line of hCnt, a frame of vCnt lines.
  void update_scan() {
    const vamiga::Beam& pos = amiga.agnus.pos;
    const bool pal = amiga.agnus.isPAL();
    scan.dma_hz = pal ? 3'546'895 : 3'579'545;
    scan.programmed = pos.varH != 0;
    scan.rows = standard_rows(pal);
    scan.rows_per_line = 2;
    const std::int64_t h = scan.programmed ? pos.varH : pal ? 227 : 227; // NTSC alternates 227 and 228: 227.5
    const std::int64_t v = scan.programmed ? pos.varV : pal ? 313 : 263;
    scan.line_centihz = pal || scan.programmed ? scan.dma_hz * 100 / h : scan.dma_hz * 200 / 455;
    scan.field_centihz = scan.line_centihz / v;
    scan.frame_dma_cycles = pal || scan.programmed ? h * v : 263 * 455 / 2;
  }

  // A programmed frame (productivity, DblPAL and the like, at 27-31 kHz): one row a line, from the end of vertical
  // blanking (VBSTOP when VARVBEN programs it) to the frame's end or VBSTRT, two rows a line when interlaced (each
  // field on its own rows, the other kept from the last frame), and one super-hires texel a pixel (the line is half as
  // long, so its super-hires pixels span what hires ones do at 15 kHz). Across, the monitor's timebase centres the
  // picture between the end of horizontal sync and the next one (HSSTRT, HSSTOP when VARHSYEN programs them), else
  // the whole line is centred.
  void render_programmed(const std::uint32_t* texels, int texture_width, bool laced, int field_row) {
    const vamiga::Agnus& agnus = amiga.agnus;
    const int lines = static_cast<int>(agnus.pos.varV);
    const int cycles = static_cast<int>(agnus.pos.varH);
    const bool varvben = (agnus.vitrineBeamcon0 & 0x1000) != 0;
    const bool varhsyen = (agnus.vitrineBeamcon0 & 0x0100) != 0;
    int first = varvben ? static_cast<int>(agnus.vbstop & 0x7FF) : 25;
    int last = varvben && (agnus.vbstrt & 0x7FF) > first ? static_cast<int>(agnus.vbstrt & 0x7FF) : lines;
    first = std::clamp(first, 0, lines);
    last = std::clamp(last, first, lines);
    const int rows_per_line = laced ? 2 : 1;
    const int lines_shown = std::min(last - first, Frame::kMaxHeight / rows_per_line);
    scan.rows = lines_shown * rows_per_line;
    scan.rows_per_line = rows_per_line;
    // where the line's cycles lie in the texture: from HBLANK_MIN on, the ones before it after the line's end
    const int line_texels = 8 * cycles;
    const auto texel_of = [&](int cycle) {
      const int hblank = static_cast<int>(vamiga::HBLANK_MIN);
      return 8 * (cycle >= hblank ? cycle - hblank : cycle - hblank + cycles);
    };
    int centre = line_texels / 2;
    if (varhsyen) {
      const int sync_end = agnus.hsstop & 0xFF;
      const int next_sync = (agnus.hsstrt & 0xFF) + cycles;
      centre = texel_of(((sync_end + next_sync) / 2) % cycles);
    }
    const int start = centre - Frame::kWidth / 2;
    // Programmed horizontal blanking: AGA only (ECS Denise has no HBSTRT/HBSTOP), with BPLCON0's ECSENA and BPLCON3's
    // EXTBLKEN. The registers count Denise's horizontal position in super-hires (35 ns) steps, bits 0-7 in 280 ns and
    // bits 8-10 the 35 ns ones, as the display window does (Linux's amifb puts HBSTOP 4 after DIWSTRT); Denise's
    // position at texel i is HBLANK_MIN x 8 + i.
    const vamiga::Denise& denise = amiga.denise;
    const bool hblank = denise.isAGA() && (denise.bplcon0 & 0x0001) != 0 && (denise.bplcon3 & 0x0001) != 0;
    const auto position = [](std::uint16_t reg) { return (reg & 0xFF) * 8 + ((reg >> 8) & 7); };
    const int blank_from = position(agnus.hbstrt);
    const int blank_to = position(agnus.hbstop);
    const auto blanked = [&](int texel) {
      const int at = static_cast<int>(vamiga::HBLANK_MIN) * 8 + texel;
      return blank_from <= blank_to ? at >= blank_from && at < blank_to : at >= blank_from || at < blank_to;
    };
    for (int line = 0; line < lines_shown; ++line) {
      const std::uint32_t* source = texels + static_cast<std::ptrdiff_t>(first + line) * texture_width;
      const int row = line * rows_per_line + (laced ? field_row : 0);
      std::uint32_t* target = frame.data() + static_cast<std::ptrdiff_t>(row) * Frame::kWidth;
      for (int x = 0; x < Frame::kWidth; ++x) {
        const int at = start + x;
        // outside the line the beam is in its sync and blanking: black
        const std::uint32_t texel = at >= 0 && at < line_texels && !(hblank && blanked(at)) ? source[at] : 0;
        target[x] = texel | ((texel >> 4) & 0x000F0F0Fu) | 0xFF000000u;
      }
    }
  }

  // vAmiga's output buffer starts half full of silence, a cushion for a real-time audio callback; Vitrine takes each
  // frame's samples as they are made, so the cushion would only delay the sound.
  void empty_audio() {
    vamiga::AudioStream& stream = amiga.audioPort.stream;
    utl::AutoMutex lock(stream.mutex);
    stream.clear();
  }

  void collect_audio() {
    vamiga::AudioStream& stream = amiga.audioPort.stream;
    std::size_t available = 0;
    {
      utl::AutoMutex lock(stream.mutex);
      available = static_cast<std::size_t>(stream.count());
    }
    available = std::min(available, kMaxAudioFramesPerFrame);
    const std::size_t copied = available == 0 ? 0
                                              : static_cast<std::size_t>(stream.copyStereo(
                                                    left.data(), right.data(), static_cast<vamiga::isize>(available)));
    for (std::size_t index = 0; index < copied; ++index) {
      audio[index * 2] = to_s16(left[index]);
      audio[index * 2 + 1] = to_s16(right[index]);
    }
    audio_samples = copied * 2;
    if (akiko) {
      akiko->mix_audio(std::span(audio.data(), audio_samples)); // the CD's audio beside Paula's
    }
    if (cdtv) {
      cdtv->mix_audio(std::span(audio.data(), audio_samples));
    }
    if (sdmac) {
      sdmac->mix_audio(std::span(audio.data(), audio_samples));
    }
  }
};

Machine::Machine(const MachineConfig& config) : impl_(std::make_unique<Impl>()) {
  vamiga::Emulator& emulator = impl_->emulator;
  emulator.initialize();
  emulator.set(preset_for(config.model));
  emulator.set(vamiga::Opt::AMIGA_VIDEO_FORMAT,
               static_cast<vamiga::i64>(config.ntsc ? vamiga::TV::NTSC : vamiga::TV::PAL));
  emulator.set(vamiga::Opt::MEM_CHIP_RAM, config.chip_ram_kb);
  emulator.set(vamiga::Opt::MEM_SLOW_RAM, config.slow_ram_kb);
  emulator.set(vamiga::Opt::MEM_FAST_RAM, config.fast_ram_kb);
  emulator.set(vamiga::Opt::MEM_RAM_INIT_PATTERN, static_cast<vamiga::i64>(vamiga::RamInitPattern::ALL_ZEROES));
  emulator.set(vamiga::Opt::AMIGA_WARP_MODE, static_cast<vamiga::i64>(vamiga::Warp::NEVER));
  emulator.set(vamiga::Opt::AMIGA_WARP_BOOT, 0);
  emulator.set(vamiga::Opt::HOST_TEX_FORMAT, static_cast<vamiga::i64>(vamiga::TexFormat::ARGB));
  // The machine's own 12-bit colours, each nibble doubled (0x5A -> 0x55AA): the CRT's look is Vitrine's monitor
  // model's job, not vAmiga's colour adjustment.
  emulator.set(vamiga::Opt::MON_PALETTE, static_cast<vamiga::i64>(vamiga::Palette::RGB));
  emulator.set(vamiga::Opt::HOST_SAMPLE_RATE, static_cast<vamiga::i64>(kAudioRate));
  emulator.set(vamiga::Opt::AUD_ASR, false); // adaptive sample rate follows the wall clock: never in Vitrine
  // Its idle fast path skips the filters while the output's last sample is silent, so their state hangs on what the
  // output buffer held, which a loaded state empties: a replay's next sound came out different. Always filtered.
  emulator.set(vamiga::Opt::AUD_FASTPATH, false);
  for (int drive = 0; drive < 4; ++drive) {
    emulator.set(vamiga::Opt::DRIVE_CONNECT, drive < config.floppy_drives ? 1 : 0, {drive});
  }
  impl_->amiga.audioPort.setSampleRate(kAudioRate);
  impl_->amiga.controlPort1.joystick.vitrineCd32 = config.cd32_pads;
  impl_->amiga.controlPort2.joystick.vitrineCd32 = config.cd32_pads;
  impl_->amiga.controlPort1.setDevice(config.port1_joystick ? vamiga::ControlPortDevice::JOYSTICK
                                                            : vamiga::ControlPortDevice::MOUSE);
  impl_->amiga.controlPort2.setDevice(vamiga::ControlPortDevice::JOYSTICK);
  if (config.model == Model::CD32 && config.kickstart.size() == 0x100000) {
    // Kickstart in the first half, the CD32's own ROM in the second, at 0xE00000
    impl_->amiga.mem.loadRom(config.kickstart.data(), 0x80000);
    impl_->amiga.mem.loadExt(config.kickstart.data() + 0x80000, 0x80000);
    emulator.set(vamiga::Opt::MEM_EXT_START, 0xE0);
    // CIA-A's PA0 is the CD audio's mute on the CD32; the ROM overlay holds only from reset
    impl_->amiga.mem.vitrineCiaOverlay = false;
    // a line: 227 colour clocks (PAL) or 227.5 (NTSC)
    impl_->akiko = std::make_unique<Akiko>(Akiko::Bus{impl_.get(), &Impl::chip_read, &Impl::chip_write},
                                           config.ntsc ? 63'556 : 64'000);
    impl_->akiko_device = {impl_.get(), &Impl::akiko_read8, &Impl::akiko_read16, &Impl::akiko_write8,
                           &Impl::akiko_write16};
    impl_->amiga.mem.vitrineAkiko = &impl_->akiko_device;
    impl_->amiga.agnus.vitrineLineContext = impl_.get();
    impl_->amiga.agnus.vitrineLineHook = &Impl::line;
  } else {
    impl_->amiga.mem.loadRom(config.kickstart.data(), static_cast<vamiga::isize>(config.kickstart.size()));
  }
  // The CDTV, or an A500 with the A570: the same DMAC, drive and ROM address.
  if (config.model == Model::CDTV || config.a570) {
    if (config.model == Model::CDTV) {
      emulator.set(vamiga::Opt::AGNUS_REVISION, static_cast<vamiga::i64>(vamiga::AgnusRevision::ECS_1MB));
      emulator.set(vamiga::Opt::RTC_MODEL, static_cast<vamiga::i64>(vamiga::RTCRevision::OKI));
      emulator.set(vamiga::Opt::MEM_CHIP_RAM, config.chip_ram_kb);
    }
    if (!config.extended_rom.empty()) {
      impl_->amiga.mem.loadExt(config.extended_rom.data(), static_cast<vamiga::isize>(config.extended_rom.size()));
      emulator.set(vamiga::Opt::MEM_EXT_START, 0xF0);
    }
    impl_->cdtv = std::make_unique<Cdtv>(Cdtv::Bus{impl_.get(), &Impl::chip_write}, config.ntsc ? 63'556 : 64'000);
    impl_->cdtv_board = {impl_.get(),         &Impl::cdtv_read8, &Impl::cdtv_read16, &Impl::cdtv_write8,
                         &Impl::cdtv_write16, Cdtv::kProduct,    Cdtv::kFlags,       Cdtv::kManufacturer};
    impl_->amiga.vitrineBoard.device = &impl_->cdtv_board;
    impl_->a570 = config.model != Model::CDTV;
    if (impl_->a570) {
      impl_->cdtv->set_a570_nvram(); // two 2 KB EEPROMs (AT28C16), one a byte lane, not the CDTV's 16 KB
    }
    impl_->cdtv_nvram = {impl_.get(), &Impl::nvram_read8, &Impl::nvram_read16, &Impl::nvram_write8,
                         &Impl::nvram_write16};
    impl_->amiga.mem.vitrineDc8 = &impl_->cdtv_nvram;
    impl_->amiga.agnus.vitrineLineContext = impl_.get();
    impl_->amiga.agnus.vitrineLineHook = &Impl::line;
  }
  if (!config.action_replay.empty()) {
    impl_->cartridge = std::make_unique<ActionReplay>(config.action_replay);
    impl_->cartridge_bus = {impl_.get(),
                            &Impl::cartridge_read,
                            &Impl::cartridge_look,
                            &Impl::cartridge_write,
                            &Impl::cartridge_interrupt,
                            &Impl::cartridge_custom,
                            false};
    impl_->amiga.mem.vitrineCartridge = &impl_->cartridge_bus;
  }
  if (config.model == Model::A3000) {
    emulator.set(vamiga::Opt::MEM_MOBO_RAM, config.motherboard_ram_kb);
    emulator.set(vamiga::Opt::MEM_Z3_RAM, config.zorro3_ram_kb);
    // no autoconfig controller: the hard disks are on the machine's own SCSI bus
    emulator.set(vamiga::Opt::HDC_CONNECT, 0, {0});
    impl_->amiga.cpu.vitrineHz = config.cpu_hz;
    impl_->amiga.cpu.vitrineDmaHz = config.ntsc ? 3'579'545 : 3'546'895;
    impl_->amiga.cpu.vitrineFpuTiming = true;
    impl_->sdmac = std::make_unique<Sdmac>(Sdmac::Bus{impl_.get(), &Impl::dma_read, &Impl::dma_write, &Impl::dma_stall},
                                           config.scsi_cdrom);
    impl_->sdmac_device = {impl_.get(), &Impl::sdmac_read8, &Impl::sdmac_read16, &Impl::sdmac_write8,
                           &Impl::sdmac_write16};
    impl_->amiga.mem.vitrineSdmac = &impl_->sdmac_device;
    impl_->amiga.mem.vitrineSdmacReset = &Impl::sdmac_reset;
    impl_->amiga.agnus.vitrineLineContext = impl_.get();
    impl_->amiga.agnus.vitrineLineHook = &Impl::line;
  }
  impl_->amiga.rtc.vitrineStart = config.rtc_start;
  // their RP5C01 (the others with a clock have the MSM6242)
  impl_->amiga.rtc.vitrineBatteryKept = config.model == Model::A3000 || config.model == Model::A4000;
  emulator.powerOn();
  if (config.model == Model::A1000 && !config.wom_kickstart.empty() && impl_->amiga.mem.hasWom()) {
    // the Kickstart in the WOM, write-protected, then the reset that starts it (the boot ROM is no longer seen)
    auto& mem = impl_->amiga.mem;
    const auto size = std::min(config.wom_kickstart.size(), static_cast<std::size_t>(mem.getConfig().womSize));
    std::memcpy(mem.wom, config.wom_kickstart.data(), size);
    mem.womTraits.invalidate();
    mem.womIsLocked = true;
    mem.updateMemSrcTables();
    emulator.hardReset();
  }
  emulator.run();
  impl_->empty_audio();
  impl_->update_scan();
}

Machine::~Machine() = default;

bool Machine::run_frame() {
  const auto polls = impl_->amiga.inputPolls;
  impl_->amiga.computeFrame();
  impl_->render_frame();
  impl_->collect_audio();
  return impl_->amiga.inputPolls != polls;
}

bool Machine::has_cd() const {
  return impl_->akiko != nullptr || impl_->cdtv != nullptr || (impl_->sdmac && impl_->sdmac->has_cdrom());
}

bool Machine::has_scsi() const { return impl_->sdmac != nullptr; }

void Machine::sync_scsi_state(emu::StateArchive& archive) {
  if (impl_->sdmac) {
    impl_->sdmac->sync_state(archive);
    archive.section("fpu_timing", 1, [&] { // not in vAmiga's snapshot
      std::int64_t ready = impl_->amiga.cpu.vitrineFpuReady;
      std::int64_t tail = impl_->amiga.cpu.vitrineFpuTail;
      archive.sync("ready", ready);
      archive.sync("tail", tail);
      impl_->amiga.cpu.vitrineFpuReady = ready;
      impl_->amiga.cpu.vitrineFpuTail = tail;
    });
  }
}

void Machine::insert_cd(std::shared_ptr<const devices::optical::CdImage> disc) {
  if (impl_->akiko) {
    impl_->akiko->insert(std::move(disc));
  } else if (impl_->cdtv) {
    impl_->cdtv->insert(std::move(disc));
  } else if (impl_->sdmac) {
    impl_->sdmac->insert_cd(std::move(disc));
  }
}

bool Machine::has_cartridge() const { return impl_->cartridge != nullptr; }

void Machine::press_cartridge_button() {
  if (impl_->cartridge) {
    impl_->cartridge->press_button();
    impl_->cartridge_lines();
  }
}

void Machine::sync_cartridge_state(emu::StateArchive& archive) {
  impl_->cartridge->sync_state(archive);
  impl_->cartridge_bus.nmi = impl_->cartridge->interrupts();
}

void Machine::sync_cd_state(emu::StateArchive& archive) {
  if (impl_->akiko) {
    impl_->akiko->sync_state(archive);
  } else if (impl_->cdtv) {
    impl_->cdtv->sync_state(archive);
  }
}

std::vector<std::uint8_t> Machine::cd_nvram() const {
  return impl_->akiko ? impl_->akiko->nvram() : impl_->cdtv ? impl_->cdtv->nvram() : std::vector<std::uint8_t>{};
}

void Machine::set_cd_nvram(std::span<const std::uint8_t> data) {
  if (impl_->akiko) {
    impl_->akiko->set_nvram(data);
  } else if (impl_->cdtv) {
    impl_->cdtv->set_nvram(data);
  }
}

void Machine::hard_reset() {
  if (impl_->akiko) {
    impl_->akiko->reset();
  }
  if (impl_->cdtv) {
    impl_->cdtv->reset();
  }
  impl_->reset_cartridge(true);
  impl_->emulator.hardReset();
  if (impl_->sdmac) {
    impl_->sdmac->reset(impl_->scsi_clock()); // again, now that the clock has started over
  }
  impl_->empty_audio();
}

// The Reset key (Ctrl-Amiga-Amiga): the reset line resets every device, as vAmiga's soft reset does (it models the
// RESET instruction), and the CPU as well, which starts again from the vectors in ROM (the overlay is back on).
// vAmiga's soft reset alone left the CPU running where it was among reset chips, and the machine hung on a black
// screen. RAM is kept, as on the machine, so reset-proof programs (a RAD: disk, LoadModule's modules) survive; a hard
// reset would wipe it.
void Machine::soft_reset() {
  if (impl_->akiko) {
    impl_->akiko->reset();
  }
  if (impl_->cdtv) {
    impl_->cdtv->reset();
  }
  impl_->reset_cartridge(false);
  impl_->emulator.softReset();
  impl_->amiga.mem.updateMemSrcTables();
  impl_->amiga.cpu.Moira::reset();
}

const std::uint32_t* Machine::frame() const { return impl_->frame.data(); }

bool Machine::interlaced() const { return impl_->interlaced; }

const Machine::Scan& Machine::scan() const { return impl_->scan; }

std::span<const std::int16_t> Machine::audio() const { return {impl_->audio.data(), impl_->audio_samples}; }

double Machine::frames_per_second() const { return impl_->amiga.nativeRefreshRate(); }

std::int64_t Machine::cpu_cycles() const { return impl_->amiga.cpu.getCpuClock(); }

void Machine::set_key(std::uint8_t raw_code, bool down) {
  if (down) {
    impl_->amiga.keyboard.press(raw_code);
  } else {
    impl_->amiga.keyboard.release(raw_code);
  }
}

void Machine::press_remote(RemoteKey key, bool held) {
  if (!impl_->cdtv) {
    return;
  }
  if (impl_->cdtv->panel_on()) {
    impl_->cdtv->press_panel(static_cast<Cdtv::PanelKey>(key), held);
    return;
  }
  // The raw key codes 72 to 75, down and up at once (CDTV Developer Reference Manual, "CDTV_FRONTPANEL"). The manual
  // has Forward at 74 and Rewind at 75; the CDTV's own CD player takes them the other way round.
  const auto code = static_cast<std::uint8_t>(0x72 + static_cast<int>(key));
  set_key(code, true);
  set_key(code, false);
}

void Machine::sync_cd_panel(emu::StateArchive& archive) {
  if (impl_->cdtv) {
    impl_->cdtv->sync_panel(archive);
  }
}

void Machine::set_joystick(int port, bool up, bool down, bool left, bool right, bool fire, bool fire2, bool fire3) {
  vamiga::ControlPort& control_port = port == 1 ? impl_->amiga.controlPort1 : impl_->amiga.controlPort2;
  const std::array<bool, 5> state{up, down, left, right, fire};
  std::array<bool, 5>& previous = impl_->joystick[static_cast<std::size_t>(port == 1 ? 0 : 1)];
  if (state != previous) {
    control_port.joystick.trigger(state, previous);
    previous = state;
  }
  std::array<bool, 2>& extra = impl_->joystick_extra[static_cast<std::size_t>(port == 1 ? 0 : 1)];
  if (fire2 != extra[0]) {
    control_port.joystick.trigger(fire2 ? vamiga::GamePadAction::PRESS_FIRE2 : vamiga::GamePadAction::RELEASE_FIRE2);
    extra[0] = fire2;
  }
  if (fire3 != extra[1]) {
    control_port.joystick.trigger(fire3 ? vamiga::GamePadAction::PRESS_FIRE3 : vamiga::GamePadAction::RELEASE_FIRE3);
    extra[1] = fire3;
  }
}

void Machine::set_parallel(std::uint8_t data, std::uint8_t status) {
  impl_->amiga.ciaA.vitrineParallelData = data;
  impl_->amiga.ciaB.vitrineParallelStatus = status;
}

void Machine::set_cd32_buttons(int port, std::uint8_t pressed) {
  vamiga::ControlPort& control_port = port == 1 ? impl_->amiga.controlPort1 : impl_->amiga.controlPort2;
  control_port.joystick.vitrineCd32Buttons = pressed;
}

void Machine::set_mouse(int port, int dx, int dy, bool left, bool right) {
  vamiga::ControlPort& control_port = port == 1 ? impl_->amiga.controlPort1 : impl_->amiga.controlPort2;
  if (dx != 0 || dy != 0) {
    control_port.mouse.setDxDy(static_cast<double>(dx), static_cast<double>(dy));
  }
  std::array<bool, 2>& previous = impl_->mouse_buttons[static_cast<std::size_t>(port == 1 ? 0 : 1)];
  if (left != previous[0]) {
    control_port.mouse.trigger(left ? vamiga::GamePadAction::PRESS_LEFT : vamiga::GamePadAction::RELEASE_LEFT);
    previous[0] = left;
  }
  if (right != previous[1]) {
    control_port.mouse.trigger(right ? vamiga::GamePadAction::PRESS_RIGHT : vamiga::GamePadAction::RELEASE_RIGHT);
    previous[1] = right;
  }
}

std::vector<std::uint8_t> Machine::input_latches() const {
  std::vector<std::uint8_t> latches;
  for (const auto& port : impl_->joystick) {
    latches.insert(latches.end(), port.begin(), port.end());
  }
  for (const auto& port : impl_->mouse_buttons) {
    latches.insert(latches.end(), port.begin(), port.end());
  }
  for (const auto& port : impl_->joystick_extra) {
    latches.insert(latches.end(), port.begin(), port.end());
  }
  return latches;
}

void Machine::set_input_latches(std::span<const std::uint8_t> latches) {
  std::size_t index = 0;
  const auto next = [&] { return index < latches.size() && latches[index++] != 0; };
  for (auto& port : impl_->joystick) {
    for (bool& value : port) {
      value = next();
    }
  }
  for (auto& port : impl_->mouse_buttons) {
    for (bool& value : port) {
      value = next();
    }
  }
  for (auto& port : impl_->joystick_extra) {
    for (bool& value : port) {
      value = next();
    }
  }
}

namespace {

vamiga::FloppyDrive& drive_for(vamiga::Amiga& amiga, int drive) {
  switch (drive) {
  case 1:
    return amiga.df1;
  case 2:
    return amiga.df2;
  case 3:
    return amiga.df3;
  default:
    return amiga.df0;
  }
}

} // namespace

namespace {

bool starts_with(std::span<const std::uint8_t> image, std::string_view magic) {
  return image.size() >= magic.size() &&
         std::equal(magic.begin(), magic.end(), image.begin(),
                    [](char a, std::uint8_t b) { return static_cast<std::uint8_t>(a) == b; });
}

// The largest executable vAmiga puts on a double-density disk (the drives are DD; a bigger one needs an HD disk).
constexpr std::size_t kMaxExecutableBytes = 853000;

bool ends_with_nocase(std::string_view name, std::string_view suffix) {
  return name.size() >= suffix.size() &&
         std::ranges::equal(name.substr(name.size() - suffix.size()), suffix,
                            [](char a, char b) { return std::tolower(static_cast<unsigned char>(a)) == b; });
}

// The image by its header: an extended ADF (raw MFM tracks, "UAE-1ADF"), a DMS archive ("DMS!"), an Amiga executable
// (its hunk header, 0x3F3), which vAmiga puts on a bootable OFS disk with a startup-sequence that runs it; a PC disk
// image (.img, 720 KB only: vAmiga's IMG is 3.5" DD), its tracks written in the PC's MFM for CrossDOS; else a plain
// ADF.
std::unique_ptr<vamiga::FloppyDisk> make_disk(std::span<const std::uint8_t> image, std::string_view name) {
  const auto* data = image.data();
  const auto size = static_cast<vamiga::isize>(image.size());
  if (starts_with(image, "UAE-1ADF") || starts_with(image, "UAE--ADF")) {
    return std::make_unique<vamiga::FloppyDisk>(retro::vault::EADFFile(data, size));
  }
  if (starts_with(image, "DMS!")) {
    return std::make_unique<vamiga::FloppyDisk>(retro::vault::DMSFile(data, size));
  }
  if (starts_with(image, std::string_view("\0\0\3\xF3", 4))) {
    if (image.size() > kMaxExecutableBytes) {
      throw std::runtime_error("The executable is too big for a floppy disk");
    }
    return std::make_unique<vamiga::FloppyDisk>(retro::vault::EXEFile(data, size));
  }
  if (image.size() == retro::vault::IMGFile::IMGSIZE_35_DD) {
    return std::make_unique<vamiga::FloppyDisk>(retro::vault::IMGFile(data, size));
  }
  if (ends_with_nocase(name, ".img")) {
    throw std::runtime_error("Only 720 KB PC disk images (.img) can be read");
  }
  return std::make_unique<vamiga::FloppyDisk>(retro::vault::ADFFile(data, size));
}

} // namespace

std::optional<std::string> Machine::insert_disk(int drive, std::span<const std::uint8_t> image,
                                                const std::string& name) {
  try {
    drive_for(impl_->amiga, drive).insertDisk(make_disk(image, name));
    return std::nullopt;
  } catch (const std::exception& error) {
    return std::string(error.what());
  }
}

void Machine::eject_disk(int drive) { drive_for(impl_->amiga, drive).ejectDisk(); }

bool Machine::drive_motor(int drive) const { return drive_for(impl_->amiga, drive).getMotor(); }

int Machine::drive_cylinder(int drive) const { return static_cast<int>(drive_for(impl_->amiga, drive).currentCyl()); }

std::uint64_t Machine::drive_steps(int drive) const { return drive_for(impl_->amiga, drive).vitrineSteps; }

namespace {

vamiga::HardDrive& hard_drive(vamiga::Amiga& amiga, int unit) {
  switch (unit) {
  case 1:
    return amiga.hd1;
  case 2:
    return amiga.hd2;
  case 3:
    return amiga.hd3;
  default:
    return amiga.hd0;
  }
}

} // namespace

std::optional<std::string> Machine::attach_hard_drive(int unit, std::span<const std::uint8_t> image) {
  if (impl_->sdmac) {
    if (image.size() < devices::ScsiMedium::kBlock) {
      return "The image is empty";
    }
    impl_->sdmac->attach(
        unit, devices::ImageStore(ScsiHardDisk::whole(std::vector<std::uint8_t>(image.begin(), image.end()))));
    hard_reset();
    return std::nullopt;
  }
  try {
    auto hdf = std::make_unique<retro::vault::HDFFile>();
    hdf->init(image.data(), static_cast<vamiga::isize>(image.size()));
    hdf->vitrineKeepOriginals(); // so a state needs only what was written
    hard_drive(impl_->amiga, unit).init(std::move(hdf));
    impl_->emulator.set(vamiga::Opt::HDC_CONNECT, 1, {unit});
    hard_reset();
    return std::nullopt;
  } catch (const std::exception& error) {
    return std::string(error.what());
  }
}

std::optional<std::string> Machine::attach_hard_drive_file(int unit, const std::filesystem::path& path) {
  if (impl_->sdmac) {
    try {
      impl_->sdmac->attach(unit, devices::ImageStore(path));
    } catch (const std::exception& error) {
      return std::string(error.what());
    }
    hard_reset();
    return std::nullopt;
  }
  try {
    auto& drive = hard_drive(impl_->amiga, unit);
    drive.init(path); // vAmiga's lazy image: blocks are read as the machine asks for them
    if (auto* image = drive.vitrineImage()) {
      image->vitrineSetReadOnly();
    }
    impl_->emulator.set(vamiga::Opt::HDC_CONNECT, 1, {unit});
    hard_reset();
    return std::nullopt;
  } catch (const std::exception& error) {
    return std::string(error.what());
  }
}

bool Machine::hard_drive_file_backed(int unit) const {
  if (impl_->sdmac) {
    const ScsiHardDisk* disk = impl_->sdmac->disk(unit);
    return disk != nullptr && disk->image().from_file();
  }
  const auto* image = hard_drive(impl_->amiga, unit).vitrineImage();
  return image != nullptr && image->fileBacked();
}

void Machine::hard_drive_pages(int unit,
                               const std::function<void(std::uint64_t, std::span<const std::uint8_t>)>& f) const {
  if (impl_->sdmac) {
    if (const ScsiHardDisk* disk = impl_->sdmac->disk(unit); disk != nullptr && disk->image().from_file()) {
      disk->image().each_written(f);
    }
    return;
  }
  if (const auto* image = hard_drive(impl_->amiga, unit).vitrineImage();
      image != nullptr && (image->fileBacked() || image->vitrineKeepsOriginals())) {
    image->vitrineForEachDirtyPage([&](vamiga::isize offset, const vamiga::u8* bytes, vamiga::isize length) {
      f(static_cast<std::uint64_t>(offset), std::span<const std::uint8_t>(bytes, static_cast<std::size_t>(length)));
    });
  }
}

Machine::Window Machine::display_window() const {
  if (impl_->scan.programmed) {
    return {};
  }
  // Denise's positions are super-hires, counted from the start of the line; the texture starts at HBLANK_MIN.
  const auto port = impl_->amiga.denise.debugger.vitrineViewPort();
  const auto column = [](vamiga::isize position) {
    const int texel = static_cast<int>(position) - static_cast<int>(vamiga::HBLANK_MIN) * 8 - kHBlankEndTexels;
    return std::clamp(texel / 2, 0, Frame::kWidth);
  };
  const auto row = [this](vamiga::isize line) {
    const int first = first_line(impl_->amiga.agnus.isPAL());
    return std::clamp((static_cast<int>(line) - first) * 2, 0, impl_->scan.rows);
  };
  const int x = column(port.hstrt);
  const int y = row(port.vstrt);
  return {x, y, std::max(column(port.hstop) - x, 0), std::max(row(port.vstop) - y, 0)};
}

std::uint64_t Machine::hard_drive_writes(int unit) const {
  if (impl_->sdmac) {
    const ScsiHardDisk* disk = impl_->sdmac->disk(unit);
    return disk != nullptr ? disk->image().writes() : 0;
  }
  const auto* image = hard_drive(impl_->amiga, unit).vitrineImage();
  return image != nullptr ? image->vitrineWrites() : 0;
}

void Machine::write_hard_drive(int unit, std::uint64_t offset, std::span<const std::uint8_t> bytes) {
  if (impl_->sdmac) {
    ScsiHardDisk* disk = impl_->sdmac->disk(unit);
    if (disk != nullptr && offset + bytes.size() <= disk->image().size()) {
      disk->image().write(offset, bytes);
    }
    return;
  }
  auto* image = hard_drive(impl_->amiga, unit).vitrineImage();
  if (image == nullptr || offset + bytes.size() > static_cast<std::uint64_t>(image->getSize())) {
    return;
  }
  auto view = image->mutableByteView(static_cast<vamiga::isize>(offset), static_cast<vamiga::isize>(bytes.size()));
  std::memcpy(const_cast<vamiga::u8*>(view.data()), bytes.data(), bytes.size());
}

void Machine::detach_hard_drive(int unit) {
  if (impl_->sdmac) {
    impl_->sdmac->detach(unit);
    hard_reset();
    return;
  }
  impl_->emulator.set(vamiga::Opt::HDC_CONNECT, 0, {unit});
  hard_drive(impl_->amiga, unit).detach();
  hard_reset();
}

// vAmiga's snapshot, written straight into `out` (reused from one save to the next: rewind captures every few
// frames, and a fresh 11 MB buffer each time cost more than the save itself). The header is Snapshot's own with no
// preview: vAmiga's file browser shows the last picture drawn and its creation time is the computer's clock, neither
// of them the machine's state, so the same machine gives the same bytes, a restored state included.
void Machine::save_state(std::vector<std::uint8_t>& out) {
  const auto size = static_cast<std::size_t>(impl_->amiga.size());
  out.resize(sizeof(vamiga::SnapshotHeader) + size);
  auto* header = reinterpret_cast<vamiga::SnapshotHeader*>(out.data());
  std::memset(header, 0, sizeof(vamiga::SnapshotHeader));
  constexpr char kMagic[] = {'V', 'A', 'S', 'N', 'A', 'P'};
  std::memcpy(header->magic, kMagic, sizeof(kMagic));
  header->major = SNP_MAJOR;
  header->minor = SNP_MINOR;
  header->subminor = SNP_SUBMINOR;
  header->beta = SNP_BETA;
  header->rawSize = static_cast<std::int32_t>(out.size());
  impl_->amiga.save(out.data() + sizeof(vamiga::SnapshotHeader));
}

bool Machine::load_state(std::span<const std::uint8_t> data) {
  try {
    const vamiga::Snapshot snapshot(data.data(), static_cast<vamiga::isize>(data.size()));
    impl_->amiga.loadSnapshot(snapshot);
    impl_->empty_audio();
    return true;
  } catch (const std::exception&) {
    return false;
  }
}

std::uint8_t Machine::peek(std::uint32_t address) const {
  std::uint16_t word = 0;
  if (impl_->cartridge && impl_->cartridge->look(address, word)) {
    return static_cast<std::uint8_t>((address & 1) != 0 ? word : word >> 8);
  }
  return impl_->amiga.mem.spypeek8<vamiga::Accessor::CPU>(address);
}

void Machine::poke(std::uint32_t address, std::uint8_t value) {
  auto& rtc = impl_->amiga.rtc;
  if ((address & 0xFF8001) == 0xDC0001 && rtc.getConfig().model != vamiga::RTCRevision::NONE) {
    rtc.poke((address >> 2) & 15, value); // the clock's registers, on the odd bytes
    return;
  }
  impl_->amiga.mem.patch(address, value);
}

std::uint8_t* Machine::chip_ram() { return impl_->amiga.mem.chip; }

std::size_t Machine::chip_ram_size() const { return static_cast<std::size_t>(impl_->amiga.mem.getConfig().chipSize); }

CpuRegisters Machine::registers() const {
  const vamiga::CPU& cpu = impl_->amiga.cpu;
  CpuRegisters result;
  for (int index = 0; index < 8; ++index) {
    result.d[index] = cpu.getD(index);
    result.a[index] = cpu.getA(index);
  }
  result.pc = cpu.getPC0();
  result.sr = cpu.getSR();
  result.usp = cpu.getUSP();
  result.isp = cpu.getISP();
  return result;
}

void Machine::set_step_hook(std::function<void(std::uint32_t pc, std::uint32_t sp, bool interrupt)> hook) {
  impl_->step_hook = std::move(hook);
  auto& cpu = impl_->amiga.cpu;
  if (impl_->step_hook) {
    cpu.vitrineStepContext = impl_.get();
    cpu.vitrineStepHook = [](void* context, vamiga::u32 pc, vamiga::u32 sp, bool interrupt) {
      static_cast<Impl*>(context)->step_hook(pc, sp, interrupt);
    };
  } else {
    cpu.vitrineStepHook = nullptr;
    cpu.vitrineStepContext = nullptr;
  }
}

std::string Machine::disassemble(std::uint32_t address, int& length) const {
  // Moira's format: %i is the instruction.
  return impl_->amiga.cpu.disassemble("%i", address, &length);
}

} // namespace vitrine::cores::amiga
