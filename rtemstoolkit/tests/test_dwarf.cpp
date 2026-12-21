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

#include "elf_dwarf.h"
#include "test_helpers.hpp"
#include "test_elf_images.hpp"

using namespace rtems::binfmt;
using namespace rtems::binfmt::test;

TEST_SUITE("dwarf_context") {
  TEST_CASE("DWARF 4 compile unit and DIE parsing") {
    byte_writer abbrev(true);
    abbrev.uleb128(1);
    abbrev.uleb128(0x11);
    abbrev.u8(0);
    abbrev.uleb128(0x03);
    abbrev.uleb128(0x08);
    abbrev.uleb128(0x13);
    abbrev.uleb128(0x0b);
    abbrev.uleb128(0);
    abbrev.uleb128(0);
    abbrev.uleb128(0);

    byte_writer info(true);
    info.u32(0);
    info.u16(4);
    info.u32(0);
    info.u8(8);
    info.uleb128(1);
    info.cstring("hello.c");
    info.u8(0x0c);
    info.patch_u32(0, static_cast<uint32_t>(info.size() - 4));

    auto img = build_elf(true, true, {
      {.name = ".debug_abbrev", .content = abbrev.data()},
      {.name = ".debug_info", .content = info.data()},
    });

    auto elf = elf_image::parse(img);
    REQUIRE(elf.has_value());
    auto ctx = dwarf_context::create(*elf);
    REQUIRE(ctx.has_value());
    CHECK(ctx->has_debug_info());

    auto cus = ctx->compilation_units();
    REQUIRE(cus.has_value());
    REQUIRE(cus->size() == 1);
    CHECK((*cus)[0].version == 4);
    CHECK((*cus)[0].address_size == 8);

    auto dies = ctx->parse_cu_dies((*cus)[0]);
    REQUIRE(dies.has_value());
    REQUIRE(dies->size() == 1);
    CHECK((*dies)[0].tag == 0x11);
    REQUIRE((*dies)[0].attributes.size() == 2);
    CHECK((*dies)[0].attributes[0].str_val == "hello.c");
    CHECK((*dies)[0].attributes[1].uint_val == 0x0c);
  }

  TEST_CASE("DWARF unsupported version returns error") {
    byte_writer info(true);
    info.u32(7);
    info.u16(99);
    info.u32(0);
    info.u8(4);

    auto img = build_elf(false, true, {
      {.name = ".debug_info", .content = info.data()},
    });
    auto elf = elf_image::parse(img);
    REQUIRE(elf.has_value());
    auto ctx = dwarf_context::create(*elf);
    REQUIRE(ctx.has_value());

    auto cus = ctx->compilation_units();
    REQUIRE_FALSE(cus.has_value());
    CHECK(cus.error() == error_code::unsupported_dwarf_version);
  }

  TEST_CASE("DWARF 4 line table parsing") {
    byte_writer line(true);
    line.u32(0);
    line.u16(4);
    const size_t hdr_len_pos = line.size();
    line.u32(0);
    const size_t hdr_start = line.size();

    line.u8(1);
    line.u8(1);
    line.u8(1);
    line.i8(-5);
    line.u8(14);
    line.u8(13);
    line.zeros(12);
    line.u8(0);
    line.cstring("main.c");
    line.uleb128(0);
    line.uleb128(0);
    line.uleb128(0);
    line.u8(0);

    line.patch_u32(hdr_len_pos, static_cast<uint32_t>(line.size() - hdr_start));

    line.u8(1);
    line.u8(0);
    line.uleb128(1);
    line.u8(1);

    line.patch_u32(0, static_cast<uint32_t>(line.size() - 4));

    auto img = build_elf(true, true, {
      {.name = ".debug_line", .content = line.data()},
    });
    auto elf = elf_image::parse(img);
    REQUIRE(elf.has_value());
    auto ctx = dwarf_context::create(*elf);
    REQUIRE(ctx.has_value());

    auto tbl = ctx->parse_line_table(0, 8);
    REQUIRE(tbl.has_value());
    REQUIRE(tbl->files.size() == 2);
    CHECK(tbl->files[1].name == "main.c");
    REQUIRE(tbl->rows.size() == 2);
    CHECK(tbl->rows[0].line == 1);
    CHECK(tbl->rows[1].end_sequence);
  }

  TEST_CASE("dwarf_context::create handles char-block ELF images without debug sections") {
    using namespace rtems::binfmt::test::images;
    auto elf = elf_image::parse(as_bytes(elf_image_aarch64));
    REQUIRE(elf.has_value());
    auto ctx = dwarf_context::create(*elf);
    REQUIRE(ctx.has_value());
    CHECK_FALSE(ctx->has_debug_info());
  }
}
