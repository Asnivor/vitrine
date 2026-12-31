// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace vitrine::emu {

// Optional capabilities a core may expose through Core::service<T>(). Hosts and tools must
// degrade gracefully when one is absent (BizHawk's service model).
enum class ServiceId : std::uint32_t {
  MemoryDomains = 1,
  Debuggable = 2,
  MediaBay = 3,
  TapeDeck = 4,
  DriveLight = 5,
  Disassembler = 6,
  Tracer = 7,
  ExecHooks = 8,
  OnScreenKeyboard = 9,
  DriveActivity = 10,
  DiskInfo = 11,
  SnapshotExport = 12,
  InputRecording = 13,
  SoundChipLog = 14,
  SaveRam = 15,
  CartridgeInfo = 16,
  Printer = 17,
  MidiOut = 18,
  Vibration = 19,
};

// ---- Memory domains ---------------------------------------------------------------------------

enum class Endian { Little, Big };

class MemoryDomain {
public:
  virtual ~MemoryDomain() = default;
  [[nodiscard]] virtual std::string_view name() const = 0;
  [[nodiscard]] virtual std::uint64_t size() const = 0;
  [[nodiscard]] virtual Endian endian() const { return Endian::Little; }
  [[nodiscard]] virtual int word_size() const { return 1; }
  [[nodiscard]] virtual bool writable() const { return true; }
  [[nodiscard]] virtual std::uint8_t peek(std::uint64_t address) const = 0;
  virtual void poke(std::uint64_t address, std::uint8_t value) = 0;
};

// A domain over a byte array the core owns. Addresses wrap at the array size.
class ByteSpanDomain final : public MemoryDomain {
public:
  ByteSpanDomain(std::string name, std::span<std::uint8_t> bytes, bool writable = true)
      : name_(std::move(name)), bytes_(bytes), writable_(writable) {}

  void rebind(std::span<std::uint8_t> bytes) { bytes_ = bytes; }

  [[nodiscard]] std::string_view name() const override { return name_; }
  [[nodiscard]] std::uint64_t size() const override { return bytes_.size(); }
  [[nodiscard]] bool writable() const override { return writable_; }
  [[nodiscard]] std::uint8_t peek(std::uint64_t address) const override { return bytes_[address % bytes_.size()]; }
  void poke(std::uint64_t address, std::uint8_t value) override {
    if (writable_) {
      bytes_[address % bytes_.size()] = value;
    }
  }

private:
  std::string name_;
  std::span<std::uint8_t> bytes_;
  bool writable_;
};

class MemoryDomains {
public:
  static constexpr ServiceId kId = ServiceId::MemoryDomains;
  virtual ~MemoryDomains() = default;

  [[nodiscard]] virtual std::span<MemoryDomain* const> domains() = 0;
  [[nodiscard]] virtual MemoryDomain* main_memory() = 0;

  [[nodiscard]] MemoryDomain* find(std::string_view name) {
    for (MemoryDomain* d : domains()) {
      if (d->name() == name) {
        return d;
      }
    }
    return nullptr;
  }
};

// ---- Debugging --------------------------------------------------------------------------------

struct RegisterValue {
  std::string name;
  std::uint64_t value = 0;
  std::uint8_t bits = 8;
};

class Debuggable {
public:
  static constexpr ServiceId kId = ServiceId::Debuggable;
  virtual ~Debuggable() = default;

  [[nodiscard]] virtual std::vector<RegisterValue> registers() const = 0;
  // Returns false if the register is unknown or read-only.
  virtual bool set_register(std::string_view name, std::uint64_t value) = 0;
  [[nodiscard]] virtual std::uint64_t total_cycles() const = 0;
};

// ---- Disassembly and tracing (BizHawk's IDisassemblable and ITraceable) ------------------------

struct Disassembly {
  std::string text;  // in the CPU's usual notation
  int length = 1;    // bytes
};

class Disassembler {
public:
  static constexpr ServiceId kId = ServiceId::Disassembler;
  virtual ~Disassembler() = default;

  [[nodiscard]] virtual std::string cpu_name() const = 0;     // "Z80"
  [[nodiscard]] virtual std::string pc_register() const = 0;  // the register name in Debuggable
  // The instruction at `address` as the CPU sees memory now, read without side effects.
  [[nodiscard]] virtual Disassembly disassemble(std::uint64_t address) const = 0;
};

struct TraceLine {
  std::string disassembly;  // address, bytes and instruction; or an event such as "====IRQ===="
  std::string registers;    // empty for an event
};

