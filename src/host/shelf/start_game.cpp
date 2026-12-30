// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "host/shelf/start_game.h"

#include "devices/storage/cartridge/exelmemoire/exelmemoire_image.h"
#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/formats/exeldos/exeldos.h"
#include "devices/storage/floppy/media/mfm_format.h"
#include "devices/storage/tape/formats/sorcerer_tape/sorcerer_tape.h"
#include "emu/core.h"
#include "emu/services.h"
#include "host/config.h"
#include "host/core_settings.h"
#include "host/media/media_files.h"
#include "host/session.h"
#include "host/typing/loading.h"

#include <algorithm>
#include <initializer_list>
#include <stdexcept>
#include <string_view>
#include <utility>
#include <vector>

namespace vitrine::host {

namespace {

enum class Takes { Yes, No, NoMachine };

Takes takes_game(const emu::CoreFactory& factory, const emu::SettingsValues& sync, const SessionOptions& options,
                 std::span<const std::filesystem::path> files) {
  auto answer = Takes::NoMachine; // (its firmware is missing)
  try {
    Session session(factory, sync, emu::SettingsValues(factory.settings_schema()), options);
    answer = Takes::No;
    (void)insert_game(session, files.first(1));
    return Takes::Yes;
  } catch (const emu::MediaNeedsConfig&) {
    return Takes::Yes; // the core names the preset itself, and the user is asked
  } catch (const std::exception&) {
    return answer;
  }
}

// What a kind of file wants, where the first machine that takes it wouldn't start it.
struct Suits {
  std::string_view core, extension;
  std::vector<std::pair<std::string_view, emu::SettingValue>> settings;
  std::string_view label;
};

const std::vector<Suits>& suits() {
  static const std::vector<Suits> kSuits{
      {"vtech", ".dsk", {{"disk", true}, {"memexp", std::string("16K")}}, "Disk controller, and 16K more memory for its DOS"},
      // the 56K model shows only its own disks; this one starts those as well
      {"microbee", ".dsk", {{"model", std::string("mbee128")}}, "Microbee 128K"},
  };
  return kSuits;
}

} // namespace

std::optional<FittedGame> fit_game(const emu::CoreFactory& factory, const emu::SettingsValues& sync,
                                   const SessionOptions& options, std::span<const std::filesystem::path> files) {
  if (files.empty() || takes_game(factory, sync, options, files) != Takes::No) {
    return std::nullopt;
  }
  for (const auto& s : suits()) {
    auto extension = files.front().extension().string();
    std::ranges::transform(extension, extension.begin(), [](char c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; });
    if (s.core != factory.info().id || s.extension != extension) {
      continue;
    }
    auto changed = sync;
    for (const auto& [key, value] : s.settings) {
      changed.set(key, value);
    }
    if (takes_game(factory, changed, options, files) == Takes::Yes) {
      return FittedGame{std::move(changed), std::string(s.label)};
    }
  }
  const auto* models = model_field(factory);
  const auto model = models != nullptr ? sync.get_string(models->key) : std::string{};
  for (const auto& field : factory.sync_schema().fields()) {
    if (&field == models || !field.available_on(model)) {
      continue;
    }
    std::vector<std::pair<emu::SettingValue, std::string>> values;
    if (field.type == emu::SettingType::Bool) {
      const bool on = !sync.get_bool(field.key);
      values.emplace_back(on, on ? "on" : "off");
    } else if (field.type == emu::SettingType::Enum) {
      for (const auto& option : field.options) {
        if (option.value != sync.get_string(field.key) && field.option_available(option.value, model)) {
          values.emplace_back(option.value, option.label);
        }
      }
    }
    for (auto& [value, label] : values) {
      auto changed = sync;
      changed.set(field.key, std::move(value));
      if (takes_game(factory, changed, options, files) == Takes::Yes) {
        return FittedGame{std::move(changed), field.label + ": " + label};
      }
    }
  }
  for (const auto& preset : factory.presets()) {
    auto changed = sync;
    if (apply_preset(factory, changed, preset.id) && takes_game(factory, changed, options, files) == Takes::Yes) {
      return FittedGame{std::move(changed), preset.label};
    }
  }
  return std::nullopt;
}

emu::SettingsValues game_settings(const Config& config, const emu::CoreFactory& factory,
                                  const Recognised::Machine& machine, const std::optional<ShelfChoice>& choice) {
  if (choice && choice->core == factory.info().id) {
    try {
      return emu::SettingsValues::from_json(factory.sync_schema(), choice->sync_settings);
    } catch (const std::exception&) {
      // chosen with a version whose settings were different: as if never chosen
    }
  }
  auto sync = load_sync_settings(config, factory);
  if (!machine.preset.empty()) {
    apply_preset(factory, sync, machine.preset);
  }
  return sync;
}

namespace {

// A cartridge that a machine's tapes or disks can't start without. The core declares it as optional firmware.
struct Companion {
  std::string_view core, slot; // the slot the game goes in
  std::string_view into;       // the cartridge's own
  std::vector<std::pair<std::string_view, std::string_view>> parts; // firmware id, and the name it goes in under
  std::string_view label;
  bool (*wanted)(Session&, const std::filesystem::path&);
};

// A program file goes in at 300 baud, and TOSEC's names give a recording's speed. Without one it is AstroBASIC's 2000.
bool bally_basic_tape(Session& session, const std::filesystem::path& file) {
  const auto* bay = session.core().service<emu::MediaBay>();
  const auto slot = media_slot_for(file, *bay);
  const auto read = slot ? read_media_files(file, *bay, *slot) : std::vector<MediaFile>{};
  if (read.empty()) {
    return false;
  }
  std::string name = read.front().name;
  std::ranges::transform(name, name.begin(),
                         [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c; });
  return name.ends_with(".prg") || name.find("300 baud") != std::string::npos;
}

// Whether a P2000 disk's first sector starts with one of these: Disk BASIC's system or a file's name in its directory,
// CP/M's loader, or the UCSD p-System's.
bool p2000_disk_starts(Session& session, const std::filesystem::path& file,
                       std::initializer_list<std::string_view> texts) {
  const auto* bay = session.core().service<emu::MediaBay>();
  const auto slot = media_slot_for(file, *bay);
  const auto read = slot ? read_media_files(file, *bay, *slot) : std::vector<MediaFile>{};
  if (read.empty()) {
    return false;
  }
  std::vector<std::uint8_t> first = read.front().data;
  constexpr std::size_t kSector = 256;
  if (first.size() % (16 * kSector) != 0) { // a dump of the disk
    try {
      const auto track = devices::load_disk_image(first).track(0, 0);
      devices::WeakBitRng random;
      first.clear();
      if (track) {
        for (const auto& sector : devices::mfm_format::decode_sectors(*track, random)) {
          if (sector.r == 1) {
            first = sector.data;
          }
        }
      }
    } catch (const devices::DiskFormatError&) {
      return false;
    }
  }
  return std::ranges::any_of(texts, [&](std::string_view text) {
    return first.size() >= text.size() &&
           std::equal(text.begin(), text.end(), first.begin(),
                      [](char a, std::uint8_t b) { return static_cast<std::uint8_t>(a) == b; });
  });
}

// What the first BASIC program on a Sord M5's tape says it is (20 BASIC-I, 60 BASIC-G, 80 and more BASIC-F), or 0 when it
// has none or is a recording. Machine code says less than 20. A zipped tape side has a file for each program.
int m5_tape_type(Session& session, const std::filesystem::path& file) {
  constexpr std::string_view kMark = "SORDM5";
  constexpr std::size_t kType = 0x12;
  const auto* bay = session.core().service<emu::MediaBay>();
  const auto slot = media_slot_for(file, *bay);
  const auto read = slot ? read_media_files(file, *bay, *slot) : std::vector<MediaFile>{};
  for (const auto& program : read) {
    if (program.data.size() > kType && std::equal(kMark.begin(), kMark.end(), program.data.begin()) &&
        program.data[kType] >= 0x20) {
      return program.data[kType];
    }
  }
  return 0;
}

// Whether an ExelDOS disk has programs in BASIC, which want the cartridge.
bool exeldos_basic(Session& session, const std::filesystem::path& file) {
  const auto* bay = session.core().service<emu::MediaBay>();
  const auto slot = media_slot_for(file, *bay);
  const auto read = slot ? read_media_files(file, *bay, *slot) : std::vector<MediaFile>{};
  return !read.empty() && std::ranges::any_of(devices::exeldos_files(devices::exeldos_sectors(read.front().data)),
                                              [](const auto& on) { return on.extension == "BAS"; });
}

const std::vector<Companion>& companions() {
  static const std::vector<Companion> kCompanions{
      {"m5",
       "tape",
       "cart",
       {{"m5.basic_g", "BASIC-G.bin"}},
       "BASIC-G",
       [](Session& session, const std::filesystem::path& file) { return m5_tape_type(session, file) == 0x60; }},
      {"m5",
       "tape",
       "cart",
       {{"m5.basic_f", "BASIC-F.bin"}},
       "BASIC-F",
       [](Session& session, const std::filesystem::path& file) { return m5_tape_type(session, file) >= 0x80; }},
      {"m5",
       "tape",
       "cart",
       {{"m5.basic_i", "BASIC-I.bin"}},
       "BASIC-I",
       [](Session& session, const std::filesystem::path& file) {
         const int type = m5_tape_type(session, file);
         return type != 0x60 && type < 0x80;
       }},
      {"m5", "disk", "cart", {{"m5.basic_f", "BASIC-F.bin"}}, "BASIC-F", nullptr},
      // a machine-code tape loads from the monitor, as it does without a ROM-PAC
      {"sorcerer",
       "tape",
       "rom",
       {{"sorcerer.basic", "Standard BASIC.rom"}},
       "Standard BASIC",
       [](Session& session, const std::filesystem::path& file) {
         const auto* bay = session.core().service<emu::MediaBay>();
         const auto slot = media_slot_for(file, *bay);
         const auto read = slot ? read_media_files(file, *bay, *slot) : std::vector<MediaFile>{};
         const auto tape = read.empty() ? decltype(devices::sorcerer_tape_files({})){}
                                        : devices::sorcerer_tape_files(read.front().data);
         return !tape.empty() && tape.front().basic();
       }},
      {"ti99",
       "dsk1",
       "cart",
       {{"ti99.xb_c", "Extended BASIC.c"}, {"ti99.xb_d", "Extended BASIC.d"}, {"ti99.xb_g", "Extended BASIC.g"}},
       "TI Extended BASIC",
       nullptr},
      {"exl100",
       "tape",
       "cart",
       {{"exl100.basic", "ExelBASIC.bin"}},
       "ExelBASIC",
       [](Session& session, const std::filesystem::path&) {
         return session.sync_settings().get_string("model") == "EXL100"; // the Exeltel has none
       }},
      {"exl100", "disk1", "cart", {{"exl100.basic", "ExelBASIC.bin"}}, "ExelBASIC", exeldos_basic},
      {"exl100",
       "cram",
       "cart",
       {{"exl100.basic", "ExelBASIC.bin"}},
       "ExelBASIC",
       [](Session& session, const std::filesystem::path& file) {
         const auto* bay = session.core().service<emu::MediaBay>();
         const auto slot = media_slot_for(file, *bay);
         const auto read = slot ? read_media_files(file, *bay, *slot) : std::vector<MediaFile>{};
         return !read.empty() && devices::exelmemoire_wants_basic(read.front().data);
       }},
      {"astrocade",
       "tape",
       "cartridge",
       {{"astrocade.bally_basic", "Bally BASIC.bin"}},
       "Bally BASIC",
       bally_basic_tape},
      {"astrocade", "tape", "cartridge", {{"astrocade.astrobasic", "AstroBASIC.bin"}}, "AstroBASIC", nullptr},
      {"p2000t",
       "disk1",
       "cartridge",
       {{"p2000t.cpm", "Philips CP/M.bin"}},
       "Philips CP/M",
       [](Session& session, const std::filesystem::path& file) {
         return p2000_disk_starts(session, file, {std::string_view("\xC3\x80\x36", 3)});
       }},
      {"p2000t",
       "disk1",
       "cartridge",
       {{"p2000t.pascal", "UCSD Pascal.bin"}},
       "UCSD Pascal",
       [](Session& session, const std::filesystem::path& file) {
         return p2000_disk_starts(session, file, {std::string_view("\0\0\xC3\x0D\x81", 5)});
       }},
      {"p2000t", "disk1", "cartridge", {{"p2000t.disk_basic", "Disk BASIC.bin"}}, "Disk BASIC", nullptr},
  };
  return kCompanions;
}

// Puts in the cartridge that the game in `slot` needs: its label, or nothing.
std::string insert_companion(Session& session, std::size_t slot, const std::filesystem::path& file) {
  const auto* bay = session.core().service<emu::MediaBay>();
  const auto slots = bay->slots();
  for (const auto& c : companions()) {
    if (c.core != session.factory().info().id || c.slot != slots[slot].id || !session.options().firmware ||
        (c.wanted != nullptr && !c.wanted(session, file))) {
      continue;
    }
    const auto it = std::ranges::find(slots, c.into, &emu::MediaSlot::id);
    if (it == slots.end() || bay->current(static_cast<std::size_t>(it - slots.begin()))) {
      return {};
    }
    std::vector<std::pair<std::string_view, std::vector<std::uint8_t>>> parts;
    for (const auto& [id, name] : c.parts) {
      auto data = session.options().firmware(id);
      if (!data) {
        return {};
      }
      parts.emplace_back(name, std::move(*data));
    }
    for (auto& [name, data] : parts) {
      session.insert_media(static_cast<std::size_t>(it - slots.begin()), std::move(data), std::string(name));
    }
    return std::string(c.label);
  }
  return {};
}

} // namespace

MediaSetResult insert_game(Session& session, std::span<const std::filesystem::path> files) {
  const auto* bay = session.core().service<emu::MediaBay>();
  const auto slot = bay != nullptr && !files.empty() ? media_slot_for(files.front(), *bay) : std::nullopt;
  if (!slot) {
    throw std::runtime_error("this machine has nowhere to put " +
                             (files.empty() ? "it" : files.front().filename().string()));
  }
  const auto companion = insert_companion(session, *slot, files.front()); // first: a cartridge restarts the machine
  auto result = load_media_set(session, *slot, files, false);
  result.companion = companion;
  return result;
}

std::string game_loading(Session& session, std::span<const std::filesystem::path> files) {
  const auto* bay = session.core().service<emu::MediaBay>();
  const auto slot = bay != nullptr && !files.empty() ? media_slot_for(files.front(), *bay) : std::nullopt;
  if (!slot) {
    return {};
  }
  try {
    const auto read = read_media_files(files.front(), *bay, *slot);
    return read.empty() ? std::string{}
                        : loading_script(session.factory(), session.sync_settings(), read.front().name, read.front().data);
  } catch (const std::exception&) {
    return {}; // inserting it said why
  }
}

} // namespace vitrine::host
