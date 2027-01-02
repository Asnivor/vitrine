// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The game shelf on the start screen (docs/game-shelf.md): the games in the user's folders, the machine each starts on,
// and what was settled for one.

#include "cores/registry.h"
#include "frontend/app.h"
#include "host/core_settings.h"
#include "host/media/recent_media.h"
#include "host/shelf/last_played.h"
#include "host/shelf/start_game.h"
#include "jukebox/track.h"

#include <algorithm>
#include <chrono>
#include <iterator>
#include <utility>

namespace vitrine::frontend {

namespace {

constexpr std::size_t kMostRows = 300; // the list draws no more; a search reaches the rest
constexpr const char* kFolders = "shelf/folders";
constexpr const char* kShelfOrder = "launcher/shelf_order";
constexpr const char* kPlayed = "launcher/played"; // the first file of each game played, the last one first
constexpr std::size_t kMostPlayed = 100;

std::string utf8(const std::filesystem::path& path) {
  const auto u = path.u8string();
  return {u.begin(), u.end()};
}

// Files opened by themselves, as a game of the shelf's.
host::ShelfGame game_of(const std::vector<std::filesystem::path>& files) {
  host::ShelfGame game;
  const auto name = host::game_name(utf8(files.front().filename()));
  game.title = name.title;
  game.year = name.year;
  game.publisher = name.publisher;
  game.version = name.version;
  game.files = files;
  return game;
}

} // namespace

host::GameShelf& App::shelf() {
  if (!shelf_) {
    shelf_ = std::make_unique<host::GameShelf>(data_dir("paths/shelf", "shelf") / "games.json");
  }
  return *shelf_;
}

std::vector<std::filesystem::path> App::shelf_folders() const {
  std::vector<std::filesystem::path> folders;
  for (const auto& f : config_.get_string_list(kFolders)) {
    folders.push_back(path_from_utf8(f.c_str()));
  }
  return folders;
}

void App::wire_shelf() {
  shelf_recent_ = config_.get_string(kShelfOrder, "name") == "recent";
  ui_->show_shelf_order(shelf_recent_);
  ui_->on_shelf({
      [this](const std::string& text) {
        shelf_search_ = text;
        list_shelf();
      },
      [this](int row) { select_game(row); },
      [this](int machine) {
        // the user says which machine it is for: kept
        if (auto* game = selected_game();
            game != nullptr && static_cast<std::size_t>(machine) < shelf_machines_.size()) {
          const auto& m = shelf_machines_[static_cast<std::size_t>(machine)];
          shelf().remember(*game, {m.core, host::game_settings(config_, *cores::find_core(m.core), m).to_json()});
          select_game(shelf_selected_);
        }
      },
      [this](bool recent) {
        shelf_recent_ = recent;
        config_.set_string(kShelfOrder, recent ? "recent" : "name");
        save_config();
        list_shelf();
      },
      [this] { play_game(); },
      [this] {
        dialogs_->open_folder({}, [this](const std::filesystem::path& p) {
          auto folders = config_.get_string_list(kFolders);
          if (std::ranges::find(folders, utf8(p)) == folders.end()) {
            folders.push_back(utf8(p));
            config_.set_string_list(kFolders, folders);
            save_config();
          }
          scan_shelf();
        });
      },
      [this](int folder) {
        auto folders = config_.get_string_list(kFolders);
        if (folder >= 0 && static_cast<std::size_t>(folder) < folders.size()) {
          folders.erase(folders.begin() + folder);
          config_.set_string_list(kFolders, folders);
          save_config();
          scan_shelf();
        }
      },
      [this] { scan_shelf(); },
      [this](bool games) {
        config_.set_string("launcher/list", games ? "games" : "machines");
        if (games) {
          list_shelf();
        } else {
          shelf_selected_ = -1;
          ui_->show_game({});
        }
      },
  });
}

// Looks through the folders again, on a thread of its own: thousands of files take a while.
void App::scan_shelf() {
  stop_shelf_scan();
  shelf_progress_ = std::make_unique<host::GameShelf::Progress>();
  shelf_scan_ = std::async(std::launch::async, [folders = shelf_folders(), progress = shelf_progress_.get()] {
    return host::GameShelf::scan(folders, progress);
  });
  list_shelf();
}

void App::stop_shelf_scan() {
  if (shelf_scan_.valid()) {
    shelf_progress_->cancel = true;
    shelf_scan_.wait();
    shelf_scan_ = {};
  }
}

// Once a loop: the scan's count, then its games.
void App::update_shelf() {
  update_shelf_art();
  if (!shelf_scan_.valid()) {
    return;
  }
  if (shelf_scan_.wait_for(std::chrono::seconds(0)) != std::future_status::ready) {
    if (SDL_GetTicks() >= shelf_note_due_) {
      shelf_note_due_ = SDL_GetTicks() + 250;
      ui_->show_shelf_note("Looking… " + std::to_string(shelf_progress_->files.load()) + " files");
    }
    return;
  }
  shelf().set_games(shelf_scan_.get());
  list_shelf();
}

// The selected game's box art, from the same places as that of a game that runs, and kept with it.
void App::update_shelf_art() {
  constexpr std::uintmax_t kLargest = 8u << 20; // what is read at once without the list halting
  if (shelf_art_due_ != 0 && SDL_GetTicks() >= shelf_art_due_) {
    shelf_art_due_ = 0;
    const auto* game = selected_game();
    std::error_code error;
    if (game == nullptr || std::filesystem::file_size(game->files.front(), error) > kLargest || error) {
      return;
    }
    try {
      const auto medium = host::first_medium(game->files.front());
      const auto query =
          medium ? host::artwork_query(shelf_art_core_, md5_hex(std::as_bytes(std::span(medium->data))), medium->name)
                 : std::nullopt;
      if (query) {
        open_artwork();
        artwork_->request(*query);
        shelf_art_md5_ = query->md5;
      }
    } catch (const std::exception&) { // it can't be read, which starting it will say
    }
  }
  if (!shelf_art_md5_.empty() && artwork_->status(shelf_art_md5_) != host::ArtworkService::Status::Pending) {
    const auto art = artwork_->artwork(shelf_art_md5_);
    shelf_art_md5_.clear();
    if (art) {
      ui_->show_game_art(art->inlay);
    }
  }
}

void App::list_shelf() {
  std::vector<host::RecentMedia::Entry> played;
  if (shelf_recent_) {
    for (const auto& file : config_.get_string_list(kPlayed)) {
      played.push_back({std::filesystem::path(std::u8string(file.begin(), file.end()))});
    }
  }
  shelf_found_ = shelf().find(shelf_search_, played);
  std::vector<Ui::ShelfRow> rows;
  for (const auto i : shelf_found_) {
    if (rows.size() == kMostRows) {
      break;
    }
    const auto& g = shelf().games()[i];
    const auto choice = shelf().choice(g);
    const auto* factory = cores::find_core(choice ? choice->core : g.machines.front().core);
    auto name = g.title + (g.version.empty() ? "" : "  " + g.version);
    rows.push_back(
        {std::move(name), (factory != nullptr ? factory->info().system : "?") + (g.sure || choice ? "" : "?"), g.year});
  }
  std::vector<std::string> folders;
  for (const auto& f : shelf_folders()) {
    folders.push_back(utf8(f.filename().empty() ? f : f.filename()));
  }
  std::string note = std::to_string(shelf_found_.size()) + (shelf_found_.size() == 1 ? " game" : " games");
  if (shelf_found_.size() > kMostRows) {
    note += ", the first " + std::to_string(kMostRows) + " shown";
  }
  const bool any = !rows.empty();
  ui_->show_shelf(std::move(rows), std::move(folders));
  ui_->show_shelf_note(note);
  shelf_selected_ = -1;
  ui_->show_game_art({});
  if (any) {
    select_game(0);
  } else {
    ui_->show_game({});
  }
}

const host::ShelfGame* App::selected_game() {
  return shelf_selected_ >= 0 && static_cast<std::size_t>(shelf_selected_) < shelf_found_.size()
             ? &shelf().games()[shelf_found_[static_cast<std::size_t>(shelf_selected_)]]
             : nullptr;
}

// The right-hand side: the game, over the machine it starts on.
void App::select_game(int row) {
  constexpr Uint64 kArtAfter = 300; // ms, so that nothing is looked up for the games that the list runs past
  if (shelf_selected_ != row || row < 0) {
    ui_->show_game_art({});
  }
  shelf_selected_ = row;
  shelf_art_due_ = 0;
  shelf_art_md5_.clear();
  const auto* game = selected_game();
  if (game == nullptr) {
    return;
  }
  const auto choice = shelf().choice(*game);
  shelf_machines_.clear();
  for (const auto& m : game->machines) {
    if (cores::find_core(m.core) != nullptr) {
      shelf_machines_.push_back(m);
    }
  }
  if (shelf_machines_.empty()) {
    ui_->show_game({game->title, "Vitrine doesn't have its machine yet", {}, 0, row, false});
    return;
  }
  std::size_t at = 0;
  Ui::Game shown{game->title, game->publisher, {}, 0, row, true};
  for (std::size_t i = 0; i < shelf_machines_.size(); ++i) {
    shown.machines.push_back(cores::find_core(shelf_machines_[i].core)->info().system);
    if (choice && choice->core == shelf_machines_[i].core) {
      at = i;
    }
  }
  shown.machine = static_cast<int>(at);
  if (!game->year.empty()) {
    shown.about += (shown.about.empty() ? "" : ", ") + game->year;
  }
  if (game->files.size() > 1) {
    shown.about += (shown.about.empty() ? "" : "  ·  ") + std::to_string(game->files.size()) + " disks or sides";
  }
  if (!game->sure && !choice) {
    shown.about += std::string(shown.about.empty() ? "" : "  ·  ") + "pick its machine if this isn't it";
  }
  const auto& factory = *cores::find_core(shelf_machines_[at].core);
  const auto sync = host::game_settings(config_, factory, shelf_machines_[at], choice);
  select_machine(factory.info().id, {}, &sync);
  ui_->show_game(shown);
  if (devices_settings_.get_bool("artwork") && devices_settings_.get_string("box_art") != "off") {
    shelf_art_core_ = factory.info().id;
    shelf_art_due_ = SDL_GetTicks() + kArtAfter;
  }
}

// A model picked for the selected game: kept for it.
void App::pick_game_model(const std::string& core, const std::string& model) {
  if (const auto* game = selected_game()) {
    shelf().remember(*game,
                     {core, host::load_sync_settings(config_, *cores::find_core(core), nullptr, model).to_json()});
    select_game(shelf_selected_);
  }
}

void App::play_game() {
  const auto* selected = selected_game();
  if (selected == nullptr || shelf_machines_.empty() || !selected_sync_ || selected_factory_ == nullptr) {
    return;
  }
  const auto game = *selected;
  start_game(game, *selected_factory_, *selected_sync_);
}

void App::keep_continue() {
  const auto* bay = session_ ? session_->core().service<emu::MediaBay>() : nullptr;
  if (bay == nullptr || session_->movie() != nullptr || session_->factory().info().id == "jukebox") {
    return;
  }
  const auto& factory = session_->factory();
  host::LastPlayed last{.core = factory.info().id,
                        .title = {},
                        .sync_settings = session_->sync_settings().to_json(),
                        .game = playing_ && playing_->core == factory.info().id,
                        .media = {}};
  if (last.game) {
    last.title = playing_->game.title;
    last.media.emplace_back("", playing_->game.files);
  } else {
    for (std::size_t slot = 0; slot < bay->slots().size(); ++slot) {
      if (auto files = slot_files(slot); !files.empty()) {
        last.title = game_of(files).title; // (the last slot's: those before it have cartridges and system disks)
        last.media.emplace_back(bay->slots()[slot].id, std::move(files));
      }
    }
  }
  if (!last.media.empty()) { // a machine without any leaves the game before it to go on with
    host::keep_last_played(config_, last);
  }
}

void App::show_continue() {
  const auto last = host::last_played(config_, cores::find_core);
  const auto* factory = last ? cores::find_core(last->core) : nullptr;
  if (factory == nullptr) {
    ui_->show_continue("", "", {});
    return;
  }
  ui_->show_continue(last->title, host::machine_label(*factory, host::settings_of(*last, *factory)),
                     [this] { continue_last(); });
}

void App::continue_last() {
  const auto last = host::last_played(config_, cores::find_core);
  const auto* factory = last ? cores::find_core(last->core) : nullptr;
  if (factory == nullptr) {
    notify("The files that were played last aren't there any more");
    show_continue();
    return;
  }
  auto sync = host::settings_of(*last, *factory);
  if (last->game) {
    start_game(game_of(last->media.front().second), *factory, std::move(sync));
    return;
  }
  start_core(last->core, std::move(sync));
  const auto* bay = session_ ? session_->core().service<emu::MediaBay>() : nullptr;
  for (std::size_t slot = 0; bay != nullptr && slot < bay->slots().size(); ++slot) {
    const auto& id = bay->slots()[slot].id;
    const auto in = std::ranges::find(last->media, id, [](const auto& medium) { return medium.first; });
    if (in != last->media.end()) {
      insert_media_files(slot, in->second);
    }
  }
}

void App::run_files(const std::vector<std::filesystem::path>& files) {
  if (session_ && !files.empty()) {
    const auto& factory = session_->factory();
    auto sync = session_->sync_settings();
    start_game(game_of(files), factory, std::move(sync), true);
  }
}

std::vector<std::filesystem::path> App::slot_files(std::size_t slot) const {
  std::vector<std::filesystem::path> files;
  const auto* bay = session_ ? session_->core().service<emu::MediaBay>() : nullptr;
  const auto in = bay != nullptr ? bay->current(slot) : std::nullopt;
  if (!in) {
    return files;
  }
  const auto sources = session_->queue_sources(slot);
  const auto& media = session_->media();
  for (std::size_t i = 0; i < sources.size(); ++i) {
    const auto source = sources[(*in + i) % sources.size()];
    std::string_view from = source < media.size() ? std::string_view(media[source].path) : std::string_view{};
    from = from.substr(0, from.find('|')); // a zip's: what follows is the file in it
    const std::filesystem::path file(std::u8string(from.begin(), from.end()));
    std::error_code ec;
    if (file.empty() || !std::filesystem::is_regular_file(file, ec)) {
      if (i == 0) {
        return {};
      }
    } else if (std::ranges::find(files, file) == files.end()) { // (a disk's two sides are two entries)
      files.push_back(file);
    }
  }
  return files;
}

std::string App::slot_source(std::size_t slot) const {
  const auto* bay = session_ ? session_->core().service<emu::MediaBay>() : nullptr;
  const auto in = bay != nullptr && slot < bay->slots().size() ? bay->current(slot) : std::nullopt;
  const auto sources = in ? session_->queue_sources(slot) : decltype(session_->queue_sources(slot)){};
  const auto& media = session_->media();
  return in && *in < sources.size() && sources[*in] < media.size() ? media[sources[*in]].path : std::string{};
}

// The media menu's checksums of what is in a slot: of its file as it is on disk. A CD takes some seconds, so that is
// done on a thread of its own.
void App::work_out_sums(std::size_t slot) {
  auto path = slot_source(slot);
  if (path.empty()) {
    return;
  }
  sums_job_.reset(); // (gives up one under way)
  sums_job_ = std::make_unique<SumsJob>();
  auto& job = *sums_job_;
  job.slot = slot;
  job.path = std::move(path);
  job.sums = std::async(std::launch::async, [&job] {
    return host::file_sums(job.path, [&job](std::uint64_t done, std::uint64_t all) {
      job.done = done;
      job.all = all;
      return !job.stop;
    });
  });
}

// Once a loop.
void App::update_sums() {
  if (!sums_job_) {
    return;
  }
  auto& job = *sums_job_;
  if (!ui_->media().is_open() || !session_ || slot_source(job.slot) != job.path) {
    sums_job_.reset();
    return;
  }
  const int slot = static_cast<int>(job.slot);
  if (job.sums.wait_for(std::chrono::seconds(0)) != std::future_status::ready) {
    const std::uint64_t all = job.all;
    const std::uint64_t part = all == 0 ? 0 : job.done * 100 / all;
    if (part != job.said) {
      job.said = part;
      ui_->media().show_sums(slot, {}, "Working out the checksums… " + std::to_string(part) + "%");
    }
    return;
  }
  std::vector<std::pair<std::string, std::string>> lines;
  std::string note = "Click a checksum to copy it.";
  try {
    for (const auto& file : job.sums.get()) {
      lines.emplace_back(file.name + "  ·  " + std::to_string(file.size) + " bytes", "");
      std::ranges::move(host::named_sums(file.sums), std::back_inserter(lines));
    }
  } catch (const std::exception& e) {
    note = e.what();
  }
  sums_job_.reset();
  ui_->media().show_sums(slot, std::move(lines), std::move(note));
}

void App::run_slot(std::size_t slot) { run_files(slot_files(slot)); }

void App::play_files(const std::vector<std::filesystem::path>& files) {
  if (jukebox::is_music_file(files.front())) { // a tune, and not a game: the jukebox has it
    if (!session_ || session_->factory().info().id != "jukebox") {
      start_core("jukebox");
    }
    if (session_ && session_->factory().info().id == "jukebox") {
      insert_media_files(0, files);
      set_state(State::Running);
    }
    return;
  }
  auto game = game_of(files);
  const emu::CoreFactory* factory = nullptr;
  try {
    if (const auto known = host::recognise_file(files.front(), true)) {
      game.machines = known->machines;
      game.sure = known->sure;
    }
  } catch (const std::exception& e) {
    notify(std::string("Could not open it: ") + e.what());
    return;
  }
  const auto choice = shelf().choice(game);
  const host::Recognised::Machine* machine = nullptr;
  for (const auto& m : game.machines) {
    const auto* its = cores::find_core(m.core);
    if (its != nullptr && (factory == nullptr || (choice && choice->core == m.core))) {
      factory = its;
      machine = &m;
    }
  }
  if (factory == nullptr) {
    notify("Vitrine can't tell which machine " + utf8(files.front().filename()) + " is for");
    return;
  }
  start_game(game, *factory, host::game_settings(config_, *factory, *machine, choice));
}

void App::start_game(const host::ShelfGame& game, const emu::CoreFactory& factory, emu::SettingsValues sync, bool type) {
  const auto core = factory.info().id;
  std::string fitted; // what the machine was given for this game
  if (!shelf().choice(game)) { // (as the user set it up for this game, it stays)
    host::SessionOptions options;
    options.firmware = firmware().provider(factory);
    if (auto fit = host::fit_game(factory, sync, options, game.files)) {
      sync = std::move(fit->sync);
      fitted = std::move(fit->what);
    }
  }
  start_core(core, sync);
  if (!session_ || session_->factory().info().id != core) {
    return; // it said why
  }
  playing_ = PlayingGame{game, core, sync};
  config_.set_string_list(kPlayed,
                          host::add_recent(config_.get_string_list(kPlayed), utf8(game.files.front()), kMostPlayed));
  save_config();
  try {
    const auto r = host::insert_game(*session_, game.files);
    std::string text = "Inserted " + r.first;
    if (r.added > 1) {
      text += "  (+" + std::to_string(r.added - 1) + " more in the queue)";
    }
    if (!r.companion.empty()) {
      text += "  ·  with the " + r.companion + " cartridge";
    }
    if (!fitted.empty()) {
      text += "  ·  fitted for it: " + fitted;
    }
    notify(text);
    if (type || host_settings_.get_bool("type_loading")) {
      type_script(host::game_loading(*session_, game.files));
    }
  } catch (const emu::MediaNeedsConfig& need) {
    if (const auto slot = host::media_slot_for(game.files.front(), *session_->core().service<emu::MediaBay>())) {
      offer_preset_for_media(*slot, game.files, need);
    }
  } catch (const std::exception& e) {
    notify(std::string("Could not insert: ") + e.what());
  }
  keep_continue();
  save_config();
  set_state(State::Running);
}

// The machine settings in force: the game's own while one from the shelf is playing, else the core's.
emu::SettingsValues App::machine_sync(const emu::CoreFactory& factory) const {
  return playing_ && playing_->core == factory.info().id ? playing_->sync
                                                         : host::load_sync_settings(config_, factory, nullptr);
}

void App::keep_machine_sync(const emu::CoreFactory& factory, const emu::SettingsValues& sync) {
  if (playing_ && playing_->core == factory.info().id) {
    playing_->sync = sync;
    shelf().remember(playing_->game, {playing_->core, sync.to_json()});
  } else {
    host::save_sync_settings(config_, factory, sync);
  }
}

} // namespace vitrine::frontend
