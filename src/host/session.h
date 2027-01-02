// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"
#include "emu/midi_module.h"
#include "host/frame_digest.h"
#include "host/media/image_changes.h"
#include "host/media/media_files.h"
#include "host/midi/roland_module.h"
#include "host/movie/movie_session.h"
#include "host/rewind/rewinder.h"
#include "host/state/save_ram_file.h"
#include "host/timeline/timeline.h"

#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace vitrine::host {

class Debugger;

struct SessionOptions {
  bool deterministic = true;
  // Resolves the core's firmware (see FirmwareManager::provider); empty = none available.
  emu::FirmwareProvider firmware;
  emu::MessageSink message;
  // The machine's writes to images read from their files (Session::add_media_file): kept nowhere by default.
  ImageChangesPolicy image_changes;
};

// A medium added to one of the core's MediaBay slots.
struct InsertedMedia {
  std::size_t slot = 0;
  std::string name;
  std::string path;
  std::string sha1;                // a streamed medium's: "sampled:<hex>" (see Session::add_media_file)
  std::vector<std::uint8_t> image; // empty for a streamed medium, which the core reads from `path`
};

// The SHA-1 field's prefix for a medium the core reads from its file (Session::add_media_file).
inline constexpr std::string_view kSampledMediaPrefix = "sampled:";

// Finds a medium for movie playback: given a recorded event (name, path hint, SHA-1), returns its
// bytes or nullopt. The caller checks the SHA-1.
using MediaResolver = std::function<std::optional<std::vector<std::uint8_t>>(const MediaEvent& event)>;
// Looks where each medium was recorded from, then beside the movie.
[[nodiscard]] MediaResolver file_media_resolver(std::filesystem::path movie_dir);

// The emulator minus the window: one running core plus everything the host layers around it.
// Contains no UI, no GPU, no audio device and no threads, so the GUI, the headless CLI and tests
// all drive exactly the same code (plan §4): core lifecycle, frames, media, states, rewind and
// movies.
class Session {
public:
  // Throws on failure: invalid settings, missing firmware, core construction errors.
  Session(const emu::CoreFactory& factory, emu::SettingsValues sync_settings, emu::SettingsValues settings,
          SessionOptions options = {});
  ~Session();
  Session(const Session&) = delete;
  Session& operator=(const Session&) = delete;

  [[nodiscard]] const emu::CoreFactory& factory() const { return *factory_; }
  // How this session was made (a second session for the same machine is made the same way).
  [[nodiscard]] const SessionOptions& options() const { return options_; }
  [[nodiscard]] emu::Core& core() { return *core_; }
  [[nodiscard]] const emu::Core& core() const { return *core_; }
  [[nodiscard]] const emu::ControllerDefinition& controller() const { return core_->controller(); }
  [[nodiscard]] const emu::SettingsValues& sync_settings() const { return sync_settings_; }
  [[nodiscard]] const emu::SettingsValues& settings() const { return settings_; }

  // An input frame shaped for this core's controller, all controls at rest.
  [[nodiscard]] emu::InputFrame make_input() const { return emu::InputFrame(controller()); }

  emu::FrameResult run_frame(const emu::InputFrame& input, emu::RunFlags flags = {});

  // Instant response (docs/instant-response.md): the picture `frames` frames from now if the controls stay as they are. The
  // machine runs that far and its state is put back, so call it once the last frame's sound and picture have been used:
  // core().video() isn't part of the state and may show the picture ahead until the next frame. Null while a movie is
  // playing or a debugger is attached. The picture is good until the next call.
  [[nodiscard]] const emu::VideoView* look_ahead(const emu::InputFrame& input, int frames);

  // Digest of the most recent frame's video and audio.
  [[nodiscard]] FrameDigest digest() const;
  // The most recent frame's sound as the user hears it: the machine's, with its MIDI sound module's if it has one. The
  // digest is the machine's alone.
  [[nodiscard]] emu::AudioView audio() const { return mixed_ ? *mixed_ : core_->audio(); }

