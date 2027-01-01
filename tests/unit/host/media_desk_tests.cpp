// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The media tool without its window: what clicks, keys and drags do.

#include "host/media/desk/media_desk.h"
#include "host/media/image_tool.h"
#include "media/create/blank.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <memory>
#include <string>
#include <thread>
#include <vector>

namespace fs = std::filesystem;
using vitrine::host::Config;
using vitrine::host::MediaDesk;

namespace {

struct Folder {
  fs::path path;
  Folder() {
    path = fs::temp_directory_path() /
           ("vitrine-desk-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    fs::create_directories(path);
  }
  ~Folder() {
    std::error_code none;
    fs::remove_all(path, none);
  }
};

std::vector<char> contents(const fs::path& path) {
  std::ifstream in(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

fs::path disk(const Folder& folder, const std::string& name, const char* kind,
              const std::vector<vitrine::media::NewFile>& files = {}) {
  const auto image = vitrine::media::make_blank(*vitrine::media::find_blank(kind), {});
  vitrine::media::ImageEdit edit(vitrine::media::open_medium(image, name));
  for (const auto& f : files) {
    (void)edit.add(0, "", f);
  }
  vitrine::host::save_new_file(folder.path / name, edit.image());
  return folder.path / name;
}

// A desk whose dialogs answer at once.
struct Bench {
  Config config;
  MediaDesk::Paths chosen; // files to open
  fs::path save_to;        // and where to save
  int closed = 0;
  MediaDesk desk;
  Bench()
      : desk(config,
             {.open = [this](const fs::path&, auto done) { done(chosen); },
              .save = [this](const std::string&, const std::string&, const fs::path&, auto done) { done(save_to); },
              .folder = [this](const fs::path&, auto done) { done(save_to); },
              .keep_config = {},
              .close = [this] { ++closed; }}) {}
  const MediaDesk::View& view() {
    desk.show_again();
    return desk.view();
  }
};

} // namespace

TEST_CASE("Media desk: several media are open, each once, and the recent ones are offered", "[media][desk]") {
  const Folder folder;
  const auto a = disk(folder, "a.d64", "c64", {{"one", {1}, {}, {}}});
  const auto b = disk(folder, "b.adf", "amiga");
  Bench t;
  CHECK(t.view().panes.at(0).empty);
  t.desk.open({a, b, a});
  CHECK(t.view().tabs.size() == 2);
  CHECK(t.view().tabs[0].selected); // the last that was asked for
  t.desk.open({folder.path / "nothing.d64"});
  CHECK(t.view().note.find("nothing.d64") != std::string::npos);
  CHECK(t.view().tabs.size() == 2);
  t.desk.act_all("close_tab:0,close_tab:0");
  CHECK(t.view().tabs.empty());
  REQUIRE(t.view().recent.size() == 2);
  CHECK(t.view().recent[0].label == "b.adf");
  t.desk.act("recent", 1);
  CHECK(t.view().panes[0].title == "a.d64");
}

TEST_CASE("Media desk: files are copied to the other side by button, key and drag, and it is all undone",
          "[media][desk]") {
  const Folder folder;
  const auto a =
      disk(folder, "a.img", "pc-720", {{"one.txt", {1}, {}, {}}, {"two.txt", {2}, {}, {}}, {"three", {3}, {}, {}}});
  const auto b = disk(folder, "b.st", "st");
  const auto before = contents(b);
  Bench t;
  t.desk.open({b, a});
  t.desk.act("split");
  REQUIRE(t.view().panes.size() == 2);
  CHECK(t.view().panes[0].title == "a.img");
  CHECK(t.view().panes[1].title == "b.st");
  t.desk.act("row", 0, 0);
  t.desk.act("copy");
  if (!t.view().copy_title.empty()) {
    t.desk.act("copy_yes");
  }
  CHECK(t.view().panes[1].rows.size() == 1);
  t.desk.act("row", 1, 0);
  CHECK(t.desk.key("Shift+Down"));
  CHECK(t.view().panes[0].picked == 2);
  CHECK(t.desk.key("F5"));
  if (!t.view().copy_title.empty()) {
    CHECK(t.desk.key("Return"));
  }
  CHECK(t.view().panes[1].rows.size() == 3);
  CHECK(t.view().tabs[0].changed);
  CHECK(contents(b) == before); // only in memory
  // the undo is the other side's
  CHECK(t.desk.key("Tab"));
  CHECK(t.desk.key("Ctrl+Z"));
  CHECK(t.desk.key("Ctrl+Z"));
  CHECK(t.view().panes[1].rows.empty());
  CHECK_FALSE(t.view().tabs[0].changed);
  // into a folder, by dragging
  t.desk.act_all("folder,type:Tools,name");
  REQUIRE(t.view().panes[1].rows.size() == 1);
  t.desk.act("drag", 0, 0);
  t.desk.act("drop", 1, 1);
  if (!t.view().copy_title.empty()) {
    t.desk.act("copy_yes");
  }
  t.desk.act("enter", 0, 1);
  CHECK(t.view().panes[1].rows.size() == 1);
  t.desk.act("save_changes");
  CHECK_FALSE(t.view().tabs[0].changed);
  CHECK(contents(b) != before);
  CHECK(contents(fs::path(b).concat(".bak")) == before);
}

TEST_CASE("Media desk: what a disk can't hold is said first", "[media][desk]") {
  const Folder folder;
  const auto a = disk(folder, "a.ssd", "bbc", {{"CODE", {1, 2, 3}, "load &2000, run &2010", {}}});
  const auto b = disk(folder, "b.st", "st");
  Bench t;
  t.desk.open({b, a});
  t.desk.act_all("split,row@0:0,copy");
  REQUIRE_FALSE(t.view().copy_title.empty());
  REQUIRE(t.view().copy.size() == 1);
  CHECK(t.view().copy[0].lost.find("2000") != std::string::npos);
  CHECK(t.view().panes[1].rows.empty());
  CHECK_FALSE(t.view().tabs[0].changed);
  t.desk.act("copy_no");
  CHECK(t.view().panes[1].rows.empty());
  t.desk.act_all("copy,copy_yes");
  CHECK(t.view().panes[1].rows.size() == 1);
}

TEST_CASE("Media desk: closing asks about changes that aren't saved", "[media][desk]") {
  const Folder folder;
  const auto a = disk(folder, "a.img", "pc-720", {{"one", {1}, {}, {}}});
  Bench t;
  t.desk.open({a});
  CHECK(t.desk.may_close());
  t.desk.act_all("row:0,delete");
  CHECK_FALSE(t.desk.may_close());
  CHECK_FALSE(t.view().question.empty());
  CHECK(t.desk.key("Escape"));
  CHECK(t.view().question.empty());
  CHECK(t.closed == 0);
  t.desk.act("close_tab", 0);
  t.desk.act("answer", 2); // keep it
  CHECK(t.view().tabs.size() == 1);
  CHECK_FALSE(t.desk.may_close());
  t.desk.act("answer", 0); // save it and close
  CHECK(t.closed == 1);
  CHECK_FALSE(t.desk.unsaved());
  CHECK(vitrine::host::open_image(a).volumes[0].files->list().empty());
}

TEST_CASE("Media desk: files dropped are opened, or put on the disk that is shown", "[media][desk]") {
  const Folder folder;
  const auto a = disk(folder, "a.img", "pc-720");
  const auto b = disk(folder, "b.d64", "c64");
  const auto note = folder.path / "notes for the disk.xyz";
  std::ofstream(note, std::ios::binary) << "hello";
  Bench t;
  t.desk.take({a, b});
  CHECK(t.view().tabs.size() == 2);
  t.desk.act("tab", 0);
  t.desk.take({note});
  CHECK(t.view().tabs.size() == 2);
  CHECK(t.view().panes[0].rows.size() == 1);
}

namespace {

// What the desktop opens, without a desktop.
struct Kinds final : vitrine::host::FileAssociations {
  std::map<std::string, State, std::less<>> all;
  [[nodiscard]] State state(std::string_view extension) const override {
    const auto it = all.find(extension);
    return it != all.end() ? it->second : State::Free;
  }
  void take(std::string_view extension) override { all[std::string(extension)] = State::Ours; }
  void give_back(std::string_view extension) override {
    if (state(extension) == State::Ours) {
      all.erase(all.find(extension));
    }
  }
};

} // namespace

TEST_CASE("Media desk: a program's own buttons, its settings, and what was open last", "[media][desk]") {
  const Folder folder;
  const auto a = disk(folder, "a.d64", "c64", {{"one", {1}, {}, {}}});
  Config config;
  std::vector<fs::path> run;
  const auto kinds = std::make_shared<Kinds>();
  kinds->all["adf"] = Kinds::State::Others;
  MediaDesk::Around around;
  around.run = [&](const fs::path& p) { run.push_back(p); };
  around.run_label = "Run in Vitrine";
  around.associations = kinds;
  {
    MediaDesk desk(config, {}, around);
    CHECK(desk.view().run.empty()); // with nothing to run
    desk.open({a});
    CHECK(desk.view().run == "Run in Vitrine");
    CHECK(desk.view().pass.empty());
    desk.act("run");
    CHECK(run == std::vector<fs::path>{a});
    desk.act_all("row:0,delete,run");
    CHECK(run.size() == 1); // the change isn't in the file
    CHECK_FALSE(desk.view().note.empty());
    desk.act_all("undo,settings,setting:0");
    const auto settings = desk.view().settings;
    REQUIRE(settings.size() > 20);
    CHECK(settings[0].selected);
    CHECK(std::ranges::none_of(settings, [](const auto& s) { return s.label == ".zip" || s.label == ".img"; }));
    desk.act("associate_all");
    CHECK(kinds->state("d64") == Kinds::State::Ours);
    CHECK(kinds->state("adf") == Kinds::State::Others); // another's isn't taken by the way
    const auto adf = std::ranges::find(settings, ".adf", &MediaDesk::Choice::label);
    REQUIRE(adf != settings.end());
    desk.act("setting", static_cast<int>(adf - settings.begin()));
    CHECK(kinds->state("adf") == Kinds::State::Ours);
    desk.act("associate_none");
    CHECK(kinds->all.empty());
    desk.keep_open_files();
  }
  MediaDesk again(config, {}, around);
  again.open_last();
  CHECK(again.count() == 1);
}

TEST_CASE("Media desk: a tape's blocks are shown, moved and deleted", "[media][desk]") {
  const Folder folder;
  const auto tape = folder.path / "a.tap";
  {
    vitrine::media::TapeEdit edit(
        vitrine::media::open_medium(vitrine::media::make_blank(*vitrine::media::find_blank("tap"), {}), "a.tap"));
    (void)edit.add_file(0, {"one", {1, 2}, "CODE 100", {}});
    (void)edit.add_file(2, {"two", {3, 4}, "CODE 200", {}});
    vitrine::host::save_new_file(tape, edit.image());
  }
  Bench t;
  t.desk.open({tape});
  CHECK(t.view().panes[0].tape);
  CHECK(t.view().panes[0].rows.size() == 2);
  t.desk.act("blocks");
  REQUIRE(t.view().panes[0].rows.size() == 4);
  t.desk.act_all("row:2,row_to:3,earlier");
  CHECK(t.view().panes[0].rows[1].name.find("two") != std::string::npos);
  CHECK(t.view().panes[0].picked == 2);
  t.desk.act_all("undo,row:0,row_add:1,delete");
  CHECK(t.view().panes[0].rows.size() == 2);
  t.desk.act("save_changes");
  CHECK(vitrine::host::open_image(tape).volumes[0].files->list().size() == 1);
}

TEST_CASE("Media desk: files are saved to a folder, and a blank disk is made and opened", "[media][desk]") {
  const Folder folder;
  const auto a = disk(folder, "a.img", "pc-720", {{"one", {1}, {}, {}}, {"two", {2}, {}, {}}});
  Bench t;
  t.desk.open({a});
  t.save_to = folder.path;
  t.desk.act("save_all");
  for (int i = 0; i < 500 && t.view().busy; ++i) {
    std::this_thread::sleep_for(std::chrono::milliseconds(10));
    (void)t.desk.update();
  }
  CHECK_FALSE(t.view().busy);
  CHECK(std::distance(fs::directory_iterator(folder.path / "a"), fs::directory_iterator{}) == 2);
  t.save_to = folder.path / "new.d64";
  t.desk.act_all("create,blank:0,type:MINE,save_blank");
  CHECK(t.view().tabs.size() == 2);
  CHECK(t.view().panes[0].title == "new.d64");
}

TEST_CASE("Media desk: bytes of a file and of the disk are typed over, applied, undone and saved", "[media][desk]") {
  const Folder folder;
  const auto a = disk(folder, "a.img", "pc-720", {{"HELLO.TXT", {'h', 'e', 'l', 'l', 'o'}, {}, {}}});
  Bench t;
  t.desk.open({a});
  t.desk.act_all("row:0,bytes");
  REQUIRE(t.view().page == MediaDesk::Page::Bytes);
  CHECK(t.view().bytes.title == "HELLO.TXT");
  REQUIRE(t.view().bytes.rows.size() == 1);
  CHECK(t.view().bytes.rows[0].count == 5);
  t.desk.act_all("key:4,key:A");
  CHECK(t.view().bytes.waiting == 1);
  CHECK(t.view().bytes.rows[0].bytes[0] == 'J');
  CHECK_FALSE(t.view().changed); // it waits
  t.desk.act_all("type_bytes,type:EL,name");
  CHECK(t.view().bytes.waiting == 3);
  t.desk.act("bytes_back");
  CHECK(t.view().page == MediaDesk::Page::Files);
  CHECK(t.view().changed);
  const auto file = [&] {
    const auto& files = *t.desk.medium(0).files(0);
    return files.read(files.list()[0]).bytes;
  };
  CHECK(file() == std::vector<std::uint8_t>{'J', 'E', 'L', 'l', 'o'});
  t.desk.act("undo");
  CHECK(file()[0] == 'h');
  // the disk: searching finds the same bytes in their sector
  t.desk.act_all("disk_bytes,find,type:hello,name,next"); // its name in the folder comes first
  CHECK_FALSE(t.view().bytes.where.empty());
  const auto text = t.view().bytes.where;
  CHECK(text.starts_with("Track 0, side "));
  t.desk.act_all("find_all");
  REQUIRE(t.view().bytes.found.size() == 1);
  CHECK(t.view().bytes.found[0].label == "HELLO.TXT");
  t.desk.act_all("key:5,key:9,save_changes");
  CHECK(t.view().note.starts_with("Saved"));
  CHECK(file() == std::vector<std::uint8_t>{'Y', 'e', 'l', 'l', 'o'});
  // past the end nothing is written
  t.desk.act_all("row:0,bytes,type_bytes,type:much too long,name");
  CHECK(t.view().bytes.waiting == 0);
  CHECK_FALSE(t.view().note.empty());
}

TEST_CASE("Media desk: a disk's tracks lead to a sector's bytes", "[media][desk]") {
  const Folder folder;
  const auto a = disk(folder, "a.d64", "c64");
  Bench t;
  t.desk.open({a});
  t.desk.act("map");
  REQUIRE(t.view().page == MediaDesk::Page::Map);
  CHECK(t.view().map.tracks.size() == 35);
  t.desk.act_all("map_track:17,map_sector:0");
  CHECK(t.view().map.selected == "Track 18, sector 0");
  t.desk.act("map_bytes");
  REQUIRE(t.view().page == MediaDesk::Page::Bytes);
  CHECK(t.view().bytes.where == "Track 18, sector 0");
  t.desk.act("bytes_back");
  CHECK(t.view().page == MediaDesk::Page::Map);
  t.desk.act_all("key:Right,key:Down");
  CHECK(t.view().map.track == 18);
  CHECK(t.view().map.sector == 1);
  t.desk.act("close_tab");
  CHECK(t.view().page == MediaDesk::Page::Files);
}

TEST_CASE("Media desk: two disks compared, then two of their files", "[media][desk]") {
  const Folder folder;
  const auto a = disk(folder, "a.img", "pc-720", {{"ONE", {1, 2, 3}, {}, {}}, {"TWO", {5}, {}, {}}});
  const auto b = disk(folder, "b.st", "st", {{"ONE", {1, 9, 3}, {}, {}}, {"TWO", {5}, {}, {}}});
  Bench t;
  t.desk.open({a, b});
  t.desk.act("compare");
  CHECK_FALSE(t.view().note.empty()); // there is only one side
  t.desk.act_all("split,compare");
  REQUIRE(t.view().page == MediaDesk::Page::Compare);
  REQUIRE(t.view().compare.lines.size() == 2);
  CHECK(t.view().compare.lines[0].name == "ONE");
  CHECK(t.view().compare.lines[1].result == "same");
  t.desk.act("compare_line", 0);
  CHECK(t.view().compare.inside);
  REQUIRE(t.view().compare.lines.size() == 1);
  CHECK(t.view().compare.lines[0].name == "&1");
  t.desk.act("compare_up");
  CHECK(t.view().compare.lines.size() == 2);
  t.desk.act("compare_up");
  CHECK(t.view().page == MediaDesk::Page::Files);
}

TEST_CASE("Media desk: a tape's sound is shown, gone into and played", "[media][desk][tape-sound]") {
  const Folder folder;
  vitrine::media::TapeEdit tape(
      vitrine::media::open_medium(vitrine::media::make_blank(*vitrine::media::find_blank("tap"), {}), "a.tap"));
  (void)tape.add_file(0, {"GAME", std::vector<std::uint8_t>(100, 7), "CODE 32768", {}});
  vitrine::host::save_new_file(folder.path / "a.tap", tape.image());
  Config config;
  std::vector<std::int16_t> heard;
  double played = -1;
  MediaDesk::Around around;
  around.play = [&](const std::vector<std::int16_t>& s, int, int) {
    heard = s;
    played = 0;
  };
  around.stop_playing = [&] { played = -1; };
  around.played = [&] { return played; };
  MediaDesk desk(config, {}, around);
  desk.open({folder.path / "a.tap"});
  CHECK(desk.view().can_hear);
  desk.act("wave");
  REQUIRE(desk.view().page == MediaDesk::Page::Wave);
  CHECK(desk.view().wave.list.size() == 2);
  CHECK_FALSE(desk.view().wave.zoomed);
  desk.act_all("wave_part:1,play");
  CHECK(desk.view().wave.zoomed);
  CHECK(desk.view().wave.playing);
  CHECK_FALSE(heard.empty());
  CHECK(desk.view().wave.played >= 0);
  CHECK(desk.update()); // the line moves
  played = -1;
  (void)desk.update();
  desk.show_again();
  CHECK_FALSE(desk.view().wave.playing);
  desk.act_all("play,files");
  (void)desk.view();
  CHECK(played == -1); // leaving stops it
  desk.act_all("blocks,row:1,wave");
  CHECK(desk.view().wave.title.starts_with("Block 2"));
  CHECK(desk.view().wave.list.size() == 1);
}

TEST_CASE("Media desk: a file is shown as what it is, and saved so", "[media][desk][preview]") {
  const Folder folder;
  using vitrine::media::NewFile;
  auto disk =
      vitrine::media::open_medium(vitrine::media::make_blank(*vitrine::media::find_blank("pc-720"), {}), "a.img");
  vitrine::media::ImageEdit edit(disk);
  std::vector<std::uint8_t> screen(6912, 0);
  (void)edit.add(0, "", NewFile{"NOTES.TXT", {'H', 'i', '\r', '\n', 'y', 'o'}, "", ""});
  (void)edit.add(0, "", NewFile{"PIC.SCR", screen, "", ""});
  vitrine::host::save_new_file(folder.path / "a.img", edit.image());
  Config config;
  MediaDesk::Dialogs dialogs;
  dialogs.save = [&](const std::string&, const std::string& extension, const std::filesystem::path&,
                     std::function<void(std::filesystem::path)> chosen) { chosen(folder.path / ("out." + extension)); };
  MediaDesk desk(config, dialogs);
  desk.open({folder.path / "a.img"});
  desk.act("row", 0);
  CHECK(desk.view().preview == std::vector<std::string>{"Hi", "yo"});
  desk.act("show");
  REQUIRE(desk.view().page == MediaDesk::Page::Show);
  CHECK(desk.view().show.lines == std::vector<std::string>{"Hi", "yo"});
  desk.act("save_shown");
  CHECK(std::filesystem::file_size(folder.path / "out.txt") == 6);
  CHECK(desk.key("Right"));
  CHECK(desk.view().show.title == "PIC.SCR");
  REQUIRE(desk.view().show.picture != nullptr);
  CHECK(desk.view().show.picture->width == 256);
  desk.act("save_shown");
  CHECK(std::filesystem::exists(folder.path / "out.png"));
  desk.act("files");
  CHECK(desk.view().page == MediaDesk::Page::Files);
  CHECK(desk.view().thumbnail != nullptr);
  CHECK(desk.view().preview.empty());
}

TEST_CASE("Media desk: a disk is checked, and a repaired copy saved and opened", "[media][desk][check]") {
  const Folder folder;
  const auto a = disk(folder, "a.d64", "c64", {{"one", {1, 2, 3}, {}, {}}});
  vitrine::media::ImageEdit edit(vitrine::host::open_image(a));
  const std::vector<std::uint8_t> full = {0, 0, 0, 0};
  edit.write(357 * 256 + 4, full); // the map says that track 1 is
  vitrine::host::save_new_file(folder.path / "b.d64", edit.image());
  Bench t;
  t.desk.open({a});
  CHECK(t.view().can_check);
  t.desk.act("check");
  REQUIRE(t.view().page == MediaDesk::Page::Report);
  CHECK_FALSE(t.view().report.can_repair);
  t.desk.act("files");
  t.desk.open({folder.path / "b.d64"});
  CHECK(t.desk.key("F6"));
  REQUIRE(t.view().report.can_repair);
  CHECK(t.view().report.lines.size() > 1);
  t.save_to = folder.path / "report.txt";
  t.desk.act("save_report");
  CHECK(fs::file_size(t.save_to) > 10);
  t.save_to = folder.path / "c.d64";
  t.desk.act("save_repaired");
  INFO(t.view().note);
  CHECK(fs::exists(t.save_to));
  CHECK(t.view().panes[0].title == "c.d64");
  t.desk.act("check");
  CHECK_FALSE(t.view().report.can_repair);
  t.desk.act("files");
  t.desk.act("checksums");
  REQUIRE(t.view().page == MediaDesk::Page::Report);
  CHECK(t.view().report.copies);
  REQUIRE(t.view().report.lines.size() == 5);
  CHECK(t.view().report.lines[4].about.size() == 64);
}

TEST_CASE("Media desk: a whole folder is done with a report", "[media][desk][folder-job]") {
  const Folder folder;
  fs::create_directories(folder.path / "in");
  fs::rename(disk(folder, "a.d64", "c64", {{"one", {1, 2, 3}, {}, {}}}), folder.path / "in/a.d64");
  Bench t;
  t.desk.act("whole_folder");
  REQUIRE(t.view().page == MediaDesk::Page::Folder);
  CHECK(t.view().works.size() > 10);
  CHECK(t.view().works[0].selected);
  t.save_to = folder.path / "in"; // both dialogs give this one
  t.desk.act("choose_folder");
  while (t.view().busy) {
    std::this_thread::sleep_for(std::chrono::milliseconds(5));
    (void)t.desk.update();
  }
  REQUIRE(t.view().page == MediaDesk::Page::Report);
  REQUIRE(t.view().report.lines.size() == 1);
  CHECK(t.view().report.lines[0].result == "good");
  CHECK(fs::exists(folder.path / "in/in (files)/Report.txt"));
}

TEST_CASE("Media desk: a hard disk is divided, made, and a partition of it formatted", "[media][desk][hard-disk]") {
  const Folder folder;
  Bench t;
  t.save_to = folder.path / "disk.img";
  const auto kinds = vitrine::media::blanks();
  const auto pc = std::ranges::find(kinds, std::string_view("pc-hard-disk"), &vitrine::media::Blank::id);
  t.desk.act("create");
  t.desk.act("blank", static_cast<int>(pc - kinds.begin()));
  CHECK(t.view().divisible);
  CHECK(t.view().sizes.size() > 5);
  t.desk.act_all("blank_size:3,type:,parts:12:ONE rest:TWO,save_blank");
  INFO(t.view().note);
  REQUIRE(t.view().panes[0].volumes.size() == 2);
  CHECK(fs::file_size(t.save_to) >= 32u << 20);
  t.desk.act("volume", 1);
  CHECK(t.view().can_format);
  t.desk.act_all("format_volume,type:GAMES,name");
  CHECK(t.view().changed);
  CHECK(t.view().panes[0].what.find("GAMES") != std::string::npos);
  t.desk.act("undo");
  CHECK(t.view().panes[0].what.find("TWO") != std::string::npos);
}