class Tracer {
public:
  static constexpr ServiceId kId = ServiceId::Tracer;
  virtual ~Tracer() = default;

  // What the columns are, for the top of a trace file.
  [[nodiscard]] virtual std::string trace_header() const = 0;
  // While set, called before each instruction and as interrupts are taken. An empty function
  // stops tracing. Not part of the state; tracing does not change emulation.
  virtual void set_trace_sink(std::function<void(const TraceLine&)> sink) = 0;
};

// Breakpoints and the like (BizHawk's execute callbacks).
class ExecHooks {
public:
  static constexpr ServiceId kId = ServiceId::ExecHooks;
  virtual ~ExecHooks() = default;

  // While set, called with the address of each instruction before it runs. An empty function
  // removes it. Not part of the state; the hook must not change the machine.
  virtual void set_exec_hook(std::function<void(std::uint64_t address)> hook) = 0;

  // For tools that follow the program, such as the jukebox's music ripper: before each instruction,
  // its address and the stack pointer, and whether an interrupt has just been taken (this is the
  // handler's first instruction); and each write to an I/O port. Not part of the state; the hooks
  // must not change the machine. False if the core has no such hook. An empty function removes it.
  struct Step {
    std::uint64_t pc = 0;
    std::uint64_t sp = 0;
    bool interrupt = false;
  };
  virtual bool set_step_hook(std::function<void(const Step&)> /*hook*/) { return false; }
  virtual bool set_port_write_hook(std::function<void(std::uint64_t port, std::uint8_t value)> /*hook*/) {
    return false;
  }
  // Each read or write of the CPU's RAM (not ROM or I/O), its address, as it happens: which memory a routine uses.
  virtual bool set_ram_access_hook(std::function<void(std::uint64_t address, bool write)> /*hook*/) { return false; }
};

// ---- Drive activity (drive sounds) ------------------------------------------------------------

// What a machine's disk drives are doing, for the frontend's drive sounds: they are mixed into the
// sound the user hears, outside emulation, so nothing here may change the machine.
class DriveActivity {
public:
  static constexpr ServiceId kId = ServiceId::DriveActivity;
  virtual ~DriveActivity() = default;

  struct Drive {
    std::string kind;            // the mechanism, which picks the samples: "3inch", "3.5inch"
    bool motor = false;          // spinning
    bool disk = false;           // a disk is in
    std::uint64_t steps = 0;     // tracks the head has moved, ever (the difference is what matters)
    int step_ms = 6;             // the time one step takes, for spacing several in a frame
    std::uint64_t bumps = 0;     // steps that knocked the head against its stop, ever (the 1541's bump:
                                 // its DOS steps past track 1 to find it); counted in `steps` too
    int cylinder = -1;           // where the head is; -1: the core doesn't say
  };
  [[nodiscard]] virtual std::vector<Drive> drives() const = 0;
};

// ---- Disk information (the disk panel) ----------------------------------------------------------

// What the disk in each drive holds, read off its tracks (devices/storage/floppy/analysis), for the
// disk information panel. Read-only: nothing here changes the machine.
class DiskInfo {
public:
  static constexpr ServiceId kId = ServiceId::DiskInfo;
  virtual ~DiskInfo() = default;

  struct Sector {
    std::uint8_t c = 0, h = 0, r = 0, n = 0;
    int bytes = 0;
    bool deleted = false, id_crc_error = false, data_crc_error = false, no_data = false, weak = false;
  };
  struct Track {
    int cylinder = 0, side = 0;
    bool present = false;
    bool unusual = false;  // differs from the disk's usual layout, or has a flagged sector
    std::vector<Sector> sectors;
  };
  struct File {
    std::string name;
    std::int64_t size = 0;
    std::string detail;  // "BASIC LINE 10", "CODE 32768,6912"
    bool hidden = false;
  };
  struct Report {
    std::string name;        // the medium's name
    int cylinders = 0, sides = 0;
    std::string layout;      // "9 sectors of 512 bytes"
    std::string protection;  // empty when none is recognised
    std::string filesystem;  // empty when not recognised
    bool boot_sector = false;
    std::string label;
    std::int64_t free_bytes = -1;
    std::vector<File> files;
    std::vector<Track> tracks;
  };
  struct Live {
    int cylinder = 0; // the head; -1: the core doesn't say
    bool motor = false;
  };
  // The drive's disk (nullopt: no disk). Kept until the disk changes, so it is cheap to ask again.
  [[nodiscard]] virtual std::optional<Report> disk_report(int drive) const = 0;
  [[nodiscard]] virtual Live disk_live(int drive) const = 0;
  [[nodiscard]] virtual int disk_drives() const = 0;
  // The media slot (its id) that holds the drive's medium, when the drive isn't one of the usual disk slots
  // ("disk"/"disk2" and the like): e.g. a Microdrive's "mdr1". Empty: the frontend finds it by the usual ids.
  [[nodiscard]] virtual std::string drive_slot_id(int drive) const {
    (void)drive;
    return {};
  }
};

