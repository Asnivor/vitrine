// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "jukebox/rip/rip.h"

#include "cores/registry.h"
#include "host/media/media_files.h"

#include <algorithm>
#include <fstream>
#include <string_view>
#include <cctype>
#include <stdexcept>

namespace vitrine::jukebox {

namespace {

std::string lower_extension(const std::filesystem::path& p) {
  auto e = p.extension().string();
  std::transform(e.begin(), e.end(), e.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return e;
}

// Keys held for a few frames, after a wait: how the machine is got going.
struct Press {
  int wait;                        // frames before
  std::vector<std::string> keys;   // held together
};

// The keys that type `text` (capitals with Caps Shift, " with Symbol Shift and P), after `wait`.
void type_text(std::vector<Press>& out, const std::string& text, int wait = 16) {
  for (const char c : text) {
    if (c >= 'A' && c <= 'Z') {
      out.push_back({wait, {"Key Caps Shift", std::string("Key ") + c}});
    } else if (c >= 'a' && c <= 'z') {
      out.push_back({wait, {std::string("Key ") + static_cast<char>(c - 'a' + 'A')}});
    } else if (c >= '0' && c <= '9') {
      out.push_back({wait, {std::string("Key ") + c}});
    } else if (c == ' ') {
      out.push_back({wait, {"Key Space"}});
    } else if (c == '"') {
      out.push_back({wait, {"Key Symbol Shift", "Key P"}});
    }
    wait = 16;
  }
}

// What the machine needs typed to start the medium. `trdos_program`: the TR-DOS disk's program to RUN
// (empty: "boot", which plain RUN starts).
std::vector<Press> start_sequence(const std::string& machine, const std::string& trdos_program) {
  if (machine == "ZXSpectrum16" || machine == "ZXSpectrum48") {
    return {{120, {"Key J"}}, {16, {"Key Symbol Shift", "Key P"}}, {16, {"Key Symbol Shift", "Key P"}}, {16, {"Key Return"}}};
  }
  if (machine == "Pentagon128" || machine == "Scorpion256") {
    // the menu's last item is TR-DOS (Up wraps to it); then RUN (R, in TR-DOS's keyword mode)
    std::vector<Press> keys = {{150, {"Key Up Cursor"}}, {16, {"Key Return"}}, {150, {"Key R"}}};
    if (!trdos_program.empty()) {
      type_text(keys, "\"" + trdos_program + "\"");
    }
    keys.push_back({16, {"Key Return"}});
    return keys;
  }
  return {{150, {"Key Return"}}};  // the 128 menu's Tape Loader, the +3's Loader
}

// The program a TR-DOS disk starts with: none if it has "boot" (RUN finds it), else its first BASIC
// program's name.
std::string trdos_program(host::Session& session) {
  auto* info = session.core().service<emu::DiskInfo>();
  const auto report = info != nullptr ? info->disk_report(0) : std::nullopt;
  if (!report) {
    return {};
  }
  std::string first;
  for (const auto& f : report->files) {
    if (!f.detail.starts_with("BASIC")) {
      continue;
    }
    auto name = f.name.substr(0, f.name.find('<'));
    while (!name.empty() && name.back() == ' ') {
      name.pop_back();
    }
    std::string lower = name;
    std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    if (lower == "boot") {
      return {};
    }
    if (first.empty()) {
      first = name;
    }
  }
  return first;
}

} // namespace

namespace {

// The machine for a medium: a +3 disk on the +3, a TR-DOS disk (and the Russian UDI and FDI images) on
// the Pentagon, the rest on the 128, which has the AY.
std::string machine_for(const RipOptions& options, const std::string& ext) {
  if (!options.machine.empty()) {
    return options.machine;
  }
  if (ext == ".dsk" || ext == ".ipf" || ext == ".scp" || ext == ".hfe" || ext == ".raw" || ext == ".ctr") {
    return "ZXSpectrum128Plus3";
  }
  if (ext == ".trd" || ext == ".scl" || ext == ".udi" || ext == ".fdi") {
    return "Pentagon128";
  }
  return "ZXSpectrum128";
}

std::unique_ptr<host::Session> make_spectrum(const std::string& machine, const RipOptions& options) {
  const auto* factory = cores::find_core("zxspectrum");
  if (factory == nullptr) {
    throw std::runtime_error("no ZX Spectrum core");
  }
  emu::SettingsValues sync(factory->sync_schema());
  sync.set("machine", machine);
  if (factory->sync_schema().find("flash_load") != nullptr) {
    sync.set("flash_load", true);  // standard ROM blocks load at once
  }
  sync.set("joystick1", std::string("NULL"));
  return std::make_unique<host::Session>(*factory, sync, emu::SettingsValues(factory->settings_schema()), options.session);
}

RipResult run_rip(host::Session& session, std::size_t slot, const std::string& machine, const RipOptions& options);

// A file name both Windows and Linux take.
std::string safe_name(const std::string& game) {
  std::string out;
  for (const char c : game) {
    const bool bad = static_cast<unsigned char>(c) < 32 || std::string_view("<>:\"/\\|?*").find(c) != std::string_view::npos;
    out.push_back(bad ? '_' : c);
  }
  return out.empty() ? std::string("rip") : out;
}

} // namespace

RipResult rip_media(const std::filesystem::path& file, const RipOptions& options) {
  // A zip is tried on each kind of Spectrum until one takes what is in it.
  std::vector<std::string> machines = {machine_for(options, lower_extension(file))};
  if (options.machine.empty() && host::is_archive(file)) {
    machines = {"ZXSpectrum128", "ZXSpectrum128Plus3", "Pentagon128"};
  }
  std::unique_ptr<host::Session> session;
  std::optional<std::size_t> slot;
  std::string machine;
  for (const auto& m : machines) {
    session = make_spectrum(m, options);
    slot = host::media_slot_for(file, *session->core().service<emu::MediaBay>());
    if (slot) {
      machine = m;
      break;
    }
  }
  if (!slot) {
    throw std::runtime_error(file.filename().string() + ": no tape, disk or snapshot the Spectrum takes");
  }
  auto* bay = session->core().service<emu::MediaBay>();
  bool first = true;
  for (auto& f : host::read_media_files(file, *bay, *slot)) {
    if (first) {
      session->insert_media(*slot, std::move(f.data), std::move(f.name), std::move(f.path));
      first = false;
    } else {
      session->add_media(*slot, std::move(f.data), std::move(f.name), std::move(f.path));
    }
  }
  return run_rip(*session, *slot, machine, options);
}

RipResult rip_image(const std::string& name, std::vector<std::uint8_t> image, const RipOptions& options) {
  const auto machine = machine_for(options, lower_extension(name));
  auto session = make_spectrum(machine, options);
  auto* bay = session->core().service<emu::MediaBay>();
  const auto slot = host::media_slot_for(name, *bay);
  if (!slot) {
    throw std::runtime_error(name + ": not a tape, disk or snapshot the Spectrum takes");
  }
  session->insert_media(*slot, std::move(image), name);
  return run_rip(*session, *slot, machine, options);
}

const std::vector<std::string>& scannable_extensions() {
  static const std::vector<std::string> kExtensions = {"tzx", "tap", "pzx", "csw", "wav", "cdt", "dsk", "trd", "scl",
                                                       "udi", "fdi", "ipf", "scp", "hfe", "raw", "ctr", "sna", "z80",
                                                       "szx", "zip"};
  return kExtensions;
}

std::optional<std::filesystem::path> export_tunes(const RipResult& result, const std::string& game,
                                                  const std::filesystem::path& dir, std::string* why) {
  std::vector<RippedTune> tunes;
  for (const auto& t : result.tunes) {
    if (can_export(t)) {
      tunes.push_back(t);
    }
  }
  if (tunes.empty()) {
    if (why != nullptr) {
      *why = result.tunes.empty()
                 ? "no music was heard from the AY in " + std::to_string(result.frames / 50) + " seconds"
                 : "the music found can't be an .ay file (it uses several 128K banks, or didn't play back the same)";
    }
    return std::nullopt;
  }
  auto bytes = cores::ay::write(to_file(tunes, game), why);
  if (!bytes) {
    return std::nullopt;
  }
  std::filesystem::create_directories(dir);
  const auto stem = safe_name(game);
  const auto path = dir / std::filesystem::path(std::u8string(stem.begin(), stem.end()) + u8".ay");
  std::ofstream out(path, std::ios::binary);
  out.write(reinterpret_cast<const char*>(bytes->data()), static_cast<std::streamsize>(bytes->size()));
  if (!out) {
    if (why != nullptr) {
      *why = "could not write " + path.string();
    }
    return std::nullopt;
  }
  return path;
}

namespace {

RipResult run_rip(host::Session& session, std::size_t slot, const std::string& machine, const RipOptions& options) {
  RipResult result;
  result.machine = machine;
  auto* bay = session.core().service<emu::MediaBay>();
  const bool snapshot = !bay->slots()[slot].queues;

  AyRipper ripper(session);
  const auto& buttons = session.controller().buttons();
  auto input_for = [&](const std::vector<std::string>& keys) {
    auto in = session.make_input();
    for (const auto& k : keys) {
      for (std::size_t i = 0; i < buttons.size(); ++i) {
        if (buttons[i].name == k) {
          in.set_pressed(i, true);
        }
      }
    }
    return in;
  };
  const auto idle = session.make_input();
  auto run = [&](const emu::InputFrame& in) {
    session.run_frame(in, {false, false});
    ripper.frame_done();
    ++result.frames;
  };
  if (!snapshot) {
    const auto program = machine == "Pentagon128" || machine == "Scorpion256" ? trdos_program(session) : std::string();
    for (const auto& p : start_sequence(result.machine, program)) {
      for (int i = 0; i < p.wait; ++i) {
        run(idle);
      }
      const auto in = input_for(p.keys);
      for (int i = 0; i < 8; ++i) {  // held long enough for TR-DOS's keyboard too
        run(in);
      }
    }
  }
  // A game waiting at "press any key" (or SPACE, or a menu's 1) plays nothing: with no music from
  // the interrupt for six seconds, keys are tried in turn.
  const std::vector<std::vector<std::string>> nudges = {{"Key Space"}, {"Key Return"}, {"Key 1"}, {"Key 0"}};
  std::size_t nudge = 0;
  std::uint64_t music_seen = ripper.counts().music_frames, quiet_since = result.frames;
  while (result.frames < options.max_frames) {
    if (options.cancel != nullptr && options.cancel->load()) {
      break;
    }
    run(idle);
    if (options.on_frames && result.frames % 25 == 0) {
      options.on_frames(result.frames, ripper.tunes().size());
    }
    if (ripper.counts().music_frames != music_seen) {
      music_seen = ripper.counts().music_frames;
      quiet_since = result.frames;
    } else if (result.frames - quiet_since >= 300) {
      const auto in = input_for(nudges[nudge++ % nudges.size()]);
      for (int i = 0; i < 4; ++i) {
        run(in);
      }
      quiet_since = result.frames;
    }
    const auto& tunes = ripper.tunes();
    if (options.stop_after != 0 && tunes.size() >= options.stop_after &&
        (tunes.back().beeper || tunes.back().registers.size() >= ripper.log_frames)) {
      break;
    }
    if (options.progress && result.frames % 500 == 0) {
      const auto& c = ripper.counts();
      options.progress("frame " + std::to_string(result.frames) + ", " + std::to_string(tunes.size()) +
                       " tune(s); AY writes " + std::to_string(c.interrupt_writes) + " in interrupts, " +
                       std::to_string(c.other_writes) + " elsewhere; " + std::to_string(c.interrupts) + " interrupts");
    }
  }
  result.tunes = ripper.tunes();
  for (auto& t : result.tunes) {
    verify(t);
  }
  return result;
}

} // namespace

} // namespace vitrine::jukebox
