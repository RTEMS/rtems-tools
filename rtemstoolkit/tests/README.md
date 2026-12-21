# RTEMS Toolkit Unit Tests

Unit tests for `rtems-tools/rtemstoolkit` built with **doctest 2.5.3** and
integrated with Waf.

## Running Tests

At the top level use `./waf test`

You can also filter suites or cases by running the compiled binary directly:

```sh
./build-*/rtemstoolkit/tests/unit_tests --test-suite=cursor
./build-*/rtemstoolkit/tests/unit_tests --test-case="*line table*"
```

## Test Outline

- `test_cursor.cpp` - Binary cursor, endian-aware integer reads, LEB128,
  C-strings, and bounds/truncation checks.
- `test_elf_image.cpp` - `elf_image::parse` (ELF32/ELF64, LSB/MSB, all target
  machine types), sections, symbol table reading, and error handling.
- `test_dwarf.cpp` - DWARF 4/5 compilation units, DIE parsing, line tables,
  and unsupported-version errors.
- `test_dump.cpp` - `readelf`-style header and section header dumpers.
- `test_rld.cpp` - Core `rld` string helpers, version parsing, and command-line
  utilities.
- `test_rld_buffer.cpp` - `rld::buffer` read/write, copy, fill/set, bounds
  errors, and stream operators.
- `test_rld_compression.cpp` - `rld::compress::compressor` guards, FastLZ
  compression, and raw pass-through round-trips.
- `test_rld_cc.cpp` - `rld::cc` flag stripping/filtering, compiler/linker
  setters, and command builders.
- `test_rld_path.cpp` - `rld::path` basename/dirname/extension, joining,
  normalization, file/dir checks, and unlinking.
- `test_rld_process.cpp` - `rld::process` argument splitting, tempfiles, and
  subprocess execution.
- `test_rld_elf.cpp` - `rld::elf` file/archive handling, machine types,
  sections, symbols, and reference counting.
- `test_rld_dwarf.cpp` - `rld::dwarf` addresses, ranges, compilation units,
  functions, and producer metadata.
- `test_rld_files.cpp` - `rld::files` file metadata, image I/O, and library
  lookup.
- `test_rld_outputter.cpp` - `rld::outputter::script` generation.
- `test_rld_symbols.cpp` - `rld::symbols` C++ demangling, symbol metadata,
  tables, and reference counts.
- `test_rld_rtems.cpp` - `rld::rtems` version and arch/BSP helpers.
- `test_rld_rap.cpp` - `rld::rap` section names, bounds checks, and constants.
- `test_rld_resolver.cpp` - `rld::resolver::resolve` base/global/weak
  precedence, bound-symbol skipping, and missing-symbol errors.

## Adding More Tests

1. Add a new `test_<module>.cpp` file with `#include <doctest/doctest.h>` and
   a `TEST_SUITE("<module>")`.
2. Add the filename to `test_sources` in `tests/wscript`.