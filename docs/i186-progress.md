# The 80186 machines: progress

For whoever goes on with this work (branch `cl/i186`). Removed when it is finished.

| Step | State |
|---|---|
| Shared: 80186 peripherals, `I80186Unit`, MCS-51, MSM5205, 80130, `pc_drives` | written, not yet compiled |
| RM Nimbus (`src/cores/nimbus`) | written, not yet compiled |
| Mindset (`src/cores/mindset`) | written, not yet compiled |
| Compis and Compis II (`src/cores/compis`) | written, not yet compiled |
| Philips :YES | a system disk was found (`tests/data/local/philips-yes/dosplus`): being worked out from its ROM |
| Cards, key styles, bezels, shelf, typing, media registry (FLP) | done, not yet compiled |
| `merge/night` 8976d9b merged; Nimbus and Compis II have no card | done |
| Documents, `docs/firmware.md` (from `vitrine-cli firmware --markdown`) | to do |

- MM58174 (`src/devices/rtc/mm58174`) is `cl/pcfam`'s, unchanged: a merge takes either.
- Software is unpacked in `tests/data/local/{nimbus,mindset,compis}` from `i186/mame-sl`; TOSEC's Nimbus games are loose
  files that have to be put on 720K disks.
- The builds are asked for by message; the answers come to `G:\Repos\vitrine-wt\out-i186`.
