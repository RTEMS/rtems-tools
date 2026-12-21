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

#include <string>

#include <rld.h>
#include <rld-path.h>
#include <rld-process.h>

TEST_SUITE("rld_process") {
  TEST_CASE("args_append splits whitespace-delimited flags") {
    rld::process::arg_container args;
    rld::process::args_append(args, "-Wall -O2 -I/tmp");
    REQUIRE(args.size() == 3);
    CHECK(args[0] == "-Wall");
    CHECK(args[1] == "-O2");
    CHECK(args[2] == "-I/tmp");
  }

  TEST_CASE("tempfile override, write, read, read_line, and size") {
    rld::process::tempfile tf(".txt");
    tf.override("rld_proc_tf_test", true);
    CHECK(tf.name() == "rld_proc_tf_test.txt");

    tf.open(true);
    tf.write_line("line1");
    tf.write_line("line2");
    CHECK(tf.size() > 0);
    tf.close();

    tf.open(false);
    std::string line;
    tf.read_line(line);
    CHECK(line.find("line1") != std::string::npos);
    tf.read_line(line);
    CHECK(line.find("line2") != std::string::npos);
    tf.close();

    tf.open(false);
    std::string all;
    tf.read(all);
    CHECK(all.find("line1") != std::string::npos);
    CHECK(all.find("line2") != std::string::npos);
    tf.close();
  }

  TEST_CASE("execute captures stdout from sh") {
    rld::process::tempfile out(".out");
    rld::process::tempfile err(".err");

    rld::process::arg_container args = {"sh", "-c", "echo rtems-ok"};
    rld::process::status st =
        rld::process::execute("sh", args, out.name(), err.name());

    CHECK(st.type == rld::process::status::normal);
    CHECK(st.code == 0);

    out.open(false);
    std::string content;
    out.read(content);
    out.close();
    CHECK(content.find("rtems-ok") != std::string::npos);
  }
}
