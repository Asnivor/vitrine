// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/snapshot/ace/ace_snapshot.h"
#include "devices/storage/snapshot/cpc/cpc_snapshot.h"
#include "devices/storage/snapshot/galaksija/galaksija_snapshot.h"
#include "devices/storage/snapshot/microtan/microtan_snapshot.h"
#include "devices/storage/snapshot/nascom/nas.h"
#include "devices/storage/snapshot/nex/nex.h"
#include "devices/storage/snapshot/primo/primo_program.h"
#include "devices/storage/snapshot/sorcerer/sorcerer_snapshot.h"
#include "devices/storage/snapshot/spg/spg.h"
#include "devices/storage/snapshot/zx_spectrum/rzx.h"
#include "devices/storage/snapshot/zx_spectrum/zx_snapshot.h"
#include "media/contents/contents.h"
#include "media/contents/parts.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <format>
#include <memory>
#include <stdexcept>
#include <utility>

namespace vitrine::media {
namespace {

using View = std::span<const std::uint8_t>;
namespace zx = devices::zx;

constexpr std::size_t kScreen = 6912; // the Spectrum's

// ---- the ZX Spectrum ----

std::string_view machine_name(const zx::Snapshot& s) {
  switch (s.timex) {
  case zx::Snapshot::Timex::TC2048:
    return "Timex TC2048";
  case zx::Snapshot::Timex::TC2068:
    return "Timex TC2068";
  case zx::Snapshot::Timex::TS2068:
    return "Timex Sinclair 2068";
  case zx::Snapshot::Timex::None:
    break;
  }
  switch (s.machine) {
  case zx::Snapshot::Machine::K48:
    return "ZX Spectrum 48K";
  case zx::Snapshot::Machine::K128:
    return "ZX Spectrum 128";
  case zx::Snapshot::Machine::Plus2:
    return "ZX Spectrum +2";
  case zx::Snapshot::Machine::Plus2a:
    return "ZX Spectrum +2A";
  case zx::Snapshot::Machine::Plus3:
    return "ZX Spectrum +3";
  }
  return "";
}

Contents spectrum(const zx::Snapshot& s) {
  Contents c;
  c.facts.push_back({"machine", std::string(machine_name(s))});
  devices::Z80Registers r{s.af,  s.bc,  s.de,  s.hl, s.ix, s.iy,   s.pc,   s.sp, s.af_,
                          s.bc_, s.de_, s.hl_, s.i,  s.r,  s.iff1, s.iff2, s.im};
  add_registers(c.facts, r);
  c.facts.push_back({"border", std::to_string(s.border)});
  if (s.is_128()) {
    c.facts.push_back({"port &7FFD", std::format("&{:02X}", s.port_7ffd)});
  }
  if (s.port_1ffd) {
    c.facts.push_back({"port &1FFD", std::format("&{:02X}", *s.port_1ffd)});
  }
  if (s.if1_paged) {
    c.facts.push_back({"Interface 1", "fitted"});
  }
  if (s.multiface) {
    c.facts.push_back({"Multiface", "fitted"});
  }
  auto files = std::make_unique<TapeFiles>("snapshot");
  const auto& shown = s.banks[s.is_128() && (s.port_7ffd & 0x08) != 0 ? 7 : 5];
  if (shown && shown->size() >= kScreen) {
    add_part(*files, "screen.scr", "screen", View(*shown).first(kScreen));
  }
  if (s.is_128()) {
    for (std::size_t bank = 0; bank < s.banks.size(); ++bank) {
      if (s.banks[bank]) {
        add_part(*files, std::format("bank-{}.bin", bank), std::format("bank {}", bank), *s.banks[bank]);
      }
    }
  } else {
    for (const auto& [bank, at] : {std::pair{5, 0x4000}, std::pair{2, 0x8000}, std::pair{0, 0xC000}}) {
      if (const auto& bytes = s.banks[static_cast<std::size_t>(bank)]) {
        add_memory(*files, static_cast<std::uint32_t>(at), *bytes);
      }
    }
  }
  if (s.multiface) {
    add_part(*files, "multiface.bin", "the Multiface's memory", s.multiface->ram);
  }
  c.files = std::move(files);
  return c;
}

Contents screen(View data) {
  Contents c;
  c.facts.push_back({"picture", data.size() > kScreen ? "256 x 192, with a ULAplus palette" : "256 x 192"});
  auto files = std::make_unique<TapeFiles>("screen");
  add_part(*files, "bitmap.bin", "&4000 to &57FF", data.first(6144));
  add_part(*files, "colours.bin", "&5800 to &5AFF", data.subspan(6144, 768));
  if (data.size() > kScreen) {
    add_part(*files, "palette.bin", "ULAplus palette", data.subspan(kScreen));
  }
  c.files = std::move(files);
  return c;
}

Contents recording(View data) {
  const auto rzx = zx::read_rzx(data);
  Contents c;
  if (!rzx.creator.empty()) {
    c.facts.push_back({"made by", std::format("{} {}.{}", rzx.creator, rzx.creator_major, rzx.creator_minor)});
  }
  const auto frames = rzx.frame_count();
  const auto seconds = frames / 50;
  c.facts.push_back({"length", std::format("{} frames ({}:{:02})", frames, seconds / 60, seconds % 60)});
  c.facts.push_back({"parts", std::to_string(rzx.segments.size())});
  auto files = std::make_unique<TapeFiles>("RZX recording");
  int n = 0;
  for (const auto& segment : rzx.segments) {
    ++n;
    if (!segment.snapshot.empty()) {
      add_part(*files, std::format("snapshot-{}.{}", n, segment.snapshot_ext),
               std::format("before {} frames", segment.frames.size()), segment.snapshot);
    }
  }
  c.files = std::move(files);
  return c;
}

// ---- others with a Z80 ----

Contents cpc(View data) {
  const auto s = devices::read_cpc_snapshot(data);
  Contents c;
  const auto pair = [](std::uint8_t high, std::uint8_t low) { return static_cast<std::uint16_t>(high << 8 | low); };
  c.facts.push_back({"version", std::to_string(s.version)});
  c.facts.push_back({"memory", std::format("{}K", s.pages.size() * 64)});
  add_registers(c.facts, {pair(s.a, s.f), pair(s.b, s.c), pair(s.d, s.e), pair(s.h, s.l), s.ix, s.iy, s.pc, s.sp, s.af2,
                          s.bc2, s.de2, s.hl2, s.i, s.r, s.iff1, s.iff2, s.interrupt_mode});
  c.facts.push_back({"screen mode", std::to_string(s.rmr & 3)});
  auto files = std::make_unique<TapeFiles>("snapshot");
  if (!s.pages.empty()) {
    const auto at = static_cast<std::uint32_t>(s.crtc_registers[12] >> 4 & 3) * 0x4000;
    add_part(*files, "screen.bin", "screen, " + address(at), View(s.pages[0]).subspan(at, 0x4000));
  }
  for (std::size_t page = 0; page < s.pages.size(); ++page) {
    add_part(*files, std::format("memory-{}.bin", page), std::format("{}K to {}K", page * 64, page * 64 + 64),
             s.pages[page]);
  }
  c.files = std::move(files);
  return c;
}

Contents ace(View data) {
  const auto s = devices::read_ace_snapshot(data);
  Contents c;
  if (s.registers) {
    add_registers(c.facts, {s.af, s.bc, s.de, s.hl, s.ix, s.iy, s.pc, s.sp, s.af2, s.bc2, s.de2, s.hl2, s.i, s.r,
                            s.iff1 != 0, s.iff2 != 0, s.interrupt_mode});
  } else {
    c.facts.push_back({"registers", "none"});
  }
  auto files = std::make_unique<TapeFiles>("snapshot");
  add_part(*files, "screen.bin", "screen, 32 x 24 characters", View(s.memory).subspan(0x2400, 768));
  add_part(*files, "characters.bin", "characters' shapes", View(s.memory).subspan(0x2C00, 1024));
  add_memory(*files, 0x2000, View(s.memory).subspan(0x2000, 0x6000));
  c.files = std::move(files);
  return c;
}

Contents galaksija(View data) {
  const auto s = devices::read_galaksija_snapshot(data);
  Contents c;
  add_registers(c.facts, s.registers);
  auto files = std::make_unique<TapeFiles>("snapshot");
  add_part(*files, "screen.bin", "screen, 32 x 16 characters", s.memory.first(512));
  add_memory(*files, 0x2800, s.memory);
  c.files = std::move(files);
  return c;
}

Contents sorcerer(View data) {
  const auto s = devices::read_sorcerer_snapshot(data);
  Contents c;
  add_registers(c.facts, s.registers);
  auto files = std::make_unique<TapeFiles>("snapshot");
  add_part(*files, "screen.bin", "screen, 64 x 30 characters", s.memory.subspan(0xF080, 1920));
  add_part(*files, "characters.bin", "the user's characters' shapes", s.memory.subspan(0xFC00, 1024));
  add_memory(*files, 0, s.memory);
  c.files = std::move(files);
  return c;
}

Contents primo(View data) {
  const auto p = devices::read_primo_program(data);
  Contents c;
  if (p.snapshot) {
    const auto& r = *p.snapshot;
    add_registers(c.facts, {r.main[3], r.main[0], r.main[1], r.main[2], r.ix, r.iy, r.pc, r.sp, r.shadow[3],
                            r.shadow[0], r.shadow[1], r.shadow[2], r.i, r.r, false, false, 1});
    c.facts.pop_back(); // a .pss doesn't say how the interrupts were
  }
  auto files = std::make_unique<TapeFiles>("snapshot");
  add_memory(*files, p.load, p.data);
  c.files = std::move(files);
  return c;
}

// ---- memory as text, and the Microtan's ----

Contents nascom(View data) {
  const auto lines = devices::read_nas(data);
  if (!lines) {
    throw std::runtime_error("one of its lines isn't an address and bytes");
  }
  std::vector<std::uint8_t> memory(0x10000);
  std::vector<bool> filled(0x10000);
  for (const auto& line : *lines) {
    for (std::size_t i = 0; i < line.bytes.size(); ++i) {
      memory[(line.address + i) & 0xFFFF] = line.bytes[i];
      filled[(line.address + i) & 0xFFFF] = true;
    }
  }
  Contents c;
  auto files = std::make_unique<TapeFiles>("memory as text");
  for (std::size_t at = 0; at < memory.size();) {
    std::size_t end = at;
    while (end < memory.size() && filled[end]) {
      ++end;
    }
    if (end > at) {
      add_memory(*files, static_cast<std::uint32_t>(at), View(memory).subspan(at, end - at));
    }
    at = end + 1;
  }
  c.files = std::move(files);
  return c;
}

Contents microtan(View data) {
  const auto s = devices::read_microtan_snapshot(data);
  Contents c;
  const auto r = s.registers;
  c.facts.push_back({"PC", address(static_cast<std::uint32_t>(r[0] | r[1] << 8))});
  c.facts.push_back(
      {"registers", std::format("A {:02X} X {:02X} Y {:02X} S {:02X} P {:02X}", r[3], r[4], r[5], r[6], r[2])});
  auto files = std::make_unique<TapeFiles>("snapshot");
  if (s.memory.size() >= 0x400) {
    add_part(*files, "screen.bin", "screen, 32 x 16 characters", s.memory.subspan(0x200, 0x200));
  }
  add_part(*files, "blocks.bin", "which characters are blocks", s.chunky);
  add_memory(*files, 0, s.memory);
  c.files = std::move(files);
  return c;
}

// A ZX Spectrum Next program: its banks of 16K, as they lie in the file.
Contents nex(View data) {
  const auto program = devices::read_nex(data);
  Contents c;
  c.facts.push_back({"version", program.version});
  c.facts.push_back({"needs", program.needs_2mb ? "2 MB" : "1 MB"});
  if (program.program_counter != 0) {
    c.facts.push_back({"starts at", std::format("&{:04X}, bank {} at &C000", program.program_counter,
                                                program.entry_bank)});
  }
  c.facts.push_back({"stack", std::format("&{:04X}", program.stack_pointer)});
  c.facts.push_back({"border", std::to_string(program.border)});
  if (program.appended != 0) {
    c.facts.push_back({"more after its banks", std::format("{} bytes", program.appended)});
  }
  auto files = std::make_unique<TapeFiles>("program");
  const std::size_t screens = program.blocks.size() - static_cast<std::size_t>(program.banks);
  for (std::size_t n = 0; n < program.blocks.size(); ++n) {
    const auto& block = program.blocks[n];
    if (n < screens) {
      const std::string from = address(static_cast<std::uint32_t>(block.offset));
      add_part(*files, std::format("screen-{}.bin", n + 1),
               std::format("loading screen, bank {} from {}", block.bank, from), block.data);
    } else {
      add_part(*files, std::format("bank-{}.bin", block.bank), std::format("bank {}", block.bank), block.data);
    }
  }
  c.files = std::move(files);
  return c;
}

// A ZX Evolution's program: pieces of its memory, unpacked.
Contents spg(View data) {
  const auto program = devices::read_spg(data);
  Contents c;
  c.facts.push_back({"version", program.version});
  if (!program.author.empty()) {
    c.facts.push_back({"by", program.author});
  }
  if (!program.made.empty()) {
    c.facts.push_back({"made", program.made});
  }
  constexpr std::array<const char*, 3> kSpeeds{"3.5 MHz", "7 MHz", "14 MHz"};
  c.facts.push_back({"runs at", kSpeeds[std::min<std::size_t>(program.speed, kSpeeds.size() - 1)]});
  c.facts.push_back({"starts at", std::format("&{:04X}, page {} at &C000", program.start, program.page)});
  c.facts.push_back({"stack", std::format("&{:04X}", program.stack)});
  auto files = std::make_unique<TapeFiles>("program");
  for (const auto& block : program.blocks) {
    const bool packed = block.packed != block.data.size();
    add_part(*files, std::format("page-{:02X}-{:04X}.bin", block.page, block.offset),
             packed ? std::format("page {}, packed in {} bytes", block.page, block.packed)
                    : std::format("page {}", block.page),
             block.data);
  }
  c.files = std::move(files);
  return c;
}

} // namespace

Contents open_snapshot(const Format& format, View data) {
  const auto id = format.id;
  return id == "z80"      ? spectrum(zx::read_z80(data))
         : id == "sna"    ? spectrum(zx::read_sna(data))
         : id == "szx"    ? spectrum(zx::read_szx(data))
         : id == "nex"    ? nex(data)
         : id == "spg"    ? spg(data)
         : id == "scr"    ? screen(data)
         : id == "rzx"    ? recording(data)
         : id == "cpcsna" ? cpc(data)
         : id == "ace"    ? ace(data)
         : id == "gal"    ? galaksija(data)
         : id == "snp"    ? sorcerer(data)
         : id == "pss"    ? primo(data)
         : id == "nas"    ? nascom(data)
         : id == "m65"    ? microtan(data)
                          : Contents{};
}

} // namespace vitrine::media
