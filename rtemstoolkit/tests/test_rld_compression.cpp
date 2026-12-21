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
#include <cstdio>
#include <string>
#include <vector>

#include <rld-compression.h>
#include <rld.h>

namespace {
struct temp_image {
  std::string path;

  explicit temp_image(const char* name) : path(name) {}
  ~temp_image() { std::remove(path.c_str()); }
};
} // namespace

TEST_SUITE("rld_compression") {
  TEST_CASE("rejects buffer size > 0xffff") {
    temp_image tmp("rld_comp_size_test.bin");
    rld::files::image img(tmp.path);
    img.open(true);
    CHECK_THROWS_AS(rld::compress::compressor(img, 0x10000, true, true),
                    rld::error);
    img.close();
  }

  TEST_CASE("enforces read-only and write-only guards") {
    temp_image tmp("rld_comp_guard_test.bin");
    rld::files::image img(tmp.path);
    img.open(true);

    {
      rld::compress::compressor writer(img, 1024, true, true);
      uint8_t b = 0;
      CHECK_THROWS_AS(writer.read(&b, 1), rld::error);
    }
    img.close();

    img.open(false);
    {
      rld::compress::compressor reader(img, 1024, false, true);
      uint8_t b = 0;
      CHECK_THROWS_AS(reader.write(&b, 1), rld::error);
    }
    img.close();
  }

  TEST_CASE("compress and decompress round-trip with stream operators") {
    temp_image tmp("rld_comp_roundtrip.bin");
    const uint64_t u64_in = 0x1122334455667788ULL;
    const uint32_t u32_in = 0xAABBCCDDu;
    const std::string payload =
        "rtems-toolkit-compression-test-payload-repeated-repeated-repeated";

    {
      rld::files::image img(tmp.path);
      img.open(true);
      rld::compress::compressor comp(img, 512, true, true);
      comp << u64_in << u32_in << payload;
      comp.flush();
      CHECK(comp.transferred() == sizeof(uint64_t) + sizeof(uint32_t) + payload.size());
      CHECK(comp.compressed() > 0);
      img.close();
    }

    {
      rld::files::image img(tmp.path);
      img.open(false);
      rld::compress::compressor decomp(img, 512, false, true);
      uint64_t u64_out = 0;
      uint32_t u32_out = 0;
      std::string out(payload.size(), '\0');

      decomp >> u64_out >> u32_out;
      size_t got = decomp.read(out.data(), out.size());

      CHECK(u64_out == u64_in);
      CHECK(u32_out == u32_in);
      CHECK(got == payload.size());
      CHECK(out == payload);
      img.close();
    }
  }

  TEST_CASE("uncompressed pass-through round-trip") {
    temp_image tmp("rld_comp_raw.bin");
    std::vector<uint8_t> data(64);
    for (size_t i = 0; i < data.size(); ++i) {
      data[i] = static_cast<uint8_t>(i);
    }

    {
      rld::files::image img(tmp.path);
      img.open(true);
      rld::compress::compressor comp(img, 64, true, false);
      comp.write(data.data(), data.size());
      comp.flush();
      img.close();
    }

    {
      rld::files::image img(tmp.path);
      img.open(false);
      rld::compress::compressor decomp(img, 64, false, false);
      std::vector<uint8_t> out(data.size(), 0);
      CHECK(decomp.read(out.data(), out.size()) == data.size());
      CHECK(out == data);
      img.close();
    }
  }
}
