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
#include <vector>

#include <rld.h>
#include <rld-files.h>

namespace {
struct temp_file_guard {
  std::string path;
  explicit temp_file_guard(const std::string& p) : path(p) {}
  ~temp_file_guard() { std::remove(path.c_str()); }
};
} // namespace

TEST_SUITE("rld_files") {
  TEST_CASE("file metadata, full path, and basename") {
    rld::files::file empty;
    CHECK_FALSE(empty.is_valid());
    CHECK_FALSE(empty.is_archive());
    CHECK_FALSE(empty.is_object());

    rld::files::file member("libfoo.a", "bar.o", 128, 64);
    CHECK(member.is_valid());
    CHECK(member.is_object());
    CHECK_FALSE(member.is_archive());
    CHECK(member.aname() == "libfoo.a");
    CHECK(member.oname() == "bar.o");
    CHECK(member.offset() == 128);
    CHECK(member.size() == 64);
    CHECK(member.full() == "libfoo.a:bar.o@128");
  }

  TEST_CASE("image open, write, seek, read, and close") {
    temp_file_guard guard("rld_files_img_test.bin");
    rld::files::image img(guard.path);
    img.open(true);
    CHECK(img.is_open());
    CHECK(img.is_writable());
    CHECK(img.references() == 1);

    const std::string payload = "rtems-files-image";
    CHECK(img.write(payload.data(), payload.size()) ==
          static_cast<ssize_t>(payload.size()));
    img.close();
    CHECK_FALSE(img.is_open());

    img.open(false);
    std::string out(payload.size(), '\0');
    CHECK(img.read(out.data(), out.size()) ==
          static_cast<ssize_t>(payload.size()));
    CHECK(out == payload);
    img.close();
  }

  TEST_CASE("find_libraries locates lib<name>.a and throws when missing") {
    temp_file_guard guard("/tmp/lib_rld_ut_dummy.a");
    {
      std::ofstream ofs(guard.path);
      ofs << "!<arch>\n";
    }

    rld::path::paths libpaths = {"/tmp"};
    rld::path::paths libs = {"_rld_ut_dummy"};
    rld::path::paths found;
    rld::files::find_libraries(found, libpaths, libs);
    REQUIRE(found.size() == 1);
    CHECK(found[0] == guard.path);

    rld::path::paths missing = {"_rld_ut_nonexistent_xyz"};
    CHECK_THROWS_AS(rld::files::find_libraries(found, libpaths, missing),
                    rld::error);
  }
}