  void put_settings(emu::SettingsValues settings);

  // A complete savestate: a session header (core id + canonical SyncSettings JSON) and the core's
  // state. Loading rejects a state from another core or with different SyncSettings, and on any
  // failure restores the core to exactly how it was before the attempt. A successful load is a jump
  // to another timeline, so it empties the rewind buffer.
  [[nodiscard]] std::vector<std::byte> save_state();
  void load_state(std::span<const std::byte> state);

  // The state as text, for diffing.
  [[nodiscard]] std::string dump_state_text();

  // ---- media (plan §7) ----
  // All media changes go through the Session so a recording movie can log them. Throws if the core
  // has no such slot or rejects the image.
  // Each slot has a queue (docs/media-queue.md); insert is add-then-select, eject selects nothing.
  void insert_media(std::size_t slot, std::vector<std::uint8_t> image, std::string name, std::string path = {});
  void eject_media(std::size_t slot);
  // Appends to the slot's queue (going in if nothing is in); returns the new entry's index.
  std::size_t add_media(std::size_t slot, std::vector<std::uint8_t> image, std::string name, std::string path = {});
  // A medium too large to read into memory (host::kStreamedMediaBytes and up: an Amiga hard disk of gigabytes), which
  // the core reads from its file as it goes (MediaBay::add_file), or gets whole if it can't. Its identity is
  // host::sampled_sha1, recorded as "sampled:<hex>". Throws std::runtime_error if the file can't be read, or is of
  // gigabytes and the core takes only whole images.
  std::size_t add_media_file(std::size_t slot, const std::filesystem::path& path, std::string name);
  void insert_media_file(std::size_t slot, const std::filesystem::path& path, std::string name);
  // A medium as read_media_files gives it: read into memory, or streamed (MediaFile::streamed).
  void insert_media(std::size_t slot, MediaFile file);
  std::size_t add_media(std::size_t slot, MediaFile file);
  void select_media(std::size_t slot, std::optional<std::size_t> index);
  void remove_media(std::size_t slot, std::size_t index);
  // Winds a slot's medium (a tape) to a position (a block). Logged by a recording movie; not part
  // of media_history(), which describes the queues (a state already holds the tape's position).
  void seek_media(std::size_t slot, std::size_t position);
  // The inserted medium's write-protect tab (MediaBay::set_write_protected), logged in a movie.
  void set_write_protected(std::size_t slot, bool on);
  // Every medium added this session, in order.
  [[nodiscard]] const std::vector<InsertedMedia>& media() const { return media_; }
  // Per queue entry of the slot, the index in media() of the file it came from.
  [[nodiscard]] std::vector<std::size_t> queue_sources(std::size_t slot) const {
    return slot < queue_sources_.size() ? queue_sources_[slot] : std::vector<std::size_t>{};
  }
  // A medium the machine has written to (a disk saved to), with the file it came from: what the host saves
  // when media are written back (decision 20). Only entries that are their file's only entry (a file split
  // into a disk's sides can't be written back as one).
  struct WrittenMedium {
    std::size_t slot = 0;
    std::size_t index = 0;   // in the slot's queue
    std::string name;        // the file's name, as inserted
    std::string path;        // where it came from (may be "archive.zip|entry", or empty)
    std::string extension;   // the format it is written in, without the dot
    std::vector<std::uint8_t> image;  // empty: not saved, as `note` says
    bool converted = false;           // another format than its file's
    std::string note;                 // for the user
  };
  [[nodiscard]] std::vector<WrittenMedium> written_media() const;
  // ---- changes to large images (images read from their files: add_media_file) ----
  // With SessionOptions::image_changes.keep, an image's changes from earlier sessions (host/media/image_changes.h) are
  // put back as it goes in, and this saves the new ones: at once, or (`now` false, for calls every second or two) once
  // the machine has stopped writing. Never while a movie records or plays, nor after one has played: a movie's disks
  // are as it recorded them, and what it writes is not the user's.
  void save_image_changes(bool now);
  // A change of policy: keeping starts with the next image to go in.
  void set_image_changes(const ImageChangesPolicy& policy) { image_changes_.set_policy(policy); }
  // With image_changes.write_image too: the changes written into the images themselves. The last thing before the
  // session goes, since the images are then no longer the ones the machine opened.
  void write_images();
  // The file the slot's inserted medium came from (one file may be several entries: a disk's sides).
  [[nodiscard]] const InsertedMedia* current_media(std::size_t slot) const;
  // Every media change this session (frames not set), which rebuilds the queues exactly when
  // replayed onto a fresh machine with replay_media().
  [[nodiscard]] const std::vector<MediaEvent>& media_history() const { return media_history_; }
  void replay_media(const std::vector<MediaEvent>& history, const std::vector<InsertedMedia>& media);

