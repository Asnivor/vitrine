# Tape analysis

## Holds

- `tape_protection.h`, `tape_protection.cpp`: tape copy-protection names and detection for Spectrum and CPC loading schemes.

## Used by

The analysis is included by the amstradcpc and zxspectrum cores, and by tape-media reporting code.

## Where it comes from

`tape_protection.h` and `tape_protection.cpp` are Vitrine-owned code. The detection signatures are described in the
implementation as Spectrum/CPC loader and format fingerprints; no separate upstream `Derived from:` line is present.

## Tests

`src/devices/storage/tape/tests/tape_protection_tests.cpp` (`[tape][protection]`) covers plaintext signatures, flag bytes,
pilot tones and CPC-specific schemes.
