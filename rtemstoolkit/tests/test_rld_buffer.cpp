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
#include <cstring>
#include <string>
#include <vector>

#include <rld-buffer.h>
#include <rld.h>

TEST_SUITE("rld_buffer") {
  TEST_CASE("default and sized construction") {
    rld::buffer::buffer empty;
    CHECK(empty.level() == 0);
    CHECK(empty.little_endian());

    rld::buffer::buffer buf(64, false);
    CHECK(buf.level() == 0);
    CHECK_FALSE(buf.little_endian());
  }

  TEST_CASE("write, read, clear, and copy constructor") {
    rld::buffer::buffer buf(32, true);
    const char msg[] = "rtems";
    buf.write(msg, sizeof(msg));
    CHECK(buf.level() == sizeof(msg));

    rld::buffer::buffer copy(buf);
    CHECK(copy.level() == sizeof(msg));

    char out[sizeof(msg)] = {};
    copy.read(out, sizeof(msg));
    CHECK(std::strcmp(out, "rtems") == 0);

    buf.clear();
    CHECK(buf.level() == 0);
  }

  TEST_CASE("overflow and underflow throw rld::error") {
    rld::buffer::buffer buf(4, true);
    uint32_t v = 0x12345678u;
    CHECK_THROWS_AS(buf.read(&v, 1), rld::error);

    buf.write(&v, 4);
    CHECK_THROWS_AS(buf.write(&v, 1), rld::error);
  }

  TEST_CASE("fill, set, and manipulators") {
    rld::buffer::buffer buf(16, true);
    buf << rld::buffer::fill(4, 0xAA);
    CHECK(buf.level() == 4);

    buf << rld::buffer::set(8, 0x55);
    CHECK(buf.level() == 8);

    CHECK_THROWS_AS(buf.set(4, 0x00), rld::error);
    CHECK_THROWS_AS(buf.fill(16, 0x00), rld::error);

    uint8_t bytes[8] = {};
    buf.read(bytes, 8);
    CHECK(bytes[0] == 0xAA);
    CHECK(bytes[3] == 0xAA);
    CHECK(bytes[4] == 0x55);
    CHECK(bytes[7] == 0x55);
  }

  TEST_CASE("integer and string stream operators") {
    rld::buffer::buffer buf(64, true);
    const uint64_t u64_in = 0x0102030405060708ULL;
    const uint32_t u32_in = 0xDEADBEEFu;
    const uint16_t u16_in = 0xCAFEu;
    const uint8_t u8_in = 0x42u;
    const std::string s_in = "binfmt";

    buf << u64_in << u32_in << u16_in << u8_in << s_in;

    uint64_t u64_out = 0;
    uint32_t u32_out = 0;
    uint16_t u16_out = 0;
    uint8_t u8_out = 0;
    char s_out[7] = {};

    buf >> u64_out >> u32_out >> u16_out >> u8_out;
    buf.read(s_out, s_in.size());

    CHECK(u64_out == u64_in);
    CHECK(u32_out == u32_in);
    CHECK(u16_out == u16_in);
    CHECK(u8_out == u8_in);
    CHECK(std::string(s_out, s_in.size()) == s_in);
  }
}
