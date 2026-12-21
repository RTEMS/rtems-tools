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
#include <rld-files.h>
#include <rld-outputter.h>

TEST_SUITE("rld_outputter") {
  TEST_CASE("script writes !# rls header and entry/exit markers") {
    const std::string out_path = "rld_outputter_script_test.rls";
    rld::files::object_list dependents;
    rld::files::cache cache;

    rld::outputter::script(out_path, "rtems_entry", "rtems_exit", dependents,
                           cache);

    std::ifstream ifs(out_path);
    REQUIRE(ifs.is_open());
    std::string content((std::istreambuf_iterator<char>(ifs)),
                        std::istreambuf_iterator<char>());
    ifs.close();
    std::remove(out_path.c_str());

    CHECK(content.find("!# rls") != std::string::npos);
    CHECK(content.find("E: rtems_entry") != std::string::npos);
    CHECK(content.find("e: rtems_exit") != std::string::npos);
  }
}