// ---- Snapshot export ------------------------------------------------------------------------

// The running machine as the system's own snapshot file (the ZX Spectrum's .z80), for tools that
// rebuild a game from its memory (the tape-to-+3-disk tool). It is taken at the next instruction
// boundary: request one, run a frame, then collect it. Emulation is unaffected.
class SnapshotExport {
public:
  static constexpr ServiceId kId = ServiceId::SnapshotExport;
  virtual ~SnapshotExport() = default;

  [[nodiscard]] virtual std::string snapshot_extension() const = 0;  // "z80"
  virtual void request_snapshot() = 0;
  // The snapshot, once taken (and then forgotten); nullopt until then.
  [[nodiscard]] virtual std::optional<std::vector<std::uint8_t>> take_snapshot() = 0;

  // A capture made as a tape loads (the tape-to-disk tool's automatic route). Armed, the machine is
  // captured each time a tape block's data has finished loading, and the loading screen kept as the
  // tape drew it; when the tape stops for good, the last capture is the game the moment loading
  // ended. Optional: a core without tapes leaves these as they are.
  struct LoadCapture {
    std::vector<std::uint8_t> snapshot;     // as take_snapshot's
    std::vector<std::uint8_t> loading_screen;  // the system's screen format (the Spectrum's 6912 bytes), or empty
    int next_block = -1;  // the tape block after the last one loaded (where a multi-load goes on)
  };
  virtual void arm_load_capture(bool /*armed*/) {}
  // The loading screen as the tape left it: the screen when the last tape block that drew a picture
  // finished (whether or not a capture is armed), in the system's screen format; empty if none yet.
  [[nodiscard]] virtual std::vector<std::uint8_t> tape_loading_screen() const { return {}; }
  [[nodiscard]] virtual bool load_capture_armed() const { return false; }
  [[nodiscard]] virtual std::optional<LoadCapture> take_load_capture() { return std::nullopt; }
};

// The system's own input-recording format, which its other emulators play and make too (the ZX
// Spectrum's RZX): a snapshot, then for each frame what the machine read from its ports and when its
// interrupt came. Playing one is a medium - the MediaBay's slot recording_slot() takes it and it
// starts at once - so movies and savestates record it like any other. Played, the machine ignores
// the controller. Recording is the host's to drive: start it, collect each frame after it has run
// (the core keeps only the frame just run, so run_frame allocates nothing), then finish to get the
// file. A savestate loaded while recording winds the recording back to the state's frame.
class InputRecording {
public:
  static constexpr ServiceId kId = ServiceId::InputRecording;
  virtual ~InputRecording() = default;

  [[nodiscard]] virtual std::string recording_format() const = 0;     // "RZX"
  [[nodiscard]] virtual std::string recording_extension() const = 0;  // "rzx"
  [[nodiscard]] virtual std::size_t recording_slot() const = 0;

  struct Playback {
    bool loaded = false;    // a recording is in its slot
    bool playing = false;   // and still playing (false once it ends or is stopped)
    std::uint64_t frame = 0;   // frames played
    std::uint64_t frames = 0;  // frames in the recording
    bool out_of_step = false;  // the machine read more ports than recorded: playback stopped there
    std::string creator;       // the emulator that recorded it
  };
  [[nodiscard]] virtual Playback playback() const = 0;
  // Stops playing where it is: the machine carries on from there, played live.
  virtual void stop_playback() = 0;

  // Starts recording from a snapshot taken at the next instruction. False if it can't (a recording
  // is playing).
  virtual bool start_recording() = 0;
  // While a recording plays: stops it where it is and records on from there, keeping what was
  // played, so the finished file is the recording so far and then the new play. False if none plays.
  virtual bool take_over_recording() = 0;
  [[nodiscard]] virtual bool recording() const = 0;
  [[nodiscard]] virtual std::uint64_t recorded_frames() const = 0;
  // After each frame run while recording.
  virtual void collect_recorded_frame() = 0;
  // Ends the recording: the file, or an error message (nothing was recorded, a frame overflowed).
  struct Finished {
    std::vector<std::uint8_t> file;
    std::string error;
  };
  virtual Finished finish_recording() = 0;
};

