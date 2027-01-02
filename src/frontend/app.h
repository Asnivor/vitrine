// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "automation/api.h"
#include "automation/lua/lua_host.h"
#include "cores/zxspectrum/tools/multiload.h"
#include "cores/zxspectrum/tools/snapshot_to_disk.h"
#include "cores/zxspectrum/tools/tape_to_disk.h"
#include "frontend/audio_output.h"
#include "frontend/debug/debug_tools.h"
#include "frontend/drive_sounds.h"
#include "frontend/emulation_thread.h"
#include "frontend/filmed_picture.h"
#include "frontend/host_input_sdl.h"
#include "frontend/hotkeys.h"
#include "frontend/key_presser.h"
#include "frontend/presenter.h"
#include "frontend/speed_meter.h"
#include "frontend/startup_screens.h"
#include "frontend/ui.h"
#include "host/artwork/artwork_service.h"
#include "host/avdump/av_dump.h"
#include "host/avdump/dump_settings.h"
#include "host/avdump/ffmpeg_tool.h"
#include "host/avdump/movie_video.h"
#include "host/config.h"
#include "host/firmware/firmware_manager.h"
#include "host/input/default_bindings.h"
#include "host/input/input_chain.h"
#include "host/media/drives.h"
#include "host/media/file_sums.h"
#include "host/media/recent_media.h"
#include "host/midi/midi_file.h"
#include "host/printer/dot_printout.h"
#include "host/session.h"
#include "host/shelf/game_shelf.h"
#include "host/typing/typist.h"
#include "host/video/beam.h"
#include "host/video/film_look.h"
#include "host/video/picture_crop.h"
#include "jukebox/playlist.h"
#include "jukebox/rip/rip.h"
#include "jukebox/rip/sid_ripper.h"
#include "jukebox/rip/vgm_recorder.h"
#include "jukebox/track.h"
#include "window/desk_dialogs.h"
#include "window/file_dialogs.h"

#include <SDL3/SDL.h>

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <future>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <thread>
#include <vector>

namespace vitrine::frontend {

// The GUI application: one window, one SDL_GPU device, the RmlUi shell and (when a machine is
// running) a host::Session. Everything emulator-related goes through the Session; this class only
// does windowing, presentation, pacing, host input and persistence.
class App {
public:
  struct Options {
    std::string core;                       // start this core immediately, skipping the launcher
    std::optional<std::uint64_t> pause_at;  // open the pause overlay after this many frames
    std::string pause_screen;               // with pause_at: "settings" opens the settings screen
    std::filesystem::path lua_script;       // run this Lua script alongside the machine
    std::string choose_core;                // select this core on the start screen
    bool show_shelf = false;                // the start screen with its games listed
    double beam = 0;                        // CRT-like motion as if the display made this many refreshes a frame
    std::vector<std::filesystem::path> shelf_folders;  // these folders on the shelf, looked through at once
    std::string find_music;                 // scan this tape, disk or snapshot for music at start
    std::string about;                                  // open the About window at start, on this page (window/about_window.h)
    bool media_tool = false;                            // open the media tool at start...
    std::vector<std::filesystem::path> media_tool_files; // ...with these
    std::vector<std::filesystem::path> games;            // start this game, on the machine it is for
    std::string media_tool_do;              // and do these there: "row:3,convert,format:1"
    bool show_firmware = false;             // open the launcher's firmware page
    bool firmware_one = false;              // the selected machine's only
    bool firmware_end = false;              // capture the last machine and ROM
    bool firmware_missing = false;          // the page's Missing required tab
    bool show_debug_tools = false;          // open the debug tools
    std::vector<std::filesystem::path> drop;  // treat these as dropped onto the window at start
    std::filesystem::path capture;          // save the window's picture here, then exit
    std::uint64_t capture_at_ms = 3000;     // ...this long after start
    int tab = 0;                            // ...after so many presses of Tab, half a second before
    std::string drag_window;                // at pause_at, not pausing: "tape:200,100" drags that window
    std::string click_keys;                 // "<frame>:<control>|<control>...": on-screen key clicks, one each 12 frames
    bool show_bar = false;                  // the menu bar shown while running, as after a mouse move
    std::string search;                     // typed into the launcher's search box at start
    std::string bezel;                      // draw this bezel (bezel.h's id) whatever the machine (screenshots)
  };

  explicit App(Options options);
  ~App();
  App(const App&) = delete;
  App& operator=(const App&) = delete;

