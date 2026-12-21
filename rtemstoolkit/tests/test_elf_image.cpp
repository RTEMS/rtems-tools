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
#include <stdexcept>

#include "elf_dwarf.h"
#include "test_helpers.hpp"
#include "test_elf_images.hpp"

using namespace rtems::binfmt;
using namespace rtems::binfmt::test;

TEST_SUITE("elf_image") {
  TEST_CASE("parse rejects too-short buffer") {
    std::vector<std::byte> tiny(8, std::byte{0});
    auto res = elf_image::parse(tiny);
    REQUIRE_FALSE(res.has_value());
    CHECK(res.error() == error_code::truncated_data);
  }

  TEST_CASE("parse rejects invalid magic") {
    std::vector<std::byte> bad(64, std::byte{0});
    auto res = elf_image::parse(bad);
    REQUIRE_FALSE(res.has_value());
    CHECK(res.error() == error_code::invalid_elf_magic);
  }

  TEST_CASE("parse rejects unsupported ELF class") {
    std::vector<std::byte> bad(64, std::byte{0});
    bad[0] = std::byte{0x7F};
    bad[1] = std::byte{'E'};
    bad[2] = std::byte{'L'};
    bad[3] = std::byte{'F'};
    bad[4] = std::byte{3};
    auto res = elf_image::parse(bad);
    REQUIRE_FALSE(res.has_value());
    CHECK(res.error() == error_code::unsupported_elf_class);
  }

  TEST_CASE("parse ELF64 LE and find_section") {
    mock_section text{};
    text.name = ".text";
    text.type = 1;
    text.flags = 0x6;
    text.content = {std::byte{0x90}, std::byte{0xC3}};

    auto img = build_elf(true, true, {text});
    auto elf = elf_image::parse(img);
    REQUIRE(elf.has_value());
    CHECK(elf->is_64bit());
    CHECK(elf->is_little_endian());
    CHECK(elf->sections().size() == 3);

    auto found = elf->find_section(".text");
    REQUIRE(found.has_value());
    CHECK(found->size == 2);
    CHECK_FALSE(elf->find_section(".nonexistent").has_value());
  }

  TEST_CASE("read_symbols ELF64 and invalid symbol name throws") {
    byte_writer strtab(true);
    strtab.cstring("");
    uint32_t main_off = static_cast<uint32_t>(strtab.size());
    strtab.cstring("main");

    byte_writer symtab(true);
    symtab.u32(main_off);
    symtab.u8((1 << 4) | 2);
    symtab.u8(0);
    symtab.u16(1);
    symtab.u64(0x1000);
    symtab.u64(0x40);

    mock_section str_sec{};
    str_sec.name = ".strtab";
    str_sec.type = 3;
    str_sec.content = strtab.data();

    mock_section sym_sec{};
    sym_sec.name = ".symtab";
    sym_sec.type = 2;
    sym_sec.link = 1;
    sym_sec.entsize = 24;
    sym_sec.content = symtab.data();

    auto img = build_elf(true, true, {str_sec, sym_sec});
    auto elf = elf_image::parse(img);
    REQUIRE(elf.has_value());

    auto sh = elf->find_section(".symtab");
    REQUIRE(sh.has_value());
    auto syms = elf->read_symbols(*sh);
    REQUIRE(syms.has_value());
    REQUIRE(syms->size() == 1);
    CHECK((*syms)[0].name == "main");
    CHECK((*syms)[0].bind() == 1);
    CHECK((*syms)[0].type() == 2);
    CHECK((*syms)[0].value == 0x1000);
    CHECK((*syms)[0].size == 0x40);

    byte_writer bad_str(true);
    bad_str.u8(0x01);
    bad_str.u8(0x00);
    byte_writer bad_sym(true);
    bad_sym.u32(0);
    bad_sym.zeros(20);

    mock_section bstr{.name = ".strtab", .type = 3, .content = bad_str.data()};
    mock_section bsym{
        .name = ".symtab", .type = 2, .link = 1, .entsize = 24, .content = bad_sym.data()};
    auto bad_img = build_elf(true, true, {bstr, bsym});
    auto bad_elf = elf_image::parse(bad_img);
    REQUIRE(bad_elf.has_value());
    auto bsh = bad_elf->find_section(".symtab");
    REQUIRE(bsh.has_value());
    CHECK_THROWS_AS((void)bad_elf->read_symbols(*bsh), std::runtime_error);
  }

  TEST_CASE("parse char-block ELF images across all supported machine types") {
    struct case_t {
      const char* name;
      std::span<const std::byte> data;
      bool is64;
      bool le;
      uint16_t machine;
      uint16_t type;
    };
    using namespace rtems::binfmt::test::images;
    const case_t cases[] = {
        {"sparc", as_bytes(elf_image_sparc), false, false, 2, 1},
        {"i386", as_bytes(elf_image_i386), false, true, 3, 1},
        {"m68k", as_bytes(elf_image_m68k), false, false, 4, 1},
        {"mips", as_bytes(elf_image_mips), false, false, 8, 1},
        {"ppc", as_bytes(elf_image_ppc), false, false, 20, 1},
        {"ppc64", as_bytes(elf_image_ppc64), true, false, 21, 1},
        {"arm", as_bytes(elf_image_arm), false, true, 40, 1},
        {"coldfire", as_bytes(elf_image_coldfire), false, false, 52, 1},
        {"x86_64", as_bytes(elf_image_x86_64), true, true, 62, 1},
        {"m32r", as_bytes(elf_image_m32r), false, false, 88, 1},
        {"aarch64", as_bytes(elf_image_aarch64), true, true, 183, 1},
        {"microblaze", as_bytes(elf_image_microblaze), false, false, 189, 1},
        {"riscv", as_bytes(elf_image_riscv), true, true, 243, 1},
        {"x86_64_exec", as_bytes(elf_image_x86_64_exec), true, true, 62, 2},
    };
    for (const auto& tc : cases) {
      CAPTURE(tc.name);
      auto elf = elf_image::parse(tc.data);
      REQUIRE(elf.has_value());
      CHECK(elf->is_64bit() == tc.is64);
      CHECK(elf->is_little_endian() == tc.le);
      CHECK(elf->header().machine == tc.machine);
      CHECK(elf->header().type == tc.type);
    }
  }
}