// ---- On-screen keyboard ----------------------------------------------------------------------

// One printed legend of a key, where the real keyboard has it. A keyboard style (KeyboardStyle)
// decides how each place is drawn.
struct KeyLegend {
  enum class Place {
    Above,        // printed on the case above the key (the 48K's keyword and colour names)
    Top,          // small, at the top of the key (the Spectrum+'s extended-mode words)
    Middle,       // on the key, above the main legend (the Spectrum+'s keyword and symbol)
    Main,         // the key's own character or name
    TopRight,     // on the key, top right (the 48K's red symbol, or block graphic)
    BottomRight,  // on the key, bottom right (the 48K's keyword)
    Below,        // printed on the case below the key
  };
  Place place = Place::Main;
  std::string text;
  std::uint32_t color = 0;   // 0xRRGGBB; 0 for the style's own colour for that place
  std::uint8_t graphic = 0;  // a 2x2 block graphic instead of text: bit 0 top left, 1 top right,
                             // 2 bottom left, 3 bottom right are ink; 0x80 alone draws it blank
  bool boxed = false;        // printed in a box of its own (the 48K's BLACK)
};

struct KeyCap {
  std::string control;  // the controller button it presses ("Key Q"); empty: a gap the key's width
  std::string label;    // the main legend ("Q", "CAPS SHIFT")
  std::string alt;      // a second legend, e.g. the symbol-shifted one ("<="); may be empty
  float width = 1.0f;   // in standard keys
  bool sticky = false;  // a shift: stays down until the next other key has been pressed
  // The legends as printed; when present they are drawn instead of label and alt.
  std::vector<KeyLegend> legends = {};
  bool modifier = false;  // drawn in the keyboard's second colour (the SAM's grey keys)
  bool accent = false;    // drawn in its third colour (the CPC 464's blue keypad)
};

// How the keyboard looks: the frontend has a look for each shape it knows ("zx-48k", "zx-plus",
// "zx-plus2", "zx-plus3", "sam", "cpc", "cpc464", "cpc664") and draws any other as plain keys.
struct KeyboardStyle {
  std::string shape;
};

struct KeyboardRow {
  std::vector<KeyCap> keys;
  float indent = 0.0f;  // in standard keys
};

// The machine's keyboard as rows of keys, for a clickable on-screen keyboard. The frontend presses
// the keys through the input chain like any other input, so movies record them.
class OnScreenKeyboard {
public:
  static constexpr ServiceId kId = ServiceId::OnScreenKeyboard;
  virtual ~OnScreenKeyboard() = default;

  [[nodiscard]] virtual std::vector<KeyboardRow> keyboard_layout() const = 0;
  [[nodiscard]] virtual KeyboardStyle keyboard_style() const { return {}; }
  // Keys that are drawn in the machine's own picture (a single-board computer's), and where, as fractions of the
  // picture's width and height. The frontend presses one for as long as the mouse is held down on it.
  struct PictureKey {
    std::string control;
    float x = 0.0f, y = 0.0f, width = 0.0f, height = 0.0f;
  };
  [[nodiscard]] virtual std::vector<PictureKey> picture_keys() const { return {}; }
  // The controls (KeyCap::control names) whose lamp is lit now, for keys with a lamp of their own.
  [[nodiscard]] virtual std::vector<std::string> lit_keys() const { return {}; }
};

// ---- Media ------------------------------------------------------------------------------------

// Where media goes in: a tape deck, a disk drive, a cartridge port... Vitrine boots a core with
// no media and inserts it afterwards (plan §7). Inserted media is *not* part of a savestate - the
// state records which image was inserted (by hash) and its position, and refuses to load against
// a different image.
struct MediaSlot {
  std::string id;     // stable identifier, e.g. "tape", "drive_a"
  std::string label;  // shown in the UI
  std::vector<std::string> extensions;  // lower-case, without the dot
  bool queues = true;  // false: a medium is applied at once (a snapshot), nothing waits behind it
  // For a machine that isn't itself without a medium here (its system is on a card): what the user should know when it
  // starts with nothing in any slot, a sentence or two. The host shows it (host::missing_media).
  std::string needed = {};
};

