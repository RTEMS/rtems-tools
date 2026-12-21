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

#include <rld.h>
#include <rld-rtems.h>

TEST_SUITE("rld_rtems") {
  TEST_CASE("version setters and parsed components") {
    rld::rtems::set_version("6.2.3");
    CHECK(rld::rtems::version() == "6.2.3");
    CHECK(rld::rtems::version_major() == 6);
    CHECK(rld::rtems::version_minor() == 2);
    CHECK(rld::rtems::version_revision() == 3);
  }

  TEST_CASE("arch_bsp parsing and prefixes") {
    // Keep path empty so set_arch_bsp does not try to load a pkgconfig .pc file
    rld::rtems::set_path("");
    rld::rtems::set_arch_bsp("arm/xilinx_zynq_a9_qemu");

    CHECK(rld::rtems::arch_bsp() == "arm/xilinx_zynq_a9_qemu");
    CHECK(rld::rtems::arch() == "arm");
    CHECK(rld::rtems::bsp() == "xilinx_zynq_a9_qemu");
    CHECK(rld::rtems::rtems_arch_prefix() == "arm-rtems6.2.3");
    CHECK(rld::rtems::rtems_arch_bsp() ==
          "arm-rtems6.2.3-xilinx_zynq_a9_qemu");

    rld::rtems::set_arch_bsp("invalid_no_slash");
    CHECK_THROWS_AS((void)rld::rtems::arch(), rld::error);
    CHECK_THROWS_AS((void)rld::rtems::bsp(), rld::error);
  }
}
