// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <filesystem>
#include <functional>
#include <optional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace Rml {
class Context;
class ElementDocument;
}

namespace vitrine::frontend {

// The machine's media slots (tape deck, disk drives...): each slot's queue with the medium that is
// in, Insert / Add / Eject, and per queue entry Insert and Remove (docs/media-queue.md).
// Which file types a slot takes is the core's call (emu::MediaSlot::extensions).
class MediaScreen {
public:
  struct Slot {
    std::string label;      // "Tape"
    std::string inserted;   // file name, or empty
    std::string formats;    // "TZX, TAP, PZX" - shown as a hint
    std::vector<std::string> queue;
    int current = -1;       // the queue entry that is in
    bool queues = true;     // offers "Add to queue"
    // Files recently put in this slot, newest first (host::RecentMedia): a click puts one back in.
    // An entry of several files is a set chosen together.
    std::vector<std::vector<std::filesystem::path>> recent;
    // The inserted medium's write-protect tab (a disk's), or nullopt where it has none.
    std::optional<bool> write_protected;
    bool card = false;     // a memory card's slot: new ones can be made, and the one in it saved as a file
    bool runnable = false; // the inserted medium came from a file: the machine can restart and start it
  };
  // A tape deck's transport, shown under its slot.
  struct Tape {
    bool present = false;
    bool playing = false;
    bool recording = false;
    bool can_record = false;  // the deck has RECORD (decision 20)
    bool loaded = false;      // a tape with something on it (else only Record shows: it puts in a blank tape)
    std::string status;
    std::vector<std::string> blocks;
    int current = -1;
  };
  struct Callbacks {
    std::function<void(const std::string& action)> tape;  // play, stop, rewind, record, next, prev
    std::function<void(int slot)> insert;  // choose a file: it goes in (a zip's others queue)
    std::function<void(int slot)> add;     // choose a file: it queues
    std::function<void(int slot)> eject;
    std::function<void(int slot, int entry)> select;
    std::function<void(int slot, int entry)> remove;
    std::function<void(int slot, int entry)> recent;  // insert that recent file
    std::function<void(int slot, int entry)> forget;  // take it off the recent list
    std::function<void(int slot)> run;                 // restart the machine and start what is in
    std::function<void(int slot)> protect;             // flip the inserted medium's write-protect tab
    std::function<void(int slot)> new_card;
    std::function<void(int slot)> copy_card;
    std::function<void()> close;
    std::function<void(int slot)> checksums; // work out those of what is in
  };

  MediaScreen(Rml::Context* context, const std::filesystem::path& ui_dir, Callbacks callbacks);
  ~MediaScreen();
  MediaScreen(const MediaScreen&) = delete;
  MediaScreen& operator=(const MediaScreen&) = delete;

  void open(std::vector<Slot> slots, Tape tape);
  void close();
  // A slot's checksums under it: lines of a name and a sum (a file's name has no sum), or what to say instead. The
  // next open() with something else in the slot takes them away.
  void show_sums(int slot, std::vector<std::pair<std::string, std::string>> lines, std::string note);
  // opens a slot's Recent dropdown, as its button does (for --pause-screen media:recent:<slot>)
  void open_recent(int slot);
  [[nodiscard]] bool is_open() const;
  // The document, for the menu bar to place it as a dropdown.
  [[nodiscard]] Rml::ElementDocument* document() const;

private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

} // namespace vitrine::frontend
