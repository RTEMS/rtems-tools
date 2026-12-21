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
#include <rld-rap.h>

TEST_SUITE("rld_rap") {
  TEST_CASE("section_name returns expected names and throws on invalid index") {
    CHECK(std::string(rld::rap::section_name(rld::rap::rap_text)) == ".text");
    CHECK(std::string(rld::rap::section_name(rld::rap::rap_const)) == ".const");
    CHECK(std::string(rld::rap::section_name(rld::rap::rap_ctor)) == ".ctor");
    CHECK(std::string(rld::rap::section_name(rld::rap::rap_dtor)) == ".dtor");
    CHECK(std::string(rld::rap::section_name(rld::rap::rap_data)) == ".data");
    CHECK(std::string(rld::rap::section_name(rld::rap::rap_bss)) == ".bss");
    CHECK_THROWS_AS(rld::rap::section_name(rld::rap::rap_secs), rld::error);
  }

  TEST_CASE("RAP constants and globals") {
    CHECK(RAP_VERSION == 3);
    CHECK(rld::rap::rap_secs == 6);
    CHECK(rld::rap::add_obj_details == true);
  }
}
