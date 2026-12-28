# Tape analysis

## Holds

- `tape_protection.h`, `tape_protection.cpp`: tape copy-protection names and detection for Spectrum and CPC loading schemes.

- `fsk_reader.h`, `fsk_reader.cpp`: the bytes on a recording whose ones and zeros are two tones, as the Kansas City
  standard and many machines have them. `src/host/typing/loading.cpp` uses it to know what a sound recording holds.

## Used by

The analysis is included by the amstradcpc and zxspectrum cores, and by tape-media reporting code.

## Where it comes from

`tape_protection.h` and `tape_protection.cpp` are Vitrine-owned code. The detection signatures are described in the
implementation as Spectrum/CPC loader and format fingerprints; no separate upstream `Derived from:` line is present.

## Tests

`src/devices/storage/tape/tests/fsk_reader_tests.cpp` (`[fsk]`): every byte, at three speeds.

`src/devices/storage/tape/tests/tape_protection_tests.cpp` (`[tape][protection]`) covers plaintext signatures, flag bytes,
pilot tones and CPC-specific schemes.
