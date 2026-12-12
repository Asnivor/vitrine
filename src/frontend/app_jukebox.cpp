// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The jukebox's music finder in the GUI (docs/jukebox.md §5): a tape, disk or snapshot is scanned on
// a worker thread for the AY music it plays (jukebox/rip, a Spectrum of its own, never the running
// machine), and the browser shows what was found for the user to listen to, pick and save. Reached
// from the AY music player (opening a tape or disk there, or its core menu) and from a running
// Spectrum's core menu (its inserted media).

#include "frontend/app.h"

#include "common/compress.h"
#include "cores/jukebox/ay_file.h"
#include "cores/registry.h"
#include "frontend/file_dialogs.h"
#include "host/avdump/av_dump.h"
#include "jukebox/player.h"
#include "jukebox/playlist.h"
#include "jukebox/track.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <fstream>
#include <iterator>

namespace vitrine::frontend {

namespace {

std::string scan_pattern() {
  std::string pattern;
  for (const auto& e : jukebox::scannable_extensions()) {
    pattern += (pattern.empty() ? "" : ";") + e;
  }
  return pattern;
}

std::string clock(std::uint64_t frames) {
  char text[32];
  std::snprintf(text, sizeof text, "%llu:%02llu", static_cast<unsigned long long>(frames / 50 / 60),
                static_cast<unsigned long long>(frames / 50 % 60));
  return text;
}

bool exportable(const jukebox::RippedTune& t) { return jukebox::can_export(t); }

// The name tunes are saved under: the medium's, without its extension, its side ("Robocop - Side A"
// is Robocop's) or a zip's second extension ("Chronos.tzx.zip").
std::string game_name(const std::string& media) {
  auto path = std::filesystem::path(std::u8string(media.begin(), media.end()));
  auto stem_u8 = path.stem().u8string();
  std::string stem(stem_u8.begin(), stem_u8.end());
  if (const auto inner = std::filesystem::path(stem).extension().string(); !inner.empty() && inner.size() <= 4) {
    stem = std::filesystem::path(stem).stem().string();
  }
  std::string lower = stem;
  std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  for (const char* marker : {" - side ", " side ", "(side ", "_side"}) {
    if (const auto at = lower.find(marker); at != std::string::npos && at > 0) {
      stem.erase(at);
      lower.erase(at);
    }
  }
  while (!stem.empty() && (stem.back() == ' ' || stem.back() == '-' || stem.back() == '_')) {
    stem.pop_back();
  }
  return stem.empty() ? std::string(stem_u8.begin(), stem_u8.end()) : stem;
}

} // namespace

std::filesystem::path App::jukebox_dir() { return data_dir("paths/jukebox", "jukebox"); }

void App::stop_music_scan(bool wait) {
  if (!music_scan_) {
    return;
  }
  music_scan_->cancel = true;
  if (wait && music_scan_->worker.joinable()) {
    music_scan_->worker.join();
  }
}

void App::start_music_scan(std::vector<std::filesystem::path> files) {
  if (files.empty()) {
    return;
  }
  const auto u = files.front().filename().u8string();
  auto label = std::string(u.begin(), u.end());
  if (files.size() > 1) {
    label += " and " + std::to_string(files.size() - 1) + " more";
  }
  launch_music_scan(std::move(files), {}, {}, label);
}

void App::start_music_scan(std::vector<jukebox::NamedMedium> media, const std::string& machine) {
  if (media.empty()) {
    return;
  }
  auto label = media.front().name;
  if (media.size() > 1) {
    label += " and " + std::to_string(media.size() - 1) + " more";
  }
  launch_music_scan({}, std::move(media), machine, label);
}

void App::launch_music_scan(std::vector<std::filesystem::path> files, std::vector<jukebox::NamedMedium> media,
                            const std::string& machine, const std::string& label) {
  stop_music_scan(true);
  auto scan = std::make_unique<MusicScan>();
  scan->media = label;
  const auto u = files.empty() ? std::u8string() : files.front().filename().u8string();
  const auto first = !media.empty() ? media.front().name : std::string(u.begin(), u.end());
  scan->game = game_name(first);
  // The Spectrum's, the CPC's and the BBC's firmware, read here: the worker's machine takes it from this
  // copy (a CPC's or a BBC's disc or tape is played on its own machine).
  auto roms = std::make_shared<std::map<std::string, std::vector<std::uint8_t>>>();
  for (const char* id : {"zxspectrum", "amstradcpc", "bbcmicro", "c64", "mtx", "jukebox"}) {
    if (const auto* core = cores::find_core(id)) {
      for (const auto& req : core->firmware()) {
        if (auto bytes = firmware().load(req)) {
          (*roms)[req.id] = std::move(*bytes);
        }
      }
    }
  }
  jukebox::RipOptions options;
  options.machine = machine;
  options.stop_after = 0;  // every tune it plays in the time
  options.max_frames = 50 * 120;
  options.session.firmware = [roms](std::string_view id) -> std::optional<std::vector<std::uint8_t>> {
    const auto it = roms->find(std::string(id));
    return it == roms->end() ? std::nullopt : std::optional<std::vector<std::uint8_t>>(it->second);
  };
  auto* s = scan.get();
  options.cancel = &s->cancel;
  options.vgm_tag.game = scan->game;
  options.vgm_tag.notes = "Ripped by Vitrine";
  options.on_frames = [s](std::uint64_t frames, std::size_t tunes) {
    s->frames = frames;
    s->found = tunes;
  };
  // a C64's: its SID music, found the same way and ripped as PSIDs
  jukebox::SidRipOptions sid_options;
  sid_options.max_frames = 50 * 180;  // (a C64's disk can take two minutes to load: Commando's)
  sid_options.stop_after = 0;
  if (machine.starts_with("C64")) {
    sid_options.model = machine;
  }
  sid_options.session.firmware = options.session.firmware;
  sid_options.jukebox_session.firmware = options.session.firmware;
  sid_options.cancel = &s->cancel;
  sid_options.on_frames = options.on_frames;
  s->worker = std::thread([s, files = std::move(files), media = std::move(media), options, sid_options,
                           c64_machine = machine.starts_with("C64")]() mutable {
    try {
      const auto on_medium = [s](std::size_t i, std::size_t n, const std::string&) {
        s->medium = i;
        s->media_count = n;
      };
      const bool c64 = c64_machine || (options.machine.empty() &&
                                       (!media.empty() ? jukebox::is_c64_medium(media.front().name, media.front().data)
                                                       : !files.empty() && jukebox::is_c64_path(files.front())));
      if (c64) {
        s->sid = true;
        s->result.machine = "C64";
        s->sids = media.empty() ? jukebox::rip_c64_media(files.front(), sid_options)
                                : jukebox::rip_c64_images(std::move(media), sid_options, s->game);
        s->result.frames = s->frames;
      } else {
        s->result = media.empty() ? jukebox::rip_media_set(files, options, on_medium)
                                  : jukebox::rip_images(std::move(media), options, on_medium);
      }
    } catch (const std::exception& e) {
      s->error = e.what();
    }
    s->done = true;
  });
  music_scan_ = std::move(scan);
  show_music_browser();
}

void App::choose_music_scan_file() {
  // several at once: a game's tape sides or disks, scanned as one set
  dialogs_->open_many({{"Tapes, disks and snapshots", scan_pattern()}, {"All files", "*"}},
                      config_.get_string("jukebox/last_scan_dir", ""), [this](std::vector<std::filesystem::path> paths) {
                        config_.set_string("jukebox/last_scan_dir", paths.front().parent_path().string());
                        save_config();
                        start_music_scan(std::move(paths));
                      });
}

void App::update_music_scan() {
  auto* s = music_scan_.get();
  if (s == nullptr) {
    return;
  }
  if (s->done && s->worker.joinable()) {
    s->worker.join();
    s->selected.assign(s->result.tunes.size(), false);
    for (std::size_t i = 0; i < s->result.tunes.size(); ++i) {
      s->selected[i] = exportable(s->result.tunes[i]) && s->result.tunes[i].part_of < 0;  // (a part: unticked)
    }
    if (s->result.vgm) {
      s->selected.assign(1, true);  // the CPC's music: one VGM log
    }
    if (s->sid) {
      s->selected.assign(s->sids.size(), false);
      for (std::size_t i = 0; i < s->sids.size(); ++i) {
        s->selected[i] = jukebox::can_export(s->sids[i]);
      }
    }
  }
  if (!ui_->music_browser().is_open()) {
    return;
  }
  if ((s->done && !s->shown_done) || (!s->done && s->frames >= s->shown_frames + 25)) {
    show_music_browser();
  }
}

void App::show_music_browser() {
  auto* s = music_scan_.get();
  if (s == nullptr) {
    return;
  }
  MusicBrowser::View view;
  const bool done = s->done && !s->worker.joinable();
  const auto media_u8 = std::filesystem::path(std::u8string(s->media.begin(), s->media.end())).filename().u8string();
  view.media = std::string(media_u8.begin(), media_u8.end());
  view.scanning = !done;
  // the folder, shortened to where it is under the user's data
  const auto folder = jukebox_dir();
  const auto relative = folder.lexically_relative(config_path_.parent_path().parent_path());
  view.folder = (!relative.empty() && !relative.string().starts_with("..") ? relative : folder).generic_string();
  view.can_play = session_ && session_->factory().info().id == "jukebox";
  view.save_as = s->sid ? ".sid" : s->result.vgm ? ".vgz" : ".ay";
  if (!done) {
    const auto n = s->media_count.load();
    view.status = (n > 1 ? "Medium " + std::to_string(s->medium.load() + 1) + " of " + std::to_string(n) + ": p" : "P") +
                  "laying it on " + std::string(s->result.machine.empty() ? "the machine" : "a " + s->result.machine) +
                  " and listening: " + clock(s->frames) + " of the game, " +
                  std::to_string(s->found.load()) + (s->found == 1 ? " tune" : " tunes") + " so far";
  } else if (!s->error.empty()) {
    view.status = "Couldn't scan it: " + s->error;
  } else if (s->sid && s->sids.empty()) {
    view.status = "No SID music heard in " + clock(s->result.frames) + " of the game (on the C64)";
  } else if (s->sid) {
    const auto n = s->sids.size();
    view.status = "Found " + std::to_string(n) + (n == 1 ? " tune" : " tunes") + " in " + clock(s->result.frames) +
                  " of the game, " + (n == 1 ? "as" : "each") + " a PSID (.sid). Tick the ones to keep.";
  } else if (s->result.vgm) {
    view.status = "Found its music in " + clock(s->result.frames) + " of the game (on the " + s->result.machine +
                  "), as a VGM log of its sound chip.";
  } else if (s->result.tunes.empty()) {
    view.status = "No music heard in " + clock(s->result.frames) + " of the game (on the " + s->result.machine + ")";
  } else {
    const auto n = s->result.tunes.size();
    view.status = "Found " + std::to_string(n) + (n == 1 ? " tune" : " tunes") + " in " + clock(s->result.frames) +
                  " of the game. Tick the ones to keep.";
  }
  if (done && s->sid) {
    for (std::size_t i = 0; i < s->sids.size(); ++i) {
      const auto& t = s->sids[i];
      MusicBrowser::Tune row;
      row.title = "Tune " + std::to_string(i + 1) + ", " + clock(t.first_frame) + " into the game";
      char where[64];
      std::snprintf(where, sizeof where, "player $%04X, %s", t.play,
                    t.raster ? "on the raster interrupt" : "on a CIA timer");
      row.detail = where;
      if (t.psid.empty()) {
        row.detail += " · it can't be a PSID (no room for its INIT and PLAY)";
      } else if (t.match >= 0.999) {
        row.detail += " · plays back exactly as in the game";
      } else {
        row.detail += " · plays back " + std::to_string(static_cast<int>(t.match * 100)) + "% as in the game" +
                      (!jukebox::can_export(t) ? ": not good enough to keep" : "");
      }
      row.exportable = jukebox::can_export(t);
      row.selected = i < s->selected.size() && s->selected[i];
      view.tunes.push_back(std::move(row));
    }
    s->shown_done = true;
  } else if (done && s->result.vgm) {
    const auto& r = *s->result.vgm;
    MusicBrowser::Tune row;
    row.title = "The music, " + clock(r.start_frame) + " into the game";
    row.detail = "a VGM log, " + clock(r.length_frames) +
                 (r.looped ? " (loops after " + clock(r.loop_frame) + ")" : std::string(" (no loop found)"));
    row.exportable = true;
    row.selected = !s->selected.empty() && s->selected[0];
    view.tunes.push_back(std::move(row));
    s->shown_done = true;
  } else if (done) {
    for (std::size_t i = 0; i < s->result.tunes.size(); ++i) {
      const auto& t = s->result.tunes[i];
      MusicBrowser::Tune row;
      row.title = "Tune " + std::to_string(i + 1) + (t.source.empty() ? "" : " (" + t.source + ")") + ", " +
                  clock(t.first_frame) + " into the game";
      char where[64];
      std::snprintf(where, sizeof where, t.beeper ? "beeper music, carried on from &%04X" : "player &%04X", t.play);
      row.detail = where;
      if (t.bank >= 0) {
        row.detail += ", bank " + std::to_string(t.bank);
      }
      if (t.part_of >= 0) {
        row.detail += " · part of tune " + std::to_string(t.part_of + 1) + "'s music";
      }
      if (t.pages_memory) {
        row.detail += " · its music is in several 128K banks: it can't be an .ay yet";
      } else if (t.match >= 0.999) {
        row.detail += " · plays back exactly as in the game";
      } else {
        row.detail += " · plays back " + std::to_string(static_cast<int>(t.match * 100)) + "% as in the game" +
                      (!jukebox::can_export(t) ? ": not good enough to keep" : "");
      }
      row.exportable = exportable(t);
      row.selected = i < s->selected.size() && s->selected[i];
      view.tunes.push_back(std::move(row));
    }
    s->shown_done = true;
  }
  s->shown_frames = s->frames;
  ui_->music_browser().show(view);
}

void App::play_found_tune(int index) {
  auto* s = music_scan_.get();
  if (s != nullptr && s->result.vgm && index == 0 && session_) {
    try {
      session_->insert_media(0, s->result.vgm->file, s->game + ".vgm");
      set_state(State::Running);
      notify("Playing " + s->game);
    } catch (const std::exception& e) {
      notify(std::string("Could not play it: ") + e.what());
    }
    return;
  }
  if (s != nullptr && s->sid) {
    if (index < 0 || static_cast<std::size_t>(index) >= s->sids.size() || !session_ ||
        s->sids[static_cast<std::size_t>(index)].psid.empty()) {
      return;
    }
    try {
      session_->insert_media(0, s->sids[static_cast<std::size_t>(index)].psid,
                             s->game + " - tune " + std::to_string(index + 1) + ".sid");
      set_state(State::Running);
      notify("Playing " + s->game + ", tune " + std::to_string(index + 1));
    } catch (const std::exception& e) {
      notify(std::string("Could not play it: ") + e.what());
    }
    return;
  }
  if (s == nullptr || index < 0 || static_cast<std::size_t>(index) >= s->result.tunes.size() || !session_) {
    return;
  }
  const auto bytes = cores::ay::write(jukebox::to_file({s->result.tunes[static_cast<std::size_t>(index)]}, s->game));
  if (!bytes) {
    notify("That tune can't be played as an .ay");
    return;
  }
  try {
    session_->insert_media(0, *bytes, s->game + " - tune " + std::to_string(index + 1) + ".ay");
    set_state(State::Running);
    notify("Playing " + s->game + ", tune " + std::to_string(index + 1));
  } catch (const std::exception& e) {
    notify(std::string("Could not play it: ") + e.what());
  }
}

std::optional<std::filesystem::path> App::save_found_tunes_ay() {
  auto* s = music_scan_.get();
  if (s == nullptr) {
    return std::nullopt;
  }
  if (s->sid) {
    // a C64's: each tune ticked as its own PSID (each has its own memory), in the jukebox folder
    std::optional<std::filesystem::path> first;
    std::size_t saved = 0;
    std::error_code ec;
    std::filesystem::create_directories(jukebox_dir(), ec);
    const auto chosen = static_cast<std::size_t>(std::count(s->selected.begin(), s->selected.end(), true));
    for (std::size_t i = 0; i < s->sids.size(); ++i) {
      if (i >= s->selected.size() || !s->selected[i] || s->sids[i].psid.empty()) {
        continue;
      }
      const auto name = s->game + (chosen > 1 ? " - tune " + std::to_string(i + 1) : std::string()) + ".sid";
      const auto path = jukebox_dir() / path_from_utf8(name.c_str());
      std::ofstream out(path, std::ios::binary);
      out.write(reinterpret_cast<const char*>(s->sids[i].psid.data()), static_cast<std::streamsize>(s->sids[i].psid.size()));
      if (!out) {
        notify("Not saved: could not write " + path.string());
        return std::nullopt;
      }
      if (!first) {
        first = path;
      }
      ++saved;
    }
    if (!first) {
      notify("Nothing ticked to save");
      return std::nullopt;
    }
    notify("Saved " + std::to_string(saved) + (saved == 1 ? " tune as " + first->filename().string() : " tunes as .sid files"));
    return first;
  }
  if (s->result.vgm) {
    // the CPC's music: its VGM log, gzipped, in the jukebox folder
    auto bytes = gzip(s->result.vgm->file);
    const auto path = jukebox_dir() / path_from_utf8((s->game + ".vgz").c_str());
    std::error_code ec;
    std::filesystem::create_directories(path.parent_path(), ec);
    std::ofstream out(path, std::ios::binary);
    if (bytes) {
      out.write(reinterpret_cast<const char*>(bytes->data()), static_cast<std::streamsize>(bytes->size()));
    }
    if (!bytes || !out) {
      notify("Not saved: could not write " + path.string());
      return std::nullopt;
    }
    notify("Saved the music as " + path.filename().string());
    return path;
  }
  jukebox::RipResult chosen = s->result;
  chosen.tunes.clear();
  for (std::size_t i = 0; i < s->result.tunes.size(); ++i) {
    if (i < s->selected.size() && s->selected[i]) {
      chosen.tunes.push_back(s->result.tunes[i]);
    }
  }
  std::string why;
  if (auto path = jukebox::export_tunes(chosen, s->game, jukebox_dir(), &why)) {
    notify("Saved " + std::to_string(chosen.tunes.size()) + (chosen.tunes.size() == 1 ? " tune" : " tunes") + " as " +
           path->filename().string());
    return path;
  }
  notify("Not saved: " + why);
  return std::nullopt;
}

void App::open_found_tunes() {
  const auto path = save_found_tunes_ay();
  if (!path) {
    return;
  }
  if (!session_ || session_->factory().info().id != "jukebox") {
    start_core("jukebox");  // from a running game: the jukebox takes over
  }
  if (session_ && session_->factory().info().id == "jukebox") {
    insert_media_files(0, {*path});
    ui_->music_browser().close();
    set_state(State::Running);
  }
}

void App::render_found_tunes(const std::string& /*format*/) {
  auto* s = music_scan_.get();
  if (s == nullptr) {
    return;
  }
  if (s->result.vgm) {
    export_audio(s->game, s->result.vgm->file, {0}, s->game + ".vgm");
    return;
  }
  if (s->sid) {
    // a PSID holds one tune: the first ticked
    for (std::size_t i = 0; i < s->sids.size(); ++i) {
      if (i < s->selected.size() && s->selected[i] && !s->sids[i].psid.empty()) {
        export_audio(s->game, s->sids[i].psid, {0}, s->game + ".sid");
        return;
      }
    }
    notify("Nothing to export");
    return;
  }
  std::vector<jukebox::RippedTune> chosen;
  for (std::size_t i = 0; i < s->result.tunes.size(); ++i) {
    if (i < s->selected.size() && s->selected[i]) {
      chosen.push_back(s->result.tunes[i]);
    }
  }
  const auto bytes = chosen.empty() ? std::nullopt : cores::ay::write(jukebox::to_file(chosen, s->game));
  if (!bytes) {
    notify("Nothing to export");
    return;
  }
  std::vector<int> songs;
  for (std::size_t i = 0; i < chosen.size(); ++i) {
    songs.push_back(static_cast<int>(i));
  }
  export_audio(s->game, *bytes, std::move(songs));
}

} // namespace vitrine::frontend

