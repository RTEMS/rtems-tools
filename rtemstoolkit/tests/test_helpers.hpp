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
#ifndef RTEMS_TEST_HELPERS_HPP
#define RTEMS_TEST_HELPERS_HPP

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>
#include <string_view>
#include <vector>

#include "elf_dwarf.h"

namespace rtems::binfmt::test {

class byte_writer {
public:
  explicit byte_writer(bool little_endian = true) : le_(little_endian) {}

  void set_endian(bool le) noexcept { le_ = le; }
  size_t size() const noexcept { return buf_.size(); }
  std::span<const std::byte> span() const noexcept { return buf_; }
  std::vector<std::byte>& data() noexcept { return buf_; }
  const std::vector<std::byte>& data() const noexcept { return buf_; }

  void u8(uint8_t v) { buf_.push_back(static_cast<std::byte>(v)); }

  void u16(uint16_t v) { write_int(v); }
  void u32(uint32_t v) { write_int(v); }
  void u64(uint64_t v) { write_int(v); }

  void i8(int8_t v) { u8(static_cast<uint8_t>(v)); }

  void patch_u32(size_t offset, uint32_t v) {
    for (size_t i = 0; i < 4; ++i) {
      size_t shift = le_ ? (i * 8) : ((3 - i) * 8);
      buf_[offset + i] = static_cast<std::byte>((v >> shift) & 0xFFu);
    }
  }

  void bytes(std::span<const std::byte> src) {
    buf_.insert(buf_.end(), src.begin(), src.end());
  }

  void zeros(size_t count) {
    buf_.insert(buf_.end(), count, std::byte{0});
  }

  void cstring(std::string_view sv) {
    for (char c : sv) {
      buf_.push_back(static_cast<std::byte>(c));
    }
    buf_.push_back(std::byte{0});
  }

  void uleb128(uint64_t v) {
    do {
      uint8_t b = static_cast<uint8_t>(v & 0x7Fu);
      v >>= 7;
      if (v != 0) {
        b |= 0x80u;
      }
      u8(b);
    } while (v != 0);
  }

  void sleb128(int64_t v) {
    bool more = true;
    while (more) {
      uint8_t b = static_cast<uint8_t>(v & 0x7F);
      v >>= 7;
      if ((v == 0 && (b & 0x40) == 0) || (v == -1 && (b & 0x40) != 0)) {
        more = false;
      } else {
        b |= 0x80u;
      }
      u8(b);
    }
  }

private:
  template <typename T>
  void write_int(T v) {
    for (size_t i = 0; i < sizeof(T); ++i) {
      size_t shift = le_ ? (i * 8) : ((sizeof(T) - 1 - i) * 8);
      buf_.push_back(static_cast<std::byte>((v >> shift) & 0xFFu));
    }
  }

  std::vector<std::byte> buf_;
  bool le_;
};

struct mock_section {
  std::string_view name;
  uint32_t type{1}; // SHT_PROGBITS
  uint64_t flags{0};
  uint64_t addr{0};
  uint32_t link{0};
  uint32_t info{0};
  uint64_t addralign{1};
  uint64_t entsize{0};
  std::vector<std::byte> content;
};

// Builds a valid ELF32 or ELF64 image with a null section at index 0,
// user-provided sections, and a .shstrtab at the end.
inline std::vector<std::byte> build_elf(bool is64, bool le,
                                        std::vector<mock_section> secs,
                                        uint16_t type = 1 /* ET_REL */,
                                        uint16_t machine = 62 /* EM_X86_64 */,
                                        uint32_t flags = 0) {
  std::vector<mock_section> all;
  mock_section null_sec{};
  null_sec.name = "";
  null_sec.type = 0;
  all.push_back(std::move(null_sec));
  for (auto& s : secs) {
    all.push_back(std::move(s));
  }

  byte_writer shstr(le);
  std::vector<uint32_t> name_offsets;
  for (const auto& s : all) {
    name_offsets.push_back(static_cast<uint32_t>(shstr.size()));
    shstr.cstring(s.name);
  }
  uint32_t shstr_self_off = static_cast<uint32_t>(shstr.size());
  shstr.cstring(".shstrtab");
  name_offsets.push_back(shstr_self_off);

  mock_section shstr_sec{};
  shstr_sec.name = ".shstrtab";
  shstr_sec.type = 3; // SHT_STRTAB
  shstr_sec.content = shstr.data();
  const uint16_t shstrndx = static_cast<uint16_t>(all.size());
  all.push_back(std::move(shstr_sec));

  const uint16_t ehsize = is64 ? 64 : 52;
  const uint16_t shentsize = is64 ? 64 : 40;

  byte_writer w(le);
  w.u8(0x7F);
  w.u8('E');
  w.u8('L');
  w.u8('F');
  w.u8(is64 ? 2 : 1);
  w.u8(le ? 1 : 2);
  w.u8(1);
  w.zeros(9);

  w.u16(type);
  w.u16(machine);
  w.u32(1);

  auto write_addr = [&](uint64_t v) {
    if (is64) {
      w.u64(v);
    } else {
      w.u32(static_cast<uint32_t>(v));
    }
  };

  write_addr(0x1000);
  write_addr(0);
  const size_t shoff_pos = w.size();
  write_addr(0);
  w.u32(flags);
  w.u16(ehsize);
  w.u16(0);
  w.u16(0);
  w.u16(shentsize);
  w.u16(static_cast<uint16_t>(all.size()));
  w.u16(shstrndx);

  std::vector<uint64_t> sec_offsets(all.size(), 0);
  for (size_t i = 0; i < all.size(); ++i) {
    if (all[i].type != 8 /* SHT_NOBITS */ && !all[i].content.empty()) {
      sec_offsets[i] = w.size();
      w.bytes(all[i].content);
    }
  }

  const uint64_t shoff = w.size();
  if (is64) {
    for (size_t i = 0; i < 8; ++i) {
      size_t shift = le ? (i * 8) : ((7 - i) * 8);
      w.data()[shoff_pos + i] = static_cast<std::byte>((shoff >> shift) & 0xFFu);
    }
  } else {
    w.patch_u32(shoff_pos, static_cast<uint32_t>(shoff));
  }

  for (size_t i = 0; i < all.size(); ++i) {
    const auto& s = all[i];
    w.u32(name_offsets[i]);
    w.u32(s.type);
    write_addr(s.flags);
    write_addr(s.addr);
    write_addr(sec_offsets[i]);
    write_addr(s.content.size());
    w.u32(s.link);
    w.u32(s.info);
    write_addr(s.addralign);
    write_addr(s.entsize);
  }

  return w.data();
}

} // namespace rtems::binfmt::test

#endif // RTEMS_TEST_HELPERS_HPP
