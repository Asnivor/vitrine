// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "host/shelf/recognise.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <optional>
#include <set>
#include <utility>

namespace vitrine::host {

namespace {

std::string lower(std::string_view s) {
  std::string out(s);
  std::ranges::transform(out, out.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return out;
}

std::string extension_of(std::string_view name) {
  const auto dot = name.rfind('.');
  return dot == std::string_view::npos ? std::string{} : lower(name.substr(dot + 1));
}

// ---- the folders ----

struct FolderWord {
  std::string_view word; // in a folder's name, lower case, not inside a longer word
  std::string_view core;
};
// The longer names first where one holds another.
constexpr FolderWord kFolders[] = {
    {"zx spectrum", "zxspectrum"},
    {"spectrum", "zxspectrum"},
    {"zxspectrum", "zxspectrum"},
    {"amstrad cpc", "amstradcpc"},
    {"cpc", "amstradcpc"},
    {"gx4000", "amstradcpc"},
    {"commodore c64", "c64"},
    {"commodore 64", "c64"},
    {"c64", "c64"},
    {"c128", "c128"},
    {"commodore 128", "c128"},
    {"vic-20", "vic20"},
    {"vic20", "vic20"},
    {"plus-4", "c16"},
    {"c16", "c16"},
    {"amiga", "amiga"},
    {"atari st", "atarist"},
    {"atarist", "atarist"},
    {"atari 8bit", "atari800"},
    {"atari 8-bit", "atari800"},
    {"atari800", "atari800"},
    {"400 800 xl xe", "atari800"},
    {"bbc", "bbcmicro"},
    {"electron", "electron"},
    {"archimedes", "archimedes"},
    {"msx", "msx"},
    {"msx2", "msx"},
    {"sam coupe", "samcoupe"},
    {"dragon", "dragon"},
    {"oric", "oric"},
    {"apple ii", "apple2"},
    {"apple 2", "apple2"},
    {"x68000", "x68000"},
    {"ibm pc", "ibmpc"},
    {"ibm-pc", "ibmpc"},
    {"ibmpc", "ibmpc"},
    {"pc compatible", "ibmpc"},
    {"ms-dos", "ibmpc"},
    {"msdos", "ibmpc"},
};

bool has_word(std::string_view text, std::string_view word) {
  for (auto at = text.find(word); at != std::string_view::npos; at = text.find(word, at + 1)) {
    const auto edge = [&](std::size_t i) {
      return i >= text.size() || !std::isalnum(static_cast<unsigned char>(text[i]));
    };
    if ((at == 0 || edge(at - 1)) && edge(at + word.size())) {
      return true;
    }
  }
  return false;
}

// The machine that the nearest folder with a machine's name in it says.
std::string folder_core(const std::filesystem::path& path) {
  for (auto folder = path.parent_path(); folder.has_filename(); folder = folder.parent_path()) {
    const auto u = folder.filename().u8string();
    const auto name = lower(std::string_view(reinterpret_cast<const char*>(u.data()), u.size()));
    for (const auto& [word, core] : kFolders) {
      if (has_word(name, word)) {
        return std::string(core);
      }
    }
  }
  return {};
}

// ---- the files ----

bool starts(std::span<const std::uint8_t> data, std::string_view text, std::size_t at = 0) {
  return data.size() >= at + text.size() &&
         std::equal(text.begin(), text.end(), data.begin() + static_cast<std::ptrdiff_t>(at),
                    [](char a, std::uint8_t b) { return static_cast<std::uint8_t>(a) == b; });
}

// The first sector number on a DSK or Extended DSK's first track: a CPC's AMSDOS formats number theirs from &C1 or &41,
// a +3's and a PCW's from 1.
std::optional<int> dsk_first_sector(std::span<const std::uint8_t> d) {
  if ((!starts(d, "MV - CPC") && !starts(d, "EXTENDED CPC DSK")) || !starts(d, "Track-Info", 0x100) ||
      d.size() < 0x11B || d[0x115] == 0) {
    return std::nullopt;
  }
  int first = 255;
  for (std::size_t s = 0; s < d[0x115] && 0x11A + s * 8 < d.size(); ++s) {
    first = std::min<int>(first, d[0x11A + s * 8]);
  }
  return first;
}

// The contents' machines, or nothing where they don't tell.
std::vector<std::string> cores_by_contents(std::string_view ext, std::span<const std::uint8_t> d, std::uint64_t size) {
  if (starts(d, "C64-TAPE-RAW") && d.size() > 13) {
    return {d[13] == 1 ? "vic20" : d[13] == 2 ? "c16" : "c64"};
  }
  if (starts(d, "C16-TAPE-RAW")) {
    return {"c16"};
  }
  if (starts(d, "C64 CARTRIDGE") || starts(d, "C64S tape") || starts(d, "C64 tape image")) {
    return {"c64"};
  }
  if (starts(d, "C128 CARTRIDGE")) {
    return {"c128"};
  }
  if (starts(d, "VIC20 CARTRIDGE")) {
    return {"vic20"};
  }
  if (starts(d, "GCR-1541") || starts(d, "GCR-1571") || starts(d, "P64-1541")) {
    return {"c64", "c128", "vic20", "c16"};
  }
  if (starts(d, "MV - SNA")) {
    return {"amstradcpc"};
  }
  if (starts(d, "RIFF") && starts(d, "AMS!", 8)) {
    return {"amstradcpc"};
  }
  if (starts(d, "ZXST") || starts(d, "SINCLAIR")) {
    return {"zxspectrum"};
  }
  if (ext == "sna" && (size == 49179 || size == 131103 || size == 147487)) {
    return {"zxspectrum"};
  }
  if (starts(d, "UEF File!")) {
    return {"bbcmicro", "electron"};
  }
  if (starts(d, "RSY")) {
    return {"atarist"};
  }
  if (d.size() >= 2 && d[0] == 0x96 && d[1] == 0x02) { // ATR
    return {"atari800"};
  }
  if (starts(d, "AT8X") || starts(d, "CART") || starts(d, "FUJI")) {
    return {"atari800"};
  }
  // A PC's boot sector: a jump, and what DOS says of the disk where it says it. An MSX's has the same layout, but its
  // jump goes to itself.
  const bool plain = ext == "img" || ext == "ima" || ext == "360" || ext == "dsk";
  const bool jump = d.size() >= 24 && ((d[0] == 0xEB && d[1] != 0xFE) || d[0] == 0xE9);
  if (plain && jump && d[11] == 0 && d[12] == 2 && d[21] >= 0xF0 &&
      (size == 163840 || size == 184320 || size == 327680 || size == 368640 || size == 737280 || size == 1228800 ||
       size == 1474560)) {
    return {"ibmpc"};
  }
  if (ext == "msa" && d.size() >= 2 && d[0] == 0x0E && d[1] == 0x0F) {
    return {"atarist"};
  }
  if (ext == "rom" && starts(d, "AB")) {
    return {"msx"};
  }
  if (ext == "cas" && d.size() >= 8 && d[0] == 0x1F && d[1] == 0xA6 && d[2] == 0xDE && d[3] == 0xBA) {
    return {"msx"};
  }
  if ((ext == "adf" || ext == "adz") && starts(d, "DOS")) {
    return {"amiga"};
  }
  if (const auto first = dsk_first_sector(d)) {
    // &C1 data, &41 system: the CPC's own. From 1: a +3's, or a CPC game's own format, which the folder has to tell.
    return *first >= 0x41 ? std::vector<std::string>{"amstradcpc"}
                          : std::vector<std::string>{"zxspectrum", "amstradcpc"};
  }
  if (ext == "ipf" && starts(d, "CAPS")) {
    // the INFO record's platforms, four of them, big-endian: 1 Amiga, 2 Atari ST, 4 CPC, 5 Spectrum, 6 SAM, 7
    // Archimedes, 8 C64
    constexpr std::array<const char*, 9> kPlatforms{"",           "amiga",    "atarist",    "",   "amstradcpc",
                                                    "zxspectrum", "samcoupe", "archimedes", "c64"};
    std::vector<std::string> cores;
    constexpr std::size_t kInfo = 12 + 12; // the CAPS record, then INFO's own header
    constexpr std::size_t kPlatform = kInfo + 12 * 4;
    if (starts(d, "INFO", 12) && d.size() >= kPlatform + 16) {
      for (std::size_t i = 0; i < 4; ++i) {
        const auto* p = d.data() + kPlatform + i * 4;
        if (p[0] == 0 && p[1] == 0 && p[2] == 0 && p[3] < kPlatforms.size() && kPlatforms[p[3]][0] != 0) {
          cores.emplace_back(kPlatforms[p[3]]);
        }
      }
    }
    return cores;
  }
  return {};
}

struct ExtensionCores {
  std::string_view extension;
  std::vector<std::string> cores; // one: only that machine's files have it
};

const std::vector<ExtensionCores>& extensions() {
  static const std::vector<ExtensionCores> table{
      {"tzx", {"zxspectrum"}},
      {"z80", {"zxspectrum"}},
      {"szx", {"zxspectrum"}},
      {"trd", {"zxspectrum"}},
      {"scl", {"zxspectrum"}},
      {"opd", {"zxspectrum"}},
      {"rzx", {"zxspectrum"}},
      {"cdt", {"amstradcpc"}},
      {"cpr", {"amstradcpc"}},
      {"d64", {"c64", "c128", "vic20", "c16"}},
      {"g64", {"c64", "c128", "vic20", "c16"}},
      {"nib", {"c64", "apple2"}},
      {"t64", {"c64"}},
      {"prg", {"c64", "vic20", "c16", "c128"}},
      {"crt", {"c64"}},
      {"d81", {"c64", "c128"}},
      {"d71", {"c128", "c64"}},
      {"p64", {"c64"}},
      {"adf", {"amiga", "archimedes"}},
      {"adz", {"amiga"}},
      {"dms", {"amiga"}},
      {"st", {"atarist"}},
      {"msa", {"atarist"}},
      {"stx", {"atarist"}},
      {"ssd", {"bbcmicro", "electron"}},
      {"dsd", {"bbcmicro", "electron"}},
      {"uef", {"bbcmicro", "electron"}},
      {"atr", {"atari800"}},
      {"atx", {"atari800"}},
      {"xex", {"atari800"}},
      {"car", {"atari800"}},
      {"mgt", {"samcoupe", "zxspectrum"}},
      {"sad", {"samcoupe"}},
      {"tap", {"zxspectrum", "oric", "c64"}},
      {"dsk", {"amstradcpc", "zxspectrum", "msx", "apple2", "samcoupe", "oric"}},
      {"sna", {"zxspectrum", "amstradcpc"}},
      {"ipf", {"amiga", "atarist", "amstradcpc", "zxspectrum"}},
      {"rom", {"msx"}},
      {"cas", {"msx", "atari800", "dragon"}},
      {"woz", {"apple2"}},
      {"hfe", {}},
      {"scp", {}},
      {"d88", {}},
      {"xdf", {"x68000"}},
      {"img", {}},
      {"ima", {"ibmpc"}},
      {"360", {"ibmpc"}},
      {"imd", {}},
      {"mfm", {}},
      {"dim", {"x68000", "atarist"}},
      {"lha", {"amiga"}},
  };
  return table;
}

// ---- the models ----

std::string preset_for(std::string_view core, std::string_view name, std::string_view ext,
                       const std::filesystem::path& path, std::uint64_t size) {
  const auto n = lower(name);
  const auto has = [&](std::string_view tag) { return n.find(tag) != std::string::npos; };
  if (core == "zxspectrum") {
    if (ext == "dsk") {
      return "plus3";
    }
    if (ext == "trd" || ext == "scl") {
      return "pentagon";
    }
    if (has("(128k)") || has("[128k]") || has("(48k-128k)")) {
      return "128k";
    }
    return has("(16k)") ? "16k" : "48k";
  }
  if (core == "amiga") {
    const auto folder = lower(path.parent_path().filename().string());
    if (ext == "lha") {
      return "whdload";
    }
    return has("(aga)") || has("[aga]") || folder.find("aga") != std::string::npos ? "a1200" : "";
  }
  if (core == "amstradcpc" && ext == "cpr") {
    return "gx4000";
  }
  if (core == "ibmpc") {
    // By the drive that reads the disk: a 3.5-inch one came with the later machines, and high density with the AT.
    constexpr std::uint64_t kThreeInch = 737280;
    constexpr std::uint64_t kHighDensityThreeInch = 1474560;
    constexpr std::uint64_t kHighDensityFiveInch = 1228800;
    if (size == kThreeInch || size == kHighDensityThreeInch || has("[3.5hd]") || has("[3.5dd]")) {
      return "at486";
    }
    return size == kHighDensityFiveInch || has("[5.25hd]") ? "at286" : "";
  }
  return {};
}

} // namespace

bool may_be_game(std::string_view name) {
  const auto ext = extension_of(name);
  return std::ranges::any_of(extensions(), [&](const auto& e) { return e.extension == ext; });
}

Recognised recognise(const std::filesystem::path& path, std::string_view name, std::span<const std::uint8_t> start,
                     std::uint64_t size) {
  Recognised result;
  const auto ext = extension_of(name);
  const auto entry = std::ranges::find(extensions(), ext, &ExtensionCores::extension);
  if (entry == extensions().end()) {
    return result;
  }
  const auto folder = folder_core(path);
  auto cores = cores_by_contents(ext, start, size);
  const bool by_contents = !cores.empty();
  if (!by_contents) {
    cores = entry->cores;
  }
  // The folder chooses among several, or stands alone where nothing else tells; it never overrules the contents.
  const auto at = std::ranges::find(cores, folder);
  bool told = false;
  if (at != cores.end()) {
    std::rotate(cores.begin(), at, at + 1);
    told = true;
  } else if (!folder.empty() && !by_contents) {
    cores.insert(cores.begin(), folder);
    told = entry->cores.size() != 1;
  }
  for (const auto& core : cores) {
    result.machines.push_back({core, preset_for(core, name, ext, path, size)});
  }
  result.sure = !cores.empty() && (cores.size() == 1 || told);
  return result;
}

GameName game_name(std::string_view file_name) {
  GameName game;
  const auto slash = file_name.find_last_of("/\\|");
  if (slash != std::string_view::npos) {
    file_name.remove_prefix(slash + 1);
  }
  if (const auto dot = file_name.rfind('.'); dot != std::string_view::npos && dot > 0) {
    file_name = file_name.substr(0, dot);
  }
  const auto trim = [](std::string_view s) {
    while (!s.empty() && s.front() == ' ') {
      s.remove_prefix(1);
    }
    while (!s.empty() && s.back() == ' ') {
      s.remove_suffix(1);
    }
    return std::string(s);
  };
  const auto first = file_name.find_first_of("([", 1);
  game.title = trim(file_name.substr(0, first));
  bool publisher_next = false;
  for (auto at = first; at != std::string_view::npos && at < file_name.size();) {
    const char open = file_name[at];
    if (open != '(' && open != '[') {
      ++at;
      continue;
    }
    const auto close = file_name.find(open == '(' ? ')' : ']', at);
    if (close == std::string_view::npos) {
      break;
    }
    const auto tag = file_name.substr(at + 1, close - at - 1);
    const auto low = lower(tag);
    const bool year = open == '(' && tag.size() >= 4 && (tag.starts_with("19") || tag.starts_with("20"));
    if (year && game.year.empty()) {
      game.year = std::string(tag.substr(0, 4));
      if (game.year.find('x') != std::string::npos) {
        game.year.clear(); // "19xx": not known
      }
      publisher_next = true;
    } else if (publisher_next && open == '(') {
      game.publisher = tag == "-" ? std::string{} : std::string(tag);
      publisher_next = false;
    } else if (open == '(' && (low.starts_with("side ") || low.starts_with("disk ") || low.starts_with("disc ") ||
                               low.starts_with("tape ") || low.starts_with("part "))) {
      game.part = std::string(tag);
    } else {
      game.version += file_name.substr(at, close - at + 1);
    }
    at = close + 1;
  }
  return game;
}

} // namespace vitrine::host
