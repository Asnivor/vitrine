// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "host/config.h"
#include "host/media/desk/byte_page.h"
#include "host/media/desk/file_view.h"
#include "host/media/desk/open_medium.h"
#include "host/media/file_sums.h"
#include "host/media/folder_job.h"
#include "host/program/file_associations.h"
#include "media/check/check.h"
#include "media/convert/convert.h"
#include "media/create/blank.h"
#include "media/edit/transfer.h"
#include "media/look/compare.h"
#include "media/look/disk_map.h"
#include "media/look/disk_picture.h"
#include "media/registry/formats.h"
#include "media/sound/tape_sound.h"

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
    // The computer's sound. play() stops what was playing, and throws; played() is in seconds, -1 for nothing.
    std::function<void(const std::vector<std::int16_t>& samples, int channels, int rate)> play;
    std::function<void()> stop_playing;
    std::function<double()> played;
  };

  enum class Page : std::uint8_t { Files, Convert, Create, Settings, Map, Bytes, Compare, Wave, Show, Report, Folder };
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
  // The disk's tracks. A sector is told by its track's place in the list and its own in that.
  struct MapView {
    std::string about, legend;
    std::vector<media::MapTrack> tracks;
    int track = -1, sector = -1; // the picked one
    bool round = false;          // drawn as the disk is, and not as a strip for each track
    std::array<std::shared_ptr<const media::Picture>, 2> sides; // that drawing; null: no such side
    std::string selected;
    std::vector<std::string> facts; // about it
    bool has_bytes = false;         // they can be shown
  };
  struct BytesView {
    std::string title, where; // "Track 3, side 0, sector 5"
    std::string problem;      // why it can't be changed
    std::vector<BytePage::Row> rows;
    std::vector<std::string> facts;
    double place = 0; // how far down the rows are, from 0 to 1
    int waiting = 0;  // bytes typed
    std::string looked_for;
    std::vector<Choice> found; // in every file
  };
  struct CompareLine {
    std::string name, about, first, second; // the bytes there, of each
    std::string result;                     // "same", "different", "first" or "second"
    bool opens = false;                     // for a closer look
  };
  struct CompareView {
    std::string first, second; // what is compared
    std::string about;         // how it comes out
    std::vector<CompareLine> lines;
    int more = 0;        // that aren't shown
    bool inside = false; // two files of the two disks
  };
  // A stretch of a tape's sound.
  struct WavePart {
    std::string label;
    double left = 0, width = 0; // of the window's, from 0 to 1
    bool data = false, wrong = false, selected = false;
  };
  struct WaveView {
    std::string title, about, stretch; // "0:12.500 to 0:14.250 of 3:20.000"
    std::vector<media::TapeSound::Peak> peaks;
    std::vector<WavePart> parts; // those in sight
    std::vector<Choice> list;    // all of them
    int more = 0;
    double cursor = -1, played = -1; // where on the window's; -1: out of sight
    bool playing = false, can_play = false, zoomed = false;
  };
  // A file as what it is.
  struct ShowView {
    std::string title, about, problem;
    std::vector<Choice> ways; // to see it
    std::shared_ptr<const media::Picture> picture;
    std::vector<std::string> lines;
    std::string more;   // what isn't shown of them
    bool sound = false; // it can be played here...
    bool tune = false;  // ...or by the jukebox
    bool playing = false;
  };
  // How a check or a whole folder's job came out.
  struct ReportLine {
    std::string name, about;
    std::string result; // "good", "poor", "bad", or "none" where that isn't said
  };
  struct ReportView {
    std::string title, about;
    std::vector<ReportLine> lines;
    int more = 0;
    bool can_repair = false;
    bool copies = false; // a click on a line copies it
  };
  struct View {
    Page page = Page::Files;
    WaveView wave;
    ShowView show;
    std::shared_ptr<const media::Picture> thumbnail; // of the picked file; then `preview` is empty
    bool can_hear = false;                           // the tape has a sound
    MapView map;
    BytesView bytes;
    CompareView compare;
    bool can_map = false, can_compare = false, can_check = false, can_format = false;
    ReportView report;
    std::vector<Choice> works; // what can be done with a whole folder
    bool work_converts = false, work_loss = false;
    std::vector<Choice> sizes; // the chosen blank's, if it can have several
    bool divisible = false;    // into partitions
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
    std::optional<std::string> parts; // and the field with a new hard disk's partitions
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
  void set_partitions(std::string text) { parts_ = std::move(text); } // of a new hard disk: media::parse_partitions()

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
  // a tape's sound (media_desk_sound.cpp)
  bool act_sound(std::string_view action, std::size_t i);
  bool key_sound(std::string_view name);
  void show_sound(View& view);
  void show_wave(std::optional<std::size_t> block);
  void zoom_wave(double times, double around);
  void play_wave(double from, double to);
  void stop_sound();
  // a file as what it is (media_desk_show.cpp)
  [[nodiscard]] std::shared_ptr<FileView> view_of(const Place& place, std::size_t row); // throws for what can't be read
  void show_file(std::size_t row);
  void choose_way(std::size_t way);
  bool act_show(std::string_view action, std::size_t i);
  bool key_show(std::string_view name);
  void look_at(const Place& place, std::size_t row); // the preview beside the files
  void show_shown(View& view);
  // larger jobs (media_desk_jobs.cpp)
  bool act_jobs(std::string_view action, std::size_t i);
  void show_jobs(View& view);
  void show_report(ReportView& report) const;
  void check_shown();
  void save_repaired();
  void save_report();
  void work_out_sums();
  void choose_folders();
  void run_folder(FolderJob job);
  void save_blank();
  void format_shown(const std::string& name);
  void set_pause(const std::string& text);
  // a closer look (media_desk_look.cpp)
  bool act_closer(std::string_view action, std::size_t i);
  bool key_closer(std::string_view name);
  void show_closer(View& view);
  void show_map();
  void show_bytes(BytePage page);
  bool leave_bytes();                         // what was typed becomes a change; false: it can't, and the page stays
  void named_closer(const std::string& what); // the text that was asked for is there
  void find_everywhere();
  void compare_panes();
  void compare_two_files(const std::string& first, const std::string& second);
  void show_ranges();
  [[nodiscard]] std::string sector_at(std::uint64_t place);
  // Work on another thread, or here and now if there is little of it. What it gives is done with the result: here, with
  // nothing else going on, and says how it went.
  using Finish = std::function<std::string()>;
  void run_job(bool small, std::string doing, std::function<Finish()> work);
  void associate_all(bool on);
  [[nodiscard]] std::filesystem::path folder_for(const char* key) const;
  void keep_folder(const char* key, const std::filesystem::path& folder);

  void show_tabs(View& view);
  void show_pane(View& view, std::size_t n);

  static constexpr const char* kImages = "paths/media_tool_images"; // where images are opened from
  static constexpr const char* kFiles = "paths/media_tool";         // where files are saved to and added from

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
  // the closer look: the map and the bytes are of `closer_`, the medium the pane shows
  std::shared_ptr<OpenMedium> closer_;
  std::optional<media::DiskMap> map_;
  int map_track_ = -1, map_sector_ = -1;
  std::optional<std::pair<int, int>> map_drawn_; // the picked one when the round drawing was made
  std::optional<BytePage> bytes_;
  bool from_map_ = false;
  int byte_rows_ = 24;
  std::string looked_for_;
  std::vector<media::FileHit> found_;
  struct Compared {
    std::shared_ptr<OpenMedium> open;
    std::size_t volume = 0;
    std::string path; // of the file; empty: the whole
  };
  std::array<Compared, 2> compared_;
  struct Differences {
    std::array<std::shared_ptr<const media::Source>, 2> bytes;
    media::BytesCompared where;
  };
  std::vector<media::FileCompared> compared_files_;
  std::optional<Differences> whole_, inside_; // of the two disks; of two files, on top of that while there is one
  std::shared_ptr<FileView> shown_;           // of the medium `closer_`
  std::size_t shown_row_ = 0;
  // the sound shown: `wave_of_` says of what
  std::shared_ptr<const media::TapeSound> wave_;
  std::string wave_of_;
  double wave_from_ = 0, wave_to_ = 0, wave_at_ = 0; // the stretch in sight, and where play starts
  int wave_part_ = -1;
  double played_from_ = 0; // where what is playing began
  bool playing_ = false;
  const media::Target* target_ = nullptr;
  media::Conversion conversion_;
  const media::Blank* blank_ = nullptr;
  std::uint32_t blank_size_ = 20; // MB
  std::string parts_ = "rest";
  // the report shown: of the medium `closer_`, or of a folder
  std::optional<media::CheckReport> checked_;
  std::optional<FolderReport> folder_report_;
  std::vector<FileSums> sums_; // or of a file, its checksums
  std::size_t folder_work_ = 0;
  bool folder_loss_ = false;
  // work on a thread of its own: a hard disk holds a lot
  std::future<std::string> job_; // how it went
  std::atomic<int> saved_{0}, of_{0};
  std::atomic<bool> stop_{false};
  int said_ = -1;
  Finish finish_;     // left by run_job()'s thread, once job_ is ready
  std::string doing_; // said while it runs; empty: how many files are saved
};

} // namespace vitrine::host
