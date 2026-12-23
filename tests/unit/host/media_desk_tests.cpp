// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The media tool without its window: what clicks, keys and drags do.

#include "host/media/desk/media_desk.h"
#include "host/media/image_tool.h"
#include "media/create/blank.h"

#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <iterator>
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
