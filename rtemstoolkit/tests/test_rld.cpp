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
#include <string>

#include <rld.h>

TEST_SUITE("rld_core") {
  TEST_CASE("starts_with") {
    CHECK(rld::starts_with("rtems-tools", "rtems"));
    CHECK(rld::starts_with("rtems", "rtems"));
    CHECK(rld::starts_with("rtems", ""));
    CHECK_FALSE(rld::starts_with("rt", "rtems"));
    CHECK_FALSE(rld::starts_with("abc", "xyz"));
  }

  TEST_CASE("ltrim, rtrim, and trim") {
    CHECK(rld::ltrim("  \t hello  ") == "hello  ");
    CHECK(rld::rtrim("  hello \t ") == "  hello");
    CHECK(rld::trim("  \t hello world \r\n") == "hello world");
    CHECK(rld::trim("   ") == "");
    CHECK(rld::trim("") == "");
  }

  TEST_CASE("dequote valid and mismatched quotes") {
    CHECK(rld::dequote("\"hello\"") == "hello");
    CHECK(rld::dequote("'world'") == "world");
    CHECK(rld::dequote("plain") == "plain");
    CHECK(rld::dequote("") == "");
    CHECK_THROWS_AS(rld::dequote("\"mismatched'"), rld::error);
  }

  TEST_CASE("find_replace") {
    CHECK(rld::find_replace("a//b//c", "//", "/") == "a/b/c");
    CHECK(rld::find_replace("hello", "xyz", "123") == "hello");
    CHECK(rld::find_replace("aaa", "a", "bb") == "bbbbbb");
  }

  TEST_CASE("split and join") {
    rld::strings parts;
    rld::split(parts, " foo , \"bar\" , , baz ", ',', true, true, false);
    REQUIRE(parts.size() == 3);
    CHECK(parts[0] == "foo");
    CHECK(parts[1] == "bar");
    CHECK(parts[2] == "baz");

    CHECK(rld::join(parts, ":") == "foo:bar:baz");
  }

  TEST_CASE("tolower and to_string") {
    CHECK(rld::tolower("RTEMS_Tools 123") == "rtems_tools 123");
    CHECK(rld::to_string(42) == "42");
    CHECK(rld::to_string(0x1a, std::hex) == "1a");
  }

  TEST_CASE("version_parse decimal and git hash revision") {
    uint64_t maj = 0, min = 0, rev = 0;
    rld::version_parse("6.1.2", maj, min, rev);
    CHECK(maj == 6);
    CHECK(min == 1);
    CHECK(rev == 2);

    rld::version_parse("7.0.deadbeef_modified", maj, min, rev);
    CHECK(maj == 7);
    CHECK(min == 0);
    CHECK(rev == 0xdeadbeefULL);
  }

  TEST_CASE("set_cmdline and get_cmdline") {
    char arg0[] = "rtems-ld";
    char arg1[] = "-v";
    char* argv[] = {arg0, arg1};
    rld::set_cmdline(2, argv);
    CHECK(rld::get_cmdline() == "rtems-ld -v");
  }
}
