# Vivat-Preview

![Vivat-Preview Print Sheet with Rows × Columns Grid & Media Type](docs/screenshot.png)

Fast image, PDF & editable `.vprev` project preview, rich Thai typography markup, and effortless printing for Omarchy / Arch Linux — inspired by macOS Preview.

![Vivat-Preview Rich Text & Thai Font Markup Editor](docs/text-markup.png)

## Features

- **One window, keyboard-first**: drop or open images (`PNG`, `JPEG`, `WebP`, `GIF`, `BMP`, `TIFF`, `SVG`), **PDF documents**, or portable **`.vprev` projects**, browse thumbnails in the sidebar (`Tab`), multi-select pages or images for batch printing, zoom toward the pointer, and undo/redo effortlessly.
- **Rich Text & Full Thai Typography (`Shift+T` / `T`)**:
  - Multi-line text editor with live C++ preview directly on the canvas (`Enter` for newline, `Ctrl+Enter` to place), drag-to-move on canvas, and click-to-edit / re-style / delete any placed text annotation.
  - **System & Thai Font Picker**: automatically discovers installed system fonts, filters **Thai (`TH`)** vs **All** fonts, searches by name, renders live `กขค` previews in each font's own typeface, and uses automatic Thai fallback so mixed Thai + English never renders missing glyph boxes.
  - **Zero-clipping Thai shaping**: built on `QTextLayout` + HarfBuzz shaping with generous vertical headroom so stacked Thai vowels and tone marks (`ที่`, `น้ำ`, `ผู้`, `ปิ๊ง`, `กึ๊ก`, `ฎีกา`) never clip in any style.
  - **Full styling controls**: size (`12`–`180` + `S/M/L/XL`), **Bold**, *Italic*, Underline, Strikeout, Left/Center/Right alignment, 5 backdrop styles (**Plain**, **Shadow**, **Outline**, **Pill**, **Box**), text & backdrop color swatches + `#HEX` input, Opacity, Line Spacing, Letter Spacing, and Rotation (`−180°` to `+180°`).
- **Hybrid Save (`Ctrl+S`) & Portable `.vprev` Projects (`Ctrl+Alt+S`)**:
  - **Save (`Ctrl+S`)**: saves `.vprev` projects in place, saves images atomically in place via `QSaveFile`, and opens Save As for edited PDFs (`-edited.pdf`) to protect original PDF text layers.
  - **Editable `.vprev` Project Bundle (`Ctrl+Alt+S` / `.vprev` button)**: standard ZIP container (`application/x-vivat-preview`) bundling `manifest.json` (UTF-8 edits, Thai text layers, fonts, markup, color adjustments, crop, page order), `preview.png`, and embedded source assets — **100% self-contained and portable across machines** so you can close, move to another computer, reopen, and edit or delete text annotations with the untouched original background intact.
  - **Export & Convert (`E` / `Ctrl+Shift+S`)**: convert to `JPEG`, `PNG`, `WebP`, `TIFF`, `BMP`, or `PDF` with quality slider and live estimated file size; saves atomically and prompts before discarding unsaved edits on quit (`Q`).
- **macOS Preview–style Print Sheet (`Space` / `Ctrl+P`)**:
  - Live paper proof painted by the exact C++ renderer used for PDF and CUPS output.
  - **Pages / Images per Sheet — Quick Counts & Custom Rows × Columns**: choose quick presets (`1`, `2`, `4`, `6`, `9`, `12`, `16`) or switch to **Rows × Cols** (`1×1` up to `8×8`, 64 per sheet) with one-click layout presets (`1×2`, `2×1`, `1×3`, `3×1`, `2×2`, `2×3`, `3×2`, `2×4`, `4×2`, `3×3`, `3×4`, `4×4`), one-click **Swap (`⇄`)**, flow order (`→↓`, `↓→`, `←↓`), configurable **Gap** (`Auto`, `0 mm`, `2 mm`, `4 mm`, `8 mm`), dashed **Cut Guides**, and optional **Cell Borders**.
  - **Paper Size & Media Type**: built-in paper sizes + custom paper dimensions (`mm`, `cm`, `in`), with printer **Media Type** (e.g., Plain, Matte Photo, Photo Glossy, Envelope) shown directly beneath Paper Size and translated into readable names for Epson, Canon, and standard CUPS drivers.
  - **Print Presets & Last Used Memory**: remembers your last print settings, custom grids, and preferred printer in `~/.config/vivat-preview/presets.json` (automatically migrating settings from `omarchy-preview`), resetting Copies to 1 for safety.
  - **Print Selection & Landscape Normalization**: print only a selected region without cropping, and automatically pre-rotates landscape sheets onto physical portrait media for CUPS/Epson ESC/P-R printers.
