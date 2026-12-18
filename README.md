# ApolloPDF

A small, fast document viewer for ApolloOS R10 on the Apollo V4 (68080, SAGA,
RTG screens). It shows PDF, XPS, EPUB, CBZ, FB2, MOBI and SVG files with
[MuPDF](https://mupdf.com/) 1.28.2 as its rendering core and a MUI window
built from the ApolloOS R10 style guide.

ApolloPDF is free software under the GNU Affero General Public License v3
(see `COPYING`), as MuPDF requires. MuPDF is Copyright (C) Artifex Software,
Inc.

## Use

```
ApolloPDF [FILE] [PAGE=n] [CACHE=mb] [TIMING]
```

Open a file from its icon, the Shell, the Open button (Amiga+O) or by
dropping it on the window. `CACHE` sets MuPDF's resource store in MB
(default 32, also the `CACHE=` tooltype of the program icon). `TIMING`
prints the render time of every page to the Shell.

| Action | Toolbar | Keys | Mouse |
|---|---|---|---|
| Open | Open | Amiga+O | Drop a file on the window |
| Previous / next page | `<` `>` | Cursor left/right, PageUp/PageDown, Backspace/Space | Wheel past the page edge |
| First / last page | `\|<` `>\|` | Home / End | |
| Go to page | Page box | Amiga+G | |
| Zoom in / out (25-400%) | `+` `-` | `+` `-` | Ctrl+wheel |
| 100% (72 dpi: one point is one pixel) | 100% | `1` | |
| Fit page (default) / fit width | Page / Width | `P` / `W` | |
| Scroll | | Cursor up/down, Shift+cursor for a screen | Drag the page, scroll bars |
| Hide toolbar and status (full view) | | `F` | |
| Quit | | Esc, Amiga+Q | |

## Screenshots

On the V4 (ApolloOS R10, 1032x650 window, 0.1, 2026-12-18).

| | |
|---|---|
| ![Fit page](docs/screenshots/fit-page.png) Fit page (default) | ![Next page](docs/screenshots/next-page.png) Next page |
| ![Zoom](docs/screenshots/zoom.png) Zoomed in | ![Fit width](docs/screenshots/fit-width.png) Fit width |
| ![Fit width, scrolled](docs/screenshots/fit-width-scrolled.png) Fit width, scrolled | ![Last page](docs/screenshots/last-page.png) Last page of a 38-page text PDF |
| ![ApolloAMP slides](docs/screenshots/apolloamp-slides.png) Slides with transparency (ApolloAMP_meets_RiVA.pdf) | ![EPUB](docs/screenshots/epub.png) EPUB |
| ![349-page PDF](docs/screenshots/long-pdf.png) Page 348 of a 349-page PDF | |

## How it is fast

- Each page is parsed once into a MuPDF display list and cached (the last
  24 pages). Zoom, fit and scroll run that list again; they do not parse
  the file.
- Only the visible part of a page is rasterised first, straight to the
  screen with `WritePixelArray`. While no input waits, the rest of the
  page is rendered in bands into a page bitmap (up to 24 MB), so
  scrolling becomes a copy, and the next page's display list is built.
- No threads, JavaScript, ICC colour management, network or barcode code.

## Measured on a V4 (0.1, core 12900, 2026-12-18)

`mutool draw -s t -r 80` (about a 470x660 page), per page; the viewer's own
`TIMING` output for a 1032x650 window:

| Document | Per page |
|---|---|
| Text PDF (38 pages, embedded TrueType) | 160-250 ms, first page 820 ms (font load) |
| Same at 160 dpi | 200-380 ms |
| 349-page PDF | 220 ms |
| EPUB | 60-620 ms, 215 ms average |
| Scanned PDF and CBZ (JPEG pages) | 1.4 s |
| Slides with transparency (ApolloAMP_meets_RiVA.pdf) | 5-9 s |
| 3000 translucent vector shapes | 48 s |
| Viewer: page turn, text, fit page | 60-210 ms |
| Viewer: zoom or fit width, text | 190-235 ms |

Text pages render the same as MuPDF on the Mac (text extraction byte for
byte; pixels within anti-aliasing). Transparency groups and large images are
the slow cases; a later version will look at them.

## Build

ApolloCrossDev GCC-6.50-Dev only (`~/ApolloCrossDev/Compilers/GCC-6.50-Dev`),
libnix, Amiga HUNK output:

```
make            # build/bin/ApolloPDF and build/bin/mutool
make mutool     # MuPDF's command-line tool, for speed tests
make clean
```

Flags: `-O2 -m68080 -m68881 -ffast-math -fomit-frame-pointer -noixemul`.

## Repository

| Path | What |
|---|---|
| `mupdf/` | MuPDF 1.28.2 release source, unmodified (`mupdf-1.28.2-source.tar.gz`, sha256 `44075a84e329db55b9bef5f342a70fd26d69e48ad1d33cb89d9664581c641156`) |
| `port/` | The 68k port: libnix functions MuPDF needs (`amiga_compat.c/.h`), per-file compiler workarounds (`amiga.mk`) |
| `src/` | The viewer: `main.c` (MUI), `render.c` (MuPDF), `stack.s` (own stack) |
| `tests/pdf/` | Generated speed test set (`tools/make-testset.py`) |

### Changes to build MuPDF for the 68080

MuPDF's own sources are not changed. The port adds:

1. `fseeko`, `ftello`, `strnlen`, `realpath` (through `NameFromLock`) and
   `timegm`, which libnix lacks.
2. `-fno-ivopts` for `source/fitz/stext-table.c` and
   `thirdparty/harfbuzz/src/hb-subset-table-color.cc`: GCC-6.50-Dev stops
   there with an internal compiler error ("unrecognizable insn") at
   `-O2 -m68080`.
3. Base14 fonts only (`tofu`, `tofu_cjk`): text in fonts a document does
   not embed falls back to the 14 standard fonts; CJK without embedded
   fonts shows boxes.

The build reports four warnings from MuPDF's unmodified sources (three
`-Wmaybe-uninitialized`, one `%ld` that MuPDF's own printf reads as 64
bits); they are false positives.
