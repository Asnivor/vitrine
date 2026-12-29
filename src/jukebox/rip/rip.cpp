// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "jukebox/rip/rip.h"

#include "cores/registry.h"
#include "common/archive_reader.h"
#include "host/state/codec.h"
#include "devices/storage/floppy/media/mfm_format.h"
#include "devices/storage/floppy/formats/disk_formats.h"
#include "host/media/media_files.h"

#include <algorithm>
#include <span>
#include <fstream>
#include <iterator>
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

RipResult rip_media_set(const std::vector<std::filesystem::path>& files, const RipOptions& options,
                        const std::function<void(std::size_t, std::size_t, const std::string&)>& on_medium) {
  // the BBC Micro's media: played on a Model B, its music ripped as a VGM log
  if (!files.empty() && options.machine.empty() && is_bbc_path(files.front())) {
    if (on_medium) {
      on_medium(0, 1, files.front().filename().string());
    }
    return rip_vgm("bbcmicro", files.front(), options);
  }
  // the MTX's tapes and programs: played on an MTX512, its music ripped as a VGM log
  if (!files.empty() && options.machine.empty() && is_mtx_path(files.front())) {
    if (on_medium) {
      on_medium(0, 1, files.front().filename().string());
    }
    return rip_vgm("mtx", files.front(), options);
  }
  // the CPC's media (its discs are the +3's formats): played on a CPC, its music ripped as a VGM log
  if (!files.empty() && options.machine.empty() && is_cpc_path(files.front())) {
    if (on_medium) {
      on_medium(0, 1, files.front().filename().string());
    }
    return rip_vgm("amstradcpc", files.front(), options);
  }
  // Every medium in the set: a zip's tapes or disks each on their own.
  std::vector<NamedMedium> media;
  for (const auto& file : files) {
    if (!host::is_archive(file)) {
      const auto bytes = host::read_media_path(file.string());
      if (!bytes) {
        throw std::runtime_error("could not read " + file.string());
      }
      const auto u = file.filename().u8string();
      media.push_back({std::string(u.begin(), u.end()), *bytes});
      continue;
    }
    std::optional<std::vector<host::MediaFile>> found;
    for (const auto* m : {"ZXSpectrum128", "ZXSpectrum128Plus3", "Pentagon128"}) {
      auto session = make_spectrum(options.machine.empty() ? m : options.machine, options);
      auto* bay = session->core().service<emu::MediaBay>();
      if (const auto slot = host::media_slot_for(file, *bay)) {
        found = host::read_media_files(file, *bay, *slot);
        break;
      }
    }
    if (!found) {
      throw std::runtime_error(file.filename().string() + ": no tape, disk or snapshot the Spectrum takes");
    }
    for (auto& f : *found) {
      media.push_back({std::move(f.name), std::move(f.data)});
    }
  }
  return rip_images(std::move(media), options, on_medium);
}

namespace {

bool is_tape(const std::string& name) {
  const auto ext = lower_extension(name);
  return ext == ".tzx" || ext == ".tap" || ext == ".pzx" || ext == ".csw" || ext == ".wav" || ext == ".cdt";
}

// A game across several tape sides, played as it would be: the sides in the deck's queue, each turned
// over to the next once it has run out (and the loader picks it up). Side B's levels only load like
// this, after side A has.
RipResult rip_tape_sides(std::vector<NamedMedium> sides, const RipOptions& options) {
  const auto machine = machine_for(options, ".tzx");
  auto session = make_spectrum(machine, options);
  auto* bay = session->core().service<emu::MediaBay>();
  const auto slot = host::media_slot_for(sides.front().name, *bay);
  if (!slot) {
    throw std::runtime_error(sides.front().name + ": not a tape the Spectrum takes");
  }
  session->insert_media(*slot, std::move(sides.front().data), sides.front().name);
  for (std::size_t i = 1; i < sides.size(); ++i) {
    session->add_media(*slot, std::move(sides[i].data), sides[i].name);
  }
  return run_rip(*session, *slot, machine, options);
}

} // namespace

