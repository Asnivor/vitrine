// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/adam/firmware.h"

#include <algorithm>
#include <cstring>
#include <stdexcept>
#include <string>

namespace vitrine::cores::adam {

namespace {

std::vector<std::uint8_t> load(const emu::FirmwareProvider& provider, const char* id, std::size_t size, bool required) {
  const auto data = provider ? provider(id) : std::nullopt;
  if (!data) {
    if (required) {
      throw std::runtime_error(std::string("The Coleco Adam firmware ") + id +
                               " is missing: see the firmware manager (docs/adam.md).");
    }
    return {};
  }
  if (data->size() != size) {
    throw std::runtime_error(std::string("The firmware ") + id + " must be " + std::to_string(size) + " bytes");
  }
  return *data;
}

} // namespace

std::span<const emu::FirmwareRequirement> firmware() {
  using S = emu::KnownDump::Status;
  static const std::vector<emu::FirmwareRequirement> kFirmware = {
      {"adam.os7",
       "ColecoVision BIOS / Adam OS7 ROM (os7.u2, 8K)",
       true,
       {{"45bedc4cbdeac66c7df59e9e599195c778d86a92", 8192, "ColecoVision BIOS / OS7 (os7.u2)", S::Ideal}}},
      {"adam.master",
       "ADAMnet master 6801 ROM (master rev a 174b.u6, 2K)",
       true,
       {{"0426e6eaf18c2be9fe08066570c214ab5951ee14", 2048, "master rev a 174b.u6", S::Ideal}}},
      {"adam.keyboard",
       "Adam keyboard 6801 ROM (keyboard.u2, 2K)",
       true,
       {{"83162ffc75847328a05429135b728a63efb05b93", 2048, "keyboard.u2", S::Ideal}}},
      {"adam.ddp",
       "Adam Digital Data Pack 6801 ROM (tape rev a 8865.u24, 2K)",
       true,
       {{"b970f11e8f443fa130fba02ad1f60da51bf89673", 2048, "tape rev a 8865.u24", S::Ideal}}},
      {"adam.fdc",
       "Adam disk controller 6803 ROM (adam disk u10 ad 31 rev a 09-27-84.u10, 4K)",
       true,
       {{"1cb68891c3af80e99efad7e309136ca37244f060", 4096, "adam disk u10 ad 31 rev a", S::Ideal}}},
      {"adam.printer",
       "Adam daisy-wheel printer 6801 ROM (printer.u2, 2K)",
       true,
       {{"32b40679749ad0317c2c9ee9ca619fad6d850ce7", 2048, "printer.u2", S::Ideal}}},
      {"adam.wp_r80",
       "Adam SmartWRITER R80 boot ROM (wp_r80.rom, combined 32K dump; replaces ALF and EOS on the Z80 side)",
       false,
       {{"d4aec4efe1431e56fe52d83baf9118542c525255", 32768, "wp_r80.rom", S::Bad}}},
      {"adam.alf1",
       "Adam ALF boot ROM 1 (alf @1 rev 57, 8K)",
       false,
       {{"ebdafad6e268e7ed1674c1fb89607622748a5b36", 8192, "alf @1 rev 57 e3d5.u8", S::Ideal}}},
      {"adam.alf2",
       "Adam ALF boot ROM 2 (alf @2 rev 57, 8K)",
       false,
       {{"661cdf36d9699d6c21c5f9e205ebc41c707359dd", 8192, "alf @2 rev 57 ae6a.u20", S::Ideal}}},
      {"adam.alf3",
       "Adam ALF boot ROM 3 (alf @3 rev 57, 8K)",
       false,
       {{"d25d32ab6c8fafbc21b4b925b3e644fa26d111f7", 8192, "alf @3 rev 57 8534.u21", S::Ideal}}},
      {"adam.eos",
       "Adam EOS 6 rev 57 ROM (eos 6 rev 57 08dd.u22, 16K)",
       false,
       {{"28c7616cd02e4286f9b4c1c4a8b8850832b49fcb", 16384, "eos 6 rev 57 08dd.u22", S::Ideal}}},
      // The other disk controller ROMs MAME's adam_fdc variants use.
      {"adam.fdc.320ta",
       "Adam 320K DSDD controller ROM (320ta.u10, 4K)",
       false,
       {{"dde583e0d18ce4406e9ea44ab34d083e73ee30e2", 4096, "320ta.u10", S::Ideal}}},
      {"adam.fdc.dbl24",
       "Adam 320K controller ROM, DBL (dbl2-4.u10, 4K)",
       false,
       {{"43d5710e4fb05f520e813869a049585b41ada86b", 4096, "dbl2-4.u10", S::Ideal}}},
      {"adam.fdc.pmhd",
       "Adam 320K controller ROM, PMHD (pmhdfdc.u10, 4K)",
       false,
       {{"bc8dd00dd5cde9500a4cd7dc1e4d74330184472a", 4096, "pmhdfdc.u10", S::Ideal}}},
      {"adam.fdc.a720dipi",
       "Adam 720K 3.5\" controller ROM, A720DIPI (4K)",
       false,
       {{"15b3aaebba38af84f6a1a6ccdf840ca3d58635da", 4096, "a720dipi 7607 mmsg =c= 1988.u10", S::Ideal}}},
      {"adam.fdc.fp720at",
       "Adam 720K 3.5\" controller ROM, FastPack 720A(T) (4K)",
       false,
       {{"e593a89d7c6e7ea99e7ce376ffa2732d7b646d49", 4096, "fastpack 720a,t.u10", S::Ideal}}},
      {"adam.fdc.mihddd",
       "Adam 1.44M 3.5\" controller ROM, Micro Innovations HD-DD (4K)",
       false,
       {{"f6df22339c93dca938b65d0cbe23abcad89ec230", 4096, "1440k micro innovations hd-dd.u10", S::Ideal}}},
      {"adam.fdc.doug",
       "Adam disk controller ROM (doug, 4K)",
       false,
       {{"e40304cbb6b9f174d9f5762d920983c79c899b3e", 4096, "adam_fdc_doug.u10", S::Ideal}}},
  };
  return kFirmware;
}

Roms load_roms(const emu::FirmwareProvider& provider) {
  Roms roms;
  const auto os7 = load(provider, "adam.os7", 0x2000, true);
  roms.os7.assign(os7.begin(), os7.end());

  const auto master = load(provider, "adam.master", 0x800, true);
  std::copy(master.begin(), master.end(), roms.master.begin());
  const auto keyboard = load(provider, "adam.keyboard", 0x800, true);
  std::copy(keyboard.begin(), keyboard.end(), roms.keyboard.begin());
  const auto ddp = load(provider, "adam.ddp", 0x800, true);
  std::copy(ddp.begin(), ddp.end(), roms.ddp.begin());
  const auto fdc = load(provider, "adam.fdc", 0x1000, true);
  std::copy(fdc.begin(), fdc.end(), roms.fdc.begin());
  const auto printer = load(provider, "adam.printer", 0x800, true);
  std::copy(printer.begin(), printer.end(), roms.printer.begin());

  // MAME's ROM_START(adam) boot region (0xA000): ALF at 0-5FFF, EOS first 8K at 8000 and second at 6000, then
  // wp_r80.rom (32K) loaded at 0000 over the first 32K.
  roms.boot.assign(0xA000, 0xFF);
  const auto alf1 = load(provider, "adam.alf1", 0x2000, false);
  const auto alf2 = load(provider, "adam.alf2", 0x2000, false);
  const auto alf3 = load(provider, "adam.alf3", 0x2000, false);
  const auto eos = load(provider, "adam.eos", 0x4000, false);
  const auto wp = load(provider, "adam.wp_r80", 0x8000, false);
  if (!wp.empty() || (alf1.empty() && alf2.empty() && alf3.empty() && eos.empty())) {
    if (wp.empty()) {
      throw std::runtime_error("The Adam boot ROM is missing: install adam.wp_r80 (or adam.alf1/2/3 and adam.eos): "
                               "see docs/adam.md.");
    }
  }
  if (!alf1.empty()) {
    std::copy(alf1.begin(), alf1.end(), roms.boot.begin());
  }
  if (!alf2.empty()) {
    std::copy(alf2.begin(), alf2.end(), roms.boot.begin() + 0x2000);
  }
  if (!alf3.empty()) {
    std::copy(alf3.begin(), alf3.end(), roms.boot.begin() + 0x4000);
  }
  if (!eos.empty()) {
    std::copy(eos.begin(), eos.begin() + 0x2000, roms.boot.begin() + 0x8000);
    std::copy(eos.begin() + 0x2000, eos.end(), roms.boot.begin() + 0x6000);
  }
  if (!wp.empty()) {
    std::copy(wp.begin(), wp.end(), roms.boot.begin());
  }
  return roms;
}

} // namespace vitrine::cores::adam
