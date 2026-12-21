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

#include "elf_dwarf.h"

#include <format>
#include <stdexcept>
#include <string>

namespace rtems::binfmt {

// ============================================================================
// Cursor Implementation
// ============================================================================
std::expected<uint64_t, error_code> cursor::read_uleb128() noexcept {
  uint64_t result = 0;
  unsigned shift = 0;
  while (!eof()) {
    uint8_t byte = static_cast<uint8_t>(data_[pos_++]);
    if (shift >= 64) {
      return std::unexpected(error_code::invalid_leb128);
    }
    result |= static_cast<uint64_t>(byte & 0x7Fu) << shift;
    if ((byte & 0x80u) == 0) {
      return result;
    }
    shift += 7;
  }
  return std::unexpected(error_code::truncated_data);
}

std::expected<int64_t, error_code> cursor::read_sleb128() noexcept {
  int64_t result = 0;
  unsigned shift = 0;
  uint8_t byte = 0;
  while (!eof()) {
    byte = static_cast<uint8_t>(data_[pos_++]);
    if (shift >= 64) {
      return std::unexpected(error_code::invalid_leb128);
    }
    result |= static_cast<int64_t>(byte & 0x7Fu) << shift;
    shift += 7;
    if ((byte & 0x80u) == 0) {
      break;
    }
  }
  if ((byte & 0x80u) != 0) {
    return std::unexpected(error_code::truncated_data);
  }
  if (shift < 64 && (byte & 0x40u) != 0) {
    result |= -(static_cast<int64_t>(1) << shift);
  }
  return result;
}

std::expected<std::string_view, error_code> cursor::read_cstring() noexcept {
  size_t start = pos_;
  while (pos_ < data_.size() && data_[pos_] != std::byte{0}) {
    ++pos_;
  }
  if (pos_ >= data_.size()) {
    return std::unexpected(error_code::truncated_data);
  }
  std::string_view sv(reinterpret_cast<const char*>(data_.data() + start),
                      pos_ - start);
  ++pos_;
  return sv;
}

std::expected<std::span<const std::byte>, error_code>
cursor::read_bytes(size_t count) noexcept {
  if (remaining() < count) {
    return std::unexpected(error_code::truncated_data);
  }
  auto sub = data_.subspan(pos_, count);
  pos_ += count;
  return sub;
}

// ============================================================================
// ELF Image Implementation
// ============================================================================
std::expected<elf_image, error_code>
elf_image::parse(std::span<const std::byte> image) {
  if (image.size() < 16) {
    return std::unexpected(error_code::truncated_data);
  }
  if (image[0] != std::byte{0x7F} || image[1] != std::byte{'E'} ||
      image[2] != std::byte{'L'} || image[3] != std::byte{'F'}) {
    return std::unexpected(error_code::invalid_elf_magic);
  }

  elf_image out;
  out.raw_ = image;
  for (size_t i = 0; i < 16; ++i) {
    out.hdr_.ident[i] = static_cast<uint8_t>(image[i]);
  }
  out.hdr_.elf_class = out.hdr_.ident[4];
  out.hdr_.data_encoding = out.hdr_.ident[5];
  if (out.hdr_.elf_class != 1 && out.hdr_.elf_class != 2) {
    return std::unexpected(error_code::unsupported_elf_class);
  }
  const bool le = (out.hdr_.data_encoding == 1);
  const bool is64 = (out.hdr_.elf_class == 2);

  cursor cur(image, le);
  (void)cur.seek(16);

  auto read_addr = [&]() -> std::expected<uint64_t, error_code> {
    if (is64) {
      return cur.read_int<uint64_t>();
    }
    auto v = cur.read_int<uint32_t>();
    if (!v) {
      return std::unexpected(v.error());
    }
    return static_cast<uint64_t>(*v);
  };

  auto u16 = [&]() { return cur.read_int<uint16_t>(); };
  auto u32 = [&]() { return cur.read_int<uint32_t>(); };

  auto type = u16();
  if (!type) {
    return std::unexpected(type.error());
  }
  auto mach = u16();
  if (!mach) {
    return std::unexpected(mach.error());
  }
  auto ver = u32();
  if (!ver) {
    return std::unexpected(ver.error());
  }
  auto ent = read_addr();
  if (!ent) {
    return std::unexpected(ent.error());
  }
  auto pho = read_addr();
  if (!pho) {
    return std::unexpected(pho.error());
  }
  auto sho = read_addr();
  if (!sho) {
    return std::unexpected(sho.error());
  }
  auto flg = u32();
  if (!flg) {
    return std::unexpected(flg.error());
  }
  auto ehs = u16();
  if (!ehs) {
    return std::unexpected(ehs.error());
  }
  auto phes = u16();
  if (!phes) {
    return std::unexpected(phes.error());
  }
  auto phn = u16();
  if (!phn) {
    return std::unexpected(phn.error());
  }
  auto shes = u16();
  if (!shes) {
    return std::unexpected(shes.error());
  }
  auto shn = u16();
  if (!shn) {
    return std::unexpected(shn.error());
  }
  auto shst = u16();
  if (!shst) {
    return std::unexpected(shst.error());
  }

  out.hdr_.type = *type;
  out.hdr_.machine = *mach;
  out.hdr_.version = *ver;
  out.hdr_.entry = *ent;
  out.hdr_.phoff = *pho;
  out.hdr_.shoff = *sho;
  out.hdr_.flags = *flg;
  out.hdr_.ehsize = *ehs;
  out.hdr_.phentsize = *phes;
  out.hdr_.phnum = *phn;
  out.hdr_.shentsize = *shes;
  out.hdr_.shnum = *shn;
  out.hdr_.shstrndx = *shst;

  out.sections_.reserve(out.hdr_.shnum);
  for (uint16_t i = 0; i < out.hdr_.shnum; ++i) {
    size_t off = static_cast<size_t>(out.hdr_.shoff + i * out.hdr_.shentsize);
    if (!cur.seek(off)) {
      return std::unexpected(error_code::truncated_data);
    }

    section_header sh{};
    auto s_name = u32();
    if (!s_name) {
      return std::unexpected(s_name.error());
    }
    auto s_type = u32();
    if (!s_type) {
      return std::unexpected(s_type.error());
    }
    auto s_flags = read_addr();
    if (!s_flags) {
      return std::unexpected(s_flags.error());
    }
    auto s_addr = read_addr();
    if (!s_addr) {
      return std::unexpected(s_addr.error());
    }
    auto s_off = read_addr();
    if (!s_off) {
      return std::unexpected(s_off.error());
    }
    auto s_size = read_addr();
    if (!s_size) {
      return std::unexpected(s_size.error());
    }
    auto s_link = u32();
    if (!s_link) {
      return std::unexpected(s_link.error());
    }
    auto s_info = u32();
    if (!s_info) {
      return std::unexpected(s_info.error());
    }
    auto s_align = read_addr();
    if (!s_align) {
      return std::unexpected(s_align.error());
    }
    auto s_ent = read_addr();
    if (!s_ent) {
      return std::unexpected(s_ent.error());
    }

    sh.name_idx = *s_name;
    sh.type = *s_type;
    sh.flags = *s_flags;
    sh.addr = *s_addr;
    sh.offset = *s_off;
    sh.size = *s_size;
    sh.link = *s_link;
    sh.info = *s_info;
    sh.addralign = *s_align;
    sh.entsize = *s_ent;

    if (sh.type != 8 /* SHT_NOBITS */ && sh.size > 0) {
      if (sh.offset + sh.size > image.size()) {
        return std::unexpected(error_code::truncated_data);
      }
      sh.data = image.subspan(static_cast<size_t>(sh.offset),
                              static_cast<size_t>(sh.size));
    }
    out.sections_.push_back(sh);
  }

  if (out.hdr_.shstrndx < out.sections_.size()) {
    auto strtab = out.sections_[out.hdr_.shstrndx].data;
    for (auto& sec : out.sections_) {
      sec.name = extract_string(strtab, sec.name_idx);
    }
  }

  return out;
}

std::optional<section_header>
elf_image::find_section(std::string_view name) const noexcept {
  for (const auto& s : sections_) {
    if (s.name == name) {
      return s;
    }
  }
  return std::nullopt;
}

namespace {
bool is_valid_symbol_name(std::string_view name) noexcept {
  for (char c : name) {
    unsigned char uc = static_cast<unsigned char>(c);
    if (uc < 0x20 || uc >= 0x7F) {
      return false;
    }
  }
  return true;
}
} // namespace

std::expected<std::vector<symbol>, error_code>
elf_image::read_symbols(const section_header& symtab) const {
  if (symtab.link >= sections_.size()) {
    return std::unexpected(error_code::section_not_found);
  }
  const auto strtab = sections_[symtab.link].data;
  const bool is64 = is_64bit();
  const size_t ent_size =
      symtab.entsize ? static_cast<size_t>(symtab.entsize) : (is64 ? 24 : 16);
  const size_t count = symtab.data.size() / ent_size;

  std::vector<symbol> syms;
  syms.reserve(count);
  cursor cur(symtab.data, is_little_endian());

  for (size_t i = 0; i < count; ++i) {
    if (!cur.seek(i * ent_size)) {
      return std::unexpected(error_code::truncated_data);
    }
    symbol sym{};
    auto st_name = cur.read_int<uint32_t>();
    if (!st_name) {
      return std::unexpected(st_name.error());
    }
    sym.name = extract_string(strtab, *st_name);
    if (!is_valid_symbol_name(sym.name)) {
      throw std::runtime_error(std::format(
          "invalid symbol name at index {} (strtab offset {})", i, *st_name));
    }

    if (is64) {
      auto info = cur.read_int<uint8_t>();
      auto other = cur.read_int<uint8_t>();
      auto shndx = cur.read_int<uint16_t>();
      auto val = cur.read_int<uint64_t>();
      auto sz = cur.read_int<uint64_t>();
      if (!info || !other || !shndx || !val || !sz) {
        return std::unexpected(error_code::truncated_data);
      }
      sym.info = *info;
      sym.other = *other;
      sym.shndx = *shndx;
      sym.value = *val;
      sym.size = *sz;
    } else {
      auto val = cur.read_int<uint32_t>();
      auto sz = cur.read_int<uint32_t>();
      auto info = cur.read_int<uint8_t>();
      auto other = cur.read_int<uint8_t>();
      auto shndx = cur.read_int<uint16_t>();
      if (!val || !sz || !info || !other || !shndx) {
        return std::unexpected(error_code::truncated_data);
      }
      sym.value = *val;
      sym.size = *sz;
      sym.info = *info;
      sym.other = *other;
      sym.shndx = *shndx;
    }
    syms.push_back(sym);
  }
  return syms;
}

std::string_view elf_image::extract_string(std::span<const std::byte> table,
                                           uint64_t offset) noexcept {
  if (offset >= table.size()) {
    return {};
  }
  size_t start = static_cast<size_t>(offset);
  size_t end = start;
  while (end < table.size() && table[end] != std::byte{0}) {
    ++end;
  }
  return std::string_view(reinterpret_cast<const char*>(table.data() + start),
                          end - start);
}

// ============================================================================
// DWARF Context Implementation
// ============================================================================
std::expected<dwarf_context, error_code>
dwarf_context::create(const elf_image& elf) {
  dwarf_context ctx;
  ctx.le_ = elf.is_little_endian();
  if (auto s = elf.find_section(".debug_info")) {
    ctx.debug_info_ = s->data;
  }
  if (auto s = elf.find_section(".debug_abbrev")) {
    ctx.debug_abbrev_ = s->data;
  }
  if (auto s = elf.find_section(".debug_str")) {
    ctx.debug_str_ = s->data;
  }
  if (auto s = elf.find_section(".debug_line")) {
    ctx.debug_line_ = s->data;
  }
  if (auto s = elf.find_section(".debug_line_str")) {
    ctx.debug_line_str_ = s->data;
  }
  if (auto s = elf.find_section(".debug_str_offsets")) {
    ctx.debug_str_offsets_ = s->data;
  }
  if (auto s = elf.find_section(".debug_addr")) {
    ctx.debug_addr_ = s->data;
  }
  if (auto s = elf.find_section(".debug_aranges")) {
    ctx.debug_aranges_ = s->data;
  }
  if (auto s = elf.find_section(".debug_ranges")) {
    ctx.debug_ranges_ = s->data;
  }
  if (auto s = elf.find_section(".debug_rnglists")) {
    ctx.debug_rnglists_ = s->data;
  }
  return ctx;
}

std::expected<std::vector<dwarf_cu>, error_code>
dwarf_context::compilation_units() const {
  std::vector<dwarf_cu> cus;
  cursor cur(debug_info_, le_);
  while (!cur.eof()) {
    dwarf_cu cu{};
    cu.unit_offset = cur.tell();
    auto len32 = cur.read_int<uint32_t>();
    if (!len32) {
      return std::unexpected(len32.error());
    }
    if (*len32 == 0) {
      break;
    }

    if (*len32 == 0xFFFFFFFFu) {
      cu.is_dwarf64 = true;
      auto len64 = cur.read_int<uint64_t>();
      if (!len64) {
        return std::unexpected(len64.error());
      }
      cu.unit_length = *len64;
      cu.next_cu_offset = cur.tell() + cu.unit_length;
    } else {
      cu.is_dwarf64 = false;
      cu.unit_length = *len32;
      cu.next_cu_offset = cur.tell() + cu.unit_length;
    }

    auto ver = cur.read_int<uint16_t>();
    if (!ver) {
      return std::unexpected(ver.error());
    }
    cu.version = *ver;
    if (cu.version != 4 && cu.version != 5 && cu.version != 2 &&
        cu.version != 3) {
      return std::unexpected(error_code::unsupported_dwarf_version);
    }

    auto read_offset = [&]() -> std::expected<uint64_t, error_code> {
      if (cu.is_dwarf64) {
        return cur.read_int<uint64_t>();
      }
      auto v = cur.read_int<uint32_t>();
      if (!v) {
        return std::unexpected(v.error());
      }
      return static_cast<uint64_t>(*v);
    };

    if (cu.version >= 5) {
      auto ut = cur.read_int<uint8_t>();
      auto as = cur.read_int<uint8_t>();
      auto ao = read_offset();
      if (!ut || !as || !ao) {
        return std::unexpected(error_code::truncated_data);
      }
      cu.unit_type = *ut;
      cu.address_size = *as;
      cu.abbrev_offset = *ao;
      if (cu.unit_type == 0x04 || cu.unit_type == 0x05) {
        if (!cur.skip(8)) {
          return std::unexpected(error_code::truncated_data);
        }
      } else if (cu.unit_type == 0x02 || cu.unit_type == 0x06) {
        const size_t extra = 8 + (cu.is_dwarf64 ? 8 : 4);
        if (!cur.skip(extra)) {
          return std::unexpected(error_code::truncated_data);
        }
      }
    } else {
      auto ao = read_offset();
      auto as = cur.read_int<uint8_t>();
      if (!ao || !as) {
        return std::unexpected(error_code::truncated_data);
      }
      cu.abbrev_offset = *ao;
      cu.address_size = *as;
    }

    cu.die_start_offset = cur.tell();
    if (cu.die_start_offset > cu.next_cu_offset) {
      return std::unexpected(error_code::truncated_data);
    }
    cus.push_back(cu);
    if (!cur.seek(static_cast<size_t>(cu.next_cu_offset))) {
      return std::unexpected(error_code::truncated_data);
    }
  }
  return cus;
}

std::expected<std::vector<dwarf_die>, error_code>
dwarf_context::parse_cu_dies(const dwarf_cu& cu) const {
  auto abbrev_table = parse_abbrev_table(cu.abbrev_offset);
  if (!abbrev_table) {
    return std::unexpected(abbrev_table.error());
  }

  std::vector<dwarf_die> dies;
  cursor cur(debug_info_, le_);
  if (!cur.seek(static_cast<size_t>(cu.die_start_offset))) {
    return std::unexpected(error_code::truncated_data);
  }

  uint64_t str_offsets_base = 0;
  uint64_t addr_base = 0;

  while (cur.tell() < cu.next_cu_offset) {
    uint64_t die_off = cur.tell();
    auto code = cur.read_uleb128();
    if (!code) {
      return std::unexpected(code.error());
    }
    if (*code == 0) {
      dwarf_die null_die{};
      null_die.offset = die_off;
      dies.push_back(std::move(null_die));
      continue;
    }

    const abbrev_decl* decl = nullptr;
    for (const auto& d : *abbrev_table) {
      if (d.code == *code) {
        decl = &d;
        break;
      }
    }
    if (!decl) {
      return std::unexpected(error_code::invalid_abbreviation);
    }

    dwarf_die die{};
    die.offset = die_off;
    die.tag = decl->tag;
    die.has_children = decl->has_children;

    const bool is_root_die = dies.empty();
    const size_t attrs_start = cur.tell();

    auto decode_attrs = [&]() -> std::expected<void, error_code> {
      die.attributes.clear();
      die.attributes.reserve(decl->attrs.size());
      for (const auto& spec : decl->attrs) {
        auto attr =
            decode_attribute(cur, cu, spec.name, spec.form, spec.implicit_const,
                             str_offsets_base, addr_base);
        if (!attr) {
          return std::unexpected(attr.error());
        }
        die.attributes.push_back(*attr);
      }
      return {};
    };

    if (auto res = decode_attrs(); !res) {
      return std::unexpected(res.error());
    }

    if (is_root_die) {
      bool bases_updated = false;
      for (const auto& attr : die.attributes) {
        if (attr.name == 0x72 /* DW_AT_str_offsets_base */) {
          if (attr.uint_val != str_offsets_base) {
            str_offsets_base = attr.uint_val;
            bases_updated = true;
          }
        } else if (attr.name == 0x73 /* DW_AT_addr_base */) {
          if (attr.uint_val != addr_base) {
            addr_base = attr.uint_val;
            bases_updated = true;
          }
        }
      }
      if (bases_updated) {
        if (!cur.seek(attrs_start)) {
          return std::unexpected(error_code::truncated_data);
        }
        if (auto res = decode_attrs(); !res) {
          return std::unexpected(res.error());
        }
      }
    }
    dies.push_back(std::move(die));
  }
  return dies;
}

std::expected<dwarf_line_table, error_code>
dwarf_context::parse_line_table(uint64_t stmt_list_offset,
                                uint8_t address_size) const {
  cursor cur(debug_line_, le_);
  if (!cur.seek(static_cast<size_t>(stmt_list_offset))) {
    return std::unexpected(error_code::truncated_data);
  }

  auto len32 = cur.read_int<uint32_t>();
  if (!len32) {
    return std::unexpected(len32.error());
  }
  bool is64 = (*len32 == 0xFFFFFFFFu);
  uint64_t unit_len = 0;
  if (is64) {
    auto len64 = cur.read_int<uint64_t>();
    if (!len64) {
      return std::unexpected(len64.error());
    }
    unit_len = *len64;
  } else {
    unit_len = *len32;
  }
  size_t end_pos = cur.tell() + static_cast<size_t>(unit_len);

  auto ver = cur.read_int<uint16_t>();
  if (!ver) {
    return std::unexpected(ver.error());
  }

  uint8_t line_addr_size = address_size;
  if (*ver >= 5) {
    auto as = cur.read_int<uint8_t>();
    auto ssz = cur.read_int<uint8_t>();
    if (!as || !ssz) {
      return std::unexpected(error_code::truncated_data);
    }
    line_addr_size = *as;
  }

  uint64_t header_len = 0;
  if (is64) {
    auto hl64 = cur.read_int<uint64_t>();
    if (!hl64) {
      return std::unexpected(hl64.error());
    }
    header_len = *hl64;
  } else {
    auto hl32 = cur.read_int<uint32_t>();
    if (!hl32) {
      return std::unexpected(hl32.error());
    }
    header_len = *hl32;
  }
  size_t program_start = cur.tell() + static_cast<size_t>(header_len);

  auto min_inst_len = cur.read_int<uint8_t>();
  if (*ver >= 4) {
    auto mopi = cur.read_int<uint8_t>();
    if (!mopi) {
      return std::unexpected(mopi.error());
    }
  }
  auto default_is_stmt = cur.read_int<uint8_t>();
  auto line_base = cur.read_int<int8_t>();
  auto line_range = cur.read_int<uint8_t>();
  auto opcode_base = cur.read_int<uint8_t>();
  if (!min_inst_len || !default_is_stmt || !line_base || !line_range ||
      !opcode_base) {
    return std::unexpected(error_code::truncated_data);
  }

  const uint8_t op_base = *opcode_base;
  for (uint8_t i = 1; i < op_base; ++i) {
    if (!cur.skip(1)) {
      return std::unexpected(error_code::truncated_data);
    }
  }

  dwarf_line_table table{};

  if (*ver >= 5) {
    auto read_v5_entries = [&](bool is_dir) -> std::expected<void, error_code> {
      auto fmt_count = cur.read_int<uint8_t>();
      if (!fmt_count) {
        return std::unexpected(fmt_count.error());
      }
      struct fmt_pair {
        uint64_t content_type;
        uint64_t form;
      };
      std::vector<fmt_pair> fmts;
      for (uint8_t i = 0; i < *fmt_count; ++i) {
        auto ct = cur.read_uleb128();
        auto fm = cur.read_uleb128();
        if (!ct || !fm) {
          return std::unexpected(error_code::truncated_data);
        }
        fmts.push_back({*ct, *fm});
      }
      auto count = cur.read_uleb128();
      if (!count) {
        return std::unexpected(count.error());
      }
      dwarf_cu dummy_cu{};
      dummy_cu.version = 5;
      dummy_cu.address_size = line_addr_size;
      dummy_cu.is_dwarf64 = is64;

      for (uint64_t e = 0; e < *count; ++e) {
        std::string_view path;
        uint64_t dir_idx = 0;
        for (const auto& f : fmts) {
          auto val = decode_attribute(cur, dummy_cu, 0, f.form, 0, 0, 0);
          if (!val) {
            return std::unexpected(val.error());
          }
          if (f.content_type == 1) {
            path = val->str_val;
          } else if (f.content_type == 2) {
            dir_idx = val->uint_val;
          }
        }
        if (is_dir) {
          table.include_directories.push_back(path);
        } else {
          table.files.push_back({path, dir_idx});
        }
      }
      return {};
    };

    if (auto r = read_v5_entries(true); !r) {
      return std::unexpected(r.error());
    }
    if (auto r = read_v5_entries(false); !r) {
      return std::unexpected(r.error());
    }
  } else {
    table.include_directories.push_back({});
    while (!cur.eof()) {
      auto s = cur.read_cstring();
      if (!s) {
        return std::unexpected(s.error());
      }
      if (s->empty()) {
        break;
      }
      table.include_directories.push_back(*s);
    }
    table.files.push_back({});
    while (!cur.eof()) {
      auto fname = cur.read_cstring();
      if (!fname) {
        return std::unexpected(fname.error());
      }
      if (fname->empty()) {
        break;
      }
      auto dir_idx = cur.read_uleb128();
      auto mtime = cur.read_uleb128();
      auto fsize = cur.read_uleb128();
      if (!dir_idx || !mtime || !fsize) {
        return std::unexpected(error_code::truncated_data);
      }
      table.files.push_back({*fname, *dir_idx});
    }
  }

  if (!cur.seek(program_start)) {
    return std::unexpected(error_code::truncated_data);
  }
  uint64_t addr = 0;
  uint32_t file = 1;
  uint32_t line = 1;
  uint32_t col = 0;
  bool is_stmt = (*default_is_stmt != 0);
  bool basic_block = false;

  auto reset_regs = [&]() {
    addr = 0;
    file = 1;
    line = 1;
    col = 0;
    is_stmt = (*default_is_stmt != 0);
    basic_block = false;
  };

  while (cur.tell() < end_pos) {
    auto op_res = cur.read_int<uint8_t>();
    if (!op_res) {
      return std::unexpected(op_res.error());
    }
    uint8_t op = *op_res;

    if (op == 0) {
      auto ext_len = cur.read_uleb128();
      auto ext_op = cur.read_int<uint8_t>();
      if (!ext_len || !ext_op) {
        return std::unexpected(error_code::truncated_data);
      }
      switch (*ext_op) {
      case 1:
        table.rows.push_back(
            {addr, file, line, col, is_stmt, basic_block, true});
        reset_regs();
        break;
      case 2: {
        if (line_addr_size == 8) {
          auto a = cur.read_int<uint64_t>();
          if (!a) {
            return std::unexpected(a.error());
          }
          addr = *a;
        } else {
          auto a = cur.read_int<uint32_t>();
          if (!a) {
            return std::unexpected(a.error());
          }
          addr = *a;
        }
        break;
      }
      default:
        if (!cur.skip(static_cast<size_t>(*ext_len - 1))) {
          return std::unexpected(error_code::truncated_data);
        }
        break;
      }
    } else if (op < op_base) {
      switch (op) {
      case 1:
        table.rows.push_back(
            {addr, file, line, col, is_stmt, basic_block, false});
        basic_block = false;
        break;
      case 2: {
        auto adv = cur.read_uleb128();
        if (!adv) {
          return std::unexpected(adv.error());
        }
        addr += (*adv) * (*min_inst_len);
        break;
      }
      case 3: {
        auto adv = cur.read_sleb128();
        if (!adv) {
          return std::unexpected(adv.error());
        }
        line = static_cast<uint32_t>(static_cast<int64_t>(line) + *adv);
        break;
      }
      case 4: {
        auto f = cur.read_uleb128();
        if (!f) {
          return std::unexpected(f.error());
        }
        file = static_cast<uint32_t>(*f);
        break;
      }
      case 5: {
        auto c = cur.read_uleb128();
        if (!c) {
          return std::unexpected(c.error());
        }
        col = static_cast<uint32_t>(*c);
        break;
      }
      case 6:
        is_stmt = !is_stmt;
        break;
      case 7:
        basic_block = true;
        break;
      case 8: {
        uint8_t adj = 255 - op_base;
        addr += (adj / *line_range) * (*min_inst_len);
        break;
      }
      case 9: {
        auto adv = cur.read_int<uint16_t>();
        if (!adv) {
          return std::unexpected(adv.error());
        }
        addr += *adv;
        break;
      }
      case 10:
      case 11:
        break;
      case 12:
        (void)cur.read_uleb128();
        break;
      default:
        break;
      }
    } else {
      uint8_t adj = op - op_base;
      uint64_t addr_inc = (adj / *line_range) * (*min_inst_len);
      int64_t line_inc = *line_base + (adj % *line_range);
      addr += addr_inc;
      line = static_cast<uint32_t>(static_cast<int64_t>(line) + line_inc);
      table.rows.push_back(
          {addr, file, line, col, is_stmt, basic_block, false});
      basic_block = false;
    }
  }
  return table;
}

std::expected<std::vector<dwarf_context::abbrev_decl>, error_code>
dwarf_context::parse_abbrev_table(uint64_t offset) const {
  cursor cur(debug_abbrev_, le_);
  if (!cur.seek(static_cast<size_t>(offset))) {
    return std::unexpected(error_code::truncated_data);
  }
  std::vector<abbrev_decl> decls;
  while (!cur.eof()) {
    auto code = cur.read_uleb128();
    if (!code) {
      return std::unexpected(code.error());
    }
    if (*code == 0) {
      break;
    }

    auto tag = cur.read_uleb128();
    auto children = cur.read_int<uint8_t>();
    if (!tag || !children) {
      return std::unexpected(error_code::truncated_data);
    }

    abbrev_decl decl{};
    decl.code = *code;
    decl.tag = *tag;
    decl.has_children = (*children != 0);

    while (!cur.eof()) {
      auto name = cur.read_uleb128();
      auto form = cur.read_uleb128();
      if (!name || !form) {
        return std::unexpected(error_code::truncated_data);
      }
      if (*name == 0 && *form == 0) {
        break;
      }

      int64_t imp = 0;
      if (*form == 0x21) {
        auto c = cur.read_sleb128();
        if (!c) {
          return std::unexpected(c.error());
        }
        imp = *c;
      }
      decl.attrs.push_back({*name, *form, imp});
    }
    decls.push_back(std::move(decl));
  }
  return decls;
}

std::expected<dwarf_attribute, error_code>
dwarf_context::decode_attribute(cursor& cur, const dwarf_cu& cu, uint64_t name,
                                uint64_t form, int64_t implicit_const,
                                uint64_t str_offsets_base,
                                uint64_t addr_base) const {
  dwarf_attribute attr{};
  attr.name = name;
  attr.form = form;

  auto read_sec_offset = [&]() -> std::expected<uint64_t, error_code> {
    if (cu.is_dwarf64) {
      return cur.read_int<uint64_t>();
    }
    auto v = cur.read_int<uint32_t>();
    if (!v) {
      return std::unexpected(v.error());
    }
    return static_cast<uint64_t>(*v);
  };

  switch (form) {
  case 0x01: {
    if (cu.address_size == 8) {
      auto v = cur.read_int<uint64_t>();
      if (!v) {
        return std::unexpected(v.error());
      }
      attr.uint_val = *v;
    } else {
      auto v = cur.read_int<uint32_t>();
      if (!v) {
        return std::unexpected(v.error());
      }
      attr.uint_val = *v;
    }
    break;
  }
  case 0x03: {
    auto n = cur.read_int<uint16_t>();
    if (!n) {
      return std::unexpected(n.error());
    }
    auto b = cur.read_bytes(*n);
    if (!b) {
      return std::unexpected(b.error());
    }
    attr.block_val = *b;
    break;
  }
  case 0x04: {
    auto n = cur.read_int<uint32_t>();
    if (!n) {
      return std::unexpected(n.error());
    }
    auto b = cur.read_bytes(*n);
    if (!b) {
      return std::unexpected(b.error());
    }
    attr.block_val = *b;
    break;
  }
  case 0x05: {
    auto v = cur.read_int<uint16_t>();
    if (!v) {
      return std::unexpected(v.error());
    }
    attr.uint_val = *v;
    break;
  }
  case 0x06: {
    auto v = cur.read_int<uint32_t>();
    if (!v) {
      return std::unexpected(v.error());
    }
    attr.uint_val = *v;
    break;
  }
  case 0x07: {
    auto v = cur.read_int<uint64_t>();
    if (!v) {
      return std::unexpected(v.error());
    }
    attr.uint_val = *v;
    break;
  }
  case 0x08: {
    auto s = cur.read_cstring();
    if (!s) {
      return std::unexpected(s.error());
    }
    attr.str_val = *s;
    break;
  }
  case 0x09: {
    auto n = cur.read_uleb128();
    if (!n) {
      return std::unexpected(n.error());
    }
    auto b = cur.read_bytes(static_cast<size_t>(*n));
    if (!b) {
      return std::unexpected(b.error());
    }
    attr.block_val = *b;
    break;
  }
  case 0x0a: {
    auto n = cur.read_int<uint8_t>();
    if (!n) {
      return std::unexpected(n.error());
    }
    auto b = cur.read_bytes(*n);
    if (!b) {
      return std::unexpected(b.error());
    }
    attr.block_val = *b;
    break;
  }
  case 0x0b: {
    auto v = cur.read_int<uint8_t>();
    if (!v) {
      return std::unexpected(v.error());
    }
    attr.uint_val = *v;
    break;
  }
  case 0x0c: {
    auto v = cur.read_int<uint8_t>();
    if (!v) {
      return std::unexpected(v.error());
    }
    attr.uint_val = *v;
    break;
  }
  case 0x0d: {
    auto v = cur.read_sleb128();
    if (!v) {
      return std::unexpected(v.error());
    }
    attr.sint_val = *v;
    attr.uint_val = static_cast<uint64_t>(*v);
    break;
  }
  case 0x0e: {
    auto off = read_sec_offset();
    if (!off) {
      return std::unexpected(off.error());
    }
    attr.uint_val = *off;
    attr.str_val = elf_image::extract_string(debug_str_, *off);
    break;
  }
  case 0x0f: {
    auto v = cur.read_uleb128();
    if (!v) {
      return std::unexpected(v.error());
    }
    attr.uint_val = *v;
    break;
  }
  case 0x10:
  case 0x17: {
    auto off = read_sec_offset();
    if (!off) {
      return std::unexpected(off.error());
    }
    attr.uint_val = *off;
    break;
  }
  case 0x11: {
    auto v = cur.read_int<uint8_t>();
    if (!v) {
      return std::unexpected(v.error());
    }
    attr.uint_val = cu.unit_offset + *v;
    break;
  }
  case 0x12: {
    auto v = cur.read_int<uint16_t>();
    if (!v) {
      return std::unexpected(v.error());
    }
    attr.uint_val = cu.unit_offset + *v;
    break;
  }
  case 0x13: {
    auto v = cur.read_int<uint32_t>();
    if (!v) {
      return std::unexpected(v.error());
    }
    attr.uint_val = cu.unit_offset + *v;
    break;
  }
  case 0x14: {
    auto v = cur.read_int<uint64_t>();
    if (!v) {
      return std::unexpected(v.error());
    }
    attr.uint_val = cu.unit_offset + *v;
    break;
  }
  case 0x15: {
    auto v = cur.read_uleb128();
    if (!v) {
      return std::unexpected(v.error());
    }
    attr.uint_val = cu.unit_offset + *v;
    break;
  }
  case 0x16: {
    auto real_form = cur.read_uleb128();
    if (!real_form) {
      return std::unexpected(real_form.error());
    }
    return decode_attribute(cur, cu, name, *real_form, implicit_const,
                            str_offsets_base, addr_base);
  }
  case 0x18: {
    auto n = cur.read_uleb128();
    if (!n) {
      return std::unexpected(n.error());
    }
    auto b = cur.read_bytes(static_cast<size_t>(*n));
    if (!b) {
      return std::unexpected(b.error());
    }
    attr.block_val = *b;
    break;
  }
  case 0x19:
    attr.uint_val = 1;
    break;
  case 0x1a:
  case 0x25:
  case 0x26:
  case 0x27:
  case 0x28: {
    uint64_t idx = 0;
    if (form == 0x1a) {
      auto v = cur.read_uleb128();
      if (!v) {
        return std::unexpected(v.error());
      }
      idx = *v;
    } else if (form == 0x25) {
      auto v = cur.read_int<uint8_t>();
      if (!v) {
        return std::unexpected(v.error());
      }
      idx = *v;
    } else if (form == 0x26) {
      auto v = cur.read_int<uint16_t>();
      if (!v) {
        return std::unexpected(v.error());
      }
      idx = *v;
    } else if (form == 0x27) {
      auto b = cur.read_bytes(3);
      if (!b) {
        return std::unexpected(b.error());
      }
      idx = le_ ? (uint64_t((*b)[0]) | (uint64_t((*b)[1]) << 8) |
                   (uint64_t((*b)[2]) << 16))
                : ((uint64_t((*b)[0]) << 16) | (uint64_t((*b)[1]) << 8) |
                   uint64_t((*b)[2]));
    } else {
      auto v = cur.read_int<uint32_t>();
      if (!v) {
        return std::unexpected(v.error());
      }
      idx = *v;
    }
    const size_t entry_sz = cu.is_dwarf64 ? 8 : 4;
    cursor sc(debug_str_offsets_, le_);
    if (sc.seek(static_cast<size_t>(str_offsets_base + idx * entry_sz))) {
      uint64_t str_off = 0;
      if (cu.is_dwarf64) {
        auto v = sc.read_int<uint64_t>();
        if (!v) {
          return std::unexpected(v.error());
        }
        str_off = *v;
      } else {
        auto v = sc.read_int<uint32_t>();
        if (!v) {
          return std::unexpected(v.error());
        }
        str_off = *v;
      }
      attr.uint_val = str_off;
      attr.str_val = elf_image::extract_string(debug_str_, str_off);
    }
    break;
  }
  case 0x1b:
  case 0x29:
  case 0x2a:
  case 0x2b:
  case 0x2c: {
    uint64_t idx = 0;
    if (form == 0x1b) {
      auto v = cur.read_uleb128();
      if (!v) {
        return std::unexpected(v.error());
      }
      idx = *v;
    } else if (form == 0x29) {
      auto v = cur.read_int<uint8_t>();
      if (!v) {
        return std::unexpected(v.error());
      }
      idx = *v;
    } else if (form == 0x2a) {
      auto v = cur.read_int<uint16_t>();
      if (!v) {
        return std::unexpected(v.error());
      }
      idx = *v;
    } else if (form == 0x2b) {
      auto b = cur.read_bytes(3);
      if (!b) {
        return std::unexpected(b.error());
      }
      idx = le_ ? (uint64_t((*b)[0]) | (uint64_t((*b)[1]) << 8) |
                   (uint64_t((*b)[2]) << 16))
                : ((uint64_t((*b)[0]) << 16) | (uint64_t((*b)[1]) << 8) |
                   uint64_t((*b)[2]));
    } else {
      auto v = cur.read_int<uint32_t>();
      if (!v) {
        return std::unexpected(v.error());
      }
      idx = *v;
    }
    cursor ac(debug_addr_, le_);
    if (ac.seek(static_cast<size_t>(addr_base + idx * cu.address_size))) {
      if (cu.address_size == 8) {
        auto v = ac.read_int<uint64_t>();
        if (!v) {
          return std::unexpected(v.error());
        }
        attr.uint_val = *v;
      } else {
        auto v = ac.read_int<uint32_t>();
        if (!v) {
          return std::unexpected(v.error());
        }
        attr.uint_val = *v;
      }
    }
    break;
  }
  case 0x1f: {
    auto off = read_sec_offset();
    if (!off) {
      return std::unexpected(off.error());
    }
    attr.uint_val = *off;
    attr.str_val = elf_image::extract_string(debug_line_str_, *off);
    break;
  }
  case 0x20: {
    auto v = cur.read_int<uint64_t>();
    if (!v) {
      return std::unexpected(v.error());
    }
    attr.uint_val = *v;
    break;
  }
  case 0x21:
    attr.sint_val = implicit_const;
    attr.uint_val = static_cast<uint64_t>(implicit_const);
    break;
  case 0x22:
  case 0x23: {
    auto v = cur.read_uleb128();
    if (!v) {
      return std::unexpected(v.error());
    }
    attr.uint_val = *v;
    break;
  }
  default:
    return std::unexpected(error_code::invalid_form);
  }
  return attr;
}

// ============================================================================
// readelf-style Dumpers
// ============================================================================
namespace dump {
namespace {

constexpr std::string_view elf_osabi_name(uint8_t osabi) noexcept {
  switch (osabi) {
  case 0:
    return "UNIX - System V";
  case 1:
    return "UNIX - HP-UX";
  case 2:
    return "UNIX - NetBSD";
  case 3:
    return "UNIX - GNU";
  case 6:
    return "UNIX - Solaris";
  case 9:
    return "UNIX - FreeBSD";
  case 64:
    return "ARM EABI";
  case 97:
    return "ARM";
  case 255:
    return "Standalone App";
  default:
    return "UNKNOWN";
  }
}

constexpr std::string_view elf_type_name(uint16_t type) noexcept {
  switch (type) {
  case 0:
    return "NONE (No file type)";
  case 1:
    return "REL (Relocatable file)";
  case 2:
    return "EXEC (Executable file)";
  case 3:
    return "DYN (Shared object file)";
  case 4:
    return "CORE (Core file)";
  default:
    return "UNKNOWN";
  }
}

constexpr std::string_view elf_machine_name(uint16_t machine) noexcept {
  switch (machine) {
  case 2:
    return "Sparc";
  case 3:
    return "Intel 80386";
  case 4:
    return "MC68000";
  case 8:
    return "MIPS R3000";
  case 18:
    return "Sparc v8+";
  case 20:
    return "PowerPC";
  case 21:
    return "PowerPC64";
  case 40:
    return "ARM";
  case 42:
    return "Renesas / SuperH SH";
  case 43:
    return "Sparc v9";
  case 50:
    return "Intel IA-64";
  case 62:
    return "Advanced Micro Devices X86-64";
  case 88:
    return "Renesas M32R";
  case 92:
    return "OpenRISC 32-bit embedded processor";
  case 94:
    return "Tensilica Xtensa Processor";
  case 106:
    return "Analog Devices Blackfin";
  case 113:
    return "Altera Nios";
  case 114:
    return "Altera Nios II";
  case 138:
    return "LatticeMico32";
  case 183:
    return "AArch64";
  case 189:
    return "Xilinx MicroBlaze 32-bit RISC soft processor core";
  case 223:
    return "df";
  case 243:
    return "RISC-V";
  case 247:
    return "Linux BPF";
  case 252:
    return "C-SKY";
  case 258:
    return "LoongArch";
  default:
    return "Other/Target-Specific";
  }
}

std::string elf_flags_desc(uint16_t machine, uint32_t flags) {
  std::string out = std::format("0x{:x}", flags);
  if (machine == 8 /* EM_MIPS */) {
    if (flags & 0x00000001u) {
      out += ", noreorder";
    }
    if (flags & 0x00000002u) {
      out += ", pic";
    }
    if (flags & 0x00000004u) {
      out += ", cpic";
    }
    if (flags & 0x00000008u) {
      out += ", xgot";
    }
    if (flags & 0x00000010u) {
      out += ", ucode";
    }
    if (flags & 0x00000020u) {
      out += ", abi2";
    }
    if (flags & 0x00000100u) {
      out += ", 32bitmode";
    }
    if (flags & 0x00000200u) {
      out += ", fp64";
    }
    if (flags & 0x00000400u) {
      out += ", nan2008";
    }

    uint32_t abi = (flags >> 12) & 0xfu;
    switch (abi) {
    case 1:
      out += ", o32";
      break;
    case 2:
      out += ", o64";
      break;
    case 3:
      out += ", eabi32";
      break;
    case 4:
      out += ", eabi64";
      break;
    default:
      break;
    }

    uint32_t mach = flags & 0x00ff0000u;
    switch (mach) {
    case 0x00810000u:
      out += ", 3900";
      break;
    case 0x00820000u:
      out += ", 4010";
      break;
    case 0x00830000u:
      out += ", 4100";
      break;
    case 0x00850000u:
      out += ", 4650";
      break;
    case 0x00870000u:
      out += ", 4120";
      break;
    case 0x00880000u:
      out += ", 4111";
      break;
    case 0x00a00000u:
      out += ", 5400";
      break;
    case 0x00a20000u:
      out += ", 5500";
      break;
    case 0x00900000u:
      out += ", 10000";
      break;
    case 0x00920000u:
      out += ", sb1";
      break;
    case 0x00990000u:
      out += ", octeon";
      break;
    default:
      break;
    }

    uint32_t arch = flags & 0xf0000000u;
    switch (arch) {
    case 0x00000000u:
      if (mach == 0) {
        out += ", mips1";
      }
      break;
    case 0x10000000u:
      out += ", mips2";
      break;
    case 0x20000000u:
      out += ", mips3";
      break;
    case 0x30000000u:
      out += ", mips4";
      break;
    case 0x40000000u:
      out += ", mips5";
      break;
    case 0x50000000u:
      out += ", mips32";
      break;
    case 0x60000000u:
      out += ", mips64";
      break;
    case 0x70000000u:
      out += ", mips32r2";
      break;
    case 0x80000000u:
      out += ", mips64r2";
      break;
    case 0x90000000u:
      out += ", mips32r6";
      break;
    case 0xa0000000u:
      out += ", mips64r6";
      break;
    default:
      break;
    }
  } else if (machine == 243 /* EM_RISCV */) {
    if (flags & 0x0001u) {
      out += ", RVC";
    }
    switch (flags & 0x0006u) {
    case 0x0002u:
      out += ", single-float ABI";
      break;
    case 0x0004u:
      out += ", double-float ABI";
      break;
    case 0x0006u:
      out += ", quad-float ABI";
      break;
    default:
      break;
    }
    if (flags & 0x0008u) {
      out += ", RVE";
    }
    if (flags & 0x0010u) {
      out += ", TSO";
    }
  }
  return out;
}

constexpr std::string_view sh_type_name(uint32_t type) noexcept {
  switch (type) {
  case 0:
    return "NULL";
  case 1:
    return "PROGBITS";
  case 2:
    return "SYMTAB";
  case 3:
    return "STRTAB";
  case 4:
    return "RELA";
  case 5:
    return "HASH";
  case 6:
    return "DYNAMIC";
  case 7:
    return "NOTE";
  case 8:
    return "NOBITS";
  case 9:
    return "REL";
  case 11:
    return "DYNSYM";
  case 14:
    return "INIT_ARRAY";
  case 15:
    return "FINI_ARRAY";
  default:
    return "LOOS/PROC";
  }
}

std::string sh_flags_str(uint64_t flags) {
  std::string out;
  if (flags & 0x1) {
    out += 'W';
  }
  if (flags & 0x2) {
    out += 'A';
  }
  if (flags & 0x4) {
    out += 'X';
  }
  if (flags & 0x10) {
    out += 'M';
  }
  if (flags & 0x20) {
    out += 'S';
  }
  if (flags & 0x40) {
    out += 'I';
  }
  if (flags & 0x400) {
    out += 'T';
  }
  return out;
}

constexpr std::string_view sym_type_name(uint8_t type) noexcept {
  switch (type) {
  case 0:
    return "NOTYPE";
  case 1:
    return "OBJECT";
  case 2:
    return "FUNC";
  case 3:
    return "SECTION";
  case 4:
    return "FILE";
  case 6:
    return "TLS";
  default:
    return "OTHER";
  }
}

constexpr std::string_view sym_bind_name(uint8_t bind) noexcept {
  switch (bind) {
  case 0:
    return "LOCAL";
  case 1:
    return "GLOBAL";
  case 2:
    return "WEAK";
  default:
    return "OTHER";
  }
}

constexpr std::string_view sym_vis_name(uint8_t other) noexcept {
  switch (other & 0x03u) {
  case 0:
    return "DEFAULT";
  case 1:
    return "INTERNAL";
  case 2:
    return "HIDDEN";
  case 3:
    return "PROTECTED";
  default:
    return "DEFAULT";
  }
}

constexpr std::string_view dw_ut_name(uint8_t ut) noexcept {
  switch (ut) {
  case 0x01:
    return "DW_UT_compile";
  case 0x02:
    return "DW_UT_type";
  case 0x03:
    return "DW_UT_partial";
  case 0x04:
    return "DW_UT_skeleton";
  case 0x05:
    return "DW_UT_split_compile";
  case 0x06:
    return "DW_UT_split_type";
  default:
    return "DW_UT_unknown";
  }
}

constexpr std::string_view dw_tag_name(uint64_t tag) noexcept {
  switch (tag) {
  case 0x01:
    return "DW_TAG_array_type";
  case 0x02:
    return "DW_TAG_class_type";
  case 0x04:
    return "DW_TAG_enumeration_type";
  case 0x05:
    return "DW_TAG_formal_parameter";
  case 0x0a:
    return "DW_TAG_label";
  case 0x0b:
    return "DW_TAG_lexical_block";
  case 0x0d:
    return "DW_TAG_member";
  case 0x0f:
    return "DW_TAG_pointer_type";
  case 0x11:
    return "DW_TAG_compile_unit";
  case 0x13:
    return "DW_TAG_structure_type";
  case 0x15:
    return "DW_TAG_subroutine_type";
  case 0x16:
    return "DW_TAG_typedef";
  case 0x18:
    return "DW_TAG_unspecified_parameters";
  case 0x1d:
    return "DW_TAG_inlined_subroutine";
  case 0x24:
    return "DW_TAG_base_type";
  case 0x26:
    return "DW_TAG_const_type";
  case 0x2e:
    return "DW_TAG_subprogram";
  case 0x34:
    return "DW_TAG_variable";
  case 0x35:
    return "DW_TAG_volatile_type";
  case 0x3c:
    return "DW_TAG_partial_unit";
  case 0x41:
    return "DW_TAG_type_unit";
  case 0x4a:
    return "DW_TAG_skeleton_unit";
  default:
    return "DW_TAG_unknown";
  }
}

constexpr std::string_view dw_at_name(uint64_t at) noexcept {
  switch (at) {
  case 0x03:
    return "DW_AT_name";
  case 0x0b:
    return "DW_AT_byte_size";
  case 0x10:
    return "DW_AT_stmt_list";
  case 0x11:
    return "DW_AT_low_pc";
  case 0x12:
    return "DW_AT_high_pc";
  case 0x13:
    return "DW_AT_language";
  case 0x1b:
    return "DW_AT_comp_dir";
  case 0x1c:
    return "DW_AT_const_value";
  case 0x25:
    return "DW_AT_producer";
  case 0x31:
    return "DW_AT_abstract_origin";
  case 0x3a:
    return "DW_AT_decl_file";
  case 0x3b:
    return "DW_AT_decl_line";
  case 0x3f:
    return "DW_AT_external";
  case 0x49:
    return "DW_AT_type";
  case 0x55:
    return "DW_AT_ranges";
  case 0x72:
    return "DW_AT_str_offsets_base";
  case 0x73:
    return "DW_AT_addr_base";
  case 0x76:
    return "DW_AT_dwo_name";
  default:
    return "DW_AT_unknown";
  }
}

constexpr std::string_view dw_form_name(uint64_t form) noexcept {
  switch (form) {
  case 0x01:
    return "DW_FORM_addr";
  case 0x05:
    return "DW_FORM_data2";
  case 0x06:
    return "DW_FORM_data4";
  case 0x07:
    return "DW_FORM_data8";
  case 0x08:
    return "DW_FORM_string";
  case 0x0b:
    return "DW_FORM_data1";
  case 0x0c:
    return "DW_FORM_flag";
  case 0x0d:
    return "DW_FORM_sdata";
  case 0x0e:
    return "DW_FORM_strp";
  case 0x0f:
    return "DW_FORM_udata";
  case 0x10:
    return "DW_FORM_ref_addr";
  case 0x11:
    return "DW_FORM_ref1";
  case 0x12:
    return "DW_FORM_ref2";
  case 0x13:
    return "DW_FORM_ref4";
  case 0x17:
    return "DW_FORM_sec_offset";
  case 0x18:
    return "DW_FORM_exprloc";
  case 0x19:
    return "DW_FORM_flag_present";
  case 0x1a:
    return "DW_FORM_strx";
  case 0x1b:
    return "DW_FORM_addrx";
  case 0x1f:
    return "DW_FORM_line_strp";
  case 0x20:
    return "DW_FORM_ref_sig8";
  case 0x21:
    return "DW_FORM_implicit_const";
  case 0x23:
    return "DW_FORM_rnglistx";
  case 0x25:
    return "DW_FORM_strx1";
  case 0x29:
    return "DW_FORM_addrx1";
  default:
    return "DW_FORM_unknown";
  }
}

} // namespace

void dump_elf_header(std::ostream& os, const elf_image& elf) {
  const auto& h = elf.header();
  os << "ELF Header:\n";
  os << "  Magic:  ";
  for (uint8_t b : h.ident) {
    os << std::format(" {:02x}", b);
  }
  os << "\n";
  os << std::format("  Class:                             {}\n",
                    h.elf_class == 2 ? "ELF64" : "ELF32");
  os << std::format("  Data:                              {}\n",
                    h.data_encoding == 1 ? "2's complement, little endian"
                                         : "2's complement, big endian");
  os << std::format("  Version:                           {}{}\n", h.ident[6],
                    h.ident[6] == 1 ? " (current)" : "");
  os << std::format("  OS/ABI:                            {}\n",
                    elf_osabi_name(h.ident[7]));
  os << std::format("  ABI Version:                       {}\n", h.ident[8]);
  os << std::format("  Type:                              {}\n",
                    elf_type_name(h.type));
  os << std::format("  Machine:                           {}\n",
                    elf_machine_name(h.machine));
  os << std::format("  Version:                           0x{:x}\n", h.version);
  os << std::format("  Entry point address:               0x{:X}\n", h.entry);
  os << std::format(
      "  Start of program headers:          {} (bytes into file)\n", h.phoff);
  os << std::format(
      "  Start of section headers:          {} (bytes into file)\n", h.shoff);
  os << std::format("  Flags:                             {}\n",
                    elf_flags_desc(h.machine, h.flags));
  os << std::format("  Size of this header:               {} (bytes)\n",
                    h.ehsize);
  os << std::format("  Size of program headers:           {} (bytes)\n",
                    h.phentsize);
  os << std::format("  Number of program headers:         {}\n", h.phnum);
  os << std::format("  Size of section headers:           {} (bytes)\n",
                    h.shentsize);
  os << std::format("  Number of section headers:         {}\n", h.shnum);
  os << std::format("  Section header string table index: {}\n", h.shstrndx);
}

void dump_section_headers(std::ostream& os, const elf_image& elf) {
  const auto& secs = elf.sections();
  os << std::format(
      "There are {} section headers, starting at offset 0x{:x}:\n\n",
      secs.size(), elf.header().shoff);
  os << "Section Headers:\n";
  os << "  [Nr] Name              Type            Address          Off    Size "
        "  ES Flg Lk Inf Al\n";

  for (size_t i = 0; i < secs.size(); ++i) {
    const auto& s = secs[i];
    os << std::format("  [{:2}] {:<17.17} {:<15} {:016x} {:06x} {:06x} {:02x} "
                      "{:>3} {:2} {:3} {:2}\n",
                      i, s.name, sh_type_name(s.type), s.addr, s.offset, s.size,
                      s.entsize, sh_flags_str(s.flags), s.link, s.info,
                      s.addralign);
  }
  os << "Key to Flags:\n"
     << "  W (write), A (alloc), X (execute), M (merge), S (strings), I "
        "(info), T (TLS)\n\n";
}

void dump_symbols(std::ostream& os, const elf_image& elf) {
  const bool is64 = elf.is_64bit();
  const auto& secs = elf.sections();
  bool first = true;

  for (const auto& sh : secs) {
    if (sh.type != 2 && sh.type != 11) {
      continue;
    }
    auto syms = elf.read_symbols(sh);
    if (!syms) {
      continue;
    }

    if (!first) {
      os << '\n';
    }
    first = false;

    os << '\n'
       << std::format("Symbol table '{}' contains {} entries:\n", sh.name,
                      syms->size());
    bool has_other = false;
    for (const auto& sym : *syms) {
      if ((sym.other & ~0x03u) != 0) {
        has_other = true;
        break;
      }
    }

    if (is64) {
      os << (has_other ? "   Num:    Value          Size Type    Bind   Vis    "
                         "                Ndx Name\n"
                       : "   Num:    Value          Size Type    Bind   Vis    "
                         "   Ndx Name\n");
    } else {
      os << (has_other ? "   Num:    Value  Size Type    Bind   Vis            "
                         "        Ndx Name\n"
                       : "   Num:    Value  Size Type    Bind   Vis       Ndx "
                         "Name\n");
    }

    for (size_t i = 0; i < syms->size(); ++i) {
      const auto& sym = (*syms)[i];
      std::string ndx = (sym.shndx == 0)        ? "UND"
                        : (sym.shndx == 0xfff1) ? "ABS"
                        : (sym.shndx == 0xfff2) ? "COM"
                                                : std::to_string(sym.shndx);

      std::string_view display_name = sym.name;
      if (display_name.empty() && sym.type() == 3 /* STT_SECTION */ &&
          sym.shndx < secs.size()) {
        display_name = secs[sym.shndx].name;
      }

      std::string size_str = std::format("{:>5}", sym.size);
      std::string type_col =
          (size_str.size() > 5)
              ? std::format("{:<6}", sym_type_name(sym.type()))
              : std::format("{:<7}", sym_type_name(sym.type()));

      std::string vis_col;
      if (has_other) {
        uint8_t other_extra = sym.other & ~0x03u;
        if (other_extra != 0) {
          vis_col = std::format("{:<8}[<other: 0x{:x}>]",
                                sym_vis_name(sym.other), other_extra);
        } else {
          vis_col = std::format("{:<23}", sym_vis_name(sym.other));
        }
      } else {
        vis_col = std::format("{:<9}", sym_vis_name(sym.other));
      }

      std::string line =
          is64 ? std::format("{:6}: {:016x} {} {} {:<6} {} {:>3} {}", i,
                             sym.value, size_str, type_col,
                             sym_bind_name(sym.bind()), vis_col, ndx,
                             display_name)
               : std::format("{:6}: {:08x} {} {} {:<6} {} {:>3} {}", i,
                             static_cast<uint32_t>(sym.value), size_str,
                             type_col, sym_bind_name(sym.bind()), vis_col, ndx,
                             display_name);

      os << line << '\n';
    }
  }
}

void dump_dwarf_info(std::ostream& os, const dwarf_context& ctx) {
  if (!ctx.has_debug_info()) {
    return;
  }
  auto cus = ctx.compilation_units();
  if (!cus) {
    return;
  }

  os << "Contents of the .debug_info section:\n\n";
  for (const auto& cu : *cus) {
    os << std::format("  Compilation Unit @ offset 0x{:x}:\n", cu.unit_offset);
    os << std::format("   Length:        0x{:x} ({})\n", cu.unit_length,
                      cu.is_dwarf64 ? "64-bit" : "32-bit");
    os << std::format("   Version:       {}\n", cu.version);
    if (cu.version >= 5) {
      os << std::format("   Unit Type:     {} (0x{:x})\n",
                        dw_ut_name(cu.unit_type), cu.unit_type);
    }
    os << std::format("   Abbrev Offset: 0x{:x}\n", cu.abbrev_offset);
    os << std::format("   Pointer Size:  {}\n", cu.address_size);

    auto dies = ctx.parse_cu_dies(cu);
    if (!dies) {
      continue;
    }

    int depth = 0;
    for (const auto& die : *dies) {
      if (die.tag == 0) {
        if (depth > 0) {
          --depth;
        }
        os << std::format(" <{}><{:x}>: Abbrev Number: 0\n", depth, die.offset);
        continue;
      }
      os << std::format(" <{}><{:x}>: ({})\n", depth, die.offset,
                        dw_tag_name(die.tag));
      for (const auto& attr : die.attributes) {
        os << std::format("    <{:x}>   {:<18} ({:<20}): ", die.offset,
                          dw_at_name(attr.name), dw_form_name(attr.form));
        if (!attr.str_val.empty()) {
          os << std::format("{}\n", attr.str_val);
        } else if (!attr.block_val.empty()) {
          os << std::format("{} byte block:", attr.block_val.size());
          for (std::byte b : attr.block_val) {
            os << std::format(" {:02x}", static_cast<uint8_t>(b));
          }
          os << '\n';
        } else if (attr.form == 0x0d || attr.form == 0x21) {
          os << std::format("{}\n", attr.sint_val);
        } else {
          os << std::format("0x{:x}\n", attr.uint_val);
        }
      }
      if (die.has_children) {
        ++depth;
      }
    }
    os << '\n';
  }
}

void dump_dwarf_lines(std::ostream& os, const dwarf_context& ctx) {
  if (!ctx.has_debug_info()) {
    return;
  }
  auto cus = ctx.compilation_units();
  if (!cus) {
    return;
  }

  os << "Contents of the .debug_line section:\n\n";
  for (const auto& cu : *cus) {
    auto dies = ctx.parse_cu_dies(cu);
    if (!dies || dies->empty()) {
      continue;
    }

    std::optional<uint64_t> stmt_list;
    for (const auto& attr : (*dies)[0].attributes) {
      if (attr.name == 0x10) {
        stmt_list = attr.uint_val;
        break;
      }
    }
    if (!stmt_list) {
      continue;
    }

    auto table = ctx.parse_line_table(*stmt_list, cu.address_size);
    if (!table) {
      continue;
    }

    os << std::format("CU @ 0x{:x} (stmt_list 0x{:x}):\n", cu.unit_offset,
                      *stmt_list);
    os << "File name                            Line number    Starting "
          "address    Stmt\n";
    for (const auto& row : table->rows) {
      std::string_view fname = (row.file_index < table->files.size())
                                   ? table->files[row.file_index].name
                                   : "<unknown>";
      if (row.is_stmt) {
        os << std::format("{:<36.36} {:>11}    {:#018x}    x\n", fname,
                          row.line, row.address);
      } else {
        os << std::format("{:<36.36} {:>11}    {:#018x}\n", fname, row.line,
                          row.address);
      }
    }
    os << '\n';
  }
}

void dump_all(std::ostream& os, const elf_image& elf,
              const dwarf_context* dwarf, const trace_options& opts) {
  if (opts.elf_header) {
    dump_elf_header(os, elf);
    if (opts.section_headers || opts.symbols ||
        (dwarf && (opts.dwarf_info || opts.dwarf_line))) {
      os << '\n';
    }
  }
  if (opts.section_headers) {
    dump_section_headers(os, elf);
  }
  if (opts.symbols) {
    dump_symbols(os, elf);
    if (dwarf && (opts.dwarf_info || opts.dwarf_line)) {
      os << '\n';
    }
  }
  if (dwarf) {
    if (opts.dwarf_info) {
      dump_dwarf_info(os, *dwarf);
    }
    if (opts.dwarf_line) {
      dump_dwarf_lines(os, *dwarf);
    }
  }
}

} // namespace dump
} // namespace rtems::binfmt