RipResult rip_images(std::vector<NamedMedium> media, const RipOptions& options,
                     const std::function<void(std::size_t, std::size_t, const std::string&)>& on_medium) {
  if (!media.empty() && options.machine.empty() && is_bbc_medium(media.front().name)) {
    if (on_medium) {
      on_medium(0, 1, media.front().name);
    }
    return rip_vgm_images("bbcmicro", std::move(media), options);
  }
  if (!media.empty() && options.machine.empty() && is_mtx_medium(media.front().name)) {
    if (on_medium) {
      on_medium(0, 1, media.front().name);
    }
    return rip_vgm_images("mtx", std::move(media), options);
  }
  if (!media.empty() && (options.machine.empty() || options.machine.starts_with("CPC") || options.machine == "GX4000") &&
      is_cpc_medium(media.front().name, media.front().data)) {
    if (on_medium) {
      on_medium(0, 1, media.front().name);
    }
    auto o = options;
    if (!o.machine.starts_with("CPC")) {
      o.machine.clear();
    }
    return rip_vgm_images("amstradcpc", std::move(media), o);
  }
  RipResult all;
  // A set of tape sides is played through in one machine first (side B's levels load only after
  // side A); then every side but the first on its own, for sides with a loader of their own (a 128K
  // version). The same tune found twice is dropped at the end.
  const bool sides = media.size() > 1 && std::all_of(media.begin(), media.end(), [](const NamedMedium& m) { return is_tape(m.name); });
  const std::size_t runs = sides ? media.size() : media.size();
  if (sides) {
    if (on_medium) {
      on_medium(0, runs, media.front().name + " and the next side" + (media.size() > 2 ? "s" : ""));
    }
    auto chained = rip_tape_sides(media, options);
    all.machine = chained.machine;
    all.frames += chained.frames;
    for (auto& t : chained.tunes) {
      t.source = "all sides";
      all.tunes.push_back(std::move(t));
    }
  }
  for (std::size_t i = sides ? 1 : 0; i < media.size(); ++i) {
    if (options.cancel != nullptr && options.cancel->load()) {
      break;
    }
    if (on_medium) {
      on_medium(i, media.size(), media[i].name);
    }
    auto one = rip_image(media[i].name, std::move(media[i].data), options);
    if (all.machine.empty()) {
      all.machine = one.machine;
    }
    all.frames += one.frames;
    for (auto& t : one.tunes) {
      t.source = media[i].name;
      all.tunes.push_back(std::move(t));
    }
  }
  remove_duplicates(all.tunes);
  return all;
}

