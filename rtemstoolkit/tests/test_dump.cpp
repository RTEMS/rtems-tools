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
#include <doctest/doctest.h>
#include <sstream>

#include "elf_dwarf.h"
#include "test_helpers.hpp"

using namespace rtems::binfmt;
using namespace rtems::binfmt::test;

TEST_SUITE("dump") {
  TEST_CASE("dump_all prints ELF header and sections") {
    mock_section text{};
    text.name = ".text";
    text.type = 1;
    text.flags = 0x6;
    auto img = build_elf(true, true, {text});
    auto elf = elf_image::parse(img);
    REQUIRE(elf.has_value());

    std::ostringstream oss;
    dump::trace_options opts{};
    opts.symbols = false;
    opts.dwarf_info = false;
    opts.dwarf_line = false;
    dump::dump_all(oss, *elf, nullptr, opts);

    const std::string out = oss.str();
    CHECK(out.find("ELF Header:") != std::string::npos);
    CHECK(out.find("ELF64") != std::string::npos);
    CHECK(out.find("Section Headers:") != std::string::npos);
    CHECK(out.find(".text") != std::string::npos);
  }
}
