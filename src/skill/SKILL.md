---
name: vivat-preview
description: >
  Preview images, PDF documents, and editable .vprev projects, search/extract PDF text & outlines,
  crop/resize/adjust images, convert formats, export print-ready PDFs, and print via CUPS using the
  vivat-preview desktop app and headless CLI.
---

# Vivat-Preview

`vivat-preview` is an Omarchy image, PDF & `.vprev` project viewer, quick editor, and print utility with headless CLI support.

## Commands

- `vivat-preview [open] <file ...>` — Open image(s), PDF document(s), or editable `.vprev` project(s) in the desktop viewer.
- `vivat-preview printers --json` — List configured CUPS printers and the default destination.
- `vivat-preview presets --json` — List built-in and saved print presets.
- `vivat-preview inspect <file> [--json]` — Show image dimensions, 300 DPI print size, and EXIF metadata, or PDF page count, physical page size, outline count, and document info.
- `vivat-preview search <pdf> <query> [--case-sensitive] [--pages <range>] --json` — Search text across PDF pages and return normalized bounding boxes per match.
- `vivat-preview text <pdf> [--pages <range>] --json` — Extract UTF-8 text from all or selected PDF pages.
- `vivat-preview outline <pdf> --json` — List the PDF document outline / table of contents with nesting depths and 1-based page numbers.
- `vivat-preview export <file ...> -o <out> [options] --json` — Export edited image (PNG/JPEG/WebP/TIFF/BMP) or merge/slice/export print-ready 300 DPI PDF.
- `vivat-preview print <file ...> [--printer <name>] [--preset <name>] [--copies <n>] [options] --json` — Render and send image(s) or PDF pages directly to CUPS.
