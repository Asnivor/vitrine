// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/floppy/media/flux_disk.h"
#include "devices/storage/floppy/media/mfm_format.h"
#include "emu/services.h"

#include <cstdint>
#include <functional>
#include <span>
#include <string_view>
#include <string>
#include <optional>
#include <stdexcept>
#include <utility>
#include <vector>

namespace vitrine::devices {

// A disk image that could not be read; the message is for the user.
class DiskFormatError : public std::runtime_error {
public:
  using std::runtime_error::runtime_error;
};

// The layout of a headerless sector image.
struct DiskGeometry {
  int cylinders = 0;
  int heads = 1;
  int sectors_per_track = 0;
  int sector_size = 512;
  int first_sector_id = 1;
  int gap3 = 78;
  // For a machine whose tracks have no index mark: the gap before the first sector. 0: IBM's layout, with the mark.
  int index_gap = 0;
  bool fm = false; // single density: `gap3` and `index_gap` are its own (IBM 3740)
  int first_cylinder_id = 0; // what the first cylinder's sectors say they are on (the P2000's say 1)

  static DiskGeometry plus3() { return {40, 1, 9, 512, 1, 78}; }
  static DiskGeometry trdos() { return {80, 2, 16, 256, 1, 78}; }
  // MGT's +D and DISCiPLE (G+DOS, GDOS) and the SAM Coupe: 80 x 2 x 10 x 512, sectors 1-10, with a
  // gap 3 that fits ten 512-byte sectors in one revolution (6250 bytes).
  static DiskGeometry mgt() { return {80, 2, 10, 512, 1, 24}; }
  // The Sord M5's FD-5: 40 tracks, one side, sixteen 256-byte sectors numbered 1-16 (163840 bytes).
  static DiskGeometry fd5() { return {40, 1, 16, 256, 1, 60}; }
};

// The +3/CPC .dsk and extended .dsk as parsed, before it becomes flux.
struct ParsedDsk {
  struct Track {
    int cylinder = 0;
    int side = 0;
    std::uint8_t gap3 = 0;
    std::vector<TrackSector> sectors;
  };
  bool extended = false;
  int track_count = 0;
  int side_count = 0;
  std::vector<Track> tracks;
};

[[nodiscard]] bool is_cpc_dsk(std::span<const std::uint8_t> d);
[[nodiscard]] ParsedDsk parse_cpc_dsk(std::span<const std::uint8_t> d);
// A plain DSK cannot hold Speedlock's weak sector; this recreates it from the dump's tell-tales.
void apply_speedlock_weak_synthesis(ParsedDsk& disk);
[[nodiscard]] FluxDisk flux_from_cpc_dsk(std::span<const std::uint8_t> d);
// A disk as an Extended DSK, as the machine left it: each track's sectors in the order they pass the head, with
// their IDs, their data (weak sectors as several copies) and their FDC status bytes (CRC errors, deleted data,
// missing data fields), so a copy protection's tracks keep what an EDSK can say. What the image's own writers
// leave out (the gaps, an unformatted track's noise) is lost, as it is in any EDSK.
[[nodiscard]] std::vector<std::uint8_t> edsk_from_flux(const FluxDisk& disk);

[[nodiscard]] FluxDisk flux_from_raw_sectors(std::span<const std::uint8_t> d, const DiskGeometry& g);

// MGT disk images, headerless (so the file's name says which): .mgt holds each cylinder's two sides
// one after the other; .img all of side 0, then all of side 1. 819200 bytes.
[[nodiscard]] bool is_mgt_size(std::span<const std::uint8_t> d);
[[nodiscard]] FluxDisk flux_from_mgt(std::span<const std::uint8_t> d, bool side_by_side_order = false);
// The disk as an .mgt image again (sectors 1-10 of each track; one not found reads as zeros).
[[nodiscard]] std::vector<std::uint8_t> mgt_from_flux(const FluxDisk& disk, bool side_by_side_order = false);

// The Opus Discovery's OPD/OPU: its sectors raw, 18 of 256 bytes a track numbered from 0, 40 tracks, the first
// side's then the second's (180K or 360K; MAME's opd_dsk layout).
[[nodiscard]] bool is_opd_size(std::span<const std::uint8_t> d);
[[nodiscard]] FluxDisk flux_from_opd(std::span<const std::uint8_t> d);
// Back as an OPD: one side or two as the disk has them (sectors that can't be read are zero).
[[nodiscard]] std::vector<std::uint8_t> opd_from_flux(const FluxDisk& disk);

// The Didaktik 40/80's D40/D80 (MDOS): its sectors raw, 512 bytes, numbered from 1, cylinder by cylinder with the
// sides together; the geometry is the boot sector's (&B1 bit 4 two sides, &B2 the cylinders, &B3 the sectors a
// track), as Fuse's disk.c reads it. An 80-track two-sided D80 is laid out as an MGT image.
[[nodiscard]] bool is_d80_image(std::span<const std::uint8_t> d);
[[nodiscard]] FluxDisk flux_from_d80(std::span<const std::uint8_t> d);
// Back as a D40/D80, with the geometry its boot sector gives (sectors that can't be read are zero).
[[nodiscard]] std::vector<std::uint8_t> d80_from_flux(const FluxDisk& disk);

// A track from a dump that has only its sectors, with a gap between them that lets it fit a revolution: of an MFM or an
// FM track, at 250 kbit/s or (high density) 500.
[[nodiscard]] std::shared_ptr<const MfmTrack> build_fitting_track(const std::vector<TrackSector>& sectors, bool fm = false,
                                                                  bool high_density = false);

// Teledisk (.td0): plain ("TD") or with its "advanced" LZHUF compression ("td").
[[nodiscard]] bool is_td0(std::span<const std::uint8_t> d);
[[nodiscard]] FluxDisk flux_from_td0(std::span<const std::uint8_t> d);
// Packed data that was once sent as text, which put a return before each line feed: it without them again. Data in which
// any line feed stands alone comes back as it is.
[[nodiscard]] std::vector<std::uint8_t> without_added_returns(std::span<const std::uint8_t> packed);

[[nodiscard]] bool is_trd(std::span<const std::uint8_t> d);
[[nodiscard]] FluxDisk flux_from_trd(std::span<const std::uint8_t> d);
// A disk the machine wrote to, back as a file (decision 20): in the format `name`'s extension says when Vitrine
// writes it (DSK as an Extended DSK, TRD, SCL as a TRD, MGT, IMG, OPD, D40/D80, D81, SSD, DSD, ADFS images), else in `fallback`
// (the machine's own: "dsk", "trd", "mgt", "ssd"...). nullopt if neither can be written.
// A plain sector image is read back first: if it doesn't hold everything on the disk (an unreadable or a deleted
// sector, one more than the format has), the disk is written as an Extended DSK instead, or not at all if it is single
// density, with a note that says so.
using WrittenDisk = emu::MediaBay::Written;
using DiskReader = std::function<FluxDisk(std::span<const std::uint8_t>)>;
// `image` with its extension if `read` gets everything on the disk back from it, else as above.
[[nodiscard]] WrittenDisk checked_disk(const FluxDisk& disk, std::vector<std::uint8_t> image, std::string extension,
                                       const DiskReader& read);
[[nodiscard]] bool holds_the_disk(const FluxDisk& written, const FluxDisk& disk);
// A changed disk that was read from a flux image (FluxDisk::captured) as an HFE; nullopt for any other disk, or for one
// whose tracks an HFE can't hold. write_disk_image() asks this first.
[[nodiscard]] std::optional<WrittenDisk> written_capture(const FluxDisk& disk, std::string_view name);
[[nodiscard]] std::optional<WrittenDisk> write_disk_image(const FluxDisk& disk, std::string_view name,
                                                          std::string_view fallback);
// A TR-DOS disk's sectors back as a TRD: 16 sectors of 256 bytes a track, the sides of each cylinder in turn
// (sectors that can't be read are zero).
[[nodiscard]] std::vector<std::uint8_t> trd_from_flux(const FluxDisk& disk);
[[nodiscard]] bool is_scl(std::span<const std::uint8_t> d);
[[nodiscard]] std::vector<std::uint8_t> scl_to_trd(std::span<const std::uint8_t> d);
[[nodiscard]] FluxDisk flux_from_scl(std::span<const std::uint8_t> d);
[[nodiscard]] bool is_udi(std::span<const std::uint8_t> d);
[[nodiscard]] FluxDisk flux_from_udi(std::span<const std::uint8_t> d);
[[nodiscard]] bool is_fdi(std::span<const std::uint8_t> d);
[[nodiscard]] FluxDisk flux_from_fdi(std::span<const std::uint8_t> d);

// ---- flux-level preservation formats (formats/ipf, ct_raw, hfe, scp, kryoflux, hxc_stream) ----

// The SPS CAPS container: IPF has an INFO record, CT Raw TRCK records.
[[nodiscard]] bool caps_has_record(std::span<const std::uint8_t> d, const char* type);
[[nodiscard]] bool is_ipf(std::span<const std::uint8_t> d);
[[nodiscard]] FluxDisk flux_from_ipf(std::span<const std::uint8_t> d);
[[nodiscard]] bool is_ct_raw(std::span<const std::uint8_t> d);
[[nodiscard]] FluxDisk flux_from_ct_raw(std::span<const std::uint8_t> d);
[[nodiscard]] bool is_hfe(std::span<const std::uint8_t> d);
[[nodiscard]] bool is_hfe_v3(std::span<const std::uint8_t> d);
[[nodiscard]] FluxDisk flux_from_hfe(std::span<const std::uint8_t> d);
// HxC's MFM file ("HXCMFM"): the same cells, each side by itself.
[[nodiscard]] bool is_hxc_mfm(std::span<const std::uint8_t> d);
[[nodiscard]] FluxDisk flux_from_hxc_mfm(std::span<const std::uint8_t> d);
// The disk as an HFE v1, for a Gotek or another tool: its cells as they are, weak ones as a run with no flux. Measured
// timing is lost, and two sides of a cylinder whose tracks differ in length have the shorter's gap made longer.
[[nodiscard]] std::vector<std::uint8_t> hfe_from_flux(const FluxDisk& disk);
// MAME's own images (.mfi).
[[nodiscard]] bool is_mfi(std::span<const std::uint8_t> d);
[[nodiscard]] FluxDisk flux_from_mfi(std::span<const std::uint8_t> d);
[[nodiscard]] bool is_scp(std::span<const std::uint8_t> d);
[[nodiscard]] FluxDisk flux_from_scp(std::span<const std::uint8_t> d);
// One track's stream file each; a whole disk comes as a flux stream set (formats/flux/flux_tools.h).
[[nodiscard]] bool is_kryoflux_stream(std::span<const std::uint8_t> d);
[[nodiscard]] std::shared_ptr<const MfmTrack> decode_kryoflux_track(std::span<const std::uint8_t> d);
[[nodiscard]] bool is_hxc_stream(std::span<const std::uint8_t> d);
[[nodiscard]] std::shared_ptr<const MfmTrack> decode_hxc_stream_track(std::span<const std::uint8_t> d);
[[nodiscard]] std::vector<std::uint8_t> lz4_block_decode(std::span<const std::uint8_t> src, std::size_t output_size);

// True when the image has a header this layer recognises (raw sector images have none, so a caller
// asking "is this a disk image?" can get a no).
[[nodiscard]] bool is_known_disk_image(std::span<const std::uint8_t> d);

// Identifies the image by content (IPF, CT Raw, HFE, SCP, UDI, FDI, DSK/EDSK, a flux stream set, SCL,
// TRD) and converts it; a headerless image is taken as raw sectors with `raw_fallback` (default: the
// +3's 40x9x512).
[[nodiscard]] FluxDisk load_disk_image(std::span<const std::uint8_t> d, const DiskGeometry* raw_fallback = nullptr);

namespace disk_protection {
// Speedlock's +3/CPC disks: 9 sectors on track 0, "SPEEDLOCK" in the first.
[[nodiscard]] bool is_speedlock(int sector_count, std::span<const std::uint8_t> first_sector);
// The weak bytes of its sector 2: 32 at &150 if the sector starts with filler, else all of it.
[[nodiscard]] std::pair<int, int> speedlock_weak_region(std::span<const std::uint8_t> data);
} // namespace disk_protection

} // namespace vitrine::devices