  int run();

private:
  // Launcher: no machine. Running: emulating in real time. Halted: paused with the picture showing
  // (frame advance works). Menu: paused with the overlay open.
  enum class State { Launcher, Running, Halted, Menu };

  void handle_event(SDL_Event& event);
  void handle_hotkeys();
  void start_core(const std::string& core_id, std::optional<emu::SettingsValues> sync_override = std::nullopt);
  void stop_core();
  // The window's title: "Vitrine - <system> - <model>" while a machine runs, else "Vitrine".
  void update_window_title(const emu::CoreFactory* factory, const emu::SettingsValues* sync);
  void set_state(State state);
  void set_fast_forward(bool on);
  void step_emulation();
  // The emulation thread (docs/emulation-thread.md): whether it runs the frames now, and its step (lock held).
  [[nodiscard]] bool threaded_emulation() const;
  std::int64_t emulation_step();
  void run_frames(int count, bool with_audio, bool direct, bool racing = false);
  // Away from normal speed, sound plays in snatches unless the user turned it off.
  [[nodiscard]] bool racing_sound() const;
  // Running faster than normal for any reason: turbo, fast-forward, unthrottled, or a tape loading fast.
  [[nodiscard]] bool racing() const;
  // A tape loading as fast as the machine can go (Devices > Tape loading, or a capture as it loads).
  [[nodiscard]] bool tape_racing() const;
  void update_tape_racing();
  void render();
  void update_status();
  void save_config();
  void apply_host_settings();
  void update_info();
  void notify(const std::string& text);
  void open_view();
  void open_speed();
  void apply_speed_settings();
  void look_ahead(const emu::InputFrame& input);
  void update_beam(bool new_frame);
  void update_present_mode();
  void change_speed(int direction);
  void run_unthrottled(Uint64 budget_ns);
  void open_states(StatesScreen::Mode mode);
  void set_rewinding(bool on);
  [[nodiscard]] std::filesystem::path slot_path(int slot) const;
  [[nodiscard]] std::filesystem::path thumbnail_path(int slot) const;
  void save_slot(int slot);
  bool load_slot(int slot);
  void show_framebuffer_png(const std::vector<std::byte>& png);
  void open_media();
  void choose_media_file(int slot, bool add_only);
  [[nodiscard]] const std::vector<std::filesystem::path>* recent_entry(int slot, int entry) const;
  // Files (one, or a set chosen together) into a slot through host::load_media_set.
  // Files that the user chose for a slot: they go in, or the machine restarts and starts them (the setting
  // "insert_media"). True: it restarted.
  bool put_in(std::size_t slot, std::vector<std::filesystem::path> paths);
  void insert_media_files(std::size_t slot, std::vector<std::filesystem::path> paths, bool add_only = false);
  // Files dropped together: movies and firmware one by one, media as one set per slot.
  void handle_dropped_files(const std::vector<std::filesystem::path>& paths);
  void record_movie(bool from_power_on);
  void play_movie(const std::filesystem::path& path);
  void stop_movie();
  void mark_chapter();
  void change_chapters(const std::function<void(std::vector<host::Chapter>&)>& change);
  void save_movie();
  void update_movie();
  void update_needed_media();
  void update_drive_status();
  void update_artwork();
  void open_artwork();
  [[nodiscard]] const BezelModel* bezel_model() const;
  [[nodiscard]] const BezelModel* machine_monitor() const;
  // its tube for the CRT picture style: none when the view's "Phosphor mask" is off
  [[nodiscard]] BezelTube machine_tube() const;
  [[nodiscard]] BezelFit bezel_fit() const;
  void update_bezel_text();
  // The box art clicked: the release's pictures in the viewer, the machine paused meanwhile.
  void open_box_art();
  // After every emulated frame: the drives' sounds into `audio` (the frame's samples, about to go to
  // the device), or, with no audio, just keeping up with the drives.
  void drive_sound_frame(std::span<std::int16_t> audio);
  // The MD5 of a medium Session holds (computed once per file).
  [[nodiscard]] const std::string& media_md5(const host::InsertedMedia& media);
  void update_rewind_racing();
  void update_keyboard();
  void update_tape_panel();
  void update_disk_panel();
  void toggle_tape_panel();
  // The session's timeline (app_timeline.cpp).
  void start_timeline();
  void update_timeline();
  void toggle_timeline();
  void go_to(host::Timeline::Position position);
  void save_timeline_movie(std::optional<host::Timeline::Position> from, host::Timeline::Position to);
  void save_timeline_video(std::optional<host::Timeline::Position> from, host::Timeline::Position to);
  void update_movie_video();
  // Re-shoot: a movie filmed again in other looks (app_reshoot.cpp).
  struct Reshoot;
  void open_reshoot(const std::filesystem::path& movie = {});  // none: it asks for one
  void choose_reshoot_movie();
  void load_reshoot(const std::filesystem::path& path);
  void restart_reshoot_preview();
  void move_reshoot_preview(int seconds);
  void go_reshoot_preview(std::uint64_t frame);
  [[nodiscard]] std::filesystem::path reshoot_picture(host::FilmLook look, int width);
  void make_reshoot_videos();
  void start_reshoot_job(std::size_t index);
  void cancel_reshoot();
  void update_reshoot();
  void show_reshoot();
  void show_reshoot_settings();
  void set_reshoot_look(const host::FilmLook& look); // the user's own
  void change_reshoot(const std::string& page, const emu::SettingsValues& values);
  void mark_reshoot(int end); // where the videos begin (0), end (1), or both anew (2)
  [[nodiscard]] ReshootTool::Callbacks reshoot_callbacks();
  [[nodiscard]] FilmedPicture& filmed_picture();
  std::shared_ptr<Reshoot> reshoot_;
  // The media tool: looking into images, converting and making them (app_media_tool.cpp).
  void open_media_tool(const std::vector<std::filesystem::path>& files = {});
  void update_media_tool();
  [[nodiscard]] bool media_tool_may_close();
  [[nodiscard]] host::MediaDesk::Around media_tool_around();
  std::unique_ptr<SoundPlayer> media_sound_; // the media tool's
  std::unique_ptr<host::MediaDesk> media_desk_;
  bool media_tool_busy_ = false; // it was saving when it was last looked at
  std::unique_ptr<FilmedPicture> filmed_picture_;  // goes after ui_: RmlUi must have stopped
  void keep_session();
  [[nodiscard]] std::string movie_author() const;
  std::unique_ptr<host::MovieVideo> movie_video_;  // a stretch being made into a video
  std::filesystem::path movie_video_path_;
  int movie_video_said_ = 0;  // tenths done, last shown
  void toggle_disk_panel();
  // The cartridge panel (backlog 15), for a core with a cartridge port.
  void update_cart_panel();
  // The joystick ports swapped (InputChain::set_ports_swapped), remembered per game: by the SHA-1s of the media in,
  // under the core's "port_swap" in the config. Applied when the media change (or the session starts).
  void update_port_swap();
  void toggle_port_swap();
  [[nodiscard]] std::vector<std::string> media_sha1s() const;
  // The first joystick by the cursor keys (InputChain::set_keyboard_joystick), remembered the same way.
  void set_keyboard_joystick(bool on);
  void toggle_keyboard_joystick();
  // Whether a medium that is in has an entry under this key of the core's; and an entry made or taken away for each.
  [[nodiscard]] bool remembered_for_media(std::string_view key) const;
  void remember_for_media(std::string_view key, bool on);
  std::string port_swap_media_key_;
  void toggle_cart_panel();
  void insert_blank_tape_if_empty();
  void close_window(const std::string& id);
  void set_window_place(const std::string& id, std::optional<std::pair<float, float>> place);
  [[nodiscard]] std::optional<std::pair<float, float>> window_place(const std::string& id);
  std::map<std::string, std::pair<float, float>> window_places_;  // where floating windows were left
  bool window_places_loaded_ = false;
  void open_tape_disk_tool();
  void save_tape_disk(bool insert);
  void capture_tape_disk();
  void capture_tape_disk_loading();
  // The running core's own menu (Ui::set_core_menu): its input recordings (RZX) and tools.
  void update_core_menu();
  // Machine settings saved but not yet in the running machine (it restarts to apply them).
  [[nodiscard]] bool sync_settings_pending() const;
  void restart_machine(bool new_settings, std::optional<emu::SettingsValues> sync = std::nullopt);
  void offer_preset_for_media(std::size_t slot, std::vector<std::filesystem::path> paths,
                              const emu::MediaNeedsConfig& need);
  void insert_queued_disk(int index);
  void core_menu(const std::string& id);
  // An RZX recording played from its start, on the model it was made on, paused first with a notice
  // (so a video or a movie can be started before it runs).
  void play_input_recording(const std::filesystem::path& path);
  void finish_input_recording();
  void adopt_tape_disk_capture(const std::vector<std::uint8_t>& snapshot, int tape_block,
                               std::vector<std::uint8_t> core_screen);
  void update_tape_disk_capture();
  // The jukebox's music finder (docs/jukebox.md §5): a tape, disk or snapshot scanned for AY music on
  // a worker thread, and the browser of what it found.
  struct MusicScan {
    std::string media;  // what is scanned, as shown
    std::string game;   // the name tunes are saved under
    std::thread worker;
    std::atomic<bool> cancel{false};
    std::atomic<bool> done{false};
    std::atomic<std::uint64_t> frames{0};
    std::atomic<std::size_t> found{0};
    std::atomic<std::size_t> medium{0}, media_count{1};  // which of the set is being scanned
    jukebox::RipResult result;  // when done
    // a C64's media: its SID music, as PSIDs (`result` then has only the machine and frames)
    std::atomic<bool> sid{false};
    std::vector<jukebox::RippedSid> sids;
    std::string error;          // when done, if it failed
    std::vector<bool> selected;
    bool shown_done = false;
    std::uint64_t shown_frames = 0;
  };
  // A game's media scanned as one set (a tape's sides, disks): files (read on the worker, a zip's
  // media each on their own), or media already read (a running machine's), on `machine` if given.
  void start_music_scan(std::vector<std::filesystem::path> files);
  void start_music_scan(std::vector<jukebox::NamedMedium> media, const std::string& machine);
  void launch_music_scan(std::vector<std::filesystem::path> files, std::vector<jukebox::NamedMedium> media,
                         const std::string& machine, const std::string& label);
  void choose_music_scan_file();
  void update_music_scan();
  // The jukebox player's Now playing panel, while the AY music core runs.
  void update_now_playing();
  void advance_song();  // at a song's end: fade it out, then the next song (the last stops at the first)
  void step_song(int step);
  std::string now_playing_shown_;
  // the playing file's songs (for their lengths), and whether the output is turned down for a fade
  std::string jukebox_tracks_key_;
  std::vector<jukebox::Track> jukebox_tracks_;
  bool jukebox_fading_ = false;
  // The music file in the player: its name and bytes, as they went in; and the song playing.
  [[nodiscard]] std::optional<std::pair<std::string, std::vector<std::uint8_t>>> current_music_file() const;
  void save_music_file_as();
  void export_current_song();
  void add_to_playlist(int song);
  void play_playlist();
  void save_playlist();
  void export_playlist();
  // Renders tracks of one .ay file into an audio file the user picks (WAV, FLAC, MP3...).
  void export_audio(const std::string& name, std::vector<std::uint8_t> file, std::vector<int> songs,
                    const std::string& source_name = {});
  std::vector<jukebox::PlaylistEntry> playlist_;
  // A row of the jukebox's mix: a channel's mute or level (0-2: the AY's A-C, 3: the beeper, 11-16: the
  // SAA's 1-6) or a reverb setting (20-23; kReverbToggle turns it on or off). Cosmetic settings, kept.
  static constexpr int kReverbToggle = 99;
  void change_channel(int channel, int step, bool toggle_mute, bool reset);
  struct JukeboxRow {
    int id;
    std::string name, level_key, mute_key;  // no mute key: a level only
    bool reverb;
  };
  // the rows for the chips the music in the jukebox uses, then the reverb's
  [[nodiscard]] std::vector<JukeboxRow> jukebox_rows() const;
  void show_music_browser();
  void stop_music_scan(bool wait);
  void play_found_tune(int index);
  // nullopt if nothing was saved (and the user told why)
  std::optional<std::filesystem::path> save_found_tunes_ay();
  void open_found_tunes();
  void render_found_tunes(const std::string& format);
  [[nodiscard]] std::filesystem::path jukebox_dir();
  std::unique_ptr<MusicScan> music_scan_;
  // Types what loads a game, once the machine is on. A key of the user's own stops it.
  void type_script(std::string_view script);
  std::unique_ptr<host::Typist> typist_; // null: nothing to type
  bool tape_disk_armed_ = false;
  bool tape_racing_ = false;  // tape_racing() when last looked at (the status and present mode follow it)
  std::vector<std::uint8_t> tape_disk_loading_screen_;  // the disk's SCREEN (empty: the capture's own)
  std::string tape_disk_screen_from_;
  [[nodiscard]] std::filesystem::path tape_disk_screen(std::span<const std::uint8_t> screen);
  bool press_control(const std::string& name);
  void reset_machine(bool power);
  void keyboard_click(const std::string& control);
  // This frame's input: the host's, plus any on-screen keyboard presses.
  const emu::InputFrame& latch_input();
  // A key drawn in the machine's own picture (a single-board computer's), pressed while the mouse is held on it.
  void press_picture_key(const SDL_MouseButtonEvent& click);
  void hold_picture_key();
  // The mouse on the machine's axes: a light gun's follow the pointer over the picture, a mouse's
  // (category "Mouse") take its movement since the last frame.
  void pointer_axes();
  void record_video();
  // Asks for a video's file, with the writer chosen in the Recording settings.
  void choose_video_file(std::function<void(std::filesystem::path path, const host::DumpSettings& settings)> chosen);
  void start_video(std::filesystem::path path, host::DumpSettings settings);
  void open_recording_settings();
  [[nodiscard]] std::string recording_note() const;
  [[nodiscard]] std::string ffmpeg_path() const;
  void get_ffmpeg();
  void update_ffmpeg_download();
  void update_vibration();
  void tape_action(const std::string& action, bool reopen_media = true);
  void check_vsync_rate();
  // The start screen: the machine (and model) selected in its list, and the picture on its screen.
  // (`sync`: with these settings, not the saved ones)
  void select_machine(const std::string& core_id, const std::string& model = {}, const emu::SettingsValues* sync = nullptr);
  // The game shelf (app_shelf.cpp).
  host::GameShelf& shelf();
  [[nodiscard]] std::vector<std::filesystem::path> shelf_folders() const;
  void wire_shelf();
  void scan_shelf();
  void stop_shelf_scan();
  void update_shelf();
  void update_shelf_art();
  void list_shelf();
  [[nodiscard]] const host::ShelfGame* selected_game();
  void select_game(int row);
  void pick_game_model(const std::string& core, const std::string& model);
  void play_game();
  // `type`: with what its user would type, whatever the setting says.
  void start_game(const host::ShelfGame& game, const emu::CoreFactory& factory, emu::SettingsValues sync,
                  bool type = false);
  // What is in the machine that is on, to be gone on with from the start screen; that screen's card; and the going on.
  void keep_continue();
  void show_continue();
  void continue_last();
  // The machine that is on restarts, set up as it is, with these files in, and starts them.
  void run_files(const std::vector<std::filesystem::path>& files);
  // The same for what is in a slot already.
  void run_slot(std::size_t slot);
  // The files behind a slot's queue, the one that is in first; empty when that came from no file.
  [[nodiscard]] std::vector<std::filesystem::path> slot_files(std::size_t slot) const;
  [[nodiscard]] std::string slot_source(std::size_t slot) const; // "C:/games/x.zip|disk1.dsk", or empty
  void work_out_sums(std::size_t slot);
  void update_sums();
  // A game's file, or the disks of one, on the machine they are for, as the shelf would start them.
  void play_files(const std::vector<std::filesystem::path>& files);
  [[nodiscard]] emu::SettingsValues machine_sync(const emu::CoreFactory& factory) const;
  void keep_machine_sync(const emu::CoreFactory& factory, const emu::SettingsValues& sync);
  [[nodiscard]] std::filesystem::path screen_path(const std::string& core_id, const std::string& model, bool startup) const;
  void keep_screen();
  void update_startup_screen();
  void start_model(const std::string& core_id, const std::string& model);
  host::FirmwareManager& firmware();
  void show_firmware(const std::string& core);
  [[nodiscard]] std::string selected_core() const {
    return selected_factory_ != nullptr ? selected_factory_->info().id : std::string();
  }
  [[nodiscard]] std::vector<const emu::CoreFactory*> firmware_cores() const;
  void update_firmware();
  void list_firmware(const std::vector<host::FirmwareResolution>& results);
  void choose_firmware(const std::string& id, bool clear);
  void list_artwork(const emu::CoreFactory& factory, std::vector<Ui::FirmwareRow>& rows);
  void choose_artwork(const std::string& id, bool clear);
  // A dropped file that is a known ROM is installed; returns true if it was one.
  bool install_firmware(const std::filesystem::path& path);
  void stop_video();
  // The sound chips' writes as a VGM log (docs/jukebox.md §7a), from now until stopped.
  void record_vgm();
  void finish_vgm();
  // While recording video every frame is rendered with sound and handed to the dumper.
  [[nodiscard]] emu::RunFlags frame_flags(bool render, bool audio) const;
  void dump_frame();
  // Renders the frame again into an offscreen texture and saves it as a PNG (dev captures).
  // The window's contents at that size, drawn again somewhere they can be read back: 0xAARRGGBB. `video`: a frame to
  // show first. Empty if the graphics card refused.
  [[nodiscard]] std::vector<std::uint32_t> draw_window(Uint32 w, Uint32 h, const emu::VideoView* video, bool debug);
  void capture_window(SDL_GPUTexture* swapchain_format_source, Uint32 w, Uint32 h);
  Uint64 start_ns_ = 0;
  bool captured_ = false;
  bool show_firmware_at_start_ = false;
  [[nodiscard]] std::filesystem::path data_dir(std::string_view key, std::string_view fallback) const;
  // The machine's battery-backed memory (emu::SaveRam), kept in userdata/saveram between sessions.
  [[nodiscard]] std::filesystem::path save_ram_path() const;
  void restore_save_ram();
  void attach_printer();
  void attach_midi();
  void finish_midi();
  void save_printout(bool finished);
  void keep_save_ram();
  void save_saved_games(bool now);
  void new_card(std::size_t slot);
  void copy_card(std::size_t slot);
  std::optional<std::filesystem::path> save_card_file(std::string_view name, const emu::MediaBay::Written& card);
  std::string save_ram_problem_; // why the last try failed
  // Decision 20: media the machine has written, saved to their files when the "write_back" option is on.
  void update_written_media();
  void keep_written_media(bool stopping = false);
  void keep_image_changes(bool stopping);
  [[nodiscard]] host::ImageChangesPolicy image_changes_policy() const;
  Uint64 written_media_checked_ns_ = 0;
  std::map<std::string, unsigned> cards_gone_back_; // a card's file, and Session::times_gone_back() as it was saved
  std::map<std::string, std::uint64_t> written_media_saved_;  // the file, and the hash of what was last saved there
  void open_settings();
  // The machine's own settings (its core menu): Machine, Picture & sound, Devices, Controls.
  void open_core_settings(const std::string& tab = {});
  void process_capture(const host::HostInput& raw);
  void restore_default_bindings();
  // what: "hotkeys", "machine", "machines" (their controls) or "everything"
  void reset_to_defaults(const std::string& what);
  void reset_everything();
  void read_config();
  void set_key_priority(KeyPriority priority);
  void tell_of_clash(const std::string& key);

