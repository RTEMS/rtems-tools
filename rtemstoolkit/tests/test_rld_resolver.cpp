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

#include <rld.h>
#include <rld-files.h>
#include <rld-resolver.h>
#include <rld-symbols.h>

namespace {
rld::symbols::symbol make_sym(int index, const char* name, uint8_t bind,
                              uint8_t type = STT_FUNC, uint16_t shndx = 1,
                              rld::elf::elf_addr val = 0) {
  rld::elf::elf_sym esym{};
  esym.st_info = GELF_ST_INFO(bind, type);
  esym.st_shndx = shndx;
  esym.st_value = val;
  return rld::symbols::symbol(index, name, esym);
}
} // namespace

TEST_SUITE("rld_resolver") {
  TEST_CASE("resolve succeeds with empty inputs") {
    rld::files::object_list dependents;
    rld::files::cache cache;
    rld::symbols::table base_symbols;
    rld::symbols::table symbols;
    rld::symbols::symtab undefined;

    CHECK_NOTHROW(rld::resolver::resolve(dependents, cache, base_symbols,
                                         symbols, undefined));
    CHECK(dependents.empty());
  }

  TEST_CASE("resolve prefers base_symbols over global and weak symbols") {
    rld::files::object_list dependents;
    rld::files::cache cache;
    rld::symbols::table base_symbols;
    rld::symbols::table symbols;

    rld::symbols::bucket bkt;
    bkt.push_back(make_sym(1, "shared_fn", STB_GLOBAL, STT_FUNC, 1, 0x1000));
    bkt.push_back(make_sym(2, "shared_fn", STB_GLOBAL, STT_FUNC, 1, 0x2000));
    bkt.push_back(make_sym(3, "shared_fn", STB_WEAK, STT_FUNC, 1, 0x3000));

    base_symbols.add_global(bkt[0]);
    symbols.add_global(bkt[1]);
    symbols.add_weak(bkt[2]);

    rld::symbols::symtab undefined;
    undefined["shared_fn"] = &bkt[0];

    CHECK_NOTHROW(rld::resolver::resolve(dependents, cache, base_symbols,
                                         symbols, undefined));
    CHECK(bkt[0].references() == 1);
    CHECK(bkt[1].references() == 0);
    CHECK(bkt[2].references() == 0);
    CHECK(dependents.empty());
  }

  TEST_CASE("resolve falls back to global then weak symbols in symbols table") {
    rld::files::object_list dependents;
    rld::files::cache cache;
    rld::symbols::table base_symbols;
    rld::symbols::table symbols;

    rld::symbols::bucket bkt;
    bkt.push_back(make_sym(1, "glob_fn", STB_GLOBAL, STT_FUNC, 1, 0x100));
    bkt.push_back(make_sym(2, "glob_fn", STB_WEAK, STT_FUNC, 1, 0x200));
    bkt.push_back(make_sym(3, "weak_only_fn", STB_WEAK, STT_FUNC, 1, 0x300));
    bkt.push_back(make_sym(4, "glob_fn", STB_GLOBAL, STT_NOTYPE, SHN_UNDEF));
    bkt.push_back(
        make_sym(5, "weak_only_fn", STB_GLOBAL, STT_NOTYPE, SHN_UNDEF));

    symbols.add_global(bkt[0]);
    symbols.add_weak(bkt[1]);
    symbols.add_weak(bkt[2]);

    rld::symbols::symtab undefined;
    undefined["glob_fn"] = &bkt[3];
    undefined["weak_only_fn"] = &bkt[4];

    CHECK_NOTHROW(rld::resolver::resolve(dependents, cache, base_symbols,
                                         symbols, undefined));
    CHECK(bkt[0].references() == 1); // global preferred over weak
    CHECK(bkt[1].references() == 0);
    CHECK(bkt[2].references() == 1); // weak used when no global exists
  }

  TEST_CASE("resolve skips non-weak symbols that already have an object") {
    rld::files::object_list dependents;
    rld::files::cache cache;
    rld::symbols::table base_symbols;
    rld::symbols::table symbols;

    rld::files::object dummy_obj("dummy.o");
    rld::symbols::bucket bkt;
    bkt.push_back(make_sym(1, "already_bound", STB_GLOBAL, STT_NOTYPE, SHN_UNDEF));
    bkt[0].set_object(dummy_obj);

    rld::symbols::symtab undefined;
    // Not in base_symbols or symbols, but skipped because binding != STB_WEAK and object != nullptr
    undefined["already_bound"] = &bkt[0];

    CHECK_NOTHROW(rld::resolver::resolve(dependents, cache, base_symbols,
                                         symbols, undefined));
  }

  TEST_CASE("resolve throws rld::error when symbol is missing") {
    rld::files::object_list dependents;
    rld::files::cache cache;
    rld::symbols::table base_symbols;
    rld::symbols::table symbols;

    rld::symbols::symbol missing("no_such_symbol_xyz", 0);
    rld::symbols::symtab bad_undef;
    bad_undef["no_such_symbol_xyz"] = &missing;

    CHECK_THROWS_AS(rld::resolver::resolve(dependents, cache, base_symbols,
                                           symbols, bad_undef),
                    rld::error);
  }
}