const std::vector<std::string>& scannable_extensions() {
  static const std::vector<std::string> kExtensions = {"tzx", "tap", "pzx", "csw", "wav", "cdt", "dsk", "trd", "scl",
                                                       "udi", "fdi", "ipf", "scp", "hfe", "raw", "ctr", "sna", "z80",
                                                       "szx", "zip", "7z",  "rar", "cpr", "ssd", "dsd", "uef", "d64", "g64", "d71", "g71",
                                                       "d81", "nib", "nbz", "p64", "prg", "p00", "t64", "crt"};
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
  // a tape that has run out, with another side behind it in the queue, is turned over to that side
  auto* deck = session.core().service<emu::TapeDeckStatus>();
  std::uint32_t tape_ended = 0;

  AyRipper ripper(session);
  std::unique_ptr<VgmRecorder> vgm;
  if (options.vgm) {
    vgm = std::make_unique<VgmRecorder>(session);
  }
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
    if (vgm) {
      vgm->frame_done();
    }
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
  // Frames while the tape plays don't count against max_frames: a long loader (Midnight Resistance's
  // runs eight minutes at the tape's speed) would use them all up. Up to a limit, for a tape that
  // never stops.
  std::uint64_t loading = 0;
  constexpr std::uint64_t kMaxLoading = 50 * 60 * 15;
  while (result.frames < options.max_frames + loading) {
    if (options.cancel != nullptr && options.cancel->load()) {
      break;
    }
    run(idle);
    if (deck != nullptr && deck->media_slot() == slot && deck->playing() && loading < kMaxLoading) {
      ++loading;
    }
    if (deck != nullptr && deck->media_slot() == slot && deck->loaded() && !deck->playing() &&
        deck->current_block() >= static_cast<int>(deck->blocks().size()) - 1) {
      const auto in = bay->current(slot);
      if (in && *in + 1 < bay->queue(slot).size() && ++tape_ended == 100) {
        session.select_media(slot, *in + 1);  // two seconds after it ended: the next side
        tape_ended = 0;
      }
    } else {
      tape_ended = 0;
    }
    if (options.on_frames && result.frames % 25 == 0) {
      options.on_frames(result.frames, ripper.tunes().size());
    }
    if (ripper.counts().music_frames != music_seen) {
      music_seen = ripper.counts().music_frames;
      quiet_since = result.frames;
    } else if (result.frames - quiet_since >= 300 && (deck == nullptr || !deck->playing())) {
      const auto in = input_for(nudges[nudge++ % nudges.size()]);
      for (int i = 0; i < 4; ++i) {
        run(in);
      }
      quiet_since = result.frames;
    }
    const auto& tunes = ripper.tunes();
    if (!vgm && options.stop_after != 0 && tunes.size() >= options.stop_after &&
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
  if (vgm) {
    result.vgm = vgm->rip(options.vgm_tag);
  }
  return result;
}

} // namespace

bool is_cpc_medium(const std::string& name, std::span<const std::uint8_t> bytes) {
  const auto ext = lower_extension(name);
  if (ext == ".cdt" || ext == ".cpr") {
    return true;
  }
  if (ext == ".sna") {  // the CPC's snapshots carry a signature; the Spectrum's .sna has none
    return bytes.size() >= 8 && std::equal(bytes.begin(), bytes.begin() + 8, "MV - SNA");
  }
  if (ext != ".dsk" && ext != ".ipf" && ext != ".scp" && ext != ".hfe" && ext != ".raw" && ext != ".ctr" &&
      ext != ".udi" && ext != ".fdi" && ext != ".edsk") {
    return false;
  }
  // a disc's first track: the CPC's formats number their sectors &C1-&C9 (data) or &41-&49 (system);
  // the +3's own, 1-9
  try {
    const auto disk = devices::load_disk_image(bytes);
    for (int c = 0; c < std::min(disk.cylinders(), 3); ++c) {
      const auto track = disk.track(c, 0);
      if (!track) {
        continue;
      }
      devices::WeakBitRng rng(0);
      const auto sectors = devices::mfm_format::decode_sectors(*track, rng);
      int cpc = 0, plus3 = 0;
      for (const auto& s : sectors) {
        if ((s.r >= 0xC1 && s.r <= 0xC9) || (s.r >= 0x41 && s.r <= 0x49)) {
          ++cpc;
        } else if (s.r >= 1 && s.r <= 9) {
          ++plus3;
        }
      }
      if (cpc + plus3 > 0) {
        return cpc > plus3;
      }
    }
  } catch (const std::exception&) {
  }
  return false;
}

bool is_cpc_path(const std::filesystem::path& file) {
  std::ifstream in(file, std::ios::binary);
  const std::vector<std::uint8_t> bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
  const auto u8 = file.filename().u8string();
  const std::string name(u8.begin(), u8.end());
  if (!host::is_archive(file)) {
    return is_cpc_medium(name, bytes);
  }
  try {
    const ArchiveReader zip(std::as_bytes(std::span(bytes)), name);
    for (const auto& entry : zip.names()) {
      if (const auto data = zip.read(entry); data && is_cpc_medium(entry, std::span(reinterpret_cast<const std::uint8_t*>(data->data()), data->size()))) {
        return true;
      }
    }
  } catch (const std::exception&) {
  }
  return false;
}

bool is_mtx_medium(const std::string& name) {
  const auto ext = lower_extension(name);
  return ext == ".mtx" || ext == ".run";
}

bool is_mtx_path(const std::filesystem::path& file) {
  const auto u8 = file.filename().u8string();
  const std::string name(u8.begin(), u8.end());
  if (!host::is_archive(file)) {
    return is_mtx_medium(name);
  }
  try {
    std::ifstream in(file, std::ios::binary);
    const std::vector<std::uint8_t> bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    const ArchiveReader zip(std::as_bytes(std::span(bytes)), name);
    const auto names = zip.names();
    return std::any_of(names.begin(), names.end(), [](const auto& entry) { return is_mtx_medium(entry); });
  } catch (const std::exception&) {
  }
  return false;
}

bool is_bbc_medium(const std::string& name) {
  const auto ext = lower_extension(name);
  return ext == ".ssd" || ext == ".dsd" || ext == ".uef";
}

bool is_bbc_path(const std::filesystem::path& file) {
  const auto u8 = file.filename().u8string();
  const std::string name(u8.begin(), u8.end());
  if (!host::is_archive(file)) {
    return is_bbc_medium(name);
  }
  try {
    std::ifstream in(file, std::ios::binary);
    const std::vector<std::uint8_t> bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    const ArchiveReader zip(std::as_bytes(std::span(bytes)), name);
    const auto names = zip.names();
    return std::any_of(names.begin(), names.end(), [](const auto& entry) { return is_bbc_medium(entry); });
  } catch (const std::exception&) {
  }
  return false;
}

namespace {

// The keys that type a character at the BBC Micro's BASIC, shifted where it needs it.
std::vector<std::string> bbc_keys(char c) {
  const char u = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
  switch (u) {
  case ' ': return {"Key SPACE"};
  case '"': return {"Key SHIFT", "Key 2"};
  case '*': return {"Key SHIFT", "Key Colon"};
  case '.': return {"Key Period"};
  case ':': return {"Key Colon"};
  case '\n': return {"Key RETURN"};
  default: return {std::string("Key ") + u};
  }
}

// The keys that type a character at MTX BASIC, shifted where it needs it.
std::vector<std::string> mtx_keys(char c) {
  const char u = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
  switch (u) {
  case ' ': return {"Key Space"};
  case '"': return {"Key Left Shift", "Key 2"};
  case '\n': return {"Key RET"};
  default: return {std::string("Key ") + u};
  }
}

// The keys that type a character at the CPC's BASIC (its UK keyboard), shifted where it needs it.
std::vector<std::string> cpc_keys(char c) {
  const char u = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
  switch (u) {
  case ' ': return {"Key SPACE"};
  case '"': return {"Key SHIFT", "Key 2"};
  case '|': return {"Key SHIFT", "Key @"};
  case '.': return {"Key Period"};
  case ':': return {"Key Colon"};
  case '-': return {"Key Dash"};
  case '\n': return {"Key RETURN"};
  default: return {std::string("Key ") + u};
  }
}

// What starts a CPC disc: RUN" its DISC (or DISK) program, else its first BASIC program, else its first
// binary file; with no AMSDOS files (a system disc, or a protected one), |CPM boots its first track.
std::string cpc_disc_command(host::Session& session) {
  const auto* info = session.core().service<emu::DiskInfo>();
  const auto report = info != nullptr ? info->disk_report(0) : std::nullopt;
  std::vector<std::pair<std::string, std::string>> files;  // name, extension
  if (report) {
    for (const auto& f : report->files) {
      std::string name, ext;
      const auto dot = f.name.find('.');
      for (const char ch : f.name.substr(0, dot)) {
        if (ch != ' ') {
          name.push_back(ch);
        }
      }
      if (dot != std::string::npos) {
        for (const char ch : f.name.substr(dot + 1)) {
          if (ch != ' ') {
            ext.push_back(static_cast<char>(std::toupper(static_cast<unsigned char>(ch))));
          }
        }
      }
      if (!name.empty()) {
        files.emplace_back(name, ext);
      }
    }
  }
  const auto pick = [&](auto&& pred) -> std::optional<std::string> {
    for (const auto& [n, e] : files) {
      if (pred(n, e)) {
        return n;
      }
    }
    return std::nullopt;
  };
  auto run = pick([](const std::string& n, const std::string&) {
    std::string u;
    for (const char ch : n) {
      u.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(ch))));
    }
    return u == "disc" || u == "disk";
  });
  if (!run) {
    run = pick([](const std::string&, const std::string& e) { return e == "BAS"; });
  }
  if (!run) {
    run = pick([](const std::string&, const std::string& e) { return e == "BIN" || e.empty(); });
  }
  return run ? "run\"" + *run + "\n" : std::string("|cpm\n");
}

} // namespace

