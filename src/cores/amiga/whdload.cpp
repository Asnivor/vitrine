// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/amiga/whdload.h"

#include "devices/storage/archive/lha/lha.h"
#include "rvlib/Devices/Volume.h"
#include "rvlib/FileSystems/Amiga/FileSystem.h"
#include "rvlib/Images/HDF/HDFFile.h"
#include "vaconfig.h" // vAmiga's headers expect it first

#include <algorithm>
#include <array>
#include <cctype>
#include <map>
#include <stdexcept>
#include <string_view>

namespace vitrine::cores::amiga {

namespace {

using devices::archive_path;

std::uint32_t be32(std::span<const std::uint8_t> d, std::size_t at) {
  return at + 4 > d.size() ? 0
                           : (std::uint32_t{d[at]} << 24) | (std::uint32_t{d[at + 1]} << 16) |
                                 (std::uint32_t{d[at + 2]} << 8) | d[at + 3];
}

std::uint16_t be16(std::span<const std::uint8_t> d, std::size_t at) {
  return at + 2 > d.size() ? 0 : static_cast<std::uint16_t>((d[at] << 8) | d[at + 1]);
}

std::uint32_t le32(std::span<const std::uint8_t> d, std::size_t at) {
  return at + 4 > d.size() ? 0
                           : std::uint32_t{d[at]} | (std::uint32_t{d[at + 1]} << 8) | (std::uint32_t{d[at + 2]} << 16) |
                                 (std::uint32_t{d[at + 3]} << 24);
}

void put_le32(std::vector<std::uint8_t>& out, std::uint32_t v) {
  for (int i = 0; i < 4; ++i) {
    out.push_back(static_cast<std::uint8_t>(v >> (8 * i)));
  }
}

std::string lower(std::string_view s) {
  std::string out(s);
  std::ranges::transform(out, out.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return out;
}

bool ends_with_nocase(std::string_view s, std::string_view suffix) {
  return s.size() >= suffix.size() && lower(s.substr(s.size() - suffix.size())) == lower(suffix);
}

std::string folder_of(std::string_view path) {
  const auto slash = path.rfind('/');
  return slash == std::string_view::npos ? std::string() : std::string(path.substr(0, slash));
}

std::string name_of(std::string_view path) {
  const auto slash = path.rfind('/');
  return std::string(slash == std::string_view::npos ? path : path.substr(slash + 1));
}

std::string stem_of(std::string_view path) {
  const std::string name = name_of(path);
  const std::size_t dot = name.rfind('.');
  return dot == std::string::npos ? name : name.substr(0, dot);
}

std::optional<std::string> icon_name(std::string_view path) {
  if (!ends_with_nocase(path, ".info")) {
    return std::nullopt;
  }
  const std::string name = name_of(path);
  return name.substr(0, name.size() - 5);
}

// ---- WHDLoad's options (its documentation, "Options"), the only tool types passed on ----

constexpr std::array kOptions = {
    "addchipmem",  "addexpmem",  "branchcache", "buttonwait",   "cache",        "chipnocache", "chk",
    "chkaudpt",    "chkblthog",  "chkbltsize",  "chkbltwait",   "chkcolbst",    "chkcopcon",   "chkints",
    "custom",      "custom1",    "custom2",     "custom3",      "custom4",      "custom5",     "dblntsc",
    "dblpal",      "dcache",     "expchip",     "explocal",     "fullchip",     "memconfig",   "mmu",
    "noautovec",   "nocache",    "nofilecache", "nofilter",     "noflushmem",   "nommu",       "nomemreverse",
    "nonetwork",   "noreq",      "noresint",    "novbrmove",    "nowritecache", "nowriteinfo", "ntsc",
    "pal",         "preload",    "preloadsize", "preloadsmart", "readdelay",    "splashdelay", "storebuffer",
    "superscalar", "writecache", "writedelay"};

bool is_option(std::string_view tool_type) {
  const std::string key = lower(tool_type.substr(0, tool_type.find('=')));
  return std::ranges::find(kOptions, key) != kOptions.end();
}

// A tool type's value as one shell argument: quoted when it has to be.
std::string shell_argument(std::string_view tool_type) {
  const auto eq = tool_type.find('=');
  if (eq == std::string_view::npos) {
    return std::string(tool_type);
  }
  const std::string_view value = tool_type.substr(eq + 1);
  if (value.find_first_of(" \t\";") == std::string_view::npos) {
    return std::string(tool_type);
  }
  std::string out(tool_type.substr(0, eq + 1));
  out += '"';
  for (const char c : value) {
    if (c != '"') {
      out += c;
    }
  }
  out += '"';
  return out;
}

std::string in_quotes(std::string_view s) { return "\"" + std::string(s) + "\""; }

} // namespace

bool is_lha(std::span<const std::uint8_t> data) { return devices::is_lha(data); }

std::optional<std::vector<PackEntry>> unpack_lha(std::span<const std::uint8_t> data) {
  auto entries = devices::read_lha(data);
  if (entries.empty() || std::ranges::any_of(entries, &PackEntry::cut_short)) {
    return std::nullopt;
  }
  return entries;
}

// ---- Vitrine's pack image ----

constexpr std::string_view kPackMagic = "VTRWHDP1";

bool is_pack(std::span<const std::uint8_t> data) {
  return data.size() >= kPackMagic.size() + 4 &&
         std::equal(kPackMagic.begin(), kPackMagic.end(), data.begin(),
                    [](char a, std::uint8_t b) { return static_cast<std::uint8_t>(a) == b; });
}

std::optional<std::vector<std::uint8_t>> pack_from_files(std::span<const emu::NamedFile> files) {
  const bool has_slave =
      std::ranges::any_of(files, [](const emu::NamedFile& file) { return ends_with_nocase(file.name, ".slave"); });
  if (!has_slave) {
    return std::nullopt;
  }
  std::vector<std::uint8_t> out(kPackMagic.begin(), kPackMagic.end());
  std::vector<const emu::NamedFile*> kept;
  for (const emu::NamedFile& file : files) {
    if (!archive_path(file.name).empty()) {
      kept.push_back(&file);
    }
  }
  put_le32(out, static_cast<std::uint32_t>(kept.size()));
  for (const emu::NamedFile* file : kept) {
    const bool folder = file->name.back() == '/' || file->name.back() == '\\';
    const std::string path = archive_path(file->name) + (folder ? "/" : "");
    put_le32(out, static_cast<std::uint32_t>(path.size()));
    out.insert(out.end(), path.begin(), path.end());
    put_le32(out, static_cast<std::uint32_t>(file->data.size()));
    out.insert(out.end(), file->data.begin(), file->data.end());
  }
  return out;
}

std::optional<std::vector<PackEntry>> unpack_pack(std::span<const std::uint8_t> data) {
  if (!is_pack(data)) {
    return std::nullopt;
  }
  std::size_t at = kPackMagic.size();
  const std::uint32_t count = le32(data, at);
  at += 4;
  std::vector<PackEntry> entries;
  for (std::uint32_t i = 0; i < count; ++i) {
    const std::uint32_t name_size = le32(data, at);
    at += 4;
    if (at + name_size > data.size()) {
      return std::nullopt;
    }
    std::string path(reinterpret_cast<const char*>(data.data() + at), name_size);
    at += name_size;
    const std::uint32_t size = le32(data, at);
    at += 4;
    if (at + size > data.size()) {
      return std::nullopt;
    }
    const bool folder = !path.empty() && path.back() == '/';
    entries.push_back({archive_path(path),
                       std::vector<std::uint8_t>(data.begin() + static_cast<std::ptrdiff_t>(at),
                                                 data.begin() + static_cast<std::ptrdiff_t>(at + size)),
                       folder});
    at += size;
  }
  return entries;
}

// ---- Icons ----
//
// A DiskObject (the Amiga ROM Kernel Reference Manual, "Workbench and Icon Library"): 78 bytes with the gadget's
// render pointers at 22 and 26 and the drawer data, default tool and tool type pointers further on (each only says
// whether the part follows); then the drawer data (56 bytes), the image or images (a 20-byte Image and its planes),
// the default tool (a length and the text) and the tool types (their count + 1, times 4, then each as a length and
// the text).

std::vector<std::string> icon_tool_types(std::span<const std::uint8_t> icon) {
  if (icon.size() < 78 || be16(icon, 0) != 0xE310) {
    return {};
  }
  const std::uint32_t render = be32(icon, 22);
  const std::uint32_t select = be32(icon, 26);
  const std::uint32_t default_tool = be32(icon, 50);
  const std::uint32_t tool_types = be32(icon, 54);
  const std::uint32_t drawer = be32(icon, 66);
  std::size_t at = 78;
  if (drawer != 0) {
    at += 56;
  }
  const auto skip_image = [&] {
    const std::size_t width = be16(icon, at + 4);
    const std::size_t height = be16(icon, at + 6);
    const std::size_t depth = be16(icon, at + 8);
    const bool has_data = be32(icon, at + 10) != 0;
    at += 20;
    if (has_data) {
      at += (width + 15) / 16 * 2 * height * depth;
    }
  };
  if (render != 0) {
    skip_image();
  }
  if (select != 0) {
    skip_image();
  }
  const auto text = [&]() -> std::optional<std::string> {
    const std::uint32_t size = be32(icon, at);
    at += 4;
    if (at + size > icon.size()) {
      return std::nullopt;
    }
    std::string s(reinterpret_cast<const char*>(icon.data() + at), size);
    at += size;
    while (!s.empty() && s.back() == '\0') {
      s.pop_back();
    }
    return s;
  };
  if (default_tool != 0 && !text()) {
    return {};
  }
  std::vector<std::string> out;
  if (tool_types != 0) {
    const std::uint32_t count = be32(icon, at) / 4;
    at += 4;
    for (std::uint32_t i = 0; i + 1 < count; ++i) {
      auto s = text();
      if (!s) {
        break;
      }
      out.push_back(std::move(*s));
    }
  }
  return out;
}

// ---- The disk ----

std::vector<WhdloadSlave> whdload_slaves(std::span<const PackEntry> pack) {
  std::map<std::string, const PackEntry*> files;
  for (const PackEntry& entry : pack) {
    if (!entry.path.empty() && !entry.directory) {
      files[entry.path] = &entry;
    }
  }
  std::vector<std::string> slaves;
  for (const auto& [path, entry] : files) {
    if (ends_with_nocase(path, ".slave")) {
      slaves.push_back(path);
    }
  }
  std::vector<WhdloadSlave> choices;
  for (const std::string& slave : slaves) {
    WhdloadSlave choice;
    choice.slave = slave;
    choice.name = stem_of(slave);
    choice.options.push_back("Preload");
    for (const auto& [path, entry] : files) {
      if (!ends_with_nocase(path, ".info") || folder_of(path) != folder_of(slave)) {
        continue;
      }
      const auto named_icon = icon_name(path);
      const auto tool_types = icon_tool_types(entry->data);
      bool names_slave = false;
      for (const std::string& tool_type : tool_types) {
        if (lower(tool_type.substr(0, 6)) == "slave=") {
          const std::string named = archive_path(folder_of(path) + "/" + tool_type.substr(6));
          names_slave = lower(named) == lower(slave);
        }
      }
      if (!names_slave) {
        continue;
      }
      if (named_icon) {
        choice.name = *named_icon;
      }
      choice.icon = true;
      choice.options.clear();
      for (const std::string& option : tool_types) {
        if (is_option(option)) {
          choice.options.push_back(option);
        }
      }
      break;
    }
    choices.push_back(std::move(choice));
  }
  return choices;
}

WhdloadDisk whdload_disk(std::span<const PackEntry> pack, const WhdloadKit& kit) {
  return whdload_disk(pack, kit, std::string_view());
}

WhdloadDisk whdload_disk(std::span<const PackEntry> pack, const WhdloadKit& kit, std::string_view selected) {
  using namespace retro::vault;
  using retro::vault::amiga::FileSystem;
  using retro::vault::amiga::FSFormat;
  using retro::vault::amiga::FSName;

  // The files in a fixed order (by path), so the disk comes out the same every time.
  std::map<std::string, const PackEntry*> files;
  std::vector<std::string> empty_folders; // folders the pack names: made even when nothing goes in them
  for (const PackEntry& entry : pack) {
    if (entry.path.empty()) {
      continue;
    }
    if (entry.directory) {
      empty_folders.push_back(entry.path);
    } else {
      files[entry.path] = &entry;
    }
  }
  std::ranges::sort(empty_folders);

  const std::vector<WhdloadSlave> choices = whdload_slaves(pack);
  if (choices.empty()) {
    throw std::runtime_error("This is not a WHDLoad pack: it holds no slave (.slave)");
  }
  std::size_t chosen = 0;
  if (!selected.empty()) {
    const auto match = std::ranges::find_if(
        choices, [&](const WhdloadSlave& choice) { return lower(choice.slave) == lower(selected); });
    if (match == choices.end()) {
      throw std::runtime_error("The WHDLoad pack holds no slave named " + std::string(selected));
    }
    chosen = static_cast<std::size_t>(match - choices.begin());
  } else {
    const auto match = std::ranges::find_if(choices, [](const WhdloadSlave& choice) { return choice.icon; });
    if (match != choices.end()) {
      chosen = static_cast<std::size_t>(match - choices.begin());
    }
  }
  const WhdloadSlave& choice = choices[chosen];
  const std::string slave = choice.slave;
  std::vector<std::string> options;
  for (const std::string& option : choice.options) {
    options.push_back(shell_argument(option));
  }

  std::string command = in_quotes("SYS:C/WHDLoad") + " " + in_quotes(name_of(slave));
  for (const std::string& option : options) {
    command += " " + option;
  }
  std::string script;
  if (const std::string folder = folder_of(slave); !folder.empty()) {
    script += "CD " + in_quotes("SYS:" + folder) + "\n";
  }
  script += command + "\n";

  // Everything that goes on the disk, by path.
  std::vector<std::pair<std::string, std::span<const std::uint8_t>>> contents;
  for (const auto& [path, entry] : files) {
    contents.emplace_back(path, entry->data);
  }
  contents.emplace_back("C/WHDLoad", kit.whdload);
  for (const auto& [name, data] : kit.kickstarts) {
    contents.emplace_back("Devs/Kickstarts/" + name, data);
  }
  const std::vector<std::uint8_t> script_bytes(script.begin(), script.end());
  contents.emplace_back("S/startup-sequence", script_bytes);

  // Its size: each file's data blocks, its header and extension blocks (72 pointers each), one block per folder, and
  // 2 MB to spare for the games that save; a whole number of 16 KB tracks (32 sectors, one head).
  std::size_t blocks = 64;
  for (const auto& [path, data] : contents) {
    const std::size_t data_blocks = (data.size() + 511) / 512;
    blocks += data_blocks + 1 + data_blocks / 72 + 1 + static_cast<std::size_t>(std::ranges::count(path, '/'));
  }
  blocks += empty_folders.size();
  blocks = blocks + blocks / 8 + 4096;
  blocks = (blocks + 31) / 32 * 32;

  HDFFile hdf(static_cast<isize>(blocks * 512));
  Volume volume(hdf);
  FileSystem fs(volume);
  fs.format(FSFormat::FFS);
  fs.setName(FSName("WHD"));

  std::map<std::string, BlockNr> folders{{"", fs.root()}};
  const auto folder_block = [&](const std::string& folder, const auto& self) -> BlockNr {
    if (const auto it = folders.find(folder); it != folders.end()) {
      return it->second;
    }
    const BlockNr parent = self(folder_of(folder), self);
    const FSName name(name_of(folder));
    const BlockNr block = fs.searchdir(parent, name).value_or(0);
    const BlockNr made = block != 0 ? block : fs.mkdir(parent, name);
    folders[folder] = made;
    return made;
  };
  for (const std::string& folder : empty_folders) {
    folder_block(folder, folder_block);
  }
  for (const auto& [path, data] : contents) {
    const BlockNr parent = folder_block(folder_of(path), folder_block);
    fs.createFile(parent, FSName(name_of(path)), data.data(), static_cast<isize>(data.size()));
  }
  fs.flush();

  WhdloadDisk disk;
  disk.hdf.resize(blocks * 512);
  hdf.copy(disk.hdf.data(), 0, static_cast<isize>(disk.hdf.size()));
  disk.slave = slave;
  disk.command = command;
  return disk;
}

} // namespace vitrine::cores::amiga
