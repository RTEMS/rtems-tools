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

#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include <rld.h>
#include <rld-elf.h>
#include <rld-elf-types.h>
#include <rld-symbols.h>

#include "test_helpers.hpp"
#include "test_elf_images.hpp"

using namespace rtems::binfmt::test;

TEST_SUITE("rld_elf") {
  TEST_CASE("machine_type maps known architectures and rejects unknown") {
    CHECK(rld::elf::machine_type(EM_AARCH64) == "aarch64");
    CHECK(rld::elf::machine_type(EM_ARM) == "arm");
    CHECK(rld::elf::machine_type(EM_386) == "i386");
    CHECK(rld::elf::machine_type(EM_RISCV) == "riscv");
    CHECK(rld::elf::machine_type(EM_SPARC) == "sparc");
    CHECK_THROWS_AS(rld::elf::machine_type(0xFFFFu), rld::error);
  }

  TEST_CASE("relocation default and parameterized construction") {
    rld::elf::relocation empty;
    CHECK(empty.offset() == 0);
    CHECK(empty.info() == 0);
    CHECK(empty.addend() == 0);
    CHECK_THROWS_AS((void)empty.symbol(), rld::error);

    rld::elf::elf_sym esym{};
    esym.st_info = GELF_ST_INFO(STB_GLOBAL, STT_FUNC);
    esym.st_shndx = 1;
    rld::symbols::symbol sym(1, "foo", esym);

    const rld::elf::elf_xword info = GELF_R_INFO(1, 2);
    rld::elf::relocation rel(sym, 0x1234, info, -4);
    CHECK(rel.offset() == 0x1234);
    CHECK(rel.type() == 2);
    CHECK(rel.info() == info);
    CHECK(rel.addend() == -4);
    CHECK(rel.symbol().name() == "foo");
  }

  TEST_CASE("file::begin from memory span parses ELF64 LE headers, sections, and symbols") {
    byte_writer strtab(true);
    strtab.cstring("");
    uint32_t main_off = static_cast<uint32_t>(strtab.size());
    strtab.cstring("main");

    byte_writer symtab(true);
    symtab.u32(main_off);
    symtab.u8(GELF_ST_INFO(STB_GLOBAL, STT_FUNC));
    symtab.u8(0);
    symtab.u16(1);
    symtab.u64(0x1000);
    symtab.u64(0x40);

    mock_section text{};
    text.name = ".text";
    text.type = SHT_PROGBITS;
    text.flags = SHF_ALLOC | SHF_EXECINSTR;
    text.content = {std::byte{0x90}, std::byte{0xC3}};

    mock_section str_sec{};
    str_sec.name = ".strtab";
    str_sec.type = SHT_STRTAB;
    str_sec.content = strtab.data();

    mock_section sym_sec{};
    sym_sec.name = ".symtab";
    sym_sec.type = SHT_SYMTAB;
    sym_sec.link = 2; // index of .strtab (0=NULL, 1=.text, 2=.strtab)
    sym_sec.entsize = 24;
    sym_sec.content = symtab.data();

    auto img = build_elf(true, true, {text, str_sec, sym_sec}, ET_REL, EM_X86_64);

    rld::elf::file ef;
    ef.begin("mem.o", std::span<const std::byte>(img));
    CHECK(ef.name() == "mem.o");
    CHECK(ef.has_native_image());
    CHECK_FALSE(ef.is_archive());
    CHECK_FALSE(ef.is_writable());
    CHECK(ef.is_relocatable());
    CHECK_FALSE(ef.is_executable());
    CHECK(ef.object_class() == ELFCLASS64);
    CHECK(ef.data_type() == ELFDATA2LSB);
    CHECK(ef.machinetype() == EM_X86_64);
    CHECK(ef.is_little_endian());
    CHECK(ef.machine_size() == 8);
    CHECK(ef.section_count() == 5);

    rld::elf::section& sec = ef.get_section(1);
    CHECK(sec.name() == ".text");
    CHECK(sec.type() == SHT_PROGBITS);
    CHECK(sec.size() == 2);

    rld::symbols::pointers syms;
    ef.get_symbols(syms, false, false, false, true);
    REQUIRE(syms.size() == 1);
    CHECK(syms.front()->name() == "main");

    ef.reference_obtain();
    CHECK_THROWS_AS(ef.end(), rld::error);
    ef.reference_release();
    ef.end();
  }

  TEST_CASE("file::begin detects AR archive magic") {
    const char ar_magic[] = "!<arch>\n";
    std::vector<std::byte> buf(sizeof(ar_magic) - 1);
    for (size_t i = 0; i < buf.size(); ++i) {
      buf[i] = static_cast<std::byte>(ar_magic[i]);
    }
    rld::elf::file ef;
    ef.begin("libtest.a", std::span<const std::byte>(buf));
    CHECK(ef.is_archive());
    ef.end();
  }

  TEST_CASE("file::begin parses char-block ELF images for all machine types") {
    struct case_t {
      const char* name;
      std::span<const std::byte> data;
      unsigned int oclass;
      unsigned int dtype;
      unsigned int machine;
      const char* expected_arch;
      bool is_exec;
    };
    using namespace rtems::binfmt::test::images;
    const case_t cases[] = {
        {"sparc", as_bytes(elf_image_sparc), ELFCLASS32, ELFDATA2MSB, EM_SPARC, "sparc", false},
        {"i386", as_bytes(elf_image_i386), ELFCLASS32, ELFDATA2LSB, EM_386, "i386", false},
        {"m68k", as_bytes(elf_image_m68k), ELFCLASS32, ELFDATA2MSB, EM_68K, "m68k", false},
        {"mips", as_bytes(elf_image_mips), ELFCLASS32, ELFDATA2MSB, EM_MIPS, "mips", false},
        {"ppc", as_bytes(elf_image_ppc), ELFCLASS32, ELFDATA2MSB, EM_PPC, "powerpc", false},
        {"ppc64", as_bytes(elf_image_ppc64), ELFCLASS64, ELFDATA2MSB, EM_PPC64, "powerpc", false},
        {"arm", as_bytes(elf_image_arm), ELFCLASS32, ELFDATA2LSB, EM_ARM, "arm", false},
        {"coldfire", as_bytes(elf_image_coldfire), ELFCLASS32, ELFDATA2MSB, EM_COLDFIRE, "m68k", false},
        {"m32r", as_bytes(elf_image_m32r), ELFCLASS32, ELFDATA2MSB, EM_M32R, "m32r", false},
        {"aarch64", as_bytes(elf_image_aarch64), ELFCLASS64, ELFDATA2LSB, EM_AARCH64, "aarch64", false},
        {"microblaze", as_bytes(elf_image_microblaze), ELFCLASS32, ELFDATA2MSB, EM_MICROBLAZE, "microblaze", false},
        {"riscv", as_bytes(elf_image_riscv), ELFCLASS64, ELFDATA2LSB, EM_RISCV, "riscv", false},
        {"x86_64_exec", as_bytes(elf_image_x86_64_exec), ELFCLASS64, ELFDATA2LSB, EM_X86_64, nullptr, true},
    };
    for (const auto& tc : cases) {
      CAPTURE(tc.name);
      rld::elf::file ef;
      ef.begin(tc.name, tc.data);
      CHECK(ef.object_class() == tc.oclass);
      CHECK(ef.data_type() == tc.dtype);
      CHECK(ef.machinetype() == tc.machine);
      CHECK(ef.is_executable() == tc.is_exec);
      CHECK(ef.is_relocatable() == !tc.is_exec);
      if (tc.expected_arch != nullptr) {
        CHECK(rld::elf::machine_type(tc.machine) == tc.expected_arch);
      }
      ef.end();
    }
  }
}