namespace {

// The listening, once the medium is in: the CPC started (RUN" or |CPM), keys tried while nothing sounds,
// the chips recorded to max_frames (not counting a tape's loading), and the music ripped from the log.
RipResult run_vgm_rip(host::Session& session, const std::string& core_id, const std::string& file_name,
                      const RipOptions& options) {
  const auto* factory = &session.factory();
  const bool tape = lower_extension(file_name) == ".cdt";
  RipResult result;
  result.machine = factory->info().name;
  VgmRecorder vgm(session);
  const auto& buttons = session.controller().buttons();
  const auto idle = session.make_input();
  const auto input_for = [&](const std::vector<std::string>& names) {
    auto in = session.make_input();
    for (const auto& name : names) {
      const auto b = std::find_if(buttons.begin(), buttons.end(), [&](const auto& x) { return x.name == name; });
      if (b != buttons.end()) {
        in.set_pressed(static_cast<std::size_t>(b - buttons.begin()), true);
      }
    }
    return in;
  };
  auto run = [&](const emu::InputFrame& in) {
    session.run_frame(in, {false, false});
    vgm.frame_done();
    ++result.frames;
    if (options.on_frames && result.frames % 25 == 0) {
      options.on_frames(result.frames, 0);
    }
  };
  const bool bbc = core_id == "bbcmicro";
  const bool mtx = core_id == "mtx";
  const auto type = [&](const std::string& text) {
    for (const char c : text) {
      const auto keys = bbc ? bbc_keys(c) : mtx ? mtx_keys(c) : cpc_keys(c);
      if (keys.size() > 1) {
        // a shift a frame ahead of its key (the MTX's scan could otherwise see the key first)
        run(input_for({keys.front()}));
      }
      const auto in = input_for(keys);
      for (int i = 0; i < 4; ++i) {
        run(in);
      }
      for (int i = 0; i < 4; ++i) {
        run(idle);
      }
    }
  };
  if (core_id == "amstradcpc" && lower_extension(file_name) != ".cpr" && lower_extension(file_name) != ".sna") {
    // BASIC's Ready first, then what starts it: RUN" for a tape (and a key, for "Press PLAY then any key")
    for (int i = 0; i < 150; ++i) {
      run(idle);
    }
    if (tape) {
      type("run\"\n");
      for (int i = 0; i < 25; ++i) {
        run(idle);
      }
      type(" ");
    } else {
      type(cpc_disc_command(session));
    }
  }
  std::size_t listen_from = 0;
  if (mtx) {
    // MTX BASIC's Ready, then LOAD "" for a tape (a .RUN program goes in by itself once BASIC has started)
    for (int i = 0; i < 300; ++i) {
      run(idle);
    }
    if (lower_extension(file_name) == ".mtx") {
      type("LOAD \"\"\n");
    }
    listen_from = static_cast<std::size_t>(result.frames);
  }
  if (bbc) {
    // BASIC's prompt, then a tape CHAINed from *TAPE, or a disc booted with SHIFT+BREAK; the music is
    // looked for after that (the power-on beep and BREAK's aren't it)
    for (int i = 0; i < 100; ++i) {
      run(idle);
    }
    const auto ext = lower_extension(file_name);
    if (ext == ".uef") {
      type("*TAPE\n");
      type("CHAIN\"\"\n");
    } else {
      const auto boot = input_for({"Key SHIFT", "Key BREAK"});
      for (int i = 0; i < 5; ++i) {
        run(boot);
      }
      const auto shift = input_for({"Key SHIFT"});
      for (int i = 0; i < 60; ++i) {
        run(shift);
      }
    }
    listen_from = static_cast<std::size_t>(result.frames);
  }
  // nothing sounding for six seconds: a key in turn (a title waiting for one); not while a tape plays
  const auto* deck = session.core().service<emu::TapeDeckStatus>();
  const std::vector<std::string> nudges = {"Key Space", "Key Return", "Key 1", "Key 0", "Key SPACE", "Key RETURN"};
  std::size_t nudge = 0;
  std::uint64_t quiet_since = result.frames, loading = 0;
  constexpr std::uint64_t kMaxLoading = 50 * 60 * 15;
  while (result.frames < options.max_frames + loading) {
    if (options.cancel != nullptr && options.cancel->load()) {
      break;
    }
    run(idle);
    const bool playing = deck != nullptr && deck->playing();
    if (playing && loading < kMaxLoading) {
      ++loading;  // (a tape's loading doesn't count against the time to listen)
    }
    if (vgm.audible() || playing) {
      quiet_since = result.frames;
    } else if (result.frames - quiet_since >= 300) {
      std::vector<std::string> key;
      for (std::size_t tries = 0; tries < nudges.size() && key.empty(); ++tries) {
        const auto& name = nudges[nudge++ % nudges.size()];
        if (std::any_of(buttons.begin(), buttons.end(), [&](const auto& x) { return x.name == name; })) {
          key = {name};
        }
      }
      const auto in = input_for(key);
      for (int i = 0; i < 4; ++i) {
        run(in);
      }
      quiet_since = result.frames;
    }
  }
  result.vgm = vgm.rip(options.vgm_tag, 250, listen_from);
  return result;
}

} // namespace

