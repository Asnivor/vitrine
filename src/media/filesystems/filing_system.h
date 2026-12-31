// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "media/volume/source.h"

#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace vitrine::media {

// A file or a folder on a disk.
struct FileEntry {
  std::string name; // in UTF-8, as the machine shows it; what can't be shown as {C3}
  bool folder = false;
  std::uint64_t size = 0;  // in bytes, as far as the filing system knows it
  std::string kind;        // "PRG", "BASIC", "link"...: what the filing system says of it, or empty
  std::string attributes;  // "read-only, hidden"
  std::string date;        // "1987-03-01 12:00:00", or empty
  std::string comment;     // the Amiga's
  std::uint64_t where = 0; // the filing system's own: where it starts
  std::uint64_t more = 0;  // ...and anything else it needs
  bool directory = false;  // the disk's own directory, listed as a file: it changes when other files do
};

struct FileData {
  std::vector<std::uint8_t> bytes;
  std::vector<Range> bad; // parts of `bytes` that couldn't be read
  std::string problem;    // for the user, when it isn't whole: "the chain of blocks loops"
  [[nodiscard]] bool whole() const { return bad.empty() && problem.empty(); }
};

// A file to be put on a disk.
struct NewFile {
  std::string name; // as this computer has it, or as another disk had it
  std::vector<std::uint8_t> bytes;
  std::string kind; // as FileEntry's, from a disk of the same sort; empty: by its name
  std::string date; // as FileEntry's, or empty
};

class EditSource;
class Faults;

// The first `length` neighbours of `used` that aren't, for filing systems whose files are one piece.
[[nodiscard]] std::optional<std::size_t> free_run(const std::vector<bool>& used, std::size_t length);

// The files on a disk. It never throws for what is on the disk: damage shows in FileData and problems().
class FilingSystem {
public:
  FilingSystem() = default;
  FilingSystem(const FilingSystem&) = delete;
  FilingSystem& operator=(const FilingSystem&) = delete;
  virtual ~FilingSystem() = default;

  [[nodiscard]] virtual std::string name() const = 0; // "Commodore DOS (1541)"
  [[nodiscard]] virtual std::string label() const { return {}; }
  // The command that the disk itself has its system run once it has started, or empty.
  [[nodiscard]] virtual std::string startup_command() const { return {}; }
  [[nodiscard]] virtual std::optional<std::uint64_t> free_bytes() const { return std::nullopt; }
  // The files in `folder`, or at the top.
  [[nodiscard]] virtual std::vector<FileEntry> list(const FileEntry* folder = nullptr) const = 0;
  [[nodiscard]] virtual FileData read(const FileEntry& file) const = 0;

  // Changing what is on it (media/edit): `disk` is the disk this reads, held in memory. Each throws std::runtime_error,
  // with a reason for the user, for what the disk can't have; the disk may then be half changed, and is to be put back
  // as it was. After any of them this object is out of date. `folder`: null for the top. The names given back are as
  // the disk now has them.
  [[nodiscard]] virtual bool can_change() const { return false; }
  [[nodiscard]] virtual bool has_folders() const { return false; } // whether make_folder() can be
  // What add() is to be given for a file that other programs have put something round, as those of memory cards do.
  [[nodiscard]] virtual NewFile as_stored(NewFile file) const { return file; }
  // How many bytes at the start of what read() gives are the file's entry in the directory, not its contents.
  [[nodiscard]] virtual std::size_t entry_bytes() const { return 0; }
  virtual std::string add(EditSource& disk, const FileEntry* folder, const NewFile& file) const;
  virtual std::string make_folder(EditSource& disk, const FileEntry* folder, std::string_view name) const;
  virtual void remove(EditSource& disk, const FileEntry* folder, const FileEntry& file) const;
  virtual std::string rename(EditSource& disk, const FileEntry* folder, const FileEntry& file,
                             std::string_view name) const;

  // Looks over how the files are kept, and puts right what it can if it is given the disk (media/check).
  [[nodiscard]] virtual bool can_check() const { return false; }
  virtual void check(Faults& /*faults*/) const {}
};