  // ---- movies (plan §8.3) ----
  // Starts recording from the current state. From power-on (frame 0 of a fresh session) the movie
  // needs no anchor; otherwise the counters are reset and the state is stored as its anchor. Media
  // already inserted is recorded as frame-0 events.
  void start_recording(std::string author);
  // Starts playing `movie`, which must be for this core and these sync settings. All its media is
  // resolved and verified first. Throws with a user-facing message.
  void start_playback(Movie movie, const MediaResolver& resolver);
  void stop_movie() { movie_.reset(); }
  // A chapter at this moment of the movie being recorded; its title, or nothing when none is.
  std::optional<std::string> mark_chapter();

  // ---- a printer (emu::Printer) ----
  // Called after each frame in which the machine printed, with the bytes (the CLI's --printer, the GUI's print
  // file). Not for the frame re-run after a rewind step, which would print its bytes twice.
  void set_printer_sink(std::function<void(std::span<const std::uint8_t>)> sink) { printer_sink_ = std::move(sink); }
  // Likewise for a printer of dots (the ZX Printer): its width in dots and the rows it finished.
  void set_printer_dots_sink(std::function<void(int, std::span<const std::uint8_t>)> sink) {
    printer_dots_sink_ = std::move(sink);
  }
  // Likewise for text recognised beside a ZX Printer's dots.
  void set_printer_text_sink(std::function<void(std::span<const char>)> sink) { printer_text_sink_ = std::move(sink); }
  // And for one of whole pictures (the Loopy's stickers).
  void set_printer_picture_sink(std::function<void(const emu::Printer::PrintedPicture&)> sink) {
    printer_picture_sink_ = std::move(sink);
  }
  [[nodiscard]] bool has_printer() const;
  [[nodiscard]] bool prints_pictures() const;
  // the width in dots of the machine's printer of dots (0: none)
  [[nodiscard]] int printer_dot_width() const;

  // ---- MIDI out (emu::MidiOut) ----
  // Called after each frame in which the machine sent MIDI, with the bytes and their times (the CLI's --midi, the
  // GUI's MIDI file). Not for the frame re-run after a rewind step, as for the printer.
  void set_midi_sink(std::function<void(std::span<const emu::MidiOut::Byte>)> sink) { midi_sink_ = std::move(sink); }
  [[nodiscard]] bool has_midi_out() const;

