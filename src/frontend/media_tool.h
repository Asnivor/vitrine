// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace Rml {
class Context;
}

namespace vitrine::frontend {

// The media tool's window (docs/media-library.md): what a disk, tape, hard disk or CD image is, the files on it with a
// look at each, saving them, the image in another format, and blank media. The work is src/media's and
// host/media/image_tool's; this only shows it.
class MediaTool {
public:
  struct Row {
    std::string name, size, about;
    bool folder = false, selected = false;
  };
  struct Choice { // a partition, a format to convert to, a kind of blank medium
    std::string label, note;
    bool selected = false;
  };
  enum class Page { Files, Convert, Create };
  struct View {
    Page page = Page::Files;
    std::string title;             // the image's name; empty: none is open
    std::string what;              // "D64 (certain: size and name fit)  ·  CBM DOS "GAMES"  ·  12 KB free"
    std::string facts;             // "title: Lemmings  ·  author: DMA Design": what the file says of itself
    std::string problem;           // what stands in the way of seeing more
    std::vector<Choice> volumes;   // when there are several
    std::string folder;            // the open folder's path; empty: the top
    std::vector<Row> files;
    std::string selected;          // the selected file's name, with what is known about it below
    std::string selected_about;
    std::vector<std::string> preview;
    std::vector<Choice> formats;   // the Convert page's
    std::vector<std::string> losses;
    bool converted = false;        // a format is chosen and can be saved
    std::vector<Choice> blanks;    // the Create page's
    bool labelled = false;         // the chosen blank can have a name
    std::string note;              // how the last thing went
    bool can_convert = false, busy = false;
    bool can_change = false;       // files can be added, renamed and deleted
    bool changed = false;          // and have been, and aren't saved
    std::string naming;            // "folder" or "file": a name is being asked for
    std::optional<std::string> name; // what the name's field is to say now
  };
  struct Callbacks {
    // What was clicked, and which one: "open", "volume", "row", "up", "save_file", "save_all", "stop", "files", "convert",
    // "format", "save_converted", "create", "blank", "save_blank", "add", "folder", "rename", "name" (the name is typed),
    // "no_name", "delete", "save_changes", "save_copy", "discard".
    std::function<void(const std::string& action, int index)> act;
    std::function<void()> close;
  };

  MediaTool(Rml::Context* context, const std::filesystem::path& ui_dir, Callbacks callbacks);
  ~MediaTool();
  MediaTool(const MediaTool&) = delete;
  MediaTool& operator=(const MediaTool&) = delete;

  void show(const View& view); // opens the window, or updates it
  void close();
  void raise();
  [[nodiscard]] bool is_open() const;
  [[nodiscard]] std::string label() const; // what is typed as a name

private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

} // namespace vitrine::frontend