// For names on machines with stricter ones: in capitals; in two at the last dot; and with '_' for spaces, for anything
// that isn't ASCII and for `forbidden`.
[[nodiscard]] std::string upper(std::string_view text);
[[nodiscard]] std::pair<std::string, std::string> split_name(std::string_view name);
[[nodiscard]] std::string plain_letters(std::string_view name, std::string_view forbidden);

// A file that is one piece of the disk.
[[nodiscard]] FileData read_run(const Source& source, std::uint64_t offset, std::uint64_t size);

// The filing system on `source`, or null if it holds none Vitrine reads. Each is certain of its own: a wrong answer
// is worse than none.
[[nodiscard]] std::unique_ptr<FilingSystem> open_cbm_dos(std::shared_ptr<const Source> source);
[[nodiscard]] std::unique_ptr<FilingSystem> open_fat(std::shared_ptr<const Source> source);
[[nodiscard]] std::unique_ptr<FilingSystem> open_amiga_dos(std::shared_ptr<const Source> source);
[[nodiscard]] std::unique_ptr<FilingSystem> open_pfs3(std::shared_ptr<const Source> source);
[[nodiscard]] std::unique_ptr<FilingSystem> open_trdos(std::shared_ptr<const Source> source);
// `known`: the image is known to be of this kind, so that an empty directory is one.
[[nodiscard]] std::unique_ptr<FilingSystem> open_mgt(std::shared_ptr<const Source> source, bool known = false);
[[nodiscard]] std::unique_ptr<FilingSystem> open_acorn_dfs(std::shared_ptr<const Source> source,
                                                           bool known = false); // one side of a disk
[[nodiscard]] std::unique_ptr<FilingSystem>
open_apple_dos(std::shared_ptr<const Source> source); // sectors in either order
[[nodiscard]] std::unique_ptr<FilingSystem> open_prodos(std::shared_ptr<const Source> source);  // the same
[[nodiscard]] std::unique_ptr<FilingSystem> open_mac(std::shared_ptr<const Source> source);     // MFS and HFS
[[nodiscard]] std::unique_ptr<FilingSystem> open_iso9660(std::shared_ptr<const Source> source); // from the disc's start
[[nodiscard]] std::unique_ptr<FilingSystem> open_qdos(std::shared_ptr<const Source> source);    // the QL's floppies
// Microdrive cartridges: the QL's, in QLAY's layout, and the ZX Spectrum's .mdr.
[[nodiscard]] std::unique_ptr<FilingSystem> open_ql_cartridge(std::shared_ptr<const Source> source);
[[nodiscard]] std::unique_ptr<FilingSystem> open_zx_cartridge(const std::shared_ptr<const Source>& source);
[[nodiscard]] std::unique_ptr<FilingSystem> open_adfs(std::shared_ptr<const Source> source);     // Acorn's, any size
[[nodiscard]] std::unique_ptr<FilingSystem> open_opus_dos(std::shared_ptr<const Source> source); // Opus Discovery
[[nodiscard]] std::unique_ptr<FilingSystem> open_sedoric(std::shared_ptr<const Source> source);  // Oric Sedoric
[[nodiscard]] std::unique_ptr<FilingSystem> open_vz_dos(std::shared_ptr<const Source> source);   // VZ-200/VZ-300
[[nodiscard]] std::unique_ptr<FilingSystem> open_mdos(std::shared_ptr<const Source> source);     // the Didaktik's
[[nodiscard]] std::unique_ptr<FilingSystem> open_lynx_dos(std::shared_ptr<const Source> source); // Camputers'
[[nodiscard]] std::unique_ptr<FilingSystem> open_pcos(std::shared_ptr<const Source> source);     // the Olivetti M20's
[[nodiscard]] std::unique_ptr<FilingSystem> open_dragon_dos(std::shared_ptr<const Source> source); // and SuperDOS
[[nodiscard]] std::unique_ptr<FilingSystem> open_os9_rbf(std::shared_ptr<const Source> source);    // the 6809's OS-9
[[nodiscard]] std::unique_ptr<FilingSystem> open_sega_dos(std::shared_ptr<const Source> source); // the SF-7000's
[[nodiscard]] std::unique_ptr<FilingSystem> open_polymorphic(std::shared_ptr<const Source> source); // the Poly-8813's
[[nodiscard]] std::unique_ptr<FilingSystem> open_exeldos(std::shared_ptr<const Source> source);  // the EXL 100's
[[nodiscard]] std::unique_ptr<FilingSystem> open_fd5_dos(std::shared_ptr<const Source> source);  // the Sord M5's FD-5
[[nodiscard]] std::unique_ptr<FilingSystem> open_mega_cd_backup(std::shared_ptr<const Source> source);
[[nodiscard]] std::unique_ptr<FilingSystem> open_vmu_flash(std::shared_ptr<const Source> source);
[[nodiscard]] std::unique_ptr<FilingSystem> open_saturn_backup(std::shared_ptr<const Source> source);
[[nodiscard]] std::unique_ptr<FilingSystem> open_psx_card(std::shared_ptr<const Source> source); // a memory card
[[nodiscard]] std::unique_ptr<FilingSystem> open_nas_dos(std::shared_ptr<const Source> source);  // a side of a Nascom 2's
[[nodiscard]] std::unique_ptr<FilingSystem> open_abc_dos(std::shared_ptr<const Source> source);  // the Luxor ABCs'
[[nodiscard]] std::unique_ptr<FilingSystem> open_hdos(std::shared_ptr<const Source> source);     // Heath's
[[nodiscard]] std::unique_ptr<FilingSystem> open_rt11(std::shared_ptr<const Source> source);     // the PDP-11s'
[[nodiscard]] std::unique_ptr<FilingSystem> open_north_star_dos(std::shared_ptr<const Source> source);
[[nodiscard]] std::unique_ptr<FilingSystem> open_hp_lif(std::shared_ptr<const Source> source);
// An Atari 8-bit's disk, all of its sectors of one size (the first three padded).
[[nodiscard]] std::unique_ptr<FilingSystem> open_atari_dos(std::shared_ptr<const Source> source, std::size_t sector);
[[nodiscard]] std::unique_ptr<FilingSystem> open_sparta_dos(std::shared_ptr<const Source> source, std::size_t sector);
// `layout`: the disk's sectors, when they are known; the CPC's formats go by their numbers.
[[nodiscard]] std::unique_ptr<FilingSystem> open_cpm(std::shared_ptr<const Source> source, const FluxLayout& layout);
// CP/M on a disk whose sectors have been put in the order it numbers them in, with blocks of 1K and a directory of two:
// only to be read, as the source isn't the disk itself. `start`: of the first block.
[[nodiscard]] std::unique_ptr<FilingSystem> open_cpm_copy(std::shared_ptr<const Source> source, std::uint64_t start);
// The Osborne's, the Kaypros' and the Epson QX-10's, whose directories tell them.
[[nodiscard]] std::unique_ptr<FilingSystem> open_portable_cpm(std::shared_ptr<const Source> source);
// The TRS-80's, by the same.
[[nodiscard]] std::unique_ptr<FilingSystem> open_trs_dos(std::shared_ptr<const Source> source,
                                                         const FluxLayout& layout);
