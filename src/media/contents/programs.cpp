// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/memory_card/psx/psx_card.h"
#include "devices/storage/memory_card/saturn/saturn_backup.h"
#include "devices/storage/program/amsdos/amsdos.h"
#include "devices/storage/program/apple1/apple1_program.h"
#include "devices/storage/program/atari_dos/atari_program.h"
#include "devices/storage/program/atom_atm/atm.h"
#include "devices/storage/program/comx/comx_program.h"
#include "devices/storage/program/memory_image/memory_image.h"
#include "devices/storage/tape/formats/kim_tape/kim_tape.h"
#include "devices/storage/program/headersave/headersave.h"
#include "devices/storage/program/mtx_run/mtx_run.h"
#include "devices/storage/program/ordos/ordos.h"
#include "devices/storage/program/super80_ql/super80_ql.h"
#include "devices/storage/program/trs80_cmd/trs80_cmd.h"
#include "devices/storage/program/vz/vz.h"
#include "devices/storage/snapshot/microtan/microtan_snapshot.h"
#include "devices/storage/snapshot/primo/primo_program.h"
#include "media/contents/contents.h"
#include "media/contents/parts.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <format>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace vitrine::media {
namespace {

using View = std::span<const std::uint8_t>;

Contents one_block(std::uint32_t load, View data) {
  Contents c;
  auto files = std::make_unique<TapeFiles>("program");
  add_memory(*files, load, data);
  c.files = std::move(files);
  return c;
}

Contents vz(View data) {
  const auto p = devices::read_vz(data, "this file");
  auto c = one_block(p.start, p.data);
  const auto* from = reinterpret_cast<const std::uint8_t*>(p.name.data());
  if (const auto name = tape_text(std::span(from, p.name.size())); !name.empty()) {
    c.facts.push_back({"name", name});
  }
  c.facts.push_back({"type", p.basic ? "BASIC" : "machine code"});
  c.facts.push_back({p.basic ? "loads at" : "loads at and starts at", address(p.start)});
  return c;
}

Contents primo(View data) {
  const auto p = devices::read_primo_program(data);
  auto c = one_block(p.load, p.data);
  c.facts.push_back({"loads at", address(p.load)});
  c.facts.push_back({"starts at", address(p.start)});
  return c;
}

Contents apple1(View data) {
  const auto p = devices::read_apple1_program(data);
  Contents c;
  auto files = std::make_unique<TapeFiles>("program");
  for (const auto& block : p.blocks) {
    add_memory(*files, block.load, block.data);
    c.facts.push_back({"loads at", address(block.load)});
  }
  if (p.run) {
    c.facts.push_back({"starts at", address(*p.run)});
  }
  c.files = std::move(files);
  return c;
}

Contents microtan(View data) {
  const auto dump = devices::read_microtan_hex(data);
  const auto s = devices::read_microtan_snapshot(dump);
  // what it says nothing of is zero
  const auto first = std::ranges::find_if(s.memory, [](std::uint8_t b) { return b != 0; });
  const auto at = static_cast<std::size_t>(first - s.memory.begin());
  auto end = s.memory.size();
  while (end > at && s.memory[end - 1] == 0) {
    --end;
  }
  auto c = one_block(static_cast<std::uint32_t>(at), s.memory.subspan(at, end - at));
  c.facts.push_back({"starts at", address(static_cast<std::uint32_t>(s.registers[0] | s.registers[1] << 8))});
  return c;
}

std::uint32_t be32(View d, std::size_t at) {
  return std::uint32_t{d[at]} << 24 | std::uint32_t{d[at + 1]} << 16 | std::uint32_t{d[at + 2]} << 8 | d[at + 3];
}
std::uint32_t word(View d, std::size_t at) { return static_cast<std::uint32_t>(d[at] | d[at + 1] << 8); }

void add_name(Contents& c, View name) {
  if (auto text = tape_text(name); !text.empty()) {
    c.facts.push_back({"name", std::move(text)});
  }
}

// Pieces of memory as they come, those that follow on from one another as one.
class Memory {
public:
  void add(std::uint32_t at, View data) {
    if (blocks_.empty() || blocks_.back().first + blocks_.back().second.size() != at) {
      blocks_.push_back({at, {}});
    }
    auto& bytes = blocks_.back().second;
    bytes.insert(bytes.end(), data.begin(), data.end());
  }
  [[nodiscard]] bool empty() const { return blocks_.empty(); }
  [[nodiscard]] std::unique_ptr<TapeFiles> files() const {
    auto files = std::make_unique<TapeFiles>("program");
    for (const auto& [at, bytes] : blocks_) {
      add_memory(*files, at, bytes);
    }
    return files;
  }

private:
  std::vector<std::pair<std::uint32_t, std::vector<std::uint8_t>>> blocks_;
};

Contents atari(View data) {
  const auto p = devices::read_atari_program(data);
  Contents c;
  Memory memory;
  for (const auto& s : p.segments) {
    memory.add(s.start, s.data);
  }
  if (p.run) {
    c.facts.push_back({"starts at", address(*p.run)});
  } else if (!p.segments.empty()) {
    c.facts.push_back({"starts at", address(p.segments.front().start) + " (its first segment)"});
  }
  if (!p.inits.empty()) {
    std::string calls;
    for (const auto at : p.inits) {
      calls += (calls.empty() ? "" : ", ") + address(at);
    }
    c.facts.push_back({"calls while it loads", std::move(calls)});
  }
  c.facts.push_back({"segments", std::to_string(p.segments.size())});
  if (p.cut_short) {
    c.problem = "it ends before its last segment does";
  }
  c.files = memory.files();
  return c;
}

Contents headersave(View data, std::string_view name) {
  const auto p = devices::read_headersave(data, name);
  auto c = one_block(p.load, p.data);
  if (!p.name.empty()) {
    c.facts.push_back({"name", p.name});
  }
  const auto* type = p.type == 'C'   ? "machine code"
                     : p.type == 'B' ? "BASIC"
                     : p.type == 'T' ? "text"
                     : p.type == 'I' ? "information"
                                     : nullptr;
  c.facts.push_back({"type", type != nullptr ? type : std::string(1, p.type)});
  c.facts.push_back({"loads at", address(p.load)});
  if (p.start != 0) {
    c.facts.push_back({"starts at", address(p.start)});
  }
  if (p.data.size() < static_cast<std::size_t>(p.end - p.load) + 1) {
    c.problem = "it is shorter than its header says";
  }
  return c;
}

Contents super80(View data) {
  const auto p = devices::read_super80_quickload(data);
  auto c = one_block(0, p.memory);
  add_name(c, std::span(reinterpret_cast<const std::uint8_t*>(p.name.data()), p.name.size()));
  c.facts.push_back({"loads at and starts at", address(0)});
  return c;
}

Contents comx(View data, const devices::ComxFormat& format) {
  const auto p = devices::read_comx_program(data, format);
  Contents c;
  c.facts.push_back({"type", p.basic ? "BASIC" : "machine code"});
  if (p.start) {
    c.facts.push_back({"starts at", address(*p.start)});
  }
  Memory memory;
  for (const auto& b : p.blocks) {
    memory.add(b.address, b.data);
  }
  c.files = memory.files();
  return c;
}

Contents kim(View data) {
  const auto tape = devices::read_kim_file(data);
  auto c = one_block(tape.address, tape.data);
  c.facts.push_back({"ID", address(tape.id)});
  return c;
}

Contents board_text(View data) {
  Contents c;
  if (!devices::is_memory_image(data)) {
    return c; // text, or another machine's
  }
  const auto image = devices::read_memory_image(data);
  if (image.start) {
    c.facts.push_back({"starts at", address(*image.start)});
  }
  Memory memory;
  for (const auto& block : image.blocks) {
    memory.add(block.address, block.data);
  }
  c.files = memory.files();
  return c;
}

Contents trs80(View data) {
  const auto p = devices::read_trs80_cmd(data);
  Contents c;
  if (!p) {
    c.problem = "its loader's records don't add up";
    return c;
  }
  add_name(c, p->name);
  if (p->start) {
    c.facts.push_back({"starts at", address(*p->start)});
  }
  Memory memory;
  for (const auto& b : p->blocks) {
    memory.add(b.address, b.data);
  }
  c.files = memory.files();
  return c;
}

Contents atm(View data) {
  const auto p = devices::read_atm(data);
  if (!p) {
    Contents c;
    c.problem = "its header doesn't fit its length";
    return c;
  }
  auto c = one_block(p->load, p->data);
  add_name(c, p->name);
  const bool basic = p->run == devices::AtmProgram::kBasic;
  c.facts.push_back({"type", basic ? "BASIC" : "machine code"});
  c.facts.push_back({"loads at", address(p->load)});
  if (!basic) {
    c.facts.push_back({"starts at", address(p->run)});
  }
  return c;
}

Contents mtx(View data) {
  const auto p = devices::read_mtx_run(data);
  auto c = one_block(p.base, p.data);
  c.facts.push_back({"loads at and starts at", address(p.base)});
  return c;
}

Contents ordos(View data) {
  const auto p = devices::read_ordos_program(data);
  auto c = one_block(p.load, p.data);
  if (!p.name.empty()) {
    c.facts.push_back({"name", p.name});
  }
  c.facts.push_back({"loads at and starts at", address(p.load)});
  return c;
}

Contents amsdos(View data) {
  const auto h = devices::read_amsdos_header(data);
  const auto body = data.subspan(128);
  const auto length = std::min<std::size_t>(h.length, body.size());
  const int kind = h.type >> 1 & 7;
  auto c = one_block(h.load, body.first(length));
  c.facts.push_back({"name", devices::amsdos_name(data)});
  c.facts.push_back({"type", std::string(kind == 0   ? "BASIC"
                                         : kind == 1 ? "machine code"
                                         : kind == 2 ? "screen"
                                         : kind == 3 ? "text"
                                                     : std::format("number {}", h.type)) +
                                 ((h.type & 1) != 0 ? ", protected" : "")});
  c.facts.push_back({"loads at", address(h.load)});
  if (kind == 1) {
    c.facts.push_back({"starts at", address(h.start)});
  }
  if (length < h.length) {
    c.problem = "it is shorter than its header says";
  }
  return c;
}

// The lines of a Commodore BASIC program: each has the next one's address and its own number. Nothing if it isn't one.
std::size_t cbm_lines(std::uint32_t load, View data) {
  std::size_t lines = 0;
  for (std::size_t at = 0; at + 2 <= data.size(); ++lines) {
    const auto next = word(data, at);
    if (next == 0) {
      return lines;
    }
    if (next < load + at + 5 || next - load > data.size() || data[next - load - 1] != 0) {
      return 0;
    }
    at = next - load;
  }
  return 0;
}

Contents prg(View data) {
  Contents c;
  if (data.size() < 3) {
    c.problem = "it is too short to be a program";
    return c;
  }
  const auto load = word(data, 0);
  c = one_block(load, data.subspan(2));
  const auto lines = cbm_lines(load, data.subspan(2));
  c.facts.push_back({"type", lines == 0   ? "machine code or data"
                             : lines == 1 ? "BASIC, 1 line"
                                          : std::format("BASIC, {} lines", lines)});
  c.facts.push_back({"loads at", address(load)});
  return c;
}

// Where the Microbee's emulators put each: the file is nothing but memory.
Contents microbee(View data, std::string_view name) {
  const auto extension = upper(name.substr(std::min(name.rfind('.'), name.size())));
  const std::uint32_t load = extension == ".COM" ? 0x0100 : extension == ".MWB" ? 0x08C0 : 0x0900;
  auto c = one_block(load, data);
  c.facts.push_back({"type", extension == ".MWB" ? "BASIC" : "machine code"});
  c.facts.push_back({extension == ".MWB" ? "loads at" : "loads at and starts at", address(load)});
  return c;
}

// The monitor's text, as it would be typed: "." and an address, "/" and bytes with a return after each, "G" to run it.
// What comes after that is for the program's own loader.
Contents osi(View data) {
  Contents c;
  Memory memory;
  std::uint32_t at = 0, value = 0;
  bool bytes = false, digits = false;
  std::size_t rest = 0;
  for (std::size_t i = 0; i < data.size() && rest == 0; ++i) {
    const auto b = static_cast<char>(data[i]);
    const int digit = b >= '0' && b <= '9' ? b - '0' : b >= 'A' && b <= 'F' ? b - 'A' + 10 : -1;
    if (digit >= 0) {
      auto& shifted = bytes ? value : at;
      shifted = (shifted << 4 | static_cast<std::uint32_t>(digit)) & (bytes ? 0xFFu : 0xFFFFu);
      digits = bytes;
    } else if (b == '.' || b == '/' || b == '\r' || (b == 'G' && !bytes)) {
      if (digits) {
        const auto byte = static_cast<std::uint8_t>(value);
        memory.add(at, View(&byte, 1));
        digits = false;
      }
      if (b == '\r' && bytes) {
        at = (at + 1) & 0xFFFF;
      } else if (b == 'G') {
        c.facts.push_back({"starts at", address(at)});
        rest = i + 1;
      } else if (b != '\r') {
        bytes = b == '/';
      }
    }
  }
  if (digits) {
    const auto byte = static_cast<std::uint8_t>(value);
    memory.add(at, View(&byte, 1));
  }
  auto files = memory.files();
  if (memory.empty()) {
    add_part(*files, "text.txt", "text", data);
  } else if (rest != 0 && std::ranges::any_of(data.subspan(rest), [](std::uint8_t b) { return b > 0x20; })) {
    add_part(*files, "rest.txt", "for the program's own loader", data.subspan(rest));
  }
  c.files = std::move(files);
  return c;
}

// An AmigaDOS load file: a table of the hunks' sizes, then each hunk (long words, the top two bits of a size for chip
// and fast memory).
Contents hunks(View data) {
  enum : std::uint32_t {
    kName = 0x3E8,
    kCode = 0x3E9,
    kData,
    kBss,
    kReloc32,
    kReloc16,
    kReloc8,
    kSymbol = 0x3F0,
    kDebug,
    kEnd,
    kHeader,
    kOverlay = 0x3F5,
    kBreak,
    kDrel32,
    kReloc32Short = 0x3FC
  };
  Contents c;
  auto files = std::make_unique<TapeFiles>("program");
  std::size_t at = 4;
  bool good = true;
  const auto next = [&]() -> std::uint32_t {
    if (at + 4 > data.size()) {
      good = false;
      return 0;
    }
    at += 4;
    return be32(data, at - 4);
  };
  const auto skip = [&](std::uint64_t longs) {
    good = good && at + longs * 4 <= data.size();
    at = good ? at + static_cast<std::size_t>(longs * 4) : data.size();
  };
  while (const auto longs = next()) {
    skip(longs); // resident libraries' names
  }
  const auto count = next(), first = next(), last = next();
  good = good && last >= first && last - first < 0x4000;
  skip(good ? std::uint64_t{last} - first + 1 : 0);
  std::uint32_t number = 0;
  bool overlay = false; // whose hunks aren't all in the first part
  while (good && at + 4 <= data.size()) {
    const auto type = next() & 0x3FFFFFFF;
    if (type == kCode || type == kData || type == kBss) {
      const auto size = next();
      const auto bytes = std::uint64_t{size & 0x3FFFFFFF} * 4;
      const auto* where = (size >> 30) == 1 ? ", chip memory" : (size >> 30) == 2 ? ", fast memory" : "";
      const auto* kind = type == kCode ? "code" : type == kData ? "data" : "empty memory";
      if (type == kBss) {
        add_part(*files, std::format("hunk-{:02}-bss", number++), std::format("{} bytes of {}{}", bytes, kind, where),
                 {});
        continue;
      }
      const auto from = at;
      skip(bytes / 4);
      if (good) {
        add_part(*files, std::format("hunk-{:02}-{}.bin", number++, kind), std::string(kind) + where,
                 data.subspan(from, static_cast<std::size_t>(bytes)));
      }
    } else if (type == kName || type == kDebug) {
      skip(next());
    } else if (type == kReloc32 || type == kReloc16 || type == kReloc8) {
      while (const auto n = next()) {
        skip(std::uint64_t{n} + 1);
      }
    } else if (type == kDrel32 || type == kReloc32Short) { // the same in words, padded to a long one
      std::uint64_t words = 0;
      const auto start = at;
      while (good) {
        if (start + words * 2 + 2 > data.size()) {
          good = false;
          break;
        }
        const auto w = start + static_cast<std::size_t>(words) * 2;
        const auto n = static_cast<std::uint32_t>(data[w] << 8 | data[w + 1]);
        ++words;
        if (n == 0) {
          break;
        }
        words += std::uint64_t{n} + 1;
      }
      skip((words + 1) / 2);
    } else if (type == kSymbol) {
      while (const auto longs = next()) {
        skip(std::uint64_t{longs & 0xFFFFFF} + 1);
      }
    } else if (type == kOverlay) {
      overlay = true;
      c.facts.push_back({"overlay", std::format("{} bytes after the table", data.size() - at)});
      break;
    } else if (type != kEnd && type != kBreak) {
      break; // what follows the program: many put data of their own there
    }
  }
  c.facts.push_back({"hunks", std::to_string(count)});
  if (!good || (!overlay && number <= last - first)) {
    c.problem = "it ends before its hunks do";
  }
  c.files = std::move(files);
  return c;
}

Contents tos(View data) {
  Contents c;
  auto files = std::make_unique<TapeFiles>("program");
  std::uint64_t at = 28;
  for (const auto& [name, field] : {std::pair{"text", std::size_t{2}}, std::pair{"data", std::size_t{6}}}) {
    const std::uint64_t size = be32(data, field);
    if (at + size > data.size()) {
      c.problem = "it is shorter than its header says";
      break;
    }
    if (size != 0) {
      add_part(*files, std::string(name) + ".bin", field == 2 ? "code" : "data",
               data.subspan(static_cast<std::size_t>(at), static_cast<std::size_t>(size)));
    }
    at += size;
  }
  c.facts.push_back({"empty memory", std::format("{} bytes", be32(data, 10))});
  c.facts.push_back({"symbols", std::format("{} bytes", be32(data, 14))});
  c.files = std::move(files);
  return c;
}

} // namespace