// A medium the machine can't take as it is configured, but a preset could (a WHDLoad pack on Kickstart 1.3): thrown by
// MediaBay::add. The host may offer to restart the machine as that preset with the medium; it never changes the
// machine by itself (docs/machine-configuration.md).
class MediaNeedsConfig : public std::runtime_error {
public:
  MediaNeedsConfig(const std::string& message, std::string preset)
      : std::runtime_error(message), preset_(std::move(preset)) {}
  [[nodiscard]] const std::string& preset() const { return preset_; }

private:
  std::string preset_;
};

// A file from an archive, offered to a slot together with the others (see merge_files).
struct NamedFile {
  std::string name;  // the name inside the archive
  std::span<const std::uint8_t> data;
};

// Each slot holds a queue of media, at most one of them inserted (docs/media-queue.md).
class MediaBay {
public:
  static constexpr ServiceId kId = ServiceId::MediaBay;
  virtual ~MediaBay() = default;

  [[nodiscard]] virtual std::span<const MediaSlot> slots() const = 0;
  // Appends a medium to the slot's queue and returns its index; with nothing inserted, it goes in.
  // An image may become more than one entry (each side of a double-sided disk); the index is the
  // first. Throws std::runtime_error if the image is not acceptable for the slot.
  virtual std::size_t add(std::size_t slot, std::vector<std::uint8_t> image, std::string name) = 0;
  // A medium the core reads from its file as the machine uses it, for images too large to copy into memory (an Amiga
  // hard disk of several gigabytes). The file is never written. nullopt: the slot takes only images (add()). The host
  // identifies such a medium by its size and samples of its contents (host::sampled_sha1), not by every byte.
  virtual std::optional<std::size_t> add_file(std::size_t /*slot*/, const std::filesystem::path& /*path*/,
                                              std::string /*name*/, std::uint64_t /*identity*/) {
    return std::nullopt;
  }
  // The slot's inserted medium when it is one from add_file(): how often the machine has written to it, a number that
  // changes with every write (it may start again when a state is loaded). nullopt for anything else.
  [[nodiscard]] virtual std::optional<std::uint64_t> file_writes(std::size_t /*slot*/) const { return std::nullopt; }
  // The parts of that medium written so far, in order, as they now are: f(offset, bytes).
  virtual void file_parts(std::size_t /*slot*/,
                          const std::function<void(std::uint64_t, std::span<const std::uint8_t>)>& /*f*/) const {}
  // Puts such a part (from an earlier session) over the medium's file, before the machine has used it.
  virtual void write_file_part(std::size_t /*slot*/, std::uint64_t /*offset*/,
                               std::span<const std::uint8_t> /*bytes*/) {}
  // Inserts that entry, or ejects (nullopt); the queue keeps every entry.
  virtual void select(std::size_t slot, std::optional<std::size_t> index) = 0;
  // Drops an entry from the queue, ejecting it if it is in.
  virtual void remove(std::size_t slot, std::size_t index) = 0;
  // Winds the slot's medium to a position - a tape's block - as a hand on the transport would.
  // Changes the machine, so it goes through the Session (a movie logs it). False if the slot has no
  // such position.
  virtual bool seek(std::size_t /*slot*/, std::size_t /*position*/) { return false; }
  // Where the slot's medium is, in seek()'s terms (a music file's song), if the slot has positions.
  [[nodiscard]] virtual std::optional<std::size_t> position(std::size_t /*slot*/) const { return std::nullopt; }
  // How far into that position the machine has played, in frames (a song's time), if it keeps count.
  [[nodiscard]] virtual std::optional<std::uint64_t> position_frames(std::size_t /*slot*/) const { return std::nullopt; }
  // The inserted medium's write-protect tab (a disk's): nullopt where the slot has none or nothing is
  // in. Setting it changes the machine, so it goes through the Session (a movie logs it); false if
  // the slot has no tab.
  [[nodiscard]] virtual std::optional<bool> write_protected(std::size_t /*slot*/) const { return std::nullopt; }
  virtual bool set_write_protected(std::size_t /*slot*/, bool /*on*/) { return false; }
  [[nodiscard]] virtual std::vector<std::string> queue(std::size_t slot) const = 0;
  [[nodiscard]] virtual std::optional<std::size_t> current(std::size_t slot) const = 0;
  // A medium the machine has written to since it went in (a disk saved to, a tape recorded on), as a file
  // the host can keep: its image in a format the core writes, and that format's extension (lower case, no
  // dot). nullopt if the entry is unchanged, or the core can't write it out. The host may save it over the
  // file it came from (decision 20: an option, off by default).
  struct Written {
    std::vector<std::uint8_t> image;  // empty: it can't be saved without losing something, as `note` says
    std::string extension;
    bool converted = false;  // in another format than the medium came in: never to go over its file
    std::string note = {};   // for the user, if there is something to say
  };
  [[nodiscard]] virtual std::optional<Written> written(std::size_t /*slot*/, std::size_t /*index*/) const {
    return std::nullopt;
  }
  // The host has put what written() gave into the entry's file, and is about to end the session: the machine need not
  // keep it elsewhere as well.
  virtual void in_its_file(std::size_t /*slot*/, std::size_t /*index*/) {}
  // For a memory card's slot: the card in it as a file, though it may be the machine's own that came from none, and a
  // new card. nullopt for any other slot.
  [[nodiscard]] virtual std::optional<Written> card(std::size_t /*slot*/) const { return std::nullopt; }
  [[nodiscard]] virtual std::optional<Written> new_card(std::size_t /*slot*/) const { return std::nullopt; }
  // Files from one archive that make a single medium only together (a flux dump's per-track
  // files): the medium's image, or nullopt to take the files one by one.
  [[nodiscard]] virtual std::optional<std::vector<std::uint8_t>> merge_files(std::size_t /*slot*/,
                                                                             std::span<const NamedFile> /*files*/) const {
    return std::nullopt;
  }

