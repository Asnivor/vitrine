// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"
#include "emu/services.h"

#include <cstdint>
#include <filesystem>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <vector>

namespace vitrine::host {

// What becomes of the machine's writes to an image too large to hold in memory (Session::add_media_file).
struct ImageChangesPolicy {
  bool keep = false;        // in a file beside the image, put back when the image next goes in
  bool write_image = false; // and from there into the image itself as the machine stops (Session::write_images)
};

// A changes file (".vtd", beside its image): the parts of the image the machine has written, over an image that is
// left as it was.
struct ImageChanges {
  struct Part {
    std::uint64_t offset = 0;
    std::vector<std::uint8_t> bytes;
  };
  std::string image_identity;   // sampled_sha1 of the image they belong to
  std::uint64_t image_size = 0; // in bytes
  // They were being written into the image when this was saved, which may have stopped half way: the image's identity
  // may differ, and putting every part over it gives the right disk whatever was done.
  bool going_in = false;
  std::vector<Part> parts;
};

[[nodiscard]] std::filesystem::path image_changes_path(const std::filesystem::path& image);
// nullopt if there is no such file. Throws std::runtime_error if it is damaged or can't be read.
[[nodiscard]] std::optional<ImageChanges> load_image_changes(const std::filesystem::path& file);
// Written whole beside the old one, then put in its place, so a crash leaves one or the other. Throws on failure.
void save_image_changes(const std::filesystem::path& file, const ImageChanges& changes);
// Writes a changes file's parts into its image, then deletes it (and its backup). Throws on failure, the changes file
// still there to finish the job from.
void write_changes_into_image(const std::filesystem::path& image);

// Keeps each slot's large image's changes file in step with the machine (the Session's; docs/amiga.md, "Large hard
// disks").
class ImageChangesKeeper {
public:
  // The slot's medium, when it is read from its file.
  struct Medium {
    std::size_t source = 0; // the Session's index for it
    std::filesystem::path path;
  };

  void set_policy(const ImageChangesPolicy& policy) { policy_ = policy; }
  [[nodiscard]] const ImageChangesPolicy& policy() const { return policy_; }

  // A medium has just gone into the slot (nullopt: none, or not one read from its file): puts its changes back.
  void inserted(emu::MediaBay& bay, std::size_t slot, const std::optional<Medium>& medium,
                const emu::MessageSink& message);
  // The slot's medium is no longer followed (it is going out, or a movie has the machine).
  void forget(std::size_t slot);
  void forget_all() { slots_.clear(); }
  // A state has been loaded: what is in the slot, and what it holds, is now the state's. `keep_previous`: the changes
  // file as it is becomes the backup before the next save (not for rewind, which loads states all the time).
  void state_loaded(const emu::MediaBay& bay, std::size_t slot, const std::optional<Medium>& medium,
                    bool keep_previous);
  // Saves the slot's changes if there are new ones: at once, or (`now` false, for calls every second or two) when the
  // machine has written nothing since the last call, so a file system isn't caught half way through an update.
  void save(const emu::MediaBay& bay, std::size_t slot, bool now, const emu::MessageSink& message);
  // Writes every image's changes into it (if the policy says so). The machine must be finished with.
  void write_images(const emu::MessageSink& message);

private:
  struct Slot {
    Medium medium;
    std::string identity;
    std::uint64_t size = 0;
    std::uint64_t seen_writes = 0;  // MediaBay::file_writes at the last look
    std::uint64_t saved_writes = 0; // ...and when last saved
    std::uint64_t saved_hash = 0;   // of the parts last saved or put back
    bool unsaved = false;           // a state was loaded: the counts no longer tell
    bool keep_previous = true;      // the file as it is becomes the backup at the next save
    int deferred = 0;               // looks in a row that found the machine still writing
  };

  ImageChangesPolicy policy_;
  std::vector<std::optional<Slot>> slots_;
  std::set<std::filesystem::path> followed_; // every image whose changes file is this session's to write
};

} // namespace vitrine::host