Contents saturn_save(View data) {
  const auto save = devices::saturn_bup(data);
  if (!save) {
    return {};
  }
  Contents out;
  out.facts.push_back({"Name in the memory", save->name});
  out.facts.push_back({"Date", devices::saturn_date(save->date)});
  auto files = std::make_unique<TapeFiles>("Saturn save");
  add_part(*files, save->name, "Saturn save", save->data);
  out.files = std::move(files);
  return out;
}

Contents psx_save(View data, std::string_view name) {
  const auto save = devices::psx_loose_save(data, name);
  if (!save) {
    return {};
  }
  Contents out;
  out.facts.push_back({"Name on the card", save->name});
  out.facts.push_back({"Title", devices::psx_save_title(save->data)});
  out.facts.push_back({"Blocks", std::to_string(save->data.size() / devices::kPsxBlock)});
  auto files = std::make_unique<TapeFiles>("PlayStation save");
  add_part(*files, save->name,
           devices::is_pocketstation_program(save->data) ? "PocketStation program" : "PlayStation save", save->data);
  out.files = std::move(files);
  return out;
}

Contents open_program(const Format& format, View data, std::string_view name) {
  const auto id = format.id;
  return id == "vz"            ? vz(data)
         : id == "pp"          ? primo(data)
         : id == "apple1snp"   ? apple1(data)
         : id == "apple1hex"   ? apple1(data)
         : id == "microtanhex" ? microtan(data)
         : id == "xex"         ? atari(data)
         : id == "headersave"  ? headersave(data, name)
         : id == "super80ql"   ? super80(data)
         : id == "trs80cmd"    ? trs80(data)
         : id == "comx"        ? comx(data, devices::kComxFormat)
         : id == "kim"         ? kim(data)
         : id == "boardtext"   ? board_text(data)
         : id == "pecom"       ? comx(data, devices::kPecomFormat)
         : id == "tmc600"      ? comx(data, devices::kTmc600Format)
         : id == "atm"         ? atm(data)
         : id == "mtxrun"      ? mtx(data)
         : id == "ordos"       ? ordos(data)
         : id == "amsdos"      ? amsdos(data)
         : id == "prg"         ? prg(data)
         : id == "microbee"    ? microbee(data, name)
         : id == "osilod"      ? osi(data)
         : id == "hunk"        ? hunks(data)
         : id == "stprg"       ? tos(data)
         : id == "psxsave"     ? psx_save(data, name)
         : id == "satsave"     ? saturn_save(data)
                               : Contents{};
}

} // namespace vitrine::media