  host::Config config_;
  std::filesystem::path config_path_;

  SDL_Window* window_ = nullptr;
  SDL_GPUDevice* device_ = nullptr;
  std::unique_ptr<Presenter> presenter_;
  std::unique_ptr<AudioOutput> audio_;
  std::unique_ptr<Ui> ui_;
  std::unique_ptr<DebugTools> debug_;
  std::unique_ptr<frontend::EmulationThread> emu_thread_;
  std::unique_lock<std::mutex>* frame_lock_ = nullptr; // the main loop's hold on the emulation thread's lock
  bool threaded_logged_ = false;                       // (for the log: where the machine last ran)
  std::unique_ptr<DriveSounds> drive_sounds_;
  // what the media screen's Recent lists show, per slot, so a click finds its file
  std::vector<std::vector<host::RecentMedia::Entry>> recent_shown_;
  int tape_panel_docked_ = 0;            // -1 docked left, 1 right, 0 floating or hidden
  std::string tape_panel_last_ = "floating";  // where Shift+F7 brings it back to
  std::string tape_panel_name_;          // the tape it last listed
  std::size_t tape_panel_blocks_ = 0;
  int disk_panel_docked_ = 0;
  host::DriveReports drive_reports_;
  int disk_panel_drive_ = 0;  // the drive the disk panel shows
  int cart_panel_docked_ = 0;
  std::optional<cores::zx::TapeToDiskPlan> tape_disk_plan_;  // the tool's, while it is open
  std::optional<cores::zx::Snapshot> tape_disk_snapshot_;     // the snapshot route's capture
  // a multi-load game's set: its tape (as captured: the image and where it was) and the drive
  struct TapeDiskMultiload {
    std::vector<std::uint8_t> tape;
    cores::zx::MultiloadOptions options;
  };
  std::optional<TapeDiskMultiload> tape_disk_multiload_;
  void show_tape_disk_capture();
  std::string tape_disk_name_;
  std::string tape_disk_source_;  // where the tape came from (the disk is saved beside it)
  int tape_disk_screens_ = 0;
  std::string disk_panel_last_ = "floating";
  std::string cart_panel_last_ = "floating";
  std::vector<std::filesystem::path> pending_drops_;  // files of a drop still arriving (SDL_EVENT_DROP_*)
  std::vector<std::int16_t> mixed_audio_;  // a frame's audio with the drive sounds added
  // Box art and media scans (Vitrine > "Box art and media scans"): created when first needed.
  std::unique_ptr<host::ArtworkService> artwork_;
  std::map<std::string, std::string> media_md5_;  // SHA-1 -> MD5
  std::filesystem::path tape_scan_;               // for the datacorder: the current tape's scan
  std::filesystem::path disk_scan_;               // the current disk's scan (a disk-shaped one)
  float disk_scan_aspect_ = 0;                    // its width over its height
  std::string box_art_md5_;                        // the medium whose artwork is the box art
  bool resume_after_viewer_ = false;               // the machine was running when the viewer opened
  Uint64 disk_motor_seen_ns_ = 0;                 // when a drive's motor was last seen running
  std::unique_ptr<SdlHostInput> host_input_;
  std::unique_ptr<FileDialogs> dialogs_;