  // Adds the medium and puts it in.
  void insert(std::size_t slot, std::vector<std::uint8_t> image, std::string name) {
    select(slot, add(slot, std::move(image), std::move(name)));
  }
  void eject(std::size_t slot) { select(slot, std::nullopt); }
  // The inserted medium's name, if any.
  [[nodiscard]] std::optional<std::string> inserted(std::size_t slot) const {
    const auto c = current(slot);
    return c ? std::optional<std::string>(queue(slot)[*c]) : std::nullopt;
  }
};

// ---- Drive light ----------------------------------------------------------------------------

// An activity light (BizHawk's IDriveLight): the tape playing, a disk drive busy.
class DriveLight {
public:
  static constexpr ServiceId kId = ServiceId::DriveLight;
  virtual ~DriveLight() = default;
  [[nodiscard]] virtual bool light_on() const = 0;
  [[nodiscard]] virtual std::string light_label() const = 0;  // "Tape", "Disk"
};

// ---- Tape deck ------------------------------------------------------------------------------

// A read-only view of a core's cassette deck, for a transport panel (and, later, an animated deck).
// Operating it goes through the core's own controls (named in controls()), pressed through the input
// chain like any other input, so movies record the presses and replay them.
class TapeDeckStatus {
public:
  static constexpr ServiceId kId = ServiceId::TapeDeck;
  virtual ~TapeDeckStatus() = default;

  struct Controls {
    std::string play, stop, rewind, next_block, prev_block;
    std::string record;  // RECORD with PLAY (decision 20); empty if the deck can't record
  };

  [[nodiscard]] virtual std::size_t media_slot() const = 0;  // the MediaBay slot it plays
  [[nodiscard]] virtual bool loaded() const = 0;
  [[nodiscard]] virtual bool playing() const = 0;
  [[nodiscard]] virtual bool tape_recording() const { return false; }  // RECORD is down
  // A blank tape to record on, in the format a recording is written back as (its image and extension), for a
  // deck that can record: Record with no tape in puts one in first. Empty: the deck can't record.
  struct BlankTape {
    std::vector<std::uint8_t> image;
    std::string extension;
  };
  [[nodiscard]] virtual std::optional<BlankTape> blank_tape() const { return std::nullopt; }
  [[nodiscard]] virtual int current_block() const = 0;       // -1 with no tape
  [[nodiscard]] virtual std::vector<std::string> blocks() const = 0;  // a description per block
  // How far the tape has played and how long it is, in seconds at normal speed (0 with no tape).
  // Estimated within a block: for drawing the deck, not for timing.
  [[nodiscard]] virtual double position_seconds() const = 0;
  [[nodiscard]] virtual double length_seconds() const = 0;
  [[nodiscard]] virtual Controls controls() const = 0;