namespace vitrine::frontend {

std::optional<std::pair<std::string, std::vector<std::uint8_t>>> App::current_music_file() const {
  if (!session_ || session_->factory().info().id != "jukebox") {
    return std::nullopt;
  }
  auto* bay = session_->core().service<emu::MediaBay>();
  const auto name = bay != nullptr ? bay->inserted(0) : std::nullopt;
  if (!name) {
    return std::nullopt;
  }
  const auto& media = session_->media();
  const auto it = std::find_if(media.rbegin(), media.rend(), [&](const host::InsertedMedia& m) { return m.name == *name; });
  if (it == media.rend()) {
    return std::nullopt;
  }
  return std::make_pair(*name, it->image);
}

// The jukebox's songs play on until told otherwise (the core plays its exact output, never a fade): here, a
// song with a length fades out over its fade time once it gets there, and the next song begins; the last one
// stops, back at the first.
void App::advance_song() {
  const auto volume = static_cast<float>(host_settings_.get_int("volume")) / 100.0f;
  const auto unfade = [&] {
    if (jukebox_fading_) {
      jukebox_fading_ = false;
      audio_->set_volume(volume);
    }
  };
  auto* bay = session_ ? session_->core().service<emu::MediaBay>() : nullptr;
  const auto current = current_music_file();
  if (bay == nullptr || !current || state_ != State::Running) {
    unfade();
    return;
  }
  const auto key = current->first + "#" + std::to_string(current->second.size());
  if (key != jukebox_tracks_key_) {
    jukebox_tracks_key_ = key;
    jukebox_tracks_ = jukebox::tracks_in(path_from_utf8(current->first.c_str()), current->second).value_or(std::vector<jukebox::Track>{});
  }
  const auto song = bay->position(0);
  if (!song || *song >= jukebox_tracks_.size()) {
    unfade();
    return;
  }
  const auto& track = jukebox_tracks_[*song];
  const std::uint64_t frames = bay->position_frames(0).value_or(0);
  if (track.length_frames == 0 || frames < track.length_frames) {
    unfade();
    return;
  }
  const std::uint64_t into = frames - track.length_frames;
  if (into < track.fade_frames) {
    jukebox_fading_ = true;
    audio_->set_volume(volume * (1.0f - static_cast<float>(into) / static_cast<float>(track.fade_frames)));
    return;
  }
  unfade();
  if (*song + 1 < jukebox_tracks_.size()) {
    session_->seek_media(0, *song + 1);
  } else {
    session_->seek_media(0, 0);
    set_state(State::Halted);
  }
}

void App::update_now_playing() {
  auto& panel = ui_->now_playing();
  if (!session_ || session_->factory().info().id != "jukebox") {
    panel.hide();
    now_playing_shown_.clear();
    if (jukebox_fading_) {
      jukebox_fading_ = false;
      audio_->set_volume(static_cast<float>(host_settings_.get_int("volume")) / 100.0f);
    }
    return;
  }
  advance_song();
  auto* bay = session_->core().service<emu::MediaBay>();
  const auto song = bay != nullptr ? bay->position(0) : std::nullopt;
  const auto frames = bay != nullptr ? bay->position_frames(0).value_or(0) : 0;
  const auto current = current_music_file();
  // rebuilt when anything shown changes: the file, the song, the second, playing or not, the playlist
  const auto key = (current ? current->first : std::string()) + "#" + std::to_string(song.value_or(0)) + "#" +
                   std::to_string(frames / 50) + "#" + std::to_string(state_ == State::Running) + "#" +
                   std::to_string(playlist_.size()) + "#" + std::to_string(session_->media().size());
  if (key == now_playing_shown_ && panel.is_open()) {
    return;
  }
  now_playing_shown_ = key;
  NowPlaying::View view;
  view.playing = state_ == State::Running;
  for (const auto& e : playlist_) {
    view.playlist.push_back(e.title + " · " + e.file_name);
  }
  {
    const auto& settings = session_->settings();
    for (const auto& row : jukebox_rows()) {
      const auto* field = settings.schema().find(row.level_key);
      const auto level = static_cast<int>(settings.get_int(row.level_key));
      const bool muted = !row.mute_key.empty() && settings.get_bool(row.mute_key);
      auto& list = row.reverb ? view.reverb : view.channels;
      list.push_back({row.id, row.name, level, muted, muted || (field != nullptr && level != std::get<std::int64_t>(field->default_value)),
                      !row.mute_key.empty()});
    }
    view.reverb_on = settings.get_bool("reverb");
  }
  if (current) {
    if (const auto tracks = jukebox::tracks_in(path_from_utf8(current->first.c_str()), current->second); tracks && !tracks->empty()) {
      view.empty = false;
      view.author = tracks->front().author;
      view.misc = tracks->front().misc;
      view.file = current->first;
      for (const auto& t : *tracks) {
        view.songs.push_back(t.title);
      }
      view.current = static_cast<int>(song.value_or(0));
      if (view.current >= 0 && static_cast<std::size_t>(view.current) < view.songs.size()) {
        view.title = view.songs[static_cast<std::size_t>(view.current)];
        const auto length = (*tracks)[static_cast<std::size_t>(view.current)].length_frames;
        view.time = clock(frames) + (length > 0 ? " / " + clock(length) : "");
        view.progress = length > 0 ? std::min(1.0f, static_cast<float>(frames) / static_cast<float>(length)) : 0.0f;
      }
      view.position = "Track " + std::to_string(view.current + 1) + " of " + std::to_string(view.songs.size());
    }
  }
  panel.show(view);
}

std::vector<App::JukeboxRow> App::jukebox_rows() const {
  // which chips the music uses: the jukebox's "Chips" domain (bit 0 the AY, bit 1 the SAA 1099, bit 2 the
  // SN76489)
  int chips = 1;
  if (auto* domains = session_ ? session_->core().service<emu::MemoryDomains>() : nullptr) {
    for (const auto* d : domains->domains()) {
      if (d->name() == "Chips") {
        chips = d->peek(0) != 0 ? d->peek(0) : 1;
      }
    }
  }
  std::vector<JukeboxRow> rows;
  if ((chips & 1) != 0) {
    for (int ch = 0; ch < 3; ++ch) {
      const std::string c(1, static_cast<char>('a' + ch));
      rows.push_back({ch, std::string(1, static_cast<char>('A' + ch)), "gain_" + c, "mute_" + c, false});
    }
    rows.push_back({3, "Beeper", "beeper_volume", "mute_beeper", false});
  }
  if ((chips & 2) != 0) {
    for (int ch = 1; ch <= 6; ++ch) {
      const auto n = std::to_string(ch);
      rows.push_back({10 + ch, "SAA " + n, "saa_gain_" + n, "saa_mute_" + n, false});
    }
  }
  if ((chips & 4) != 0) {
    for (int ch = 1; ch <= 4; ++ch) {
      const auto n = std::to_string(ch);
      rows.push_back({30 + ch, ch == 4 ? std::string("Noise") : "Tone " + n, "sn_gain_" + n, "sn_mute_" + n, false});
    }
  }
  rows.push_back({20, "Room", "reverb_room", "", true});
  rows.push_back({21, "Damp", "reverb_damping", "", true});
  rows.push_back({22, "Level", "reverb_wet", "", true});
  rows.push_back({23, "Width", "reverb_width", "", true});
  return rows;
}

void App::change_channel(int channel, int step, bool toggle_mute, bool reset) {
  if (!session_ || session_->factory().info().id != "jukebox") {
    return;
  }
  auto values = session_->settings();
  if (channel == kReverbToggle) {
    values.set("reverb", !values.get_bool("reverb"));
  } else {
    const auto rows = jukebox_rows();
    const auto row = std::find_if(rows.begin(), rows.end(), [&](const JukeboxRow& r) { return r.id == channel; });
    if (row == rows.end()) {
      return;
    }
    const auto* field = values.schema().find(row->level_key);
    if (field == nullptr) {
      return;
    }
    if (reset) {
      values.set(row->level_key, field->default_value);
      if (!row->mute_key.empty()) {
        values.set(row->mute_key, false);
      }
    } else if (toggle_mute) {
      if (!row->mute_key.empty()) {
        values.set(row->mute_key, !values.get_bool(row->mute_key));
      }
    } else {
      const auto level = std::clamp<std::int64_t>(values.get_int(row->level_key) + step, field->min, field->max);
      values.set(row->level_key, level);
    }
  }
  session_->put_settings(values);
  config_.set_settings("cores/jukebox/settings", values);
  save_config();
  now_playing_shown_.clear();
}

void App::step_song(int step) {
  auto* bay = session_ ? session_->core().service<emu::MediaBay>() : nullptr;
  const auto song = bay != nullptr ? bay->position(0) : std::nullopt;
  const auto current = current_music_file();
  const auto tracks = current ? jukebox::tracks_in(path_from_utf8(current->first.c_str()), current->second) : std::nullopt;
  if (!song || !tracks || tracks->empty()) {
    return;
  }
  const auto n = static_cast<int>(tracks->size());
  session_->seek_media(0, static_cast<std::size_t>(((static_cast<int>(*song) + step) % n + n) % n));
  set_state(State::Running);
}

void App::save_music_file_as() {
  const auto current = current_music_file();
  if (!current) {
    return;
  }
  const auto start = jukebox_dir() / path_from_utf8(current->first.c_str());
  dialogs_->save({{"AY music", "ay"}}, start, [this, bytes = current->second](const std::filesystem::path& chosen) {
    auto path = chosen;
    if (path.extension().empty()) {
      path += ".ay";
    }
    std::ofstream out(path, std::ios::binary);
    out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    notify(out ? "Saved " + path.filename().string() : "Could not write " + path.string());
  });
}

void App::export_audio(const std::string& name, std::vector<std::uint8_t> file, std::vector<int> songs,
                       const std::string& source_name) {
  const auto start = jukebox_dir() / path_from_utf8((name + ".wav").c_str());
  dialogs_->save({{"WAV audio", "wav"}, {"FLAC audio (ffmpeg)", "flac"}, {"MP3 audio (ffmpeg)", "mp3"},
                  {"Ogg Vorbis audio (ffmpeg)", "ogg"}, {"VGM log (the chips' writes; one song)", "vgm"},
                  {"VGM log, gzipped", "vgz"}},
                 start, [this, name, file = std::move(file), songs = std::move(songs),
                         source = source_name.empty() ? name + ".ay" : source_name](const std::filesystem::path& chosen) {
                   auto path = chosen;
                   if (path.extension().empty()) {
                     path += ".wav";
                   }
                   const auto tracks = jukebox::tracks_in(path_from_utf8(source.c_str()), file);
                   if (!tracks) {
                     notify("Could not export: not a music file");
                     return;
                   }
                   std::vector<jukebox::Track> chosen_tracks;
                   for (const int s : songs) {
                     if (s >= 0 && static_cast<std::size_t>(s) < tracks->size()) {
                       chosen_tracks.push_back((*tracks)[static_cast<std::size_t>(s)]);
                     }
                   }
                   auto ext = path.extension().string();
                   std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
                   if ((ext == ".vgm" || ext == ".vgz") && !chosen_tracks.empty()) {
                     // a VGM log of the (first) song: from its first sound, once round its loop
                     std::string why;
                     auto log = jukebox::export_vgm(chosen_tracks.front(), file, &why);
                     if (log && ext == ".vgz") {
                       log = gzip(*log);
                     }
                     if (!log) {
                       notify("Could not export as VGM: " + (why.empty() ? std::string("could not compress it") : why));
                       return;
                     }
                     std::filesystem::create_directories(path.parent_path());
                     std::ofstream out(path, std::ios::binary);
                     out.write(reinterpret_cast<const char*>(log->data()), static_cast<std::streamsize>(log->size()));
                     notify(out ? "Exported " + path.filename().string() : "Could not write " + path.string());
                     return;
                   }
                   try {
                     std::filesystem::create_directories(path.parent_path());
                     const auto frames = jukebox::render(chosen_tracks, file, host::make_audio_writer(path));
                     notify("Exported " + path.filename().string() + " (" + clock(frames) + ")");
                   } catch (const std::exception& e) {
                     notify(std::string("Could not export: ") + e.what());
                   }
                 });
}

void App::export_current_song() {
  const auto current = current_music_file();
  auto* bay = session_ ? session_->core().service<emu::MediaBay>() : nullptr;
  const auto song = bay != nullptr ? bay->position(0) : std::nullopt;
  if (!current || !song) {
    return;
  }
  const auto stem = game_name(current->first) + " - " + std::to_string(*song + 1);
  export_audio(stem, current->second, {static_cast<int>(*song)}, current->first);
}

void App::add_to_playlist(int song) {
  const auto current = current_music_file();
  const auto tracks = current ? jukebox::tracks_in(path_from_utf8(current->first.c_str()), current->second) : std::nullopt;
  if (!tracks) {
    return;
  }
  if (!cores::ay::parse(current->second)) {  // a tracker module: no Z80 player to put in an .ay
    notify("A playlist holds .ay songs for now: export this one as audio instead");
    return;
  }
  const auto add = [&](std::size_t i) {
    playlist_.push_back({current->first, current->second, static_cast<int>(i), (*tracks)[i].title});
  };
  if (song < 0) {
    for (std::size_t i = 0; i < tracks->size(); ++i) {
      add(i);
    }
  } else if (static_cast<std::size_t>(song) < tracks->size()) {
    add(static_cast<std::size_t>(song));
  }
  now_playing_shown_.clear();
}

void App::play_playlist() {
  std::string why;
  const auto bytes = jukebox::build_playlist(playlist_, "Playlist", &why);
  if (!bytes) {
    notify("Can't play the playlist: " + why);
    return;
  }
  try {
    session_->insert_media(0, *bytes, "Playlist.ay");
    set_state(State::Running);
  } catch (const std::exception& e) {
    notify(std::string("Can't play the playlist: ") + e.what());
  }
}

void App::save_playlist() {
  std::string why;
  const auto bytes = jukebox::build_playlist(playlist_, "Playlist", &why);
  if (!bytes) {
    notify("Can't save the playlist: " + why);
    return;
  }
  dialogs_->save({{"AY music", "ay"}}, jukebox_dir() / "Playlist.ay", [this, bytes = *bytes](const std::filesystem::path& chosen) {
    auto path = chosen;
    if (path.extension().empty()) {
      path += ".ay";
    }
    std::filesystem::create_directories(path.parent_path());
    std::ofstream out(path, std::ios::binary);
    out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    notify(out ? "Saved the playlist as " + path.filename().string() : "Could not write " + path.string());
  });
}

void App::export_playlist() {
  std::string why;
  const auto bytes = jukebox::build_playlist(playlist_, "Playlist", &why);
  if (!bytes) {
    notify("Can't export the playlist: " + why);
    return;
  }
  std::vector<int> songs;
  for (std::size_t i = 0; i < playlist_.size(); ++i) {
    songs.push_back(static_cast<int>(i));
  }
  export_audio("Playlist", *bytes, std::move(songs));
}

} // namespace vitrine::frontend