  emu::SettingsValues host_settings_;
  emu::SettingsValues view_settings_;
  emu::SettingsValues devices_settings_;  // tape, disk, keyboard and artwork options (in the core menu)
  emu::SettingsValues speed_settings_;
  emu::SettingsValues dump_settings_; // how video is recorded (host::dump_schema)
  Hotkeys hotkeys_;
  host::HostInput host_state_;  // this loop's physical input, minus keys held for hotkeys

  std::unique_ptr<host::Session> session_;
  KeyPriority key_priority_ = KeyPriority::Vitrine; // the running machine's
  host::Bindings default_bindings_; // the running machine's, before the user's changes
  host::InputChain input_chain_;  // rebuilt for each session (it refers to the core's controller)
  std::unique_ptr<automation::Api> api_;
  std::unique_ptr<automation::LuaHost> lua_;
  bool lua_started_ = false;
  int exit_code_ = 0;

  // Key capture for rebinding: which binding, and what was already held when it started.
  struct Capture {
    std::string page;  // "controls" | "hotkeys"
    std::string name;
    host::Binding::Device column; // the one clicked, which Delete clears: a key or button goes in its own
    host::HostInput baseline;
    std::uint64_t started_ns = 0;
    std::string first_key; // an analogue control's key for left or up, while the other is waited for
  };
  std::optional<Capture> capture_;

