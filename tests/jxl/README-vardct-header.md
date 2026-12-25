# JPEG XL VarDCT: header/TOC milestone
The new include is independent of the existing v56 decoder. It is not called
by the application and does not return pixels. Its success means only a
supported subset of metadata, FrameHeader and a complete, bounded TOC.
The public ABI and bounds are documented at the top of the include.

Run on Linux: NASM, a C compiler, Python 3, cjxl, ffprobe and ffmpeg on PATH:
`python3 tests/jxl/test_vardct_header.py`.
The external codecs are test-only, not linked to the app.

References: [JPEG XL ISO/IEC 18181 overview](https://jpeg.org/jpegxl/),
[format overview](https://github.com/libjxl/libjxl/blob/v0.11.1/doc/format_overview.md),
[metadata](https://github.com/libjxl/libjxl/blob/v0.11.1/lib/jxl/image_metadata.cc),
[frame](https://github.com/libjxl/libjxl/blob/v0.11.1/lib/jxl/frame_header.cc),
[filter](https://github.com/libjxl/libjxl/blob/v0.11.1/lib/jxl/loop_filter.cc),
[TOC](https://github.com/libjxl/libjxl/blob/v0.11.1/lib/jxl/toc.cc).

## Proven (cloud Linux, NASM 2.16.03)
- Seven original synthetic files encoded by cjxl 0.11.2 (8, 10, 12 bits;
  dimensions 1×1 to 513×7, including single and multiple AC groups).
  ffprobe confirmed the declared dimensions/bit depth and ffmpeg decoded
  all to null. The complete header and TOC fields agreed with an independent
  Python parser.
- jxlc and jxlp split at every header byte: identical results.
- Modular lossless / 16-bit retained as proper unsupported cases.
- 202 truncations, 500 deterministic adversarial prefix mutations,
  undersized output buffers and start/end guard pages: no crash/failure.
- NASM ELF64 and COFF Win64 assemblies complete; no Windows execution.
- A separately supplied real 8-bit 320×200 JXL file was found to be regular
  VarDCT XYB, one full-size final pass, flags zero, default color/opsin,
  Gaborish on and EPF 1; two AC groups, one DC group, five complete TOC
  sections. Its header and TOC were accepted on both guard edges.
  The original file is not included in the repository.

## Remaining integration
The parser does not decode DC Global metadata (quantization, block context
map, chroma factors, global Modular tree and histograms), DC groups and AC
metadata, AC Global matrices and coefficient order, or AC coefficient groups.
Those are required to assemble the input expected by jxl_vardct.inc.
Adaptive DC smoothing, normative per-block quantization/transform support,
and color conversion must also be compared against independent decoded
pixels. Never switch the current v56 refusal into a success until proven.
