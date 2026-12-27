<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Command line

`vitrine-cli` is a version of Vitrine without a window, for scripts and batch jobs. Run it with no arguments to see all the commands. These are the ones you are most likely to want.

## Running things

```
vitrine-cli list-cores                              # all the machines and their settings
vitrine-cli run --game "Elite.dsk" --frames 3000    # work out the machine and run the game
vitrine-cli run --core bbcmicro --sync machine=Master128 --frames 600
vitrine-cli firmware --core c64                     # which ROMs it needs, and which it found
```

## Video

```
vitrine-cli play game.vtm --dump game.mkv                       # turn a movie into a video
vitrine-cli play game.vtm --film monitor4k --dump game.mkv      # the same, on a CRT in 4K
```

## Disks and tapes

```
vitrine-cli media identify mystery.img
vitrine-cli media list game.d64
vitrine-cli media extract game.dsk --to files/
vitrine-cli media convert game.adf game.hfe
vitrine-cli disk-info game.dsk
```

## Music

```
vitrine-cli jukebox rip game.tzx music.ay
vitrine-cli jukebox render music.ay --dump out.flac
```

## Exit codes

The program returns 0 if it worked, 1 if a check failed, 2 if the command was wrong, 3 for any other error, and 4 if it ran past the `--watchdog` time limit.