  // ---- battery-backed memory (emu::SaveRam): nullopt from a core without any ----
  [[nodiscard]] std::optional<std::vector<std::uint8_t>> save_ram() const;
  [[nodiscard]] std::string save_ram_name() const;
  void load_save_ram(std::span<const std::uint8_t> data);
  // False once a movie has put the defaults in: what the machine holds is no longer the user's, so it
  // must not be kept over theirs.
  [[nodiscard]] bool save_ram_is_users() const { return save_ram_is_users_; }
  // Its file, read in now if it is there and written from here on by update_save_ram(), to be called every couple of
  // seconds, and with `now` before the session ends (host/state/save_ram_file.h). Both throw std::runtime_error for a
  // file that can't be read or written.
  void keep_save_ram_in(std::filesystem::path file);
  void update_save_ram(bool now);
  // How often a state or rewinding has put earlier saved games into the machine: whoever keeps them in files copies the
  // newer ones first.
  [[nodiscard]] unsigned times_gone_back() const { return times_gone_back_; }
  [[nodiscard]] MovieSession* movie() { return movie_ ? &*movie_ : nullptr; }
  [[nodiscard]] const MovieSession* movie() const { return movie_ ? &*movie_ : nullptr; }
  // True once, after the frame in which playback reached the end of the movie.
  [[nodiscard]] bool take_movie_ended() { return std::exchange(movie_ended_, false); }

  // ---- rewind (plan §8.2) ----
  // While enabled, a state is captured before frames, at the rewinder's interval.
  void enable_rewind(const RewindConfig& config);
  void disable_rewind() { rewinder_.reset(); }
  // BizHawk's "Toggle Rewind": stop capturing (keeping what is stored) without discarding the buffer.
  void set_rewind_suspended(bool suspended) { rewind_suspended_ = suspended; }
  [[nodiscard]] bool rewind_suspended() const { return rewind_suspended_; }
  // See Rewinder::set_interval_scale.
  void set_rewind_interval_scale(std::uint32_t scale) {
    if (rewinder_) {
      rewinder_->set_interval_scale(scale);
    }
  }
  [[nodiscard]] const Rewinder* rewinder() const { return rewinder_ ? &*rewinder_ : nullptr; }
  // Steps back: loads the newest captured state from before the previous frame. The caller then runs
  // one frame (with the same input as originally, if replaying) so the picture is fresh - BizHawk's
  // rewind. Returns false when there is nothing older to go back to.
  bool rewind_step();

  // ---- the timeline (host/timeline/timeline.h, docs/session-timeline.md) ----
  // While enabled, everything played is kept: input, media changes, and a state every few seconds.
  void enable_timeline(const TimelineConfig& config);
  void disable_timeline() { timeline_.reset(); }
  [[nodiscard]] Timeline* timeline() { return timeline_ ? &*timeline_ : nullptr; }
  [[nodiscard]] const Timeline* timeline() const { return timeline_ ? &*timeline_ : nullptr; }
  // Takes the machine to a moment of the timeline. Playing on from there starts a new take; nothing played is lost.
  // Not while a movie records or plays. Throws std::runtime_error, leaving the machine as it was.
  void go_to(Timeline::Position position);
  // The play from `from` to `to`, which must lie on one path without a break in it (Timeline::anchor_of), as a movie.
  // Without `from`: as far back as it goes unbroken. The machine itself is left alone: a second one does the work.
  [[nodiscard]] Movie timeline_movie(Timeline::Position to, std::optional<Timeline::Position> from, std::string author);
  // Something outside the machine changed its memory or registers (a debugger's or a script's write), so its input alone
  // no longer explains it.
  void machine_changed() {
    if (timeline_) {
      timeline_->disturbed();
    }
  }

