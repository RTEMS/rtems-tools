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

#include "elf_dwarf.h"
#include "test_helpers.hpp"

using namespace rtems::binfmt;
using rtems::binfmt::test::byte_writer;

TEST_SUITE("cursor") {
  TEST_CASE("read_int little-endian and big-endian") {
    byte_writer le(true);
    le.u16(0x1234);
    le.u32(0x89ABCDEFu);
    le.u64(0x0102030405060708ULL);

    cursor c(le.span(), true);
    CHECK(c.read_int<uint16_t>().value() == 0x1234);
    CHECK(c.read_int<uint32_t>().value() == 0x89ABCDEFu);
    CHECK(c.read_int<uint64_t>().value() == 0x0102030405060708ULL);
    CHECK(c.eof());
    CHECK(c.read_int<uint8_t>().error() == error_code::truncated_data);

    byte_writer be(false);
    be.u32(0xDEADBEEFu);
    cursor cb(be.span(), false);
    CHECK(cb.read_int<uint32_t>().value() == 0xDEADBEEFu);
  }

  TEST_CASE("seek and skip bounds") {
    byte_writer w;
    w.u32(1);
    cursor c(w.span(), true);

    CHECK(c.seek(2));
    CHECK(c.tell() == 2);
    CHECK(c.remaining() == 2);
    CHECK_FALSE(c.seek(5));
    CHECK_FALSE(c.skip(3));
    CHECK(c.skip(2));
    CHECK(c.eof());
  }

  TEST_CASE("read_uleb128 valid, truncated, and overflow") {
    byte_writer w;
    w.uleb128(0);
    w.uleb128(127);
    w.uleb128(128);
    w.uleb128(624485);

    cursor c(w.span(), true);
    CHECK(c.read_uleb128().value() == 0);
    CHECK(c.read_uleb128().value() == 127);
    CHECK(c.read_uleb128().value() == 128);
    CHECK(c.read_uleb128().value() == 624485);

    byte_writer trunc;
    trunc.u8(0x80);
    cursor ct(trunc.span(), true);
    CHECK(ct.read_uleb128().error() == error_code::truncated_data);

    byte_writer ovf;
    for (int i = 0; i < 11; ++i) {
      ovf.u8(0x80);
    }
    ovf.u8(0x01);
    cursor co(ovf.span(), true);
    CHECK(co.read_uleb128().error() == error_code::invalid_leb128);
  }

  TEST_CASE("read_sleb128 positive, negative, and truncated") {
    byte_writer w;
    w.sleb128(0);
    w.sleb128(63);
    w.sleb128(-1);
    w.sleb128(-123456);

    cursor c(w.span(), true);
    CHECK(c.read_sleb128().value() == 0);
    CHECK(c.read_sleb128().value() == 63);
    CHECK(c.read_sleb128().value() == -1);
    CHECK(c.read_sleb128().value() == -123456);

    byte_writer trunc;
    trunc.u8(0xFF);
    cursor ct(trunc.span(), true);
    CHECK(ct.read_sleb128().error() == error_code::truncated_data);
  }

  TEST_CASE("read_cstring and read_bytes") {
    byte_writer w;
    w.cstring("rtems");
    w.cstring("");
    w.u8(0xAA);
    w.u8(0xBB);

    cursor c(w.span(), true);
    CHECK(c.read_cstring().value() == "rtems");
    CHECK(c.read_cstring().value() == "");
    auto sub = c.read_bytes(2);
    REQUIRE(sub.has_value());
    CHECK(sub->size() == 2);
    CHECK(static_cast<uint8_t>((*sub)[0]) == 0xAA);
    CHECK(c.read_bytes(1).error() == error_code::truncated_data);

    byte_writer noterm;
    noterm.u8('a');
    cursor cn(noterm.span(), true);
    CHECK(cn.read_cstring().error() == error_code::truncated_data);
  }
}