RipResult rip_vgm(const std::string& core_id, const std::filesystem::path& file, const RipOptions& options) {
  if (core_id == "zxspectrum") {
    auto o = options;
    o.vgm = true;
    return rip_media(file, o);
  }
  const auto* factory = cores::find_core(core_id);
  if (factory == nullptr) {
    throw std::runtime_error("unknown core '" + core_id + "'");
  }
  const auto u8 = file.filename().u8string();
  const std::string file_name(u8.begin(), u8.end());
  const bool tape = lower_extension(file_name) == ".cdt";
  emu::SettingsValues sync(factory->sync_schema());
  if (core_id == "mtx") {
    sync.set("flash_load", true);  // (the ROM's LOAD at once: the music, not the loading, is what is wanted)
  }
  if (core_id == "amstradcpc") {
    // a tape on the 464 (its own deck), a disc on the 6128, a cartridge on the GX4000
    const bool cart = lower_extension(file_name) == ".cpr";
    sync.set("machine", options.machine.empty() ? std::string(cart ? "GX4000" : tape ? "CPC464" : "CPC6128") : options.machine);
  }
  host::Session session(*factory, sync, emu::SettingsValues(factory->settings_schema()), options.session);
  auto* bay = session.core().service<emu::MediaBay>();
  const auto slot = bay != nullptr ? host::media_slot_for(file, *bay) : std::nullopt;
  if (!slot) {
    throw std::runtime_error(file.filename().string() + ": not a medium the " + factory->info().name + " takes");
  }
  bool first = true;
  for (auto& f : host::read_media_files(file, *bay, *slot)) {
    if (first) {
      session.insert_media(*slot, std::move(f.data), std::move(f.name), std::move(f.path));
      first = false;
    } else {
      session.add_media(*slot, std::move(f.data), std::move(f.name), std::move(f.path));
    }
  }
  return run_vgm_rip(session, core_id, file_name, options);
}