- **PDF Companion (`poppler-qt6`)**:
  - Crisp 150 DPI viewing and 300 DPI print/export output with automatic thumbnail sidebar.
  - **Text Search (`Ctrl+F` / `/`)**: live cross-page search with case-sensitivity toggle (`Aa`), Thai text normalization, match counter, highlighted hits, and `Enter` / `F3` / `Shift+F3` navigation.
  - **Text Selection & Copy (`X` or hover I-beam)**: drag to select across lines, double-click a word, triple-click a line, and `Ctrl+C` to copy.
  - **Table of Contents / Outline (`B`)**: browse nested bookmarks with expand/collapse chevrons and instant jumps.
  - **Organize & Merge**: reorder pages (`Ctrl+↑` / `Ctrl+↓`), remove pages (`Delete`), merge PDFs or images (`+ Merge` / `Ctrl+Shift+M`), and print or export custom page ranges (`1-3, 5`).
- **Quick Edit & Markup (`M`, `S`, `Ctrl+Shift+R`, `Ctrl+Shift+C`, `I`)**:
  - Crop & copy with aspect presets (`Free`, `1:1`, `4:3`, `3:2`, `16:9`, `A4`), proportional resize, live color HUD (Exposure, Contrast, Saturation, Brightness, Auto Levels), vector markup tools (Rectangle, Oval, Arrow, Line, Freehand, Styled Text, Pixelate Mosaic, Redact), and EXIF/PDF Inspector (`I`).
- **Omarchy Native**: follows your active Omarchy accent color, Hyprland corner rounding, and Omarchy desktop language live (`en`, `th`, `da`, `ar`, `de`, `fr`, `ja`).

## Keyboard Shortcuts

| Key | Action |
| --- | --- |
| `Space` / `Ctrl+P` / `P` | Open Print Sheet |
| `Enter` | Print (inside Print Sheet) |
| `PgUp` / `PgDn` | Previous / Next Page (inside Print Sheet) |
| `Ctrl+S` | Save (`.vprev` Project / Image in place / Save as PDF) |
| `Ctrl+Alt+S` | Save Editable Project (`.vprev`) |
| `E` / `Ctrl+Shift+S` | Export / Convert Format |
| `O` / `Ctrl+O` | Open Image, PDF, or `.vprev` Project |
| `Shift+T` | Add Styled Text (Font, Style & Thai Typography) |
| `M` | Toggle Markup Toolbar |
| `Tab` | Toggle Thumbnail Sidebar |
| `B` | Toggle PDF Outline / TOC |
| `Ctrl+F` / `/` | Find Text in PDF |
| `F3` / `Shift+F3` | Next / Previous Match |
| `X` | Toggle PDF Text Selection |
| `Ctrl+↑` / `Ctrl+↓` | Move Page Up / Down |
| `Ctrl+Shift+M` / `Del` | Merge PDF or Images / Remove Page |
| `S` / `Shift+Drag` | Select Region to Crop or Print |
| `I` | Toggle Inspector (EXIF / PDF) |
| `Ctrl+K` | Crop to Selection |
| `Ctrl+C` | Copy Image or Selection |
| `Ctrl+Shift+R` | Adjust Size (Resize) |
| `Ctrl+Shift+C` | Adjust Color |
| `Ctrl+A` | Select All Images / PDF Page Text |
| `←` / `→` (`H` / `L`) | Previous / Next Image in folder |
| `+` / `−` | Zoom In / Out |
| `0` / `F` | Fit to Window |
| `1` | Actual Size (100%) |
| `[` / `]` (`Ctrl+L` / `Ctrl+R`) | Rotate Left / Right |
| `Shift+H` / `Shift+V` | Flip Horizontal / Vertical |
| `Ctrl+Z` / `Ctrl+Shift+Z` | Undo / Redo |
| `T` | Toggle Transparency Grid |
| `?` | Toggle Shortcuts Help |
| `Q` | Quit (prompts to Save, Save `.vprev`, or Discard) |

## Headless CLI

Vivat-Preview can also be driven without a display:

```sh
vivat-preview printers --json
vivat-preview presets --json
vivat-preview inspect document.pdf --json
vivat-preview search document.pdf "summary" --json
vivat-preview text document.pdf --pages 1-2 --json
vivat-preview outline document.pdf --json
vivat-preview export photo.png -o edited.jpg --crop 100,100,800,600 --resize 640x480 --quality 85 --auto-levels --json
vivat-preview export report.pdf appendix.pdf --pages 1-3,5 -o merged.pdf --json
vivat-preview export photo.png -o sheet.pdf --preset "4-Up Sheet with Cut Guides" --json
vivat-preview print report.pdf --pages 1-2 --preset "Black & White Draft" --copies 2 --json
vivat-preview skill install
```

## Install

### Download Prebuilt Package (Omarchy / Arch Linux `x86_64`)

Download the latest `.pkg.tar.zst` from [GitHub Releases](https://github.com/VivatVibe/Vivat-Preview/releases/latest) and install it with `pacman`:

```sh
sudo pacman -U vivat-preview-0.9.0-1-x86_64.pkg.tar.zst
```

### Build from Source

```sh
git clone https://github.com/VivatVibe/Vivat-Preview.git
cd Vivat-Preview
./bin/build
./bin/test
./bin/install
```

## License

MIT — see [LICENSE](LICENSE).
