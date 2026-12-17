/* SPDX-License-Identifier: BSD-2-Clause */

/*
 * Copyright (C) 2026 RTEMS Project
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 * 1. Redistributions of source code must retain the above copyright
 *    notice, this list of conditions and the following disclaimer.
 * 2. Redistributions in binary form must reproduce the above copyright
 *    notice, this list of conditions and the following disclaimer in the
 *    documentation and/or other materials provided with the distribution.
 *
 * THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS"
 * AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
 * IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE
 * ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT OWNER OR CONTRIBUTORS BE
 * LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
 * CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
 * SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
 * INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
 * CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
 * ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE
 * POSSIBILITY OF SUCH DAMAGE.
 */

#include <getopt.h>
#include <iostream>
#include <string>
#include <vector>

#include <rld.h>
#include <rld-dwarf.h>
#include <rld-elf.h>

namespace {

struct options {
  bool elf_header{false};
  bool section_headers{false};
  bool symbols{false};
  bool dwarf_info{false};
  bool dwarf_line{false};
  bool trace_logging{false};
  std::vector<std::string> files;
};

void usage(std::ostream& out, const char* prog) {
  out << "Usage: " << prog << " [options] elf-file(s)\n"
      << "Options:\n"
      << "  -a, --all                    Equivalent to: -h -S -s -w\n"
      << "  -h, --file-header            Display the ELF file header\n"
      << "  -S, --section-headers        Display the sections' header\n"
      << "  -s, --syms                   Display the symbol table\n"
      << "  -w, --debug-dump[=info|line] Display DWARF debug contents (default: both)\n"
      << "  -v, --verbose                Enable rld trace logging during parse\n"
      << "  -H, --help                   Display this information\n";
}

bool parse_args(int argc, char* argv[], options& opts) {
  static const struct option long_opts[] = {
    {"all",             no_argument,       nullptr, 'a'},
    {"file-header",     no_argument,       nullptr, 'h'},
    {"section-headers", no_argument,       nullptr, 'S'},
    {"sections",        no_argument,       nullptr, 'S'},
    {"syms",            no_argument,       nullptr, 's'},
    {"symbols",         no_argument,       nullptr, 's'},
    {"debug-dump",      optional_argument, nullptr, 'w'},
    {"verbose",         no_argument,       nullptr, 'v'},
    {"help",            no_argument,       nullptr, 'H'},
    {nullptr,           0,                 nullptr, 0}
  };

  int opt = 0;
  while ((opt = getopt_long(argc, argv, "ahSsw::vH", long_opts, nullptr)) != -1) {
    switch (opt) {
      case 'a':
        opts.elf_header = true;
        opts.section_headers = true;
        opts.symbols = true;
        opts.dwarf_info = true;
        opts.dwarf_line = true;
        break;
      case 'h':
        opts.elf_header = true;
        break;
      case 'S':
        opts.section_headers = true;
        break;
      case 's':
        opts.symbols = true;
        break;
      case 'w': {
        std::string arg = optarg ? optarg : "";
        if (arg.empty()) {
          opts.dwarf_info = true;
          opts.dwarf_line = true;
        } else if (arg == "info") {
          opts.dwarf_info = true;
        } else if (arg == "line" || arg == "decodedline") {
          opts.dwarf_line = true;
        } else {
          std::cerr << "error: unknown --debug-dump section: " << arg << '\n';
          return false;
        }
        break;
      }
      case 'v':
        opts.trace_logging = true;
        break;
      case 'H':
        usage(std::cout, argv[0]);
        std::exit(0);
      default:
        return false;
    }
  }

  for (int i = optind; i < argc; ++i) {
    opts.files.emplace_back(argv[i]);
  }

  if (opts.files.empty()) {
    std::cerr << "error: no input ELF files specified\n";
    return false;
  }

  if (!opts.elf_header && !opts.section_headers && !opts.symbols &&
      !opts.dwarf_info && !opts.dwarf_line && !opts.trace_logging) {
    opts.elf_header = true;
    opts.section_headers = true;
    opts.symbols = true;
    opts.dwarf_info = true;
    opts.dwarf_line = true;
  }

  return true;
}

void process_file(const std::string& path, const options& opts) {
  if (opts.files.size() > 1) {
    std::cout << "\nFile: " << path << "\n";
  }

  rld::elf::file elf;
  elf.open(path);

  if (!opts.trace_logging &&
      (opts.elf_header || opts.section_headers || opts.symbols)) {
    elf.dump_trace(std::cout, opts.elf_header, opts.section_headers, opts.symbols);
  }

  if (opts.trace_logging || opts.dwarf_info || opts.dwarf_line) {
    rld::dwarf::file dwarf;
    dwarf.begin(elf);
    dwarf.load_debug();

    if (!opts.trace_logging) {
      dwarf.dump_trace(std::cout, opts.dwarf_info, opts.dwarf_line);
    }
  }
}

} // namespace

int main(int argc, char* argv[]) {
  options opts;
  if (!parse_args(argc, argv, opts)) {
    usage(std::cerr, argv[0]);
    return 1;
  }

  try {
    if (opts.trace_logging) {
      while (rld::verbose() < RLD_VERBOSE_TRACE) {
        rld::verbose_inc();
      }
    }

    for (const auto& file : opts.files) {
      process_file(file, opts);
    }
  } catch (const rld::error& err) {
    std::cerr << "error: " << err.where << ": " << err.what << '\n';
    return 1;
  } catch (const std::exception& ex) {
    std::cerr << "error: " << ex.what() << '\n';
    return 1;
  }

  return 0;
}
