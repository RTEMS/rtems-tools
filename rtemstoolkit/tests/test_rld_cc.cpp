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

#include <rld-cc.h>
#include <rld-process.h>
#include <rld.h>

TEST_SUITE("rld_cc") {
  TEST_CASE("strip_cflags removes -O and -g flags") {
    CHECK(rld::cc::strip_cflags("-O2 -g -Wall -mcpu=cortex-a9 -Os -ggdb") ==
          "-Wall -mcpu=cortex-a9");
    CHECK(rld::cc::strip_cflags("-O0 -g3") == "");
    CHECK(rld::cc::strip_cflags("") == "");
  }

  TEST_CASE("filter_flags sorts warnings, includes, machines, and specs") {
    std::string warnings, includes, machines, specs;
    const std::string input =
        "-O2 -g -Wall -Wextra -I /usr/include -I/opt/inc -mthumb -fno-common "
        "-B /opt/rtems --specs=nosys.specs -DTEST=1";

    const std::string out = rld::cc::filter_flags(
        input, "", "", rld::cc::ft_cflags, warnings, includes, machines, specs);

    CHECK(warnings.find("-Wall") != std::string::npos);
    CHECK(warnings.find("-Wextra") != std::string::npos);
    CHECK(includes.find("-I /usr/include") != std::string::npos);
    CHECK(includes.find("-I/opt/inc") != std::string::npos);
    CHECK(machines.find("-mthumb") != std::string::npos);
    CHECK(machines.find("-fno-common") != std::string::npos);
    CHECK(specs.find("-B /opt/rtems") != std::string::npos);
    CHECK(specs.find("--specs=nosys.specs") != std::string::npos);
    // Warnings are dropped for ft_cflags
    CHECK(out.find("-Wall") == std::string::npos);
    CHECK(out.find("-mthumb") != std::string::npos);
  }

  TEST_CASE("setters, getters, and command builders") {
    rld::cc::set_cc("/usr/bin/my-gcc");
    CHECK(rld::cc::is_cc_set());
    CHECK(rld::cc::get_cc() == "/usr/bin/my-gcc");

    rld::cc::set_ld("/usr/bin/my-ld");
    CHECK(rld::cc::is_ld_set());
    CHECK(rld::cc::get_ld() == "/usr/bin/my-ld");

    rld::cc::set_exec_prefix("arm");
    CHECK(rld::cc::is_exec_prefix_set());
    CHECK(rld::cc::get_exec_prefix() == "arm");

    rld::process::arg_container cc_args;
    rld::cc::make_cc_command(cc_args);
    REQUIRE(cc_args.size() == 1);
    CHECK(cc_args[0] == "/usr/bin/my-gcc");

    rld::process::arg_container ld_args;
    rld::cc::make_ld_command(ld_args);
    REQUIRE(ld_args.size() == 1);
    CHECK(ld_args[0] == "/usr/bin/my-ld");
  }

  TEST_CASE("set_flags, append_flags, and get_flags") {
    rld::cc::set_flags("-Wall -mcpu=rv32i -DFLAG=1", rld::cc::ft_cflags);
    CHECK(rld::cc::get_flags(rld::cc::ft_cflags).find("-mcpu=rv32i") !=
          std::string::npos);
    CHECK(rld::cc::get_flags(rld::cc::fg_warning_flags).find("-Wall") !=
          std::string::npos);
    CHECK(rld::cc::get_flags(rld::cc::fg_machine_flags).find("-mcpu=rv32i") !=
          std::string::npos);

    rld::cc::append_flags("-fno-strict-aliasing", rld::cc::ft_cflags);
    rld::process::arg_container args;
    rld::cc::append_flags(rld::cc::ft_cflags, args);
    CHECK(args.size() >= 2);
  }
}