  Options options_;
  State state_ = State::Launcher;
  const emu::VideoView* ahead_ = nullptr;  // instant response's picture, while it is newer than the machine's own
  double ahead_seconds_ = 0;               // what looking ahead takes, smoothed
  bool ahead_too_slow_ = false;            // it was given up for this session
  host::BeamClock beam_clock_;
  Uint64 frame_came_ns_ = 0;  // when the newest frame was first drawn
  std::unique_ptr<host::GameShelf> shelf_;
  std::string shelf_search_;
  bool shelf_recent_ = false;                                // the games last played come first
  std::vector<std::size_t> shelf_found_;                     // the games listed, by their index on the shelf
  std::vector<host::Recognised::Machine> shelf_machines_;    // the selected game's
  int shelf_selected_ = -1;                                  // its row
  // Its box art, looked for once it has been selected for a moment.
  Uint64 shelf_art_due_ = 0;
  std::string shelf_art_core_, shelf_art_md5_;
  std::unique_ptr<host::GameShelf::Progress> shelf_progress_;
  std::future<std::vector<host::ShelfGame>> shelf_scan_;     // (after the progress it writes)
  Uint64 shelf_note_due_ = 0;
  struct PlayingGame {
    host::ShelfGame game;
    std::string core;
    emu::SettingsValues sync;
  };
  std::optional<PlayingGame> playing_;                       // the shelf's game in the running machine
  const emu::CoreFactory* selected_factory_ = nullptr;     // the machine selected on the start screen
  std::optional<emu::SettingsValues> selected_sync_;
  std::string selected_model_;
  std::uint64_t needed_due_ns_ = 0;                        // when to say what an empty machine lacks (0: not)
  std::uint64_t startup_due_ns_ = 0;                       // when to have its start-up screen taken (0: not)
  std::unique_ptr<StartupScreens> startup_screens_;
  bool running_ = true;
  bool frame_ready_ = false;
  bool fast_forward_ = false;
  bool rewinding_ = false;
  bool turbo_ = false;
  std::optional<SDL_GPUPresentMode> present_mode_;
  int present_wanted_ = -1;         // update_present_mode()'s last choice: 0 no wait, 1 mailbox, 2 vsync
  std::uint64_t skip_counter_ = 0;  // manual frame skip: frames since the last rendered one
  bool rewind_exhausted_noted_ = false;
  int current_slot_ = 1;
  std::filesystem::path movie_path_;
  host::PictureCrop crop_; // the borders off the picture shown, where the core's settings ask for it
  std::optional<host::RecordingCrop> dump_crop_; // the recording's
  std::unique_ptr<host::AvDumper> dumper_;
  bool dump_display_ = false; // it records the picture as the window shows it
  host::DownloadProgress ffmpeg_progress_;
  std::future<void> ffmpeg_download_;         // valid while ffmpeg is being fetched
  std::unique_ptr<jukebox::VgmRecorder> vgm_; // recording the sound chips (needs session_: stopped first)
  std::filesystem::path vgm_path_;
  // MIDI out kept in a file (the machine's "Record MIDI out"): written as the session ends, and every few seconds
  std::unique_ptr<host::MidiFileWriter> midi_;
  std::filesystem::path midi_path_;
  std::uint64_t midi_saved_frame_ = 0;
  // a printer of dots' printout (the ZX Printer), as a picture: written as the session ends, and every few seconds
  std::unique_ptr<host::DotPrintout> printout_;
  std::filesystem::path printout_path_;
  std::uint64_t printout_saved_frame_ = 0;
  std::unique_ptr<host::FirmwareManager> firmware_;
  std::string firmware_core_; // whose firmware the page shows; empty: every machine's
  struct FirmwareCheck {
    ~FirmwareCheck() { progress.stop = true; }
    std::vector<emu::FirmwareRequirement> requirements;
    host::FirmwareManager::Progress progress;
    std::future<std::vector<host::FirmwareResolution>> results; // (last: it is waited for before the rest goes)
  };
  struct SumsJob {
    ~SumsJob() { stop = true; }
    std::size_t slot = 0;
    std::string path;
    std::atomic<std::uint64_t> done{0}, all{0};
    std::atomic<bool> stop{false};
    std::uint64_t said = ~std::uint64_t{0};
    std::future<std::vector<host::FileSums>> sums; // (last: it is waited for before the rest goes)
  };
  std::unique_ptr<SumsJob> sums_job_;             // while the checksums of what is in a slot are worked out
  std::unique_ptr<FirmwareCheck> firmware_check_; // while the page's files are read (after the manager it uses)
  std::filesystem::path dump_path_;
  Uint64 movie_saved_at_ = 0;
  bool frame_advance_pending_ = false;
  std::optional<Uint64> frame_advance_held_since_;  // set while the frame-advance hotkey is held
  Uint64 last_ticks_ns_ = 0;
  Uint64 last_mouse_move_ns_ = 0;
  float pointer_x_ = -1.0f, pointer_y_ = -1.0f;    // where the pointer was, and whether it moves the picture's controls
  bool pointer_leads_ = true;                      // or a gamepad's stick, whichever moved last
  float mouse_rel_x_ = 0.0f, mouse_rel_y_ = 0.0f;  // movement since the last frame, for a mouse's axes
  // A machine's mouse (the SAM's, the C64's 1351: relative axes) takes the host's once the picture is clicked: hidden
  // and held in the window, every movement its own. The menu (or anything that stops the machine) gives it back.
  bool mouse_captured_ = false;
  bool mouse_on_ui_ = false; // the button held went down on the menu bar or a panel, not on the picture
  [[nodiscard]] bool machine_has_mouse() const;
  void set_mouse_captured(bool on);
  frontend::SpeedMeter speed_meter_;
  double fps_ = 0;
  // On-screen keyboard: its layout, and the keys its clicks hold down.
  std::vector<emu::KeyboardRow> keyboard_layout_;
  KeyPresser keyboard_keys_;
  std::optional<std::size_t> picture_key_;  // the button of the key in the picture that the mouse holds down
  int picture_key_frames_ = 0;              // and for how long yet, at least
  bool rewind_paused_for_racing_ = false;  // rewind suspended by the "rewind_racing" setting
  bool rewind_suspended_before_racing_ = false;
  double time_debt_ = 0;  // seconds of emulation owed
};

} // namespace vitrine::frontend