  // A block in full, for the tape panel. The tape reads as programs: a program begins at a ROM
  // header naming a program, or at a TZX group, or at the start of the tape, and runs until the next.
  struct Block {
    std::string type;    // "Standard speed data", "Turbo speed data", "Pause"...
    std::string title;   // "Program: ROBOCOP", "Bytes: SCREEN", "Data, 6912 bytes"
    std::vector<std::pair<std::string, std::string>> fields;  // timings and the format's own entries
    int program = 0;     // which program it belongs to (counting from 0)
    bool starts_program = false;
    std::string program_name;  // the program's name (on every block of it)
    double start_seconds = 0;
    double length_seconds = 0;
    std::optional<bool> checksum_ok;  // for a ROM-format data block: its XOR checksum
    bool screen = false;  // a 6912-byte block loaded at 16384: a loading screen
  };
  [[nodiscard]] virtual std::vector<Block> block_details() const { return {}; }
  // The tape's loading scheme or protection, recognised from its blocks for display ("Speedlock",
  // "Standard ROM loader", "None (or unknown)"); empty where the core doesn't look.
  [[nodiscard]] virtual std::string loader() const { return {}; }
};

// ---- Sound chip writes (VGM logs) -------------------------------------------------------------

// The writes to a machine's sound chips, each at its moment in the frame, for recording a VGM log of
// what it plays (the jukebox's rips). While logging is on, the core keeps the last frame's writes
// (room for them is set aside when logging starts, so run_frame allocates nothing). Logging is not
// part of the state and changes nothing in the machine.
class SoundChipLog {
public:
  static constexpr ServiceId kId = ServiceId::SoundChipLog;
  virtual ~SoundChipLog() = default;

  enum class Kind : std::uint8_t { Ay, Saa, Sn76489 };
  struct Chip {
    Kind kind = Kind::Ay;
    std::uint32_t clock = 0;  // Hz
    std::uint8_t ay_type = 0;  // VGM's AY type: 0 AY-3-8910, 1 AY-3-8912, &10 YM2149
    // an SN76489's family member, as VGM's header has it (the BBC's SN76489AN by default): the noise
    // taps, the register's length, the flags (bit 0: a period of 0 is 1024)
    std::uint16_t sn_feedback = 0x0003;
    std::uint8_t sn_width = 15;
    std::uint8_t sn_flags = 1;
  };
  struct Write {
    std::uint32_t cycle = 0;  // from the frame's start, in log_hz() cycles
    Kind chip = Kind::Ay;
    std::uint8_t reg = 0, value = 0;
  };

  [[nodiscard]] virtual std::vector<Chip> sound_chips() const = 0;
  [[nodiscard]] virtual std::uint32_t log_hz() const = 0;  // the clock `cycle` and frame lengths count
  virtual void set_chip_logging(bool on) = 0;
  // the last frame's writes, and its length in log_hz() cycles
  [[nodiscard]] virtual std::span<const Write> chip_writes() const = 0;
  [[nodiscard]] virtual std::uint32_t logged_frame_cycles() const = 0;
  // A chip's registers now (the AY's 16, the SAA's 32; the SN76489's 8 latches as the bytes that set
  // them), to begin a log mid-tune. An SN76489 write is the byte on its bus (`value`; `reg` unused).
  [[nodiscard]] virtual std::vector<std::uint8_t> chip_registers(Kind chip) const = 0;
};

// ---- A printer (its output to a file) --------------------------------------------------------------

// The bytes a machine sent to a printer plugged into it, for the host to keep (a file of the print job). Fitting
// the printer is the core's sync setting, since programs read its status; what it prints is output only, like the
// sound, and not part of the state. The core keeps the last frame's bytes (room set aside, so run_frame allocates
// nothing).
class Printer {
public:
  static constexpr ServiceId kId = ServiceId::Printer;
  virtual ~Printer() = default;
  // the bytes printed in the last frame, in order
  [[nodiscard]] virtual std::span<const std::uint8_t> printed() const = 0;
  // A printer of dots rather than characters as well (the ZX Printer): its width in dots (a multiple of 8), 0 for none.
  [[nodiscard]] virtual int dot_width() const { return 0; }
  // the rows of dots it finished in the last frame, dot_width() / 8 bytes each, the high bit leftmost, 1 a dot
  [[nodiscard]] virtual std::span<const std::uint8_t> printed_dots() const { return {}; }
  // text recognised from the ZX Printer's rows, one 32-character line and a newline at a time
  [[nodiscard]] virtual std::span<const char> printed_text() const { return {}; }
  // A printer of whole pictures in colour (the Loopy's stickers).
  [[nodiscard]] virtual bool prints_pictures() const { return false; }
  // the one it finished in the last frame, of colours as a VideoView's; nullptr for none
  struct PrintedPicture {
    const std::uint32_t* pixels = nullptr;
    int width = 0;
    int height = 0;
  };
  [[nodiscard]] virtual PrintedPicture printed_picture() const { return {}; }
};

