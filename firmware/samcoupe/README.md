# SAM Coupé firmware

The SAM Coupé's system ROM. As with the Spectrum's, this file is **not** part of Vitrine's
GPL-licensed code:
- it is a separate data file shipped alongside the program;
- the firmware manager resolves it like any user-supplied ROM (`docs/implementation-plan.md` §14.1);
- it is never compiled into the program.

A packager who cannot ship it can leave this folder out.

| File | ROM | Size | SHA-1 |
|---|---|---|---|
| `samcoupe31.rom` | v3.1 (SAM BASIC and the boot code, 2 × 16K) | 32768 | `c86601633fb61a8c517f7657aad9af4e6870f2ee` |

ROM v3.0 (SHA-1 `d390f0be420dfb12b1e54a4f528b5055d7d97e2a`), MGT's last official release, is also
recognised if a user supplies it.

## Permission

The SAM ROM and SAM BASIC were written by Dr Andy Wright. He gave permission for his SAM Coupé
titles, ROMs included, to be redistributed:
- a notice in 2006 allowed his SAM titles and manuals on any site that carries such material;
- an email in April 2008 extended this to all his SAM Coupé titles, the ROMs included.

See worldofsam.org (node 955 and its copyright notices).

**No source addresses MGT's own rights** in the ROM. Every other emulator distributes it on the
strength of Andy Wright's permission:
- SimCoupe builds it in ("Dr Andy Wright - Permission to distribute the SAM ROMs");
- MAME lists every version;
- Fedora packages it as `samcoupe-rom`.

Vitrine ships it on the same basis (decision 15, `docs/samcoupe.md` §11). The file is byte-identical
to SimCoupe's built-in ROM and to MAME's `rom31.z5`.

## Not shipped

These stay local, without a confirmed permission (decision 15). Users supply them.
- SAMDOS 2.2 (`samdos2.sbt`): MGT's.
- The Atom and Atom Lite hard-disk boot ROMs.