[[nodiscard]] std::unique_ptr<FilingSystem> open_ti99_dos(std::shared_ptr<const Source> source);
[[nodiscard]] std::unique_ptr<FilingSystem> open_flex(std::shared_ptr<const Source> source);

// Microsoft's disk BASICs: the Color Computer's, Thomson's, the FM-7's and NEC's.
[[nodiscard]] std::unique_ptr<FilingSystem> open_disk_basic(std::shared_ptr<const Source> source,
                                                            const std::optional<FluxLayout>& layout);
[[nodiscard]] std::unique_ptr<FilingSystem> open_ucsd_pascal(std::shared_ptr<const Source> source);
[[nodiscard]] std::unique_ptr<FilingSystem> open_adam_eos(std::shared_ptr<const Source> source);

// The files on a tape, from an image of the format of that id (registry/); null if it is a recording of sound, or none
// of it can be read as bytes. May throw what the format's reader throws.
[[nodiscard]] std::unique_ptr<FilingSystem> open_tape(std::string_view format, std::span<const std::uint8_t> data);
// A Dragon's or a Color Computer's tape, by the first name on it, whichever bit its bytes start at.
[[nodiscard]] bool is_dragon_tape(std::span<const std::uint8_t> data);
// The Atom's .TAP, which has no mark: its files' lengths add up to the image's.
[[nodiscard]] bool is_atom_tap(std::span<const std::uint8_t> data);

} // namespace vitrine::media
