# Media library

What an image is, and the files on it: `docs/media-library.md`.

| Folder | Holds |
|---|---|
| `registry/` | every format Vitrine knows, and how to tell it |
| `medium/` | opens a file: its format, its sectors, its partitions |
| `contents/` | what is in a file that is no disk, tape or CD: archives, cartridges, snapshots, programs, music |
| `volume/` | a disk as a run of bytes that knows which of them are bad |
| `filesystems/` | one folder per filing system |

It may depend on `common` and `devices`, and on nothing above them. All of it is Vitrine's own, written from the formats'
public descriptions.
