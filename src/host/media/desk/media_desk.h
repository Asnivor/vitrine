// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "host/config.h"
#include "host/media/desk/open_medium.h"
#include "host/program/file_associations.h"
#include "media/convert/convert.h"
#include "media/create/blank.h"
#include "media/edit/transfer.h"
#include "media/registry/formats.h"

#include <array>
#include <atomic>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <future>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

// The media tool without its window (docs/media-library.md): what is open, what is picked, and everything that can be
// done with it. The window shows view() and says what was clicked; Vitrine's and vitrine-media's are the same.

namespace vitrine::host {

class MediaDesk {
public:
  using Paths = std::vector<std::filesystem::path>;
  // The computer's own dialogs. Each calls back later, or never if the user thinks better of it.
  struct Dialogs {
    std::function<void(const std::filesystem::path& start, std::function<void(Paths)> chosen)> open;
    // `kind` and `extension`: of the file to be made. `start`: a folder and the name offered.
    std::function<void(const std::string& kind, const std::string& extension, const std::filesystem::path& start,
                       std::function<void(std::filesystem::path)> chosen)>
        save;
    std::function<void(const std::filesystem::path& start, std::function<void(std::filesystem::path)> chosen)> folder;
    std::function<void()> keep_config; // write the configuration: a folder or a recent file is new in it
    std::function<void()> close;       // the window may go
  };
  // What a program has around the media tool; each may be missing, and its button is then too.
  struct Around {
    std::function<void(const std::filesystem::path&)> run;                  // start the image's game. Throws
    std::string run_label;                                                  // "Run in Vitrine"
    std::function<void(const std::vector<std::filesystem::path>&)> pass_on; // open these in the other program. Throws
    std::string pass_label;
    std::shared_ptr<FileAssociations> associations; // with these it has a page of settings
  };

  enum class Page : std::uint8_t { Files, Convert, Create, Settings };
  struct Row {
    std::string name, size, about, date;
    bool folder = false, selected = false, cursor = false, wrong = false;
  };
  struct Choice { // a partition, a format to convert to, a kind of blank medium, a recent file
    std::string label, note;
    bool selected = false;
  };
  struct Tab {
    std::string label, path;
    bool selected = false; // in the pane that has the keyboard
    bool other = false;    // in the other one
    bool changed = false;
  };
  struct Pane {
    bool active = false, empty = true;
    std::string title;           // the image's name
    std::string what;            // "D64 (certain)  ·  174 KB  ·  Commodore DOS “GAMES”  ·  12 KB free"
    std::string facts;           // "title: Lemmings  ·  author: DMA Design": what the file says of itself
    std::string problem;         // what stands in the way of seeing or changing more
    std::vector<Choice> volumes; // when there are several
    std::string folder;          // the open folder's path; empty: the top
    std::vector<Row> rows;
    std::string status; // "40 files" or "3 of 40 picked, 12,400 bytes"
    int more = 0;       // rows left out of `rows`
    bool can_change = false;
    bool tape = false;    // its blocks can be shown and changed
    bool blocks = false;  // and are shown, not its files
    bool folders = false; // it can have folders
    int picked = 0;       // rows
  };
  // A copy that loses something, or can't do all it was asked: said before it is made.
  struct CopyLine {
    std::string name, becomes, lost;
    bool refused = false;
  };
  struct View {
    Page page = Page::Files;
    std::vector<Tab> tabs;
    std::vector<Pane> panes;    // one, or two side by side
    std::vector<Choice> recent; // while nothing is open
    std::string selected;       // the picked file's name, with what is known about it below
    std::string selected_about;
    std::vector<std::string> preview;
    std::vector<Choice> formats; // the Convert page's
    std::vector<std::string> losses;
    bool converted = false;       // a format is chosen and can be saved
    std::vector<Choice> blanks;   // the Create page's
    std::vector<Choice> settings; // the Settings page's: each on or off
    bool has_settings = false;
    std::string run, pass; // the labels of those buttons; empty: there is none
    bool labelled = false; // the chosen blank can have a name
    std::string note;      // how the last thing went
    bool can_convert = false, busy = false, changed = false;
    std::string undo, redo;           // what each would take back or do again; empty: nothing
    std::string naming;               // "folder", "file" or "block": a name is being asked for
    std::optional<std::string> typed; // what the text field is to say now
    std::string copy_title;           // the copy that waits for a yes; empty: none does
    std::vector<CopyLine> copy;
    bool can_copy = false; // some of it can go
    std::string question;  // "GAME.D64 has changes that aren't saved." ...
    std::vector<std::string> answers;
  };

  MediaDesk(Config& config, Dialogs dialogs, Around around = {});
  ~MediaDesk();
  MediaDesk(const MediaDesk&) = delete;
  MediaDesk& operator=(const MediaDesk&) = delete;

