# Floppy formats

This folder groups the disk-image format implementations and dispatch code.

- [`acorn/`](acorn/README.md): Acorn DFS and FSD disk formats.
- [`apf/`](apf/README.md): the APF Imagination Machine's sector images.
- [`agat/`](agat/README.md): the Agat's 840K disks, `.dsk`, `.aim` and `.nib`.
- [`apple/`](apple/README.md): Apple sector and WOZ disk formats.
- [`apridisk/`](apridisk/README.md): the ACT Apricot's disks.
- [`atari8/`](atari8/README.md): the Atari 8-bit's ATR, XFD, DCM and ATX.
- [`ccvf/`](ccvf/README.md): the Compucolor II's CCVF.
- [`cgd/`](cgd/README.md): the Colour Genie's CGD.
- [`comx/`](comx/README.md): the COMX-35's plain sector images.
- [`ct_raw/`](ct_raw/): SPS CT Raw flux format.
- [`d80/`](d80/README.md): Commodore D80 and D82 disk images.
- [`d81/`](d81/README.md): Commodore D81 disk images.
- [`dsk/`](dsk/README.md): CPC DSK and extended DSK images.
- [`dti/`](dti/README.md): the Jupiter Ace's Deep Thought disks.
- [`copyqm/`](copyqm/README.md): CopyQM files.
- [`cpm/`](cpm/README.md): the disks of CP/M machines: Osborne, Kaypro, Epson QX-10, Tiki 100, 380Z, Xerox 820 and Zorba.
- [`fm11/`](fm11/README.md): the plain sectors of the FM-11's 2HD disks.
- [`flux/`](flux/): KryoFlux/HXC flux stream helpers.
- [`h8d/`](h8d/README.md): H8D, the hard-sectored disks of Heath's H8 and H89.
- [`hfe/`](hfe/): HFE flux container.
- [`hxc_stream/`](hxc_stream/): HXC stream decoder.
- [`imd/`](imd/README.md): ImageDisk IMD images.
- [`ipf/`](ipf/): SPS IPF container.
- [`nabu/`](nabu/README.md): the NABU PC's sector images.
- [`cortex_dsk/`](cortex_dsk/README.md): the Powertran Cortex's sector images.
- [`flex_dsk/`](flex_dsk/README.md): FLEX and POLYSYS disks, in FM (the Polycorp Poly).
- [`jvc_vdk/`](jvc_vdk/README.md): JVC and VDK sector formats.
- [`kryoflux/`](kryoflux/): KryoFlux stream decoder.
- [`mac/`](mac/README.md): Macintosh disks: DiskCopy 4.2, raw sectors, MOOF, and Applesauce's A2R through `a2r/`.
- [`a2r/`](a2r/README.md): Applesauce's flux captures.
- [`larken/`](larken/README.md): the ZX81's Larken LDOS disks.
- [`m20/`](m20/README.md): the disks of the Olivetti M20.
- [`mac/`](mac/README.md): Macintosh GCR disks: DiskCopy 4.2, raw sectors and MOOF.
- [`nib/`](nib/README.md): Commodore NIB images.
- [`oric/`](oric/README.md): Oric disk formats.
- [`pc/`](pc/README.md): the IBM PC's sector images, IMD and MFM bit streams.
- [`p64/`](p64/README.md): P64 pulse and Commodore disk formats.
- [`pc98/`](pc98/README.md): FDI, NFD, DCP and raw images of the PC-98.
- [`sam/`](sam/README.md): SAM Coupe disk formats.
- [`scp/`](scp/): SuperCard Pro SCP flux container.
- [`sorcerer/`](sorcerer/README.md): Sorcerer disk formats.
- [`anadisk/`](anadisk/): AnaDisk dumps.
- [`td0/`](td0/): Teledisk TD0 format support.
- [`trs80/`](trs80/README.md): JV1, JV3 and DMK images of the TRS-80s' disks.
- [`twiggy/`](twiggy/README.md): the first Lisa's 860K disks.
- [`victor9000/`](victor9000/README.md): the Victor 9000's variable-speed GCR disks.
- [`vtech/`](vtech/README.md): the VTech Laser's and VZ's disks.
- [`x68000/`](x68000/README.md): DIM, XDF, HDM and 2HD images of the X68000's disks.

The top-level `disk_formats.h` and `sector_formats.cpp` provide the common sector layouts, image detection and conversion
dispatch used by disk-owning cores, including amstradcpc, atom, bbcmicro, c64, cgenie, c16, dragon, enterprise, electron,
einstein, ibmpc, lynx, msx, mtx, mz, oric, pcw, samcoupe, sorcerer, svi, trs80, vic20, x68000 and
zxspectrum.

Tests live in `src/devices/storage/floppy/tests/`, format-specific subfolders, and their core test folders. The common
tags are `[floppy]`, `[floppy][local]`, `[floppy][flux]`, `[floppy][td0]`, `[floppy][sam]`, `[floppy][acorn]` and
`[apple2][apple-disk]`.
