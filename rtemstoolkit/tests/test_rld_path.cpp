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

#include <cstdio>
#include <fstream>
#include <string>

#include <rld.h>
#include <rld-path.h>

TEST_SUITE("rld_path") {
  TEST_CASE("basename, dirname, and extension") {
    CHECK(rld::path::basename("/a/b/file.tar.gz") == "file.tar.gz");
    CHECK(rld::path::basename("file.o") == "file.o");

    CHECK(rld::path::dirname("/a/b/file.o") == "/a/b");
    CHECK(rld::path::dirname("file.o") == "file.o");

    CHECK(rld::path::extension("/a/b/file.o") == ".o");
    CHECK(rld::path::extension("/a/b/noext") == "/a/b/noext");
  }

  TEST_CASE("path_join single and multiple parts") {
    std::string out;
    rld::path::path_join("/usr/local", "bin", out);
    CHECK(out == "/usr/local/bin");

    rld::path::path_join("/usr/local/", "/bin", out);
    CHECK(out == "/usr/local/bin");

    rld::path::paths parts = {"lib", "rtems", "init.o"};
    rld::path::path_join("/opt", parts, out);
    CHECK(out == "/opt/lib/rtems/init.o");
  }

  TEST_CASE("path_abs normalizes dot and dot-dot") {
    CHECK(rld::path::path_abs("/a/b/./c/../d") == "/a/b/d");
  }

  TEST_CASE("check_file, check_directory, find_file, and unlink") {
    CHECK(rld::path::check_directory("/tmp"));
    CHECK_FALSE(rld::path::check_file("/tmp"));

    const std::string fname = "rld_path_unit_test.tmp";
    const std::string full = "/tmp/" + fname;
    {
      std::ofstream ofs(full);
      ofs << "ok";
    }

    CHECK(rld::path::check_file(full));
    CHECK_FALSE(rld::path::check_directory(full));

    std::string found;
    rld::path::paths search = {"/nonexistent_dir_xyz", "/tmp"};
    rld::path::find_file(found, fname, search);
    CHECK(found == full);

    rld::path::find_file(found, "does_not_exist_xyz", search);
    CHECK(found.empty());

    rld::path::unlink(full, true);
    CHECK_FALSE(rld::path::check_file(full));
    CHECK_THROWS_AS(rld::path::unlink(full, true), rld::error);
    CHECK_NOTHROW(rld::path::unlink(full, false));
  }

  TEST_CASE("path_split and get_system_path") {
    rld::path::paths out;
    rld::path::path_split("/tmp:/nonexistent_dir_xyz", out);
    REQUIRE(out.size() == 1);
    CHECK(out[0] == "/tmp");

    rld::path::paths sys;
    rld::path::get_system_path(sys);
    CHECK_FALSE(sys.empty());
  }
}