// ---- MIDI out ----------------------------------------------------------------------------------

// A machine's MIDI OUT socket: the bytes it sent in the last frame, each with the time it went (microseconds of
// emulated time since the machine was made, so a frame's bytes keep their spacing). The host records them as a
// Standard MIDI File (the CLI's --midi, the GUI's userdata/midi). Output only: not state.
class MidiOut {
public:
  static constexpr ServiceId kId = ServiceId::MidiOut;
  struct Byte {
    std::uint64_t time_us = 0;
    std::uint8_t value = 0;
  };
  virtual ~MidiOut() = default;
  [[nodiscard]] virtual std::span<const Byte> midi_sent() const = 0;
  // Whether the user wants the GUI to keep it in a file (a cosmetic setting: many programs use the port only for its
  // interrupt). The CLI's --midi records regardless.
  [[nodiscard]] virtual bool record_midi() const = 0;
};

// ---- Battery-backed memory (BizHawk's ISaveRam) ---------------------------------------------------

// Memory a machine keeps with its power off: the BBC Master's CMOS (its *CONFIGURE settings), a
// cartridge's battery RAM. The host keeps it between sessions (the GUI in userdata/saveram); a movie
// from power-on starts from the machine's defaults, so it plays the same anywhere. It is machine state
// too (savestates hold it); this is only its life between sessions.
class SaveRam {
public:
  static constexpr ServiceId kId = ServiceId::SaveRam;
  virtual ~SaveRam() = default;
  // A name for the file it is kept in, unique to the machine (e.g. "Master128-cmos").
  [[nodiscard]] virtual std::string save_ram_name() const = 0;
  [[nodiscard]] virtual std::vector<std::uint8_t> save_ram() const = 0;
  // Puts it back; empty, or the wrong size, is the machine's defaults (a fresh battery).
  virtual void load_save_ram(std::span<const std::uint8_t> data) = 0;

  // What it keeps of cartridges that aren't in it now, for a state that is loaded to leave alone: it is another game's.
  // put_elsewhere() says whether that changed anything.
  [[nodiscard]] virtual std::vector<std::uint8_t> elsewhere() const { return {}; }
  virtual bool put_elsewhere(std::span<const std::uint8_t> /*data*/) { return false; }
};

// ---- The cartridge in a cartridge port (the cartridge panel) ----

// What a cartridge port holds and how it is set now: read-only, for the cartridge panel. A freezer's button is
// one of the controller's (a movie records it), not part of this service.
class CartridgeInfo {
public:
  static constexpr ServiceId kId = ServiceId::CartridgeInfo;
  virtual ~CartridgeInfo() = default;

  struct Report {
    std::string name;  // the cartridge's own (a CRT header's), else the file's
    std::string type;  // "Ocean", "Action Replay"
    std::string rom;   // "32K: 4 banks of 8K"
    std::string ram;   // "8K", or empty
    bool freezer = false;  // has a Freeze button (the controller's "Freeze")
  };
  // How it is set now, as the machine has it: values ("Bank" 3, "Map" "Ultimax") and lines lit while active (the
  // C64's EXROM and GAME pulled low, a freezer's NMI, its RAM mapped in).
  struct Value {
    std::string label, value;
    bool operator==(const Value&) const = default;
  };
  struct Line {
    std::string name, title;
    bool on = false;
    bool operator==(const Line&) const = default;
  };
  struct Live {
    std::vector<Value> values;
    std::vector<Line> lines;
  };
  // The cartridge in (nullopt: the port is empty).
  [[nodiscard]] virtual std::optional<Report> cartridge_report() const = 0;
  [[nodiscard]] virtual Live cartridge_live() const = 0;
};

// ---- Vibration ------------------------------------------------------------------------------

// The motors in the pads, or in a cartridge that the player holds, for the host to pass on to its gamepads. Output
// like the sound: nothing comes back from it, and no movie or state depends on it.
class Vibration {
public:
  static constexpr ServiceId kId = ServiceId::Vibration;
  virtual ~Vibration() = default;

  // From 0 (still) to 1, over the last frame.
  struct Motors {
    float strong = 0; // the heavy, slow one, or a machine's only one
    float weak = 0;   // the light, fast one
    bool operator==(const Motors&) const = default;
  };
  // The first is player 1's.
  [[nodiscard]] virtual std::span<const Motors> motors() const = 0;
};

} // namespace vitrine::emu