  // Opens files, each in a tab of its own; one that is open already is shown.
  void open(const Paths& files);
  // Files let go over the window: images are opened. Others are put on the disk that is shown, if it can be changed.
  void take(const Paths& files);
  // What was clicked and which one: the actions are listed in docs/media-library.md. `pane`: 0, 1, or -1 for the one
  // that has the keyboard.
  void act(std::string_view action, int index = 0, int pane = -1);
  // "row:3,convert,format:1", "row@1:2" for the second pane, "type:TEXT" for the text field.
  void act_all(std::string_view steps);
  // A key, "Ctrl+Z" or "Down": false if it does nothing here.
  bool key(std::string_view name);
  void set_typed(std::string text) { typed_ = std::move(text); }

  [[nodiscard]] const View& view(); // as it is now
  // Once a loop: whether the view is another than the last one taken.
  [[nodiscard]] bool update();
  void show_again() { stale_ = true; }

  // The images that were open last time, if that is wanted; and which those are, for the next.
  void open_last();
  void keep_open_files();
  [[nodiscard]] std::filesystem::path shown() const; // the file of the pane that has the keyboard; empty: none

  [[nodiscard]] bool unsaved() const;
  // Whether everything may be closed now. If changes aren't saved it asks first, and Dialogs::close follows the answer.
  [[nodiscard]] bool may_close();
  [[nodiscard]] std::size_t count() const { return media_.size(); }
  [[nodiscard]] OpenMedium& medium(std::size_t n) { return *media_.at(n)->open; }

private:
  struct Held {
    int id = 0;
    std::shared_ptr<OpenMedium> open;
  };
  // What a pane shows of a medium.
  struct Place {
    int id = -1; // the medium's; -1: none
    std::size_t volume = 0;
    std::vector<std::string> folders; // those opened, the innermost last
    std::vector<media::FileEntry> files;
    std::size_t count = 0; // of files, or of blocks
    std::set<std::size_t> picked;
    std::size_t cursor = 0, anchor = 0;
    std::size_t most = 0; // rows drawn
    bool blocks = false;
  };
  struct Waiting { // a copy
    std::vector<media::CopySource> files;
    std::vector<media::TapePiece> pieces; // or these
    std::string from;                     // the filing system's name
    int to = -1;
    std::size_t volume = 0;
    std::string folder;
    std::size_t at = 0; // on a tape
  };

  [[nodiscard]] Place& place() { return panes_[active_]; }
  [[nodiscard]] Held* held(int id);
  [[nodiscard]] OpenMedium* open_in(const Place& place);
  [[nodiscard]] const media::FilingSystem* filing(const Place& place);
  [[nodiscard]] bool changeable(const Place& place);
  void show_in(std::size_t pane, int id);
  void list(Place& place, bool from_top);
  void list_all(int id); // every place that shows it
  void enter(std::size_t pane, std::size_t row);
  void up(std::size_t pane);
  void pick(std::size_t pane, std::size_t row, char how); // ' ' alone, '+' as well, '-' all from the last one
  void move_cursor(int by, bool extend);
  void look();
  [[nodiscard]] std::string folder_path(const Place& place) const;
  [[nodiscard]] std::string path_of(const Place& place, std::size_t row) const;
  [[nodiscard]] std::vector<std::size_t> chosen(const Place& place) const;

  void change(const std::function<std::string(OpenMedium&)>& apply); // says how it went
  void delete_picked();
  void rename_picked(const std::string& name);
  void start_copy(std::size_t from, std::size_t to, const std::string& into, std::optional<std::size_t> at);
  void add_files(std::size_t to, const Paths& files, const std::string& into);
  void try_copy(Waiting copy);
  void do_copy();
  void move_blocks(std::size_t pane, std::size_t to);

  void ask(std::string question, std::vector<std::pair<std::string, std::function<void()>>> answers);
  void close_medium(int id);
  void drop_medium(int id);
  void save_medium(int id);
  void save_as(std::string_view extension, std::string_view kind, const std::string& stem, media::Conversion made);
  void save_files(bool all);
  void choose_format(std::size_t n);
  void remember(const std::filesystem::path& file);
  void switch_setting(std::size_t n);
  void associate_all(bool on);
  [[nodiscard]] std::filesystem::path folder_for(const char* key) const;
  void keep_folder(const char* key, const std::filesystem::path& folder);

  void show_tabs(View& view);
  void show_pane(View& view, std::size_t n);

  Config& config_;
  Dialogs dialogs_;
  Around around_;
  std::vector<std::string> extensions_; // those that can be associated
  std::vector<std::unique_ptr<Held>> media_;
  int last_id_ = 0;
  std::array<Place, 2> panes_;
  std::array<std::map<int, Place>, 2> left_; // where each pane was in the media it doesn't show now
  std::size_t active_ = 0;
  bool split_ = false;
  View view_;
  bool stale_ = true;
  std::string typed_;
  std::size_t dragged_from_ = 0;
  std::optional<Waiting> waiting_;
  std::vector<std::function<void()>> answers_;
  const media::Target* target_ = nullptr;
  media::Conversion conversion_;
  const media::Blank* blank_ = nullptr;
  // work on a thread of its own: a hard disk holds a lot
  std::future<std::string> job_; // how it went
  std::atomic<int> saved_{0};
  std::atomic<bool> stop_{false};
  int said_ = -1;
};

} // namespace vitrine::host
