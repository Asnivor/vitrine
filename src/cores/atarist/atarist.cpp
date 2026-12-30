// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/atarist/atarist.h"

#include "Moira.h"
#include "cores/atarist/blitter.h"
#include "cores/atarist/disks.h"
#include "cores/atarist/dma_sound.h"
#include "cores/atarist/ikbd.h"
#include "cores/atarist/mega_ste.h"
#include "cores/atarist/ports.h"
#include "cores/shared/atari_tos_names.h"
#include "devices/io/mc6850/mc6850.h"
#include "devices/io/mc68901/mc68901.h"
#include "devices/io/rp5c15/rp5c15.h"
#include "devices/sound/ay3891x/ay3891x.h"
#include "devices/sound/synth/band_limited_synth.h"
#include "devices/video/multisync_monitor/multisync_monitor.h"
#include "emu/midi_module.h"

#include <algorithm>
#include <format>
#include <stdexcept>

namespace vitrine::cores {
namespace atarist {
using namespace emu;

// The master clocks: 32.0428 MHz (PAL) or 32.0436 MHz (NTSC) crystals divided by four for the 68000 (Hatari
// clocks_timings.c, ATARI_STF_PAL_MCLK / NTSC). The MFP has its own 2.4576 MHz crystal.
constexpr int kPalClock = 8010700;
constexpr int kNtscClock = 8010900;
constexpr int kMfpClock = 2457600;

// The memory map (Atari ST Hardware Register Listing; Hatari stMemory.c and ioMemTabST/STE.c).
constexpr std::uint32_t kBankSize = 512 * 1024; // one MMU bank of 256K x 16 DRAM
constexpr std::uint32_t kRom = 0xfc0000;        // ST and Mega ST TOS 1.0x, 192K
constexpr std::uint32_t kRomSize = 192 * 1024;
constexpr std::uint32_t kSteRom = 0xe00000; // STE TOS 1.06 and 1.62, 256K
constexpr std::uint32_t kSteRomSize = 256 * 1024;
constexpr std::uint32_t kCartridge = 0xfa0000;     // the 128K cartridge port
constexpr std::uint32_t kConfiguration = 0xff8001; // MMU memory configuration: two bits a bank
constexpr std::uint32_t kVideo = 0xff8200;         // Shifter/MMU: screen base high and middle, the video counter
constexpr std::uint32_t kSync = 0xff820a;          // GLUE sync mode: bit 1 50 Hz, bit 0 external sync
constexpr std::uint32_t kBaseLow = 0xff820d;       // STE: screen base low byte
constexpr std::uint32_t kLineWidth = 0xff820f;     // STE: words added at each line's end
constexpr std::uint32_t kPalette = 0xff8240;       // sixteen colour registers (STE: four bits a gun)
constexpr std::uint32_t kResolution = 0xff8260;    // Shifter resolution: 0 low, 1 medium, 2 high
constexpr std::uint32_t kPanel = 0xff827e;         // STacy: the panel's controller, four bits
constexpr int kLampOff = 8; // of it; the others are the controller, its clock and the display's supply, all blank
constexpr std::uint32_t kPixelOffset = 0xff8265;   // STE: horizontal fine scroll, 0-15 pixels
constexpr std::uint32_t kDma = 0xff8604;           // DMA chip: the FDC/ACSI data and mode, the DMA address and count
constexpr std::uint32_t kDensity = 0xff860e;  // Mega STE: the floppy controller's clock (bit 0) and density (bit 1)
constexpr std::uint32_t kPsg = 0xff8800;      // YM2149: register select (even) and write data (+2)
constexpr std::uint32_t kDmaSound = 0xff8900; // STE: DMA sound and the Microwire interface
constexpr std::uint32_t kMegaSte = 0xff8c80;  // Mega STE: the Z8530, the interrupt masks, the cache and the clock
constexpr std::uint32_t kMegaSteEnd = 0xff8e24;
constexpr std::uint32_t kSteSwitches = 0xff9000; // STE: the board's DIP switches
constexpr std::uint32_t kJoy = 0xff9200;         // STE: enhanced joystick ports, fire buttons and directions
constexpr std::uint32_t kPaddles = 0xff9210;     // STE: analogue paddle positions
constexpr std::uint32_t kLightPen = 0xff9220;    // STE: light pen position
constexpr std::uint32_t kChips = 0xff8000;
constexpr std::uint32_t kBlitter = 0xff8a00; // Mega ST and STE blitter, 64 bytes of registers
constexpr int kChipWait = 4;                 // cycles that the MFP, the DMA chip and the YM2149 hold the CPU
constexpr std::uint32_t kMfp = 0xfffa00;     // MC68901 MFP on the odd addresses
constexpr std::uint32_t kAcia = 0xfffc00;    // MC6850 ACIAs: the keyboard at +0, MIDI at +4
constexpr std::uint32_t kRtc = 0xfffc20;     // Mega ST: RP5C15 clock on the odd addresses
constexpr std::uint32_t kIoEnd = 0xfffe00;   // the end of the decoded I/O space

// The picture: the whole raster as the monitor shows it, borders included.
constexpr int kWidth = 768;
constexpr int kHeight = 480;
// Where a monochrome monitor's 640 by 400 is in the picture: all that the STacy's panel has.
constexpr int kPanelX = 64;
constexpr int kPanelY = 40;
constexpr int kPanelWidth = 640;
constexpr int kPanelHeight = 400;
// The panel's colours, from "Atari Stacy2.jpg" (Wikimedia Commons), with the contrast knob turned up a little.
constexpr std::uint32_t kPanelLight = 0xff8ccad8;
constexpr std::uint32_t kPanelDark = 0xff2244a8;
constexpr std::uint32_t kPanelOff = 0xff10183a;

devices::MonitorScan monitor_scan(bool mono) {
  auto scan = devices::MonitorScan::standard();
  if (mono) {
    // SM124 fixed frequency, nominal 35.76 kHz at 71.38 Hz.
    scan.line[0] = {3500000, 3650000};
    scan.field = {7000, 7300};
  }
  return scan;
}

struct Dump {
  std::string_view version;
  std::string_view language;
  const char* hash;
  const char* file;
};

// Local single-image sets checked against MAME atarist.cpp ROM_START(st) and regional sets.
constexpr Dump kDumps[] = {
    {"106", "us", "6a850810a92fdb1e64d005a06ea4079f51c97145", "tos106.bin"},
    {"162", "us", "42b875f542e5b728905d819c83c31a095a6a1904", "tos162.bin"},
    {"106", "de", "3b8cf5ffa41b252eb67f8824f94608fa4005d6dd", "tos106de.bin"},
    {"162", "de", "10d9f61705048ee3dcbec67df741bed49b922149", "tos162de.bin"},
    {"106", "es", "3a18f342c8288c0bc1879b7a209c73d5d57f7e81", "tos106es.bin"},
    {"106", "fr", "7d7e3cef435caa2fd7733a3fbc6930cb9ea7bcbc", "tos106fr.bin"},
    {"162", "fr", "041e134da613f718fca8bd47cd7733076e8d7588", "tos162fr.bin"},
    {"106", "it", "28dc74e5e0fa56b685bbe15f9837f52684fee9fd", "tos106it.bin"},
    {"162", "se", "6e5454e861dbf4c46ce5020fc566c31202087b88", "tos162se.bin"},
    {"106", "uk", "06f9ea322e74b682df0396acfaee8cb4d9c90cad", "tos106uk.bin"},
    {"162", "uk", "70db24a7c252392755849f78940a41bfaebace71", "tos162uk.bin"},
    {"100", "us", "7bcc2311d122f451bd03c9763ade5a119b2f90da", "tos100.bin"},
    {"102", "us", "735793fdba07fe8d5295caa03484f6ef3de931f5", "tos102.bin"},
    {"104", "us", "2487f330b0895e5d88d580d4ecb24061125e88ad", "tos104.bin"},
    {"102", "de", "cad5d2902e875d8bf0a14dc5b5b8080b30254148", "tos102de.bin"},
    {"104", "de", "5313733f91b083c6265d93674cb9d0b7efd02da8", "tos104de.bin"},
    {"102", "fr", "f5a79aac0a4e812ca77b6ac51d58d98726f331fe", "tos102fr.bin"},
    {"104", "fr", "20dba880344b810cf63cec5066797c5a971db870", "tos104fr.bin"},
    {"102", "se", "433de547e09576743ae9ffc43d43f2279782e127", "tos102se.bin"},
    {"104", "se", "b7ad34d5cdfbe86ea74ae79eca11dce421a7bbfd", "tos104se.bin"},
    {"102", "sg", "45acb2fc4b1b13bd806c751aebd66c8304fc79bc", "tos102sg.bin"},
    {"104", "sg", "aa40bf7203f02b2251b9e4850a1a73ff1c7da106", "tos104sg.bin"},
    {"102", "uk", "87900a40a890fdf03bd08be6c60cc645855cbce5", "tos102uk.bin"},
    {"104", "uk", "9526ef63b9cb1d2a7109e278547ae78a5c1db6c6", "tos104uk.bin"},
    {"100", "de", "663d9c87cfb44ae8ada855fe9ed3cccafaa7a4ce", "tos100de.bin"},
    {"104", "es", "df63f8ac09125d0877b55d5ba1282779b7f99c16", "tos104es.bin"},
    {"100", "fr", "ecb00a2e351a6205089a281b4ce6e08959953704", "tos100fr.bin"},
    {"104", "nl", "6de7c96b2d2e5c68778f4bce3eaf85a4e121f166", "tos104nl.bin"},
    {"100", "uk", "9a6e4c88533a9eaa4d55cdc040e47443e0226eb2", "tos100uk.bin"},
    // the Mega STE's
    {"206", "us", "ee58768bdfc602c9b14942ce5481e97dd24e7c83", "tos206.bin"},
    {"206", "de", "d1da866560734289c4305f1028c36291d331d417", "tos206de.bin"},
    {"206", "fr", "387da431e6e3dd2e0c4643207e67d06cf33618c3", "tos206fr.bin"},
    {"206", "se", "ebdf5a4cf08471cd315a91683fcb24e0f029d451", "tos206se.bin"},
    {"206", "uk", "2400ea95f547d6ea754a99d05d8530c03f8b28e3", "tos206uk.bin"},
    {"205", "de", "084e083422f8fd9ac7a2490f19b81809c52b91b4", "tos205de.bin"},
    {"205", "es", "317715ad8de718b5acc7e27ecf1eb833c2017c91", "tos205es.bin"},
    {"205", "fr", "83963b0feb0d119b2ca6f51e483e8c20e6ab79e1", "tos205fr.bin"},
    {"205", "it", "8e0581b442384af69345738849cf440d72f6e6ab", "tos205it.bin"},
    {"205", "se", "c065b1a9a2e42e5e373333e99be829028902acaa", "tos205se.bin"},
    // EmuTOS 1.4, free and with Vitrine: 192K for the ST, 256K for the STE
    {"emutos", "us", "c03ae6379c88b31303dd6ebe63087054f716cba0", "etos192us.img"},
    {"emutos", "us", "2e0a0160d14e5340913b330aa7fe817adcf62365", "etos256us.img"},
    {"emutos", "uk", "904ea9dc09ff8286f6e0272c12255dfe85beb17a", "etos192uk.img"},
    {"emutos", "uk", "b9dba5346cdd237fe4ba8d89d04bc4d82e4eec72", "etos256uk.img"},
    {"emutos", "de", "8bd958c6e90b6735694491eba402d15110e5273e", "etos192de.img"},
    {"emutos", "de", "d513f9fe9e0012023f6721cf41218b092d8fa67d", "etos256de.img"},
    {"emutos", "fr", "c4241b0e55c02e9171d407615b6e1d5bd76cdcb4", "etos192fr.img"},
    {"emutos", "fr", "cb1d3b98074c7edbf0fb0c86be9813ff3caa5ab6", "etos256fr.img"},
    {"emutos", "se", "13f32055ff5afaa73b8cec1add8a2b010733ac6c", "etos192se.img"},
    {"emutos", "se", "2564c15eda04d022df46117031c511b5f95aad26", "etos256se.img"},
    {"emutos", "sg", "bb9d0bf384cc8688534d05e17172da42a0eec9ab", "etos192sg.img"},
    {"emutos", "sg", "582e68bf488a13085bbdea486b105a46689f447e", "etos256sg.img"},
    {"emutos", "es", "7baea8bec86732a273f52e5a12608fb968df97db", "etos192es.img"},
    {"emutos", "es", "d6598355a67c53151835c754f3535a855e2f3248", "etos256es.img"},
    {"emutos", "nl", "4a6e7a317af741a0d660faeccbd07b86d42c6f66", "etos192nl.img"},
    {"emutos", "nl", "404fb67e66b74028e13891b58d1bfe287e500b41", "etos256nl.img"},
    {"emutos", "it", "12baec95912dc949d8d5f2093c69d8592f40f008", "etos192it.img"},
    {"emutos", "it", "7f73d4f984735175ecdbe0c67cb20c3c88bb615c", "etos256it.img"},
};

// The STE's and the Mega STE's ROMs are 256K at E00000.
std::uint32_t rom_size(const Dump& dump) {
  const bool large =
      dump.version == "emutos" ? std::string_view(dump.file).starts_with("etos256") : dump.version >= "106";
  return large ? kSteRomSize : kRomSize;
}

class Machine;
class Processor final : public Moira {
public:
  explicit Processor(Machine& machine) : machine_(machine) {}
  // Time passing on the board, in its own cycles; Moira's sync() counts the processor's.
  void elapse(int cycles);
  void execute_instruction() {
    try {
      execute();
    } catch (const BusError&) {
      // MC68000 User's Manual, Double Bus Fault. Moira handles the
      // initial fault internally. A second bus fault fetching the
      // address-error vector can escape processException.
      flags |= State::HALTED;
      setPC(getPC0());
    }
  }
  Machine& machine_;
};

// Use Moira's portable register and prefetch serializer. The binary archive is ordered.
struct CpuArchive {
  StateArchive& archive;
  template <class T>
  CpuArchive& operator<<(T& value) {
    archive.sync("CPU", value);
    return *this;
  }
};

// The Atari ST motherboard: the 520 and 1040 STFM, the Mega ST, the 520 and 1040 STE and the Mega STE. The 68000 is
// Moira (built privately with precise timing and bus and address errors); the GLUE's beam counters, the MMU's DRAM
// mapping and the Shifter's video are modelled here, with the MC68901 MFP, the YM2149, the two MC6850 ACIAs, the DMA
// chip and WD1772 (disks.h, with the hard disk port in acsi.h), the keyboard's HD6301 (ikbd.h), the blitter (blitter.h)
// and the STE's DMA sound (dma_sound.h) beside them; mega_ste.h has what the Mega STE adds. Written from Hatari 2.6.1
// (video.c, stMemory.c, mfp.c: timing facts, cited where used), MAME's atarist.cpp (the wiring) and Atari's hardware
// documents.
//
// Time is the board's clock (8.0107 MHz PAL), and the CPU's too but on a Mega STE at 16 MHz, whose cycles are halves.
// Moira calls advance() at each bus boundary; the GLUE counters, the video fetch and the fractional MFP clock move with
// it, so a raster effect lands on the cycle the program wrote it. The class lives in this file rather than atarist.h
// because Moira is built in a private namespace for this core alone.
class Machine final : public emu::Core,
                      public MemoryDomains,
                      public Debuggable,
                      public Disassembler,
                      public Tracer,
                      public ExecHooks {
public:
  explicit Machine(const CoreCreateParams& params)
      : frequency_(params.sync_settings.get_string("standard") == "pal" ? kPalClock : kNtscClock),
        panel_(params.sync_settings.get_string("model") == "stacy" &&
               params.sync_settings.get_string("monitor") == "panel"),
        mono_(panel_ || params.sync_settings.get_string("monitor") == "mono"),
        stacy_(params.sync_settings.get_string("model") == "stacy"),
        mega_(stacy_ || params.sync_settings.get_string("model") == "megast"),
        ste_(params.sync_settings.get_string("model").ends_with("ste")),
        mega_ste_(params.sync_settings.get_string("model") == "megaste"), ram_(fitted_ram(params.sync_settings)),
        keyboard_(controller_, params), parallel_(controller_, params.sync_settings.get_string("parallel")) {
    const auto version = params.sync_settings.get_string(mega_ste_ ? "megaste_rom" : ste_ ? "ste_rom" : "rom");
    const auto language = params.sync_settings.get_string("language");
    for (const auto& dump : kDumps) {
      if (dump.version == version && dump.language == language && rom_size(dump) == (ste_ ? kSteRomSize : kRomSize) &&
          params.firmware) {
        if (auto bytes = params.firmware(std::string("atarist.") + dump.file)) {
          rom_ = std::move(*bytes);
        }
      }
    }
    if (rom_.empty() && version == (mega_ste_ ? "206" : ste_ ? "162" : "104") && params.firmware) {
      // Atari's own isn't here: EmuTOS, which Vitrine comes with, takes its place
      for (const auto& dump : kDumps) {
        if (dump.version == std::string_view("emutos") && dump.language == language &&
            rom_size(dump) == (ste_ ? kSteRomSize : kRomSize)) {
          rom_ = params.firmware(std::string("atarist.") + dump.file).value_or(std::vector<std::uint8_t>{});
        }
      }
      if (!rom_.empty() && params.message) {
        params.message("Atari's TOS isn't here: EmuTOS runs in its place.");
      }
    }
    if (rom_.size() != (ste_ ? kSteRomSize : kRomSize)) {
      throw std::runtime_error("The selected Atari TOS ROM is unavailable. Check the version and language.");
    }
    rom_domain_.rebind(rom_);
    rtc_.start("1989-04-06 00:00:00");
    if (ste_ && !mega_ste_) { // the Mega STE has no enhanced joystick ports
      int index = 0;
      for (const auto port : {"A", "B"}) {
        for (const auto button : {"Up", "Down", "Left", "Right", "Fire A", "Fire B", "Fire C", "Option", "Pause"}) {
          pads_[index++] = controller_.add_button(std::format("Pad {} {}", port, button), "Enhanced joystick");
        }
      }
      // the Jaguar pad's keypad, a row of the port's lines at a time
      for (const auto port : {"A", "B"}) {
        for (const auto key : {"Star", "7", "4", "1", "0", "8", "5", "2", "Hash", "9", "6", "3"}) {
          pads_[index++] = controller_.add_button(std::format("Pad {} {}", port, key), "Enhanced joystick");
        }
      }
    }
    if (parallel_.device() == ParallelPort::Device::Joysticks) {
      psg_.port_a_input = [this] { return parallel_.port_a(); };
      psg_.port_b_input = [this] { return parallel_.port_b(); };
    }
    put_settings(params.settings);
    synth_.set_rates(frequency_, kAudioSampleRate);
    psg_.set_variant(devices::Ay3891x::Variant::YM2149);
    psg_.init_variable(frequency_ / 4, frequency_);
    restart();
  }

  static std::size_t fitted_ram(const SettingsValues& sync) {
    const auto& ram = sync.get_string("ram");
    if (ram != "sold") {
      return ram == "512" ? kBankSize : std::stoul(ram) * 2 * kBankSize;
    }
    const auto& model = sync.get_string("model");
    return model.starts_with("mega") ? 4 * kBankSize : model.starts_with("520") ? kBankSize : 2 * kBankSize;
  }

  void restart() {
    io_.fill(0);
    colours_known_ = false;
    io_[kSync & 0xffff] = frequency_ == kPalClock ? 2 : 0;
    io_[kResolution & 0xffff] = mono_ ? 2 : 0;
    screen_.fill(0xff000000);
    vertical_ = false;
    enabled_ = false;
    sync_delay_ = 0;
    frame_pal_ = pal();
    line_pal_ = frame_pal_;
    bits_left_ = 0;
    video_address_ = 0;
    mfp_phase_ = 0;
    monitor_.reset();
    line_ = 0;
    horizontal_ = 0;
    pending_ = 0;
    mfp_ = {};
    mfp_.use_timer_d_for_serial(true);
    blitter_ = {};
    blitting_ = false;
    board_.reset();
    half_cycle_ = 0;
    dma_sound_.reset();
    psg_.reset();
    fdc_.reset();
    keyboard_.reset();
    midi_.reset();
    for (auto& port : acia_) {
      port.power_on();
    }
    update_inputs();
    cpu_.reset();
  }

  // The STF MMU multiplexes row and column addresses. A 512K bank has
  // nine pins per dimension. TOS probes with ten, aliasing both high bits
  // (Hatari stMemory.c STMemory_MMU_Translate_Addr_STF).
  std::uint32_t physical(std::uint32_t address) const {
    const int configuration = io_[kConfiguration & 0xffff];
    const int fitted = ram_.size() >= 4 * kBankSize ? 10 : 9;
    int pins = 8 + ((configuration >> 2) & 3);
    const std::uint32_t first = 2u << (2 * pins);
    std::uint32_t base = 0;
    if (address >= first) {
      address -= first;
      base = 2u << (2 * fitted);
      pins = 8 + (configuration & 3);
    }
    if (address >= (2u << (2 * pins))) {
      return 8 * kBankSize;
    }
    if (ste_) {
      // STE routes the redundant address pins to the high end of the bank
      // (Hatari stMemory.c STMemory_MMU_Translate_Addr_STE).
      return base + (address & ((2u << (2 * fitted)) - 1));
    }
    const std::uint32_t column = (address >> (pins + 1)) & ((1u << fitted) - 1);
    return base + (column << (fitted + 1)) + (address & ((2u << fitted) - 1));
  }

  std::uint32_t rom_base() const { return ste_ ? kSteRom : kRom; }

  std::uint8_t peek(std::uint32_t address) const {
    address &= 0xffffff; // TOS keeps the vector's number in the top byte of an exception's address
    if (address < 0x400000) {
      const auto offset = physical(address);
      return offset < ram_.size() ? ram_[offset] : 0xff;
    }
    if (address >= rom_base() && address - rom_base() < rom_.size()) {
      return rom_[address - rom_base()];
    }
    if (address >= kCartridge && address < kRom) {
      return fdc_.cartridge(address - kCartridge);
    }
    return address >= 0xff0000 ? io_[address & 0xffff] : 0xff;
  }

  void update_inputs(bool xsint_low = false) {
    // GPIP7 is pulled low by the SM124. FDC and the wired-OR ACIA IRQs
    // are active low on GPIP5 and GPIP4 respectively.
    int pins = mono_ ? 0x7f : 0xff;
    if (ste_ && dma_sound_.playing() && !xsint_low) {
      pins ^= 0x80; // XSINT is combined with monochrome detect on GPIP7
    }
    if (!blitter_.busy()) {
      pins &= ~8; // GPIP3 falls when the blitter finishes
    }
    if (fdc_.intrq()) {
      pins &= ~0x20;
    }
    if (!parallel_.busy()) {
      pins &= ~1;
    }
    if (acia_[0].irq() || acia_[1].irq()) {
      pins &= ~0x10;
    }
    mfp_.set_inputs(static_cast<std::uint8_t>(pins));
    update_irq();
  }

  void update_irq() {
    if (mega_ste_) {
      cpu_.setIPL(board_.level(waiting()));
      return;
    }
    cpu_.setIPL(mfp_.irq() ? 6 : (pending_ & 4) != 0 ? 4 : pending_ & 2);
  }

  // The interrupts waiting, as the Mega STE's System Control Unit has them.
  int waiting() const {
    return (mfp_.irq() ? MegaSte::kMfp : 0) | ((pending_ & 4) != 0 ? MegaSte::kVblank : 0) |
           ((pending_ & 2) != 0 ? MegaSte::kHblank : 0);
  }

  // Cycles to the next of the E clock, a tenth of the processor's, which the 6800 family's chips keep to.
  int e_clock_wait() const { return static_cast<int>((10 - cpu_.getClock() % 10) % 10); }

  // The interrupt acknowledge. Moira has given it the 68000's own 4 cycles; on the ST the MFP takes 12 to send its
  // vector, and an interrupt without one waits for the E clock and then takes 10, so that one costs 56 cycles or more
  // in place of 44 (Hatari m68000.h, "Notes on IACK", measured on an STF).
  IrqMode acknowledge(int level, std::uint8_t* vector) {
    cpu_.elapse(level > 4 ? 8 : e_clock_wait() + 6);
    if (level == 6) {
      const int channel = mfp_.acknowledge();
      update_irq();
      if (channel < 0) {
        return IrqMode::SPURIOUS;
      }
      *vector = static_cast<std::uint8_t>(channel);
      return IrqMode::USER;
    }
    if (level == 5) { // only a Mega STE's Z8530
      const int channel = board_.acknowledge_serial();
      update_irq();
      if (channel < 0) {
        return IrqMode::SPURIOUS;
      }
      *vector = static_cast<std::uint8_t>(channel);
      return IrqMode::USER;
    }
    pending_ &= ~level;
    update_irq();
    return IrqMode::AUTO;
  }

  void elapse(int cycles) { cpu_.elapse(cycles); }

  // The processor's sync(): its cycles in the board's.
  int board_cycles(int cycles) {
    if (!board_.fast()) {
      return cycles;
    }
    half_cycle_ += cycles;
    cycles = half_cycle_ / 2;
    half_cycle_ %= 2;
    return cycles;
  }

  // Wait for a turn on the bus, which the Shifter takes every other two cycles. Returns the cycles to pass after the
  // transfer. A Mega STE's processor at 16 MHz takes no turn for what its cache holds, and otherwise waits for a whole
  // one, four cycles as at 8 MHz (Hatari m68000.c, wait_cpu_cycle_read_megaste_16).
  int take_bus(std::uint32_t address, bool write, bool word) {
    if (!board_.fast()) {
      blitter_.cpu_access();
      if (const int stolen = fdc_.stolen(); stolen != 0) {
        cpu_.elapse(stolen);
      }
      if (const auto wait = static_cast<int>(-cpu_.getClock() & 3); wait != 0) {
        cpu_.elapse(wait);
      }
      return 0;
    }
    address &= 0xffffff;
    const bool rom = address >= rom_base() && address - rom_base() < rom_.size();
    if (((address < 0x400000 && physical(address) < ram_.size()) || (rom && !write)) &&
        board_.cached(address, write, word)) {
      return 0;
    }
    blitter_.cpu_access();
    if (const int stolen = fdc_.stolen(); stolen != 0) {
      cpu_.elapse(2 * stolen);
    }
    cpu_.elapse(static_cast<int>(-(cpu_.getClock() + 1) & 3) + 1);
    return 1;
  }

  // What the GLUE and the MMU refuse the processor: a user program the first 2K and the chips, and anyone a write to
  // the first eight bytes, where the ROM's start shows. (Hatari m68000.c; Atari's diagnostic cartridges check it.)
  // Returns the address with those eight bytes moved to the ROM.
  std::uint32_t checked(std::uint32_t address, bool write) const {
    address &= 0xffffff;
    const bool user = (cpu_.getFC() & 4) == 0;
    if ((write && address < 8) || (user && (address < 0x800 || address >= kChips))) {
      throw BusError(address);
    }
    return address < 8 ? rom_base() + address : address;
  }

  std::uint8_t access(std::uint32_t address, bool write, std::uint8_t value = 0, bool word = false) {
    address &= 0xffffff;
    if (address < 0x400000) {
      const auto offset = physical(address);
      if (offset >= ram_.size()) {
        return 0xff;
      }
      if (ram_hook_ && (cpu_.getFC() & 3) == 1) {
        ram_hook_(address, write);
      }
      if (write) {
        ram_[offset] = value;
      }
      return ram_[offset];
    }
    if (!write &&
        ((address >= kCartridge && address < kRom) || (address >= rom_base() && address - rom_base() < rom_.size()))) {
      return peek(address);
    }
    auto& latch = io_[address & 0xffff];
    // Hatari tests/buserror/results/{st,mst4,ste}_{b,w}.txt. Some
    // byte-wide registers acknowledge a word but fault on the unused
    // lane alone. The IMP and Ricoh chipsets differ in their mirrors.
    const bool ricoh = !mega_ && !ste_;
    if (!word &&
        ((address >= kMfp && address < kMfp + 64 && (address & 1) == 0) || (address >= kDma && address < kDma + 4) ||
         (ricoh && (address & 1) == 0 &&
          (address == kConfiguration - 1 || (address >= kVideo && address < kVideo + 16 && address != kSync) ||
           (address >= kDma + 4 && address < kDma + 12))) ||
         (ste_ && ((address == kJoy && !mega_ste_) || (address >= kLightPen && address < kLightPen + 4))))) {
      throw BusError(address);
    }
    if (mega_ste_ && address >= kMegaSte && address < kMegaSteEnd) {
      int waits = waiting();
      if (const auto result = board_.access(address, write, value, waits)) {
        if ((waits & MegaSte::kVblank) == 0) {
          pending_ &= ~4;
        }
        if ((waits & MegaSte::kHblank) == 0) {
          pending_ &= ~2;
        }
        update_irq();
        return *result;
      }
      throw BusError(address);
    }
    if (mega_ste_ && (address == kDensity || address == kDensity + 1)) {
      if (write) {
        latch = value;
        fdc_.set_high_density((io_[(kDensity + 1) & 0xffff] & 3) == 3);
      }
      return latch;
    }
    if (mega_ste_ && address >= kJoy && address < kJoy + 4) {
      // the board's switches in place of the joystick ports: 7 on, for a high-density drive (Hatari ioMemTabSTE.c)
      return address == kJoy ? 0xbf : 0xff;
    }
    if (address >= kConfiguration - 1 &&
        address < kConfiguration + (ste_    ? 15
                                    : mega_ ? 13
                                            : 1) &&
        address != kConfiguration) {
      return 0xff;
    }
    if (ste_ && ((address >= kSteSwitches && address < kSteSwitches + 2) ||
                 (address >= kPaddles && address < kPaddles + 8 && (word || (address & 1) != 0)) ||
                 (address >= kLightPen && address < kLightPen + 4) ||
                 (address >= kDmaSound + 0x26 && address < kDmaSound + 0x40))) {
      return 0xff;
    }
    if (ste_ && address >= kDmaSound && address < kDmaSound + 0x26) {
      const auto result = dma_sound_.access(address - kDmaSound, write, value);
      mfp_.set_timer_input(0, dma_sound_.playing());
      update_inputs();
      return result;
    }
    if (ste_ && address >= kJoy && address < kJoy + 4) {
      if (write) {
        latch = value;
        return 0;
      }
      polled_ = true;
      // Hatari joy.c Joy_StePadMulti_ReadWord and Joy_StePadButtons_DIPSwitches_ReadWord.
      // The low byte strobes active-low rows on the two DE-15 ports.
      const int select = io_[(kJoy + 3) & 0xffff];
      int directions = 0xff;
      int buttons = 0xff;
      for (int port = 0; port < 2; ++port) {
        for (int row = 0; row < 4; ++row) {
          if ((select & (1 << (port * 4 + row))) != 0) {
            continue;
          }
          if (row == 0) {
            directions &= ~((pad_state_[port] & 15) << (port * 4));
            if ((pad_state_[port] & 0x100) != 0) {
              buttons &= ~(1 << (port * 2));
            }
          } else {
            directions &= ~((pad_state_[port] >> (5 + 4 * row) & 15) << (port * 4));
          }
          if ((pad_state_[port] & (16 << row)) != 0) {
            buttons &= ~(2 << (port * 2));
          }
          break;
        }
      }
      if (address == kJoy + 1 || address == kJoy + 2) {
        return static_cast<std::uint8_t>(address == kJoy + 1 ? buttons : directions);
      }
      return 0xff;
    }
    if (((mega_ && !stacy_) || ste_) && address >= kBlitter && address < kBlitter + 64) {
      const int reg = address - kBlitter;
      if (write) {
        blitter_.write(reg, value);
        update_inputs();
      }
      return blitter_.read(reg);
    }
    if ((mega_ || mega_ste_) && address >= kRtc && address < kRtc + 32) {
      if ((address & 1) == 0) {
        return 0xff;
      }
      const int reg = (address - kRtc) / 2;
      if (write) {
        rtc_.write(reg, value);
      }
      return rtc_.read(reg);
    }
    if (address == kPanel || address == kPanel + 1) {
      // The STacy's Shadow chip (Atari's schematic, C103419) is on the bus's low four lines. It isn't told which half
      // of a word is written, and the processor puts a byte on both halves.
      if (stacy_ && write && (!word || address == kPanel + 1)) {
        io_[(kPanel + 1) & 0xffff] = value & 0x0f;
        colours_known_ = false;
      }
      return stacy_ && address == kPanel + 1 ? 0xf0 | io_[address & 0xffff] : 0xff;
    }
    if (address == kConfiguration || (address >= kVideo && address < kVideo + (mega_ ? 14 : 16)) ||
        (address >= kPalette && address < kVideo + 128)) {
      if (write) {
        if (address == kSync) {
          // Moira calls us before the GLUE samples the transfer. In
          // flixfull.s the write at 368 must miss the 372 compare but
          // reach 376 (Hatari video.c, BORDERMASK_RIGHT_OFF).
          previous_pal_ = pal();
          sync_delay_ = 4;
        }
        write_video_latch(address, value, word);
        if (ste_ && (address == kVideo + 1 || address == kVideo + 3)) {
          io_[kBaseLow & 0xffff] = 0;
        }
        if (ste_ && address >= kVideo + 5 && address <= kVideo + 9 && (address & 1) != 0) {
          const int shift = (kVideo + 9 - address) * 4;
          video_address_ =
              ((video_address_ & ~(0xffu << shift)) | (static_cast<std::uint32_t>(value) << shift)) & 0x3ffffe;
        }
      }
      if (!write && address >= kVideo + 5 && address <= kVideo + 9 && (address & 1) != 0) {
        // The MMU increments after each word fetch. The renderer holds
        // all planes of a group, so subtract the words not yet due.
        const int planes = mono_ ? 1 : (io_[kResolution & 0xffff] & 1) != 0 ? 2 : 4;
        const int outstanding = enabled_ ? (bits_left_ * planes / 16) * 2 : 0;
        return static_cast<std::uint8_t>((video_address_ - outstanding) >> (kVideo + 9 - address) * 4);
      }
      return write ? latch : read_video_latch(address);
    }
    if (address >= kMfp && address < kMfp + 64) {
      if ((address & 1) == 0 || address >= kMfp + 48) {
        return 0xff;
      }
      cpu_.elapse(kChipWait);
      const int reg = (address - kMfp) / 2;
      if (write) {
        mfp_.write(reg, value);
        update_irq();
        return 0;
      }
      return mfp_.read(reg);
    }
    if (address >= kAcia + 8 && address < kIoEnd) {
      return 0xff;
    }
    if (address >= kAcia && address < kAcia + 8) {
      if ((address & 1) != 0) {
        return 0xff;
      }
      cpu_.elapse(6 + e_clock_wait());
      auto& port = acia_[(address - kAcia) / 4];
      const int reg = (address >> 1) & 1;
      if (write) {
        port.write(reg, value);
      } else {
        value = port.read(reg);
        polled_ |= address == kAcia + 2;
      }
      update_inputs();
      return value;
    }
    if (address >= kPsg && address < kPsg + 256) {
      if ((address & 1) != 0) {
        return 0xff;
      }
      // The YM2149 takes a wait for each instruction that reaches it, and a MOVEM another for every four transfers
      // after the first (Hatari psg.c PSG_WaitState, measured on an STF).
      if (psg_instruction_ != instruction_) {
        psg_instruction_ = instruction_;
        psg_transfers_ = 0;
        cpu_.elapse(kChipWait);
      } else if (++psg_transfers_ % 4 == 0) {
        cpu_.elapse(kChipWait);
      }
      if (!write) {
        return static_cast<std::uint8_t>(psg_.read());
      }
      if ((address & 2) == 0) {
        io_[kPsg & 0xffff] = value;
        psg_.select_register(value & 15);
      } else {
        psg_.update(synth_, static_cast<int>(cpu_.getClock() - start_));
        psg_.write(value);
        if (io_[kPsg & 0xffff] == 14) {
          fdc_.select_lines(value);
          parallel_.port_a_written(value, port_b_);
        } else if (io_[kPsg & 0xffff] == 15) {
          port_b_ = value;
        }
      }
      return 0;
    }
    if (address >= kDma && address < kDma + (mega_ ? 10 : 12)) {
      if ((address & 1) == 0 && fdc_.waits(address - kDma, write)) {
        cpu_.elapse(kChipWait);
      }
      value = fdc_.access(address - kDma, write, value);
      update_inputs();
      return value;
    }
    throw BusError(address);
  }

  bool pal() const { return sync_delay_ > 0 ? previous_pal_ : (io_[kSync & 0xffff] & 2) != 0; }
  int line_length() const { return mono_ ? 224 : pal() ? 512 : 508; }
  int lines() const { return mono_ ? 501 : pal() ? 313 : 263; }

  // The bits that a video register has not, and the registers that only an STE has, keep nothing: programs tell the two
  // apart by them (Hatari ioMemTabST.c, ioMemTabSTE.c, video.c).
  void write_video_latch(std::uint32_t address, std::uint8_t value, bool word) {
    if (address >= kPalette && address < kResolution) {
      // The processor puts a byte on both halves of the bus, and the Shifter takes a colour as a whole.
      const std::uint8_t high = ste_ ? 0x0f : 0x07;
      const std::uint8_t low = ste_ ? 0xff : 0x77;
      const std::uint32_t even = address & 0xfffe;
      if (!word || (address & 1) == 0) {
        colours_known_ = false;
        io_[even] = value & high;
      }
      if (!word || (address & 1) != 0) {
        colours_known_ = false;
        io_[even + 1] = value & low;
      }
      return;
    }
    colours_known_ = false;
    io_[address & 0xffff] = address == kVideo + 1 ? value & 0x3f : value;
  }

  std::uint8_t read_video_latch(std::uint32_t address) const {
    const std::uint8_t value = io_[address & 0xffff];
    if (address == kConfiguration || address == kVideo + 1 || address == kVideo + 3) {
      return value;
    }
    if (address == kSync) {
      return value | 0xfc;
    }
    if (address == kResolution || address == kResolution + 1) {
      return ste_ ? value & 0x03 : value | 0xfc;
    }
    if (address >= kPalette && address < kResolution) {
      // An ST's Shifter leaves the lines of the STE's finer bits alone, which hold what was last on them: the picture's
      // last word. Code that runs from the registers finds them low.
      return ste_ || cpu_.getPC() >= 0x400000 ? value
                                              : value | (((address & 1) != 0 ? words_[0] : words_[0] >> 8) & 0x88);
    }
    if (!ste_) {
      return 0xff;
    }
    if (address == kBaseLow || address == kLineWidth || address == kPixelOffset || address == kPixelOffset - 1) {
      return value;
    }
    return address == kSync + 1 || address > kResolution ? 0 : 0xff;
  }

  std::uint32_t colour(int index) const {
    const int offset = (kPalette & 0xffff) + index * 2;
    const int word = io_[offset] * 256 + io_[offset + 1];
    if (mono_) {
      const bool light = ((io_[(kPalette & 0xffff) + 1] ^ index) & 1) != 0;
      if (panel_) {
        const int control = io_[(kPanel + 1) & 0xffff];
        const auto lit = light ? kPanelLight : kPanelDark;
        // without its lamp the panel is hard to read, not blank
        return (control & ~kLampOff) != 0 ? kPanelOff : control != 0 ? 0xff000000 | ((lit >> 2) & 0x3f3f3f) : lit;
      }
      return light ? 0xffffffff : 0xff000000;
    }
    const auto channel = [this](int value) {
      // The STE adds each component's low bit above the three STF bits.
      return ste_ ? ((value & 7) * 2 + ((value >> 3) & 1)) * 17 : ((value & 7) * 255 + 3) / 7;
    };
    return 0xff000000 | (channel(word >> 8) << 16) | (channel(word >> 4) << 8) | channel(word);
  }

  // Hatari video.c Video_InitTimings, STF WS1. Compare the current mode
  // at each edge. Changing mode between compares can skip a closing edge.
  static constexpr int kHighStart = 4;
  static constexpr int kNtscStart = 52;
  static constexpr int kPalLatch = 54;
  static constexpr int kPalStart = 56;
  static constexpr int kHighEnd = 164;
  static constexpr int kNtscEnd = 372;
  static constexpr int kPalEnd = 376;
  static constexpr int kHsyncLead = 50;
  static constexpr int kVerticalCompare = 502;
  static constexpr int kVblankInterrupt = 60;
  // The vertical sync starts three lines before the frame's end, and the MMU's address counter takes the screen's base
  // from then on: line 310 at 50 Hz, 260 at 60 Hz (Hatari video.c, RestartVideoCounter_Pos). Programs time the top
  // border from it.
  // The palette, worked out again after a write to the registers.
  void find_colours() {
    if (!colours_known_) {
      for (int index = 0; index < 16; ++index) {
        colours_[static_cast<std::size_t>(index)] = colour(index);
      }
      colours_known_ = true;
    }
  }

  int counter_reload() const { return ste_ ? 60 : 56; }

  void reload_counter() {
    video_address_ = (io_[(kVideo + 1) & 0xffff] & 63) * 65536 + io_[(kVideo + 3) & 0xffff] * 256;
    if (ste_) {
      video_address_ |= io_[kBaseLow & 0xffff] & 0xfe;
    }
  }

  int output_row() const {
    const int first = mono_ || !frame_pal_ ? 34 : 63;
    return (line_ - first) * (mono_ ? 1 : 2) + 40;
  }

  void display_enable(bool horizontal) {
    if (enabled_ && !horizontal) {
      // A border can end partway through a group: the address counter stands after the words that were due by then, one
      // in every four cycles of a colour picture. With the STE's fine scrolling there's a group more, fetched ahead,
      // and the pixels run that much behind the words.
      const int planes = mono_ ? 1 : (io_[kResolution & 0xffff] & 1) != 0 ? 2 : 4;
      const int scroll = ste_ ? io_[kPixelOffset & 0xffff] & 15 : 0;
      int words = -(bits_left_ * planes / 16);
      if (scroll != 0) {
        const int over = (32 - scroll - bits_left_) & 15; // pixels past the last whole group of the display's time
        words = over == 0 || planes != 4 ? 0 : (over + 3) / 4 - (over + scroll > 16 ? 4 : 0);
      }
      video_address_ = (video_address_ + words * 2) & 0x3fffff;
    }
    if (ste_ && enabled_ && !horizontal) {
      video_address_ = (video_address_ + 2 * io_[kLineWidth & 0xffff]) & 0x3fffff;
    }
    enabled_ = horizontal && vertical_;
    if (ste_ && enabled_) {
      skip_ = io_[kPixelOffset & 0xffff] & 15;
    }
    mfp_.set_timer_input(1, enabled_);
  }

  // The words' sixteen pixels, four bits to each, the first at the top.
  void gather_pixels() {
    static constexpr auto kSpread = [] {
      std::array<std::uint32_t, 256> spread{};
      for (std::size_t byte = 0; byte < spread.size(); ++byte) {
        for (int bit = 0; bit < 8; ++bit) {
          spread[byte] |= static_cast<std::uint32_t>(byte >> bit & 1) << (bit * 4);
        }
      }
      return spread;
    }();
    pixels_ = 0;
    for (std::size_t plane = 0; plane < words_.size(); ++plane) {
      const auto word = static_cast<unsigned>(words_[plane]);
      pixels_ |= (std::uint64_t{kSpread[word >> 8 & 0xff]} << 32 | kSpread[word & 0xff]) << plane;
    }
  }

  void shift_pixels(int end) {
    const int row = output_row();
    const int samples = mono_ ? 4 : 2;
    const int origin = mono_ ? kHighStart : frame_pal_ ? kPalStart : kNtscStart;
    const int planes = mono_ ? 1 : (io_[kResolution & 0xffff] & 1) != 0 ? 2 : 4;
    const int scale = planes == 4 ? 2 : 1;
    const int planes_mask = (1 << planes) - 1;
    const bool visible = row >= 0 && row < kHeight;
    if (!enabled_ && !visible) {
      return;
    }
    const int start = 64 + (horizontal_ - origin) * samples;
    const int stop = start + (end - horizontal_) * samples;
    if (!enabled_) {
      if (visible && !mono_) {
        std::fill(shifted_.begin() + std::clamp(start, 0, kWidth), shifted_.begin() + std::clamp(stop, 0, kWidth),
                  std::uint8_t{0});
        colour_pixels(row, stop);
      }
      return;
    }
    if (mono_) {
      find_colours();
    }
    for (int x = start; x < stop; x += scale) {
      // Load one set of interleaved plane words.
      if (bits_left_ == 0) {
        for (int plane = 0; plane < planes; ++plane) {
          words_[plane] = peek(video_address_) * 256 + peek(video_address_ + 1);
          video_address_ = (video_address_ + 2) & 0x3fffff;
        }
        bits_left_ = 16 - skip_;
        skip_ = 0;
        gather_pixels();
      }
      --bits_left_;
      if (visible && x >= 0 && x < kWidth) {
        const int index = static_cast<int>(pixels_ >> (bits_left_ * 4)) & planes_mask;
        if (mono_) {
          screen_[row * kWidth + x] = colours_[static_cast<std::size_t>(index)];
          continue;
        }
        shifted_[x] = static_cast<std::uint8_t>(index);
        if (scale == 2) {
          shifted_[x + 1] = static_cast<std::uint8_t>(index);
        }
      }
    }
    if (visible && !mono_) {
      colour_pixels(row, stop);
    }
  }

  // The Shifter shows a pixel some time after its words were fetched, and looks its colour up then: a palette write
  // lands that much further left than the address counter says. Spectrum 512's pictures, whose program finds its place
  // by the counter, give the time: the processor writes on every fourth cycle, and the format's colours change at the
  // pixels one past a multiple of four. (Hatari's figures make 20: spec512.c sets the colours 28 cycles after the
  // display's start, and video.c reads the counter 8 cycles back.)
  void colour_pixels(int row, int stop) {
    constexpr int kShifterDelay = 19;
    const int due = std::clamp(stop - kShifterDelay * 2, 0, kWidth);
    if (coloured_ >= due) {
      return;
    }
    find_colours();
    for (; coloured_ < due; ++coloured_) {
      screen_[row * kWidth + coloured_] = colours_[shifted_[coloured_] & 15];
    }
  }

  void vertical_compare() {
    // The GLUE samples frequency near HSYNC, independently of the line
    // length latch. A 60 Hz compare on line 33 opens the PAL top border.
    if (line_ == (mono_ || !pal() ? 33 : 62)) {
      vertical_ = true;
    }
    if (line_ == (mono_ ? 433 : pal() ? 262 : 233) || (!mono_ && line_ == 309)) {
      vertical_ = false;
    }
  }

  // The next place after the beam's where something happens on a line of so many cycles, the line's end at the latest.
  int next_edge(int period) const {
    static constexpr auto kEdges = [] {
      std::array<std::array<std::uint16_t, 513>, 3> table{};
      for (std::size_t kind = 0; kind < table.size(); ++kind) {
        const int length = kind == 0 ? 224 : kind == 1 ? 508 : 512;
        for (int at = 0; at < length; ++at) {
          int next = length;
          for (const int edge : {kHighStart, kNtscStart, kPalLatch, kPalStart, kVblankInterrupt, kHighEnd, kNtscEnd,
                                 kPalEnd, length - kHsyncLead, kVerticalCompare, length - 4}) {
            if (at < edge && edge < next) {
              next = edge;
            }
          }
          table[kind][static_cast<std::size_t>(at)] = static_cast<std::uint16_t>(next);
        }
      }
      return table;
    }();
    return kEdges[period == 224 ? 0 : period == 508 ? 1 : 2][static_cast<std::size_t>(horizontal_)];
  }

  void beam(int cycles) {
    while (cycles > 0) {
      const int period = mono_ ? 224 : line_pal_ ? 512 : 508;
      int next = std::min(horizontal_ + cycles, period);
      if (sync_delay_ == 0 && next < next_edge(period) && next != counter_reload()) { // nothing happens on the way
        shift_pixels(next);
        horizontal_ = next;
        return;
      }
      if (sync_delay_ > 0) {
        next = std::min(next, horizontal_ + sync_delay_);
      }
      next = std::min(next, next_edge(period));
      shift_pixels(next);
      const int elapsed = next - horizontal_;
      cycles -= next - horizontal_;
      horizontal_ = next;
      const bool high = (io_[kResolution & 0xffff] & 3) == 2;
      if (next == kPalLatch) {
        line_pal_ = pal();
      }
      if (next == (high ? kHighStart : pal() ? kPalStart : kNtscStart)) {
        display_enable(true);
      }
      // With both low-resolution closing compares missed, HSYNC
      // terminates DE (Hatari video.c HSync_On_Offset_Low).
      if (next == (high ? kHighEnd : pal() ? kPalEnd : kNtscEnd) || next == period - kHsyncLead) {
        display_enable(false);
      }
      if (next == kVblankInterrupt && line_ == 0) {
        pending_ |= 4;
      }
      if (next == counter_reload() && !mono_ && (pal() ? line_ == 310 : line_ == 260 && !frame_pal_)) {
        reload_counter();
      }
      if (next == kVerticalCompare || (mono_ && next == period - 4)) {
        vertical_compare();
      }
      if (sync_delay_ > 0) {
        sync_delay_ -= elapsed;
      }
      if (next == period - 4) {
        pending_ |= 2;
      }
      if (next == period) {
        const int row = output_row();
        if (row >= 0 && row < kHeight && !mono_) {
          auto* pixels = screen_.data() + row * kWidth;
          std::copy_n(pixels, kWidth, pixels + kWidth);
        }
        display_enable(false);
        bits_left_ = 0;
        horizontal_ = 0;
        coloured_ = 0;
        if (++line_ == (mono_ ? 501 : frame_pal_ ? 313 : 263)) {
          line_ = 0;
          vertical_ = false;
          frame_pal_ = pal();
          ++fields_;
          reload_counter(); // the sync's end: the base as it is now
        }
      }
    }
  }

  void advance(int cycles) {
    mfp_phase_ += cycles * kMfpClock;
    if (mfp_phase_ >= frequency_) {
      mfp_.clock(mfp_phase_ / frequency_);
      mfp_phase_ %= frequency_;
    }
    const bool previous = fdc_.intrq();
    const bool previous_acia = acia_[0].irq();
    keyboard_.advance(cycles, frequency_, acia_[0]);
    const bool midi = midi_.advance(cycles, cpu_.getClock(), frequency_, acia_[1]);
    if (fdc_.advance(cycles, ram_)) {
      board_.flush_cache();
    }
    if (mega_ste_) {
      board_.advance(cycles);
    }
    if (ste_) {
      if (dma_sound_.advance(cycles, static_cast<int>(cpu_.getClock() - start_), ram_, mfp_)) {
        // Hatari dmaSnd.c DmaSnd_Update_XSINT_Line. Grotesque uses GPIP7
        // (vector $13c) to sequence pictures at each sample loop.
        update_inputs(true);
        if (dma_sound_.playing()) {
          update_inputs();
        }
      }
    }
    if (previous != fdc_.intrq() || previous_acia != acia_[0].irq() || midi) {
      update_inputs();
    }
    beam(cycles);
    update_irq();
  }

  FrameResult run_frame(const InputFrame& input, RunFlags) override {
    if (input.pressed(power_)) {
      std::ranges::fill(ram_, std::uint8_t{0});
    }
    if (input.pressed(power_) || input.pressed(reset_)) {
      restart();
    }
    start_ = cpu_.getClock();
    keyboard_.update(input);
    midi_.begin_frame();
    parallel_.begin_frame(input);
    if (parallel_.device() == ParallelPort::Device::Joysticks) {
      update_inputs(); // a fire button is on the BUSY line
    }
    if (ste_ && !mega_ste_) {
      pad_state_.fill(0);
      for (int i = 0; i < 18; ++i) {
        if (input.pressed(pads_[i])) {
          pad_state_[i / 9] |= 1 << (i % 9);
        }
      }
      for (int i = 0; i < 24; ++i) {
        if (input.pressed(pads_[18 + i])) {
          pad_state_[i / 12] |= 0x200 << (i % 12);
        }
      }
    }
    polled_ = false;
    const auto field = fields_;
    while (field == fields_) {
      if (blitter_.owns_bus()) {
        if (mega_ste_ && !blitting_) {
          board_.flush_cache();
          cpu_.elapse(4); // it takes the bus in 8 cycles rather than 4 (Hatari blitter.c)
        }
        blitting_ = true;
        blitter_.transfer(ram_, rom_, rom_base());
        cpu_.elapse(4);
        if (!blitter_.busy()) {
          update_inputs();
        }
        continue;
      }
      blitting_ = false;
      if (exec_) {
        exec_(cpu_.getPC());
      }
      if (step_) {
        step_({cpu_.getPC(), cpu_.getA(7), false});
      }
      if (trace_) {
        trace_({std::format("{:06X}  {}", cpu_.getPC(), disassemble(cpu_.getPC()).text),
                std::format("SR={:04X} SP={:08X}", cpu_.getSR(), cpu_.getA(7))});
      }
      instruction_ = cpu_.getClock();
      cpu_.execute_instruction();
    }
    const int cycles = static_cast<int>(cpu_.getClock() - start_);
    rtc_.advance(cycles, frequency_);
    monitor_.frame(100LL * frequency_ * lines() / cycles, 100LL * frequency_ / cycles,
                   1000000000LL * cycles / frequency_);
    if (!monitor_.showing()) {
      screen_.fill(0xff000000);
    }
    psg_.end_frame(synth_, cycles);
    audio_.samples = synth_.end_frame(cycles);
    if (ste_) {
      audio_ = dma_sound_.finish(cycles, audio_);
    }
    ++counters_.frame;
    counters_.is_lag = !polled_;
    if (!polled_) {
      ++counters_.lag_count;
    }
    return {!polled_, static_cast<std::uint64_t>(cycles)};
  }

  const ControllerDefinition& controller() const override { return controller_; }
  VideoView video() const override {
    if (panel_) {
      return {
          screen_.data() + kPanelY * kWidth + kPanelX, kPanelWidth, kPanelHeight, kWidth, kPanelWidth, kPanelHeight};
    }
    return {screen_.data(), kWidth, kHeight, kWidth, kWidth, 576, mono_ ? 1 : 2};
  }
  AudioView audio() const override { return audio_; }
  Rational refresh_rate() const override {
    return {static_cast<unsigned>(frequency_), static_cast<unsigned>(lines() * line_length())};
  }
  FrameCounters counters() const override { return counters_; }
  void reset_counters() override { counters_ = {}; }
  void put_settings(const SettingsValues& settings) override { midi_.record = settings.get_bool("record_midi"); }

  void sync_state(StateArchive& archive) override {
    archive.section("AtariST", 5, [&] {
      CpuArchive adapter{archive};
      cpu_.serialize(adapter);
      archive.sync("Frame", counters_.frame);
      archive.sync("Lag", counters_.lag_count);
      archive.sync("IsLag", counters_.is_lag);
      archive.sync("Fields", fields_);
      archive.sync("Line", line_);
      archive.sync("Horizontal", horizontal_);
      archive.sync("Pending", pending_);
      archive.sync("VideoAddress", video_address_);
      archive.sync("FramePal", frame_pal_);
      archive.sync("LinePal", line_pal_);
      archive.sync("SyncDelay", sync_delay_);
      archive.sync("PreviousPal", previous_pal_);
      archive.sync("Vertical", vertical_);
      archive.sync("Enabled", enabled_);
      archive.sync("Bits", bits_left_);
      archive.sync("Skip", skip_);
      if (ste_) {
        dma_sound_.sync_state(archive);
      }
      archive.sync_array("Words", std::span(words_));
      gather_pixels();
      monitor_.sync_state(archive);
      archive.sync("MfpPhase", mfp_phase_);
      archive.sync_array("RAM", std::span(ram_));
      archive.sync_array("IO", std::span(io_));
      colours_known_ = false;
      mfp_.sync_state(archive);
      blitter_.sync_state(archive);
      rtc_.sync_state(archive);
      for (auto& port : acia_) {
        port.sync_state(archive);
      }
      fdc_.sync_state(archive);
      keyboard_.sync_state(archive);
      midi_.sync_state(archive);
      parallel_.sync_state(archive);
      archive.sync("PortB", port_b_);
      if (mega_ste_) {
        board_.sync_state(archive);
        archive.sync("HalfCycle", half_cycle_);
        archive.sync("Blitting", blitting_);
      }
      psg_.sync_state(archive);
      synth_.sync_state(archive);
    });
  }

  std::span<MemoryDomain* const> domains() override { return domains_; }
  MemoryDomain* main_memory() override { return &ram_domain_; }
  std::string cpu_name() const override { return "68000"; }
  std::string pc_register() const override { return "PC"; }
  std::uint64_t total_cycles() const override { return cpu_.getClock(); }
  std::vector<RegisterValue> registers() const override {
    std::vector<RegisterValue> values;
    for (int i = 0; i < 8; ++i) {
      values.push_back({std::format("D{}", i), cpu_.getD(i), 32});
      values.push_back({std::format("A{}", i), cpu_.getA(i), 32});
    }
    values.push_back({"PC", cpu_.getPC(), 32});
    values.push_back({"SR", cpu_.getSR(), 16});
    return values;
  }
  bool set_register(std::string_view name, std::uint64_t value) override {
    if (name == "PC") {
      cpu_.jump(static_cast<std::uint32_t>(value));
      return true;
    }
    for (int i = 0; i < 8; ++i) {
      if (name == std::format("D{}", i)) {
        cpu_.setD(i, static_cast<std::uint32_t>(value));
        return true;
      }
      if (name == std::format("A{}", i)) {
        cpu_.setA(i, static_cast<std::uint32_t>(value));
        return true;
      }
    }
    return false;
  }
  Disassembly disassemble(std::uint64_t address) const override {
    int length = 0;
    auto text = cpu_.disassemble("%i", static_cast<std::uint32_t>(address), &length);
    return {text, length};
  }
  std::string trace_header() const override { return "PC      Instruction    SR SP"; }
  void set_trace_sink(std::function<void(const TraceLine&)> sink) override { trace_ = std::move(sink); }
  void set_exec_hook(std::function<void(std::uint64_t)> hook) override { exec_ = std::move(hook); }
  bool set_step_hook(std::function<void(const Step&)> hook) override {
    step_ = std::move(hook);
    return true;
  }
  bool set_ram_access_hook(std::function<void(std::uint64_t, bool)> hook) override {
    ram_hook_ = std::move(hook);
    return true;
  }

private:
  void* query_service(ServiceId id) override {
    switch (id) {
    case ServiceId::OnScreenKeyboard:
      return static_cast<OnScreenKeyboard*>(&keyboard_);
    case ServiceId::MediaBay:
      return static_cast<MediaBay*>(&fdc_);
    case ServiceId::MidiOut:
      return static_cast<MidiOut*>(&midi_);
    case ServiceId::Printer:
      return parallel_.device() == ParallelPort::Device::Printer ? static_cast<Printer*>(&parallel_) : nullptr;
    case ServiceId::DriveActivity:
      return static_cast<DriveActivity*>(&fdc_);
    case ServiceId::DriveLight:
      return static_cast<DriveLight*>(&fdc_);
    case ServiceId::MemoryDomains:
      return static_cast<MemoryDomains*>(this);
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
  class BusDomain final : public MemoryDomain {
  public:
    explicit BusDomain(Machine& machine) : machine_(machine) {}
    std::string_view name() const override { return "System Bus"; }
    std::uint64_t size() const override { return 1u << 24; }
    int word_size() const override { return 2; }
    std::uint8_t peek(std::uint64_t address) const override {
      return machine_.peek(static_cast<std::uint32_t>(address));
    }
    void poke(std::uint64_t address, std::uint8_t value) override {
      if (address < 0x400000) {
        machine_.access(static_cast<std::uint32_t>(address), true, value);
      }
    }

  private:
    Machine& machine_;
  };

  int frequency_;
  bool panel_; // the STacy's own display
  bool mono_;
  bool stacy_; // a Mega ST's board without its blitter
  bool mega_;
  bool ste_; // the Mega STE too
  bool mega_ste_;
  std::vector<std::uint8_t> ram_;
  std::vector<std::uint8_t> rom_;
  std::array<std::uint8_t, 65536> io_{};
  std::array<std::uint32_t, kWidth * kHeight> screen_{};
  ControllerDefinition controller_{"Atari ST"};
  Ikbd keyboard_;
  ParallelPort parallel_;
  MidiPort midi_;
  std::array<std::size_t, 42> pads_{};
  std::array<int, 2> pad_state_{};
  std::size_t reset_ = controller_.add_button("Reset", "Power");
  std::size_t power_ = controller_.add_button("Power", "Power");
  FrameCounters counters_{};
  bool polled_ = false;
  int line_ = 0;
  int horizontal_ = 0;
  bool line_pal_ = false;
  bool previous_pal_ = false;
  int sync_delay_ = 0;
  bool frame_pal_ = false;
  bool vertical_ = false;
  bool enabled_ = false;
  int bits_left_ = 0;
  int skip_ = 0;
  std::array<int, 4> words_{};
  std::uint64_t pixels_ = 0;                // made from the words
  std::array<std::uint32_t, 16> colours_{}; // the palette as the screen shows it, made from the registers
  bool colours_known_ = false;
  std::array<std::uint8_t, kWidth> shifted_{}; // this line's colour numbers
  int coloured_ = 0;                           // how many of them have been looked up
  devices::MultisyncTimebase monitor_{monitor_scan(mono_)};
  int pending_ = 0;
  int mfp_phase_ = 0;
  std::uint8_t port_b_ = 0; // the PSG's, as last written
  std::uint32_t fields_ = 0;
  std::uint32_t video_address_ = 0;
  std::int64_t start_ = 0;
  std::int64_t instruction_ = 0; // when the one running began
  std::int64_t psg_instruction_ = -1;
  int psg_transfers_ = 0;
  Processor cpu_{*this};
  devices::Mc68901 mfp_;
  devices::Rp5c15 rtc_;
  Blitter blitter_;
  bool blitting_ = false; // it had the bus at the last step
  MegaSte board_{frequency_};
  int half_cycle_ = 0; // of the processor's at 16 MHz
  DmaSound dma_sound_{frequency_};
  devices::Mc6850 acia_[2];
  Disks fdc_{frequency_};
  devices::Ay3891x psg_;
  devices::StereoSynth synth_;
  AudioView audio_{};
  BusDomain bus_{*this};
  ByteSpanDomain ram_domain_{"RAM", ram_};
  ByteSpanDomain rom_domain_{"ROM", rom_, false};
  std::array<MemoryDomain*, 3> domains_{&bus_, &ram_domain_, &rom_domain_};
  std::function<void(std::uint64_t)> exec_;
  std::function<void(const Step&)> step_;
  std::function<void(std::uint64_t, bool)> ram_hook_;
  std::function<void(const TraceLine&)> trace_;
};

Machine& board(const Moira& cpu) { return static_cast<const Processor&>(cpu).machine_; }

void Processor::elapse(int cycles) {
  clock += cycles;
  machine_.advance(cycles);
}

// One transfer, a byte or both of a word's, in its turn on the bus.
class Transfer {
public:
  Transfer(const Moira& cpu, std::uint32_t address, bool write, bool word)
      : machine_(board(cpu)), after_(machine_.take_bus(address, write, word)) {}
  Transfer(const Transfer&) = delete;
  Transfer& operator=(const Transfer&) = delete;
  ~Transfer() {
    if (after_ != 0) {
      machine_.elapse(after_);
    }
  }

private:
  Machine& machine_;
  int after_;
};

void Moira::sync(int cycles) {
  cycles = board(*this).board_cycles(cycles);
  clock += cycles;
  board(*this).advance(cycles);
}
std::uint8_t Moira::read8(std::uint32_t address) const {
  const Transfer transfer(*this, address, false, false);
  return board(*this).access(board(*this).checked(address, false), false);
}
std::uint16_t Moira::read16(std::uint32_t address) const {
  const Transfer transfer(*this, address, false, true);
  address = board(*this).checked(address, false);
  const int high = board(*this).access(address, false, 0, true);
  return static_cast<std::uint16_t>(high * 256 + board(*this).access(address + 1, false, 0, true));
}
std::uint32_t Moira::read32(std::uint32_t address) const {
  const std::uint32_t high = read16(address);
  return (high << 16) | read16(address + 2);
}
void Moira::write8(std::uint32_t address, std::uint8_t value) const {
  const Transfer transfer(*this, address, true, false);
  address = board(*this).checked(address, true);
  board(*this).access(address, true, value);
}
void Moira::write16(std::uint32_t address, std::uint16_t value) const {
  const Transfer transfer(*this, address, true, true);
  address = board(*this).checked(address, true);
  board(*this).access(address, true, static_cast<std::uint8_t>(value >> 8), true);
  board(*this).access(address + 1, true, static_cast<std::uint8_t>(value), true);
}
void Moira::write32(std::uint32_t address, std::uint32_t value) const {
  write16(address, static_cast<std::uint16_t>(value >> 16));
  write16(address + 2, static_cast<std::uint16_t>(value));
}
std::uint16_t Moira::read16OnReset(std::uint32_t address) const {
  return read16(address < 8 ? board(*this).rom_base() + address : address);
}
std::uint16_t Moira::read16Dasm(std::uint32_t address) const {
  return static_cast<std::uint16_t>(board(*this).peek(address) * 256 + board(*this).peek(address + 1));
}
IrqMode Moira::readIrqVector(std::uint8_t level, std::uint8_t* vector) const {
  return board(*this).acknowledge(level, vector);
}

#define VITRINE_MOIRA_HOST_SYNC
#define VITRINE_MOIRA_HOST_READ16_ON_RESET
#define VITRINE_MOIRA_HOST_READ16_DASM
#define VITRINE_MOIRA_HOST_READ_IRQ_VECTOR
#include "moira_hooks.h"

class Factory final : public CoreFactory {
public:
  const CoreInfo& info() const override {
    static const CoreInfo kInfo{
        "atarist",
        "AtariST",
        "Atari ST",
        "Atari ST",
        "Vitrine contributors",
        "The 520 and 1040 STFM, Mega ST, STacy, 520 and 1040 STE and Mega STE with TOS and GEM.",
        "Atari",
        1985};
    return kInfo;
  }
  [[nodiscard]] bool flat_screen(std::string_view model) const override { return model == "stacy"; }
  [[nodiscard]] emu::LcdDots lcd_dots(std::string_view model) const override {
    return flat_screen(model) ? emu::LcdDots::Light : emu::LcdDots::None;
  }
  [[nodiscard]] std::span<const vitrine::emu::ModelParts> parts() const override {
    static constexpr vitrine::emu::ModelParts kParts[] = {
        {"", "Motorola 68000, 8 MHz", "Atari Shifter", "Yamaha YM2149F", "1M", "3.5-inch disk (WD1772), hard disk"},
        {"520stfm|520ste", "", "", "", "512K", ""},
        {"megast|megaste", "", "", "", "2M", ""},
        {"stacy", "", "Atari Shifter, 640 x 400 LCD", "", "", ""},
        {"megaste", "Motorola 68000, 8 or 16 MHz with 16K cache", "", "", "", ""},
        {"520ste|1040ste|megaste", "", "Atari STE Shifter", "Yamaha YM2149F, DMA sound", "", ""},
    };
    return kParts;
  }
  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSchema = [] {
      SettingsSchema schema;
      schema.add_enum("port0", "Port 0", "Choose the device beside the joystick port.", "mouse",
                      {{"mouse", "Mouse"}, {"joystick", "Second joystick"}});
      schema.add_enum("parallel", "Parallel port",
                      "A printer prints to a file. The four-player adapter takes two more joysticks, for Gauntlet II, "
                      "Leatherneck and a few others.",
                      "none", {{"none", "Nothing"}, {"printer", "Printer"}, {"joysticks", "Four-player adapter"}});
      schema.add_enum("model", "Model", "Choose the computer and its fitted RAM.", "520stfm",
                      {{"520stfm", "520 STFM (512 KB)"},
                       {"1040stfm", "1040 STFM (1 MB)"},
                       {"megast", "Mega ST"},
                       {"stacy", "STacy"},
                       {"520ste", "520 STE (512 KB)"},
                       {"1040ste", "1040 STE (1 MB)"},
                       {"megaste", "Mega STE"}});
      schema.add_enum("ram", "Memory", "The RAM fitted: as the model was sold, or an upgrade.", "sold",
                      {{"sold", "As sold"}, {"512", "512 KB"}, {"1", "1 MB"}, {"2", "2 MB"}, {"4", "4 MB"}});
      schema
          .add_enum("rom", "TOS", "Choose the system ROM.", "104",
                    {{"104", "1.04"}, {"102", "1.02"}, {"100", "1.00"}, {"emutos", "EmuTOS 1.4 (free)"}})
          .for_models({"520stfm", "1040stfm", "megast", "stacy"});
      schema
          .add_enum("ste_rom", "STE TOS", "Choose the system ROM.", "162",
                    {{"162", "1.62"}, {"106", "1.06"}, {"emutos", "EmuTOS 1.4 (free)"}})
          .for_models({"520ste", "1040ste"});
      schema
          .add_enum("megaste_rom", "Mega STE TOS", "Choose the system ROM.", "206",
                    {{"206", "2.06"}, {"205", "2.05"}, {"emutos", "EmuTOS 1.4 (free)"}})
          .for_models({"megaste"});
      schema.add_enum("language", "Language", "Choose a regional TOS image.", "us",
                      {{"us", "English (US)"},
                       {"uk", "English (UK)"},
                       {"de", "German"},
                       {"fr", "French"},
                       {"se", "Swedish"},
                       {"sg", "Swiss German"},
                       {"es", "Spanish"},
                       {"nl", "Dutch"},
                       {"it", "Italian"}});
      schema.add_enum("standard", "Video standard", "Choose the motherboard clock.", "pal",
                      {{"pal", "PAL"}, {"ntsc", "NTSC"}});
      schema.add_enum("monitor", "Monitor", "The SM124 and the STacy's own display select high resolution.", "colour",
                      {{"colour", "SC1224 colour"}, {"mono", "SM124 monochrome"}, {"panel", "The STacy's own"}});
      schema.option_models("monitor", "panel", {"stacy"});
      schema.add_enum("keyboard", "Keyboard processor",
                      "Atari's ROM is exact. Vitrine's own needs no file, but can't run programs that a few games and "
                      "demos load into the keyboard.",
                      "auto",
                      {{"auto", "Atari's ROM if it's there"}, {"rom", "Atari's ROM"}, {"protocol", "Vitrine's own"}});
      return schema;
    }();
    return kSchema;
  }
  std::vector<MachinePreset> presets() const override { return model_presets(sync_schema(), "model", "Atari "); }
  std::vector<std::string> per_model_sync_keys() const override { return {"monitor", "standard"}; }
  std::map<std::string, emu::SettingValue> model_sync_defaults(std::string_view model) const override {
    if (model == "stacy") {
      return {{"monitor", std::string("panel")}, {"standard", std::string("ntsc")}}; // its crystal: 32.04245 MHz
    }
    return {};
  }
  std::map<std::string, std::string> default_bindings() const override { return Ikbd::bindings(); }
  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      emu::add_midi_module_settings(schema);
      schema.add_bool(
          "record_midi", "Record MIDI out",
          "Keep what the ST sends out of its MIDI port as a MIDI file (in userdata/midi), for music programs "
          "and games that play a synthesiser.",
          false);
      return schema;
    }();
    return kSettings;
  }
  std::span<const FirmwareRequirement> firmware() const override {
    static const auto kFiles = [] {
      std::vector<FirmwareRequirement> files;
      files.push_back({"atarist.keyboard",
                       "Atari ST keyboard",
                       false,
                       {{"1102f20d38f333234041c13687d82528b7cde2e1", 4096, "keyboard.u1"}}});
      for (const auto& dump : kDumps) {
        files.push_back(
            {std::string("atarist.") + dump.file, tos_name(dump.version, dump.language, rom_size(dump)), false,
             {{dump.hash, rom_size(dump), dump.file}}});
      }
      return emu::with_midi_module_firmware(std::move(files));
    }();
    return kFiles;
  }
  std::unique_ptr<emu::Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Machine>(params);
  }
};
} // namespace atarist

const emu::CoreFactory& atarist_factory() {
  static const atarist::Factory kFactory;
  return kFactory;
}
} // namespace vitrine::cores
