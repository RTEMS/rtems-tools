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
#include <string>

#include <rld.h>
#include <rld-symbols.h>

TEST_SUITE("rld_symbols") {
  TEST_CASE("demangle_name and is_cplusplus") {
    std::string out;
    CHECK(rld::symbols::demangle_name("_Z3fooi", out));
    CHECK(out.find("foo") != std::string::npos);
    CHECK(rld::symbols::is_cplusplus("_Z3fooi"));
    CHECK_FALSE(rld::symbols::is_cplusplus("plain_c_sym"));
  }

  TEST_CASE("symbol construction, binding/type helpers, and reference counting") {
    rld::symbols::symbol empty;
    CHECK(empty.index() == -1);
    CHECK(empty.name().empty());
    CHECK(empty.references() == 0);

    rld::elf::elf_sym esym{};
    esym.st_info = GELF_ST_INFO(STB_GLOBAL, STT_FUNC);
    esym.st_shndx = 1;
    esym.st_value = 0x1000;
    esym.st_size = 0x20;

    rld::symbols::symbol sym(3, "my_func", esym);
    CHECK(sym.index() == 3);
    CHECK(sym.name() == "my_func");
    CHECK(sym.is_global());
    CHECK_FALSE(sym.is_local());
    CHECK_FALSE(sym.is_weak());
    CHECK(sym.type() == STT_FUNC);
    CHECK(sym.binding() == STB_GLOBAL);
    CHECK(sym.section_index() == 1);
    CHECK(sym.value() == 0x1000);
    CHECK(sym.object() == nullptr);

    sym.referenced();
    sym.referenced();
    CHECK(sym.references() == 2);

    std::ostringstream oss;
    oss << sym;
    CHECK(oss.str().find("STB_GLOBAL") != std::string::npos);
    CHECK(oss.str().find("STT_FUNC") != std::string::npos);
    CHECK(oss.str().find("my_func") != std::string::npos);
  }

  TEST_CASE("table add, find, address maps, and bucket load") {
    rld::symbols::bucket bkt;
    rld::elf::elf_sym g_esym{};
    g_esym.st_info = GELF_ST_INFO(STB_GLOBAL, STT_FUNC);
    g_esym.st_value = 0x100;
    bkt.emplace_back(1, "g_fn", g_esym);

    rld::elf::elf_sym w_esym{};
    w_esym.st_info = GELF_ST_INFO(STB_WEAK, STT_FUNC);
    w_esym.st_value = 0x200;
    bkt.emplace_back(2, "w_fn", w_esym);

    rld::elf::elf_sym l_esym{};
    l_esym.st_info = GELF_ST_INFO(STB_LOCAL, STT_OBJECT);
    l_esym.st_value = 0x300;
    bkt.emplace_back(3, "l_obj", l_esym);

    rld::symbols::table tbl;
    tbl.add_global(bkt[0]);
    tbl.add_weak(bkt[1]);
    tbl.add_local(bkt[2]);

    CHECK(tbl.size() == 3);
    CHECK(tbl.find_global("g_fn") == &bkt[0]);
    CHECK(tbl.find_weak("w_fn") == &bkt[1]);
    CHECK(tbl.find_local("l_obj") == &bkt[2]);
    CHECK(tbl.find_global("missing") == nullptr);

    rld::symbols::addrtab addrs;
    tbl.globals(addrs);
    REQUIRE(addrs.count(0x100) == 1);
    CHECK(addrs[0x100]->name() == "g_fn");

    rld::symbols::pointers ptrs = {&bkt[0], &bkt[1]};
    CHECK(rld::symbols::referenced(ptrs) == 0);
    bkt[0].referenced();
    CHECK(rld::symbols::referenced(ptrs) == 1);
  }
}