RipResult rip_vgm_images(const std::string& core_id, std::vector<NamedMedium> media, const RipOptions& options) {
  const auto* factory = cores::find_core(core_id);
  if (factory == nullptr || media.empty()) {
    throw std::runtime_error("unknown core '" + core_id + "'");
  }
  const bool tape = lower_extension(media.front().name) == ".cdt";
  emu::SettingsValues sync(factory->sync_schema());
  if (core_id == "mtx") {
    sync.set("flash_load", true);
  }
  if (core_id == "amstradcpc") {
    const bool cart = lower_extension(media.front().name) == ".cpr";
    sync.set("machine", options.machine.empty() ? std::string(cart ? "GX4000" : tape ? "CPC464" : "CPC6128") : options.machine);
  }
  host::Session session(*factory, sync, emu::SettingsValues(factory->settings_schema()), options.session);
  auto* bay = session.core().service<emu::MediaBay>();
  const auto slot = bay != nullptr ? host::media_slot_for(media.front().name, *bay) : std::nullopt;
  if (!slot) {
    throw std::runtime_error(media.front().name + ": not a medium the " + factory->info().name + " takes");
  }
  const auto first_name = media.front().name;
  for (std::size_t i = 0; i < media.size(); ++i) {
    if (i == 0) {
      session.insert_media(*slot, std::move(media[i].data), media[i].name);
    } else {
      session.add_media(*slot, std::move(media[i].data), media[i].name);
    }
  }
  return run_vgm_rip(session, core_id, first_name, options);
}

} // namespace vitrine::jukebox