  // ---- the debugger (host/debug/debugger.h) ----
  // The session's debugger, made on first use and shared by everything that wants one (the GUI's debug tools,
  // Lua's memory callbacks). A Debugger made separately (tests) registers itself instead while it exists.
  [[nodiscard]] Debugger& debugger();
  void set_debugger(Debugger* debugger) { debugger_ = debugger; }
  // Called at the start of every frame, before anything else (RAM Watch's frozen values are written here).
  void set_before_frame(std::function<void()> fn) { before_frame_ = std::move(fn); }

private:
  // A core the debugger holds part-way through a frame is put back to the frame's end first.
  void settle_debugger();
  void sync_with_header(emu::StateArchive& archive);
  void load_state_keep_rewind(std::span<const std::byte> state);
  [[nodiscard]] std::vector<std::byte> write_state();
  [[nodiscard]] Timeline::Machine timeline_machine();
  [[nodiscard]] Movie new_movie(std::string author) const;
  // Loads a route's state and runs its stretches: on this session, or on another of the same machine.
  void follow(const Timeline& timeline, const Timeline::Route& route, const std::vector<InsertedMedia>& media);
  void apply_media_event(const MediaEvent& event);
  // The slot's inserted medium if it is one read from its file.
  [[nodiscard]] std::optional<ImageChangesKeeper::Medium> file_medium(std::size_t slot) const;
  // After a state load: see ImageChangesKeeper::state_loaded.
  void follow_loaded_images(bool keep_previous);
  [[nodiscard]] bool keeps_image_changes() const { return !movie_ && media_are_users_; }
  // Carries out a media change, keeping the history, and logs it to a recording movie.
  void do_media(MediaEvent event, std::vector<std::uint8_t> image);
  void clear_media();
  // After a state load: a state from before a medium was added leaves the queue shorter (see
  // emu::MediaQueue); the history follows it.
  void reconcile_media();
  [[nodiscard]] emu::MediaBay& media_bay();

  const emu::CoreFactory* factory_;
  SessionOptions options_;
  emu::SettingsValues sync_settings_;
  emu::SettingsValues settings_;
  std::unique_ptr<emu::Core> core_;
  bool last_lagged_ = false;
  std::unique_ptr<Rewinder> rewinder_;
  bool rewind_suspended_ = false;
  std::optional<Timeline> timeline_;
  bool replaying_ = false;           // following a route: not new play, and nothing outside hears of it
  bool save_ram_is_default_ = true;  // no battery-backed memory of the user's was put in
  std::vector<std::byte> capture_buffer_;  // reused every capture
  std::vector<std::byte> look_buffer_;     // look_ahead's, reused
  std::vector<std::uint32_t> look_pixels_;
  emu::VideoView look_picture_;
  std::vector<InsertedMedia> media_;
  std::vector<MediaEvent> media_history_;
  std::vector<std::vector<std::size_t>> queue_sources_;  // per slot, per queue entry: its index in media_
  std::optional<MovieSession> movie_;
  std::vector<std::pair<std::string, std::vector<std::uint8_t>>> movie_media_;  // sha1 -> image (playback)
  bool movie_ended_ = false;
  bool skip_media_at_frame0_ = false;
  bool save_ram_is_users_ = true;
  std::optional<SaveRamFile> save_ram_file_;
  unsigned times_gone_back_ = 0;
  void save_ram_goes_back(); // the machine is about to get an earlier one
  ImageChangesKeeper image_changes_;
  bool media_are_users_ = true; // false once a movie has put its own in
  std::function<void(std::span<const std::uint8_t>)> printer_sink_;
  std::function<void(int, std::span<const std::uint8_t>)> printer_dots_sink_;
  std::function<void(std::span<const char>)> printer_text_sink_;
  std::function<void(const emu::Printer::PrintedPicture&)> printer_picture_sink_;
  std::function<void(std::span<const emu::MidiOut::Byte>)> midi_sink_;
  // the sound module on the MIDI out (emu/midi_module.h), made when the machine first plays a note
  std::unique_ptr<RolandModule> midi_module_;
  emu::MidiModuleChoice midi_choice_;
  bool midi_module_tried_ = false;
  std::optional<emu::AudioView> mixed_; // this frame's sound with the module's
  void play_midi_module();
  void choose_midi_module();
  bool rewound_ = false;  // the next frame redraws a rewind step: its printing is not passed on
  Debugger* debugger_ = nullptr;
  std::unique_ptr<Debugger> own_debugger_;  // (declared after core_: it goes first, while the core is there)
  std::function<void()> before_frame_;
  void save_ram_to_defaults();
};

} // namespace vitrine::host
