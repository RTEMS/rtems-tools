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

#include <span>
#include <sstream>
#include <string>
#include <vector>

#include <rld.h>
#include <rld-elf.h>
#include <rld-dwarf.h>

#include "test_helpers.hpp"
#include "test_elf_images.hpp"

using namespace rtems::binfmt::test;

TEST_SUITE("rld_dwarf") {
  TEST_CASE("address default construction, comparison, and invalid path") {
    rld::dwarf::address empty;
    CHECK_FALSE(empty.valid());
    CHECK(empty.location() == 0);
    CHECK(empty.line() == -1);
    CHECK_THROWS_AS((void)empty.path(), rld::error);
  }

  TEST_CASE("range properties, empty/end detection, and dump") {
    rld::dwarf::range invalid(nullptr);
    CHECK_THROWS_AS((void)invalid.addr1(), rld::error);
    CHECK_THROWS_AS((void)invalid.addr2(), rld::error);
    CHECK_THROWS_AS((void)invalid.type(), rld::error);

    rld::dwarf::dwarf_ranges r_entry{};
    r_entry.dwr_addr1 = 0x1000;
    r_entry.dwr_addr2 = 0x1020;
    r_entry.dwr_type = rld::dwarf::DW_RANGES_ENTRY;
    rld::dwarf::range rng(&r_entry);
    CHECK(rng.addr1() == 0x1000);
    CHECK(rng.addr2() == 0x1020);
    CHECK_FALSE(rng.empty());
    CHECK_FALSE(rng.end());

    std::ostringstream oss;
    rng.dump(oss);
    CHECK(oss.str().find("BOUNDED") != std::string::npos);

    rld::dwarf::dwarf_ranges r_end{};
    r_end.dwr_type = rld::dwarf::DW_RANGES_END;
    rld::dwarf::range rng_end(&r_end);
    CHECK(rng_end.end());
  }

  TEST_CASE("file::begin, load_debug, compilation unit, and function lookup") {
    // .debug_abbrev:
    //   1: DW_TAG_compile_unit (has_children=true): DW_AT_name, DW_AT_producer, DW_AT_low_pc, DW_AT_high_pc
    //   2: DW_TAG_subprogram (has_children=false): DW_AT_name, DW_AT_low_pc, DW_AT_high_pc
    byte_writer abbrev(true);
    abbrev.uleb128(1);
    abbrev.uleb128(DW_TAG_compile_unit);
    abbrev.u8(1);
    abbrev.uleb128(DW_AT_name);
    abbrev.uleb128(DW_FORM_string);
    abbrev.uleb128(DW_AT_producer);
    abbrev.uleb128(DW_FORM_string);
    abbrev.uleb128(DW_AT_low_pc);
    abbrev.uleb128(DW_FORM_addr);
    abbrev.uleb128(DW_AT_high_pc);
    abbrev.uleb128(DW_FORM_data4);
    abbrev.uleb128(0);
    abbrev.uleb128(0);

    abbrev.uleb128(2);
    abbrev.uleb128(DW_TAG_subprogram);
    abbrev.u8(0);
    abbrev.uleb128(DW_AT_name);
    abbrev.uleb128(DW_FORM_string);
    abbrev.uleb128(DW_AT_low_pc);
    abbrev.uleb128(DW_FORM_addr);
    abbrev.uleb128(DW_AT_high_pc);
    abbrev.uleb128(DW_FORM_data4);
    abbrev.uleb128(0);
    abbrev.uleb128(0);
    abbrev.uleb128(0); // end table

    byte_writer info(true);
    info.u32(0); // unit_length placeholder
    info.u16(4); // DWARF 4
    info.u32(0); // abbrev_offset
    info.u8(8);  // address_size

    // Root CU DIE
    info.uleb128(1);
    info.cstring("hello.c");
    info.cstring("gcc -O2 -g");
    info.u64(0x1000);
    info.u32(0x100);

    // Child subprogram DIE
    info.uleb128(2);
    info.cstring("hello_fn");
    info.u64(0x1000);
    info.u32(0x40);

    info.uleb128(0); // end children
    info.patch_u32(0, static_cast<uint32_t>(info.size() - 4));

    mock_section abbrev_sec{};
    abbrev_sec.name = ".debug_abbrev";
    abbrev_sec.content = abbrev.data();

    mock_section info_sec{};
    info_sec.name = ".debug_info";
    info_sec.content = info.data();

    auto img = build_elf(true, true, {abbrev_sec, info_sec}, ET_REL, EM_X86_64);

    rld::elf::file ef;
    ef.begin("hello.o", std::span<const std::byte>(img));

    rld::dwarf::file df;
    df.begin(ef);
    CHECK(df.name() == "hello.o");
    CHECK(df.get_debug() != nullptr);

    df.load_debug();
    auto& cus = df.get_cus();
    REQUIRE(cus.size() == 1);
    auto& cu = cus.front();
    CHECK(cu.name() == "hello.c");
    CHECK(cu.producer() == "gcc -O2 -g");
    CHECK(cu.pc_low() == 0x1000);
    CHECK(cu.pc_high() == 0x1100);
    CHECK(cu.inside(0x1010));
    CHECK_FALSE(cu.inside(0x2000));

    auto& funcs = cu.get_functions();
    REQUIRE(funcs.size() == 1);
    CHECK(funcs[0].name() == "hello_fn");
    CHECK(funcs[0].has_machine_code());
    CHECK(funcs[0].pc_low() == 0x1000);
    CHECK(funcs[0].pc_high() == 0x1040);
    CHECK(funcs[0].size() == 0x40);
    CHECK(funcs[0].inside(0x1010));

    std::string fname;
    CHECK(df.get_function(0x1010, fname));
    CHECK(fname == "hello_fn");
    CHECK_FALSE(df.get_function(0x2000, fname));

    rld::dwarf::producer_sources producers;
    df.get_producer_sources(producers);
    REQUIRE(producers.size() == 1);
    CHECK(producers.front().sources.size() == 1);
    CHECK(producers.front().sources[0].source == "hello.c");

    df.end();
    ef.end();
  }

  TEST_CASE("rld::dwarf::file::begin handles char-block ELF image without debug sections") {
    using namespace rtems::binfmt::test::images;
    rld::elf::file ef;
    ef.begin("riscv.o", as_bytes(elf_image_riscv));
    rld::dwarf::file df;
    df.begin(ef);
    CHECK(df.get_debug() != nullptr);
    df.load_debug();
    CHECK(df.get_cus().empty());
    df.end();
    ef.end();
  }
}
