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

#ifndef RTEMS_ELF_DWARF_H
#define RTEMS_ELF_DWARF_H

#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <expected>
#include <optional>
#include <ostream>
#include <span>
#include <string_view>
#include <type_traits>
#include <vector>

namespace rtems::binfmt {

enum class error_code {
  truncated_data,
  invalid_elf_magic,
  unsupported_elf_class,
  unsupported_dwarf_version,
  section_not_found,
  invalid_leb128,
  invalid_abbreviation,
  invalid_form
};

// ============================================================================
// Binary Cursor (Endian-aware, Zero-Copy)
// ============================================================================
class cursor {
public:
  constexpr cursor(std::span<const std::byte> data,
                   bool little_endian = true) noexcept
      : data_(data), pos_(0), le_(little_endian) {}

  [[nodiscard]] constexpr size_t tell() const noexcept { return pos_; }
  [[nodiscard]] constexpr size_t size() const noexcept { return data_.size(); }
  [[nodiscard]] constexpr size_t remaining() const noexcept {
    return pos_ <= data_.size() ? data_.size() - pos_ : 0;
  }
  [[nodiscard]] constexpr bool eof() const noexcept {
    return pos_ >= data_.size();
  }
  [[nodiscard]] constexpr bool is_little_endian() const noexcept { return le_; }

  constexpr void set_endian(bool le) noexcept { le_ = le; }

  [[nodiscard]] constexpr bool seek(size_t offset) noexcept {
    if (offset > data_.size()) {
      return false;
    }
    pos_ = offset;
    return true;
  }

  [[nodiscard]] constexpr bool skip(size_t bytes) noexcept {
    if (bytes > remaining()) {
      return false;
    }
    pos_ += bytes;
    return true;
  }

  template <typename T>
    requires std::is_integral_v<T>
  [[nodiscard]] std::expected<T, error_code> read_int() noexcept {
    if (remaining() < sizeof(T)) {
      return std::unexpected(error_code::truncated_data);
    }
    T val{};
    std::memcpy(&val, data_.data() + pos_, sizeof(T));
    pos_ += sizeof(T);
    if constexpr (sizeof(T) > 1) {
      constexpr bool host_le = (std::endian::native == std::endian::little);
      if (le_ != host_le) {
        val = std::byteswap(val);
      }
    }
    return val;
  }

  [[nodiscard]] std::expected<uint64_t, error_code> read_uleb128() noexcept;
  [[nodiscard]] std::expected<int64_t, error_code> read_sleb128() noexcept;
  [[nodiscard]] std::expected<std::string_view, error_code>
  read_cstring() noexcept;
  [[nodiscard]] std::expected<std::span<const std::byte>, error_code>
  read_bytes(size_t count) noexcept;

private:
  std::span<const std::byte> data_;
  size_t pos_;
  bool le_;
};

// ============================================================================
// ELF Structures & Parser (ELF32 & ELF64)
// ============================================================================
struct elf_header {
  std::array<uint8_t, 16> ident{};
  uint8_t elf_class{0};     // 1 = 32-bit, 2 = 64-bit
  uint8_t data_encoding{0}; // 1 = LSB, 2 = MSB
  uint16_t type{0};
  uint16_t machine{0};
  uint32_t version{0};
  uint64_t entry{0};
  uint64_t phoff{0};
  uint64_t shoff{0};
  uint32_t flags{0};
  uint16_t ehsize{0};
  uint16_t phentsize{0};
  uint16_t phnum{0};
  uint16_t shentsize{0};
  uint16_t shnum{0};
  uint16_t shstrndx{0};
};

struct section_header {
  uint32_t name_idx{0};
  std::string_view name;
  uint32_t type{0};
  uint64_t flags{0};
  uint64_t addr{0};
  uint64_t offset{0};
  uint64_t size{0};
  uint32_t link{0};
  uint32_t info{0};
  uint64_t addralign{0};
  uint64_t entsize{0};
  std::span<const std::byte> data;
};

struct symbol {
  std::string_view name;
  uint64_t value{0};
  uint64_t size{0};
  uint8_t info{0};
  uint8_t other{0};
  uint16_t shndx{0};

  [[nodiscard]] constexpr uint8_t bind() const noexcept { return info >> 4; }
  [[nodiscard]] constexpr uint8_t type() const noexcept { return info & 0x0Fu; }
};

class elf_image {
public:
  [[nodiscard]] static std::expected<elf_image, error_code>
  parse(std::span<const std::byte> image);

  [[nodiscard]] const elf_header& header() const noexcept { return hdr_; }
  [[nodiscard]] const std::vector<section_header>& sections() const noexcept {
    return sections_;
  }
  [[nodiscard]] bool is_little_endian() const noexcept {
    return hdr_.data_encoding == 1;
  }
  [[nodiscard]] bool is_64bit() const noexcept { return hdr_.elf_class == 2; }

  [[nodiscard]] std::optional<section_header>
  find_section(std::string_view name) const noexcept;

  [[nodiscard]] std::expected<std::vector<symbol>, error_code>
  read_symbols(const section_header& symtab) const;

  [[nodiscard]] static std::string_view
  extract_string(std::span<const std::byte> table, uint64_t offset) noexcept;

private:
  std::span<const std::byte> raw_;
  elf_header hdr_{};
  std::vector<section_header> sections_;
};

// ============================================================================
// DWARF 4 & DWARF 5 Parser (.debug_info, .debug_abbrev, .debug_line,
// .debug_aranges)
// ============================================================================
struct dwarf_attribute {
  uint64_t name{0}; // DW_AT_*
  uint64_t form{0}; // DW_FORM_*
  uint64_t uint_val{0};
  int64_t sint_val{0};
  std::string_view str_val;
  std::span<const std::byte> block_val;
};

struct dwarf_die {
  uint64_t offset{0};
  uint64_t tag{0}; // DW_TAG_*
  bool has_children{false};
  std::vector<dwarf_attribute> attributes;
};

struct dwarf_line_entry {
  uint64_t address{0};
  uint32_t file_index{1};
  uint32_t line{1};
  uint32_t column{0};
  bool is_stmt{false};
  bool basic_block{false};
  bool end_sequence{false};
};

struct dwarf_line_table {
  std::vector<std::string_view> include_directories;
  struct file_entry {
    std::string_view name;
    uint64_t dir_index{0};
  };
  std::vector<file_entry> files;
  std::vector<dwarf_line_entry> rows;
};

struct dwarf_cu {
  uint64_t unit_offset{0};
  uint64_t unit_length{0};
  uint16_t version{4};     // 4 or 5
  uint8_t unit_type{0x01}; // DW_UT_compile (DWARF 5)
  uint8_t address_size{4};
  bool is_dwarf64{false};
  uint64_t abbrev_offset{0};
  uint64_t die_start_offset{0};
  uint64_t next_cu_offset{0};
};

class dwarf_context {
public:
  [[nodiscard]] static std::expected<dwarf_context, error_code>
  create(const elf_image& elf);

  [[nodiscard]] bool has_debug_info() const noexcept {
    return !debug_info_.empty();
  }

  [[nodiscard]] std::expected<std::vector<dwarf_cu>, error_code>
  compilation_units() const;

  [[nodiscard]] std::expected<std::vector<dwarf_die>, error_code>
  parse_cu_dies(const dwarf_cu& cu) const;

  [[nodiscard]] std::expected<dwarf_line_table, error_code>
  parse_line_table(uint64_t stmt_list_offset, uint8_t address_size) const;

  [[nodiscard]] std::span<const std::byte> debug_ranges() const noexcept {
    return debug_ranges_;
  }
  [[nodiscard]] std::span<const std::byte> debug_rnglists() const noexcept {
    return debug_rnglists_;
  }
  [[nodiscard]] bool is_little_endian() const noexcept { return le_; }

private:
  struct attr_spec {
    uint64_t name{0};
    uint64_t form{0};
    int64_t implicit_const{0};
  };

  struct abbrev_decl {
    uint64_t code{0};
    uint64_t tag{0};
    bool has_children{false};
    std::vector<attr_spec> attrs;
  };

  [[nodiscard]] std::expected<std::vector<abbrev_decl>, error_code>
  parse_abbrev_table(uint64_t offset) const;

  [[nodiscard]] std::expected<dwarf_attribute, error_code>
  decode_attribute(cursor& cur, const dwarf_cu& cu, uint64_t name,
                   uint64_t form, int64_t implicit_const,
                   uint64_t str_offsets_base, uint64_t addr_base) const;

  bool le_{true};
  std::span<const std::byte> debug_info_;
  std::span<const std::byte> debug_abbrev_;
  std::span<const std::byte> debug_str_;
  std::span<const std::byte> debug_line_;
  std::span<const std::byte> debug_line_str_;
  std::span<const std::byte> debug_str_offsets_;
  std::span<const std::byte> debug_addr_;
  std::span<const std::byte> debug_aranges_;
  std::span<const std::byte> debug_ranges_;
  std::span<const std::byte> debug_rnglists_;
};

// ============================================================================
// readelf-style Verbose Trace Dumpers
// ============================================================================
namespace dump {

struct trace_options {
  bool elf_header{true};
  bool section_headers{true};
  bool symbols{true};
  bool dwarf_info{true};
  bool dwarf_line{true};
};

void dump_elf_header(std::ostream& os, const elf_image& elf);
void dump_section_headers(std::ostream& os, const elf_image& elf);
void dump_symbols(std::ostream& os, const elf_image& elf);
void dump_dwarf_info(std::ostream& os, const dwarf_context& ctx);
void dump_dwarf_lines(std::ostream& os, const dwarf_context& ctx);

void dump_all(std::ostream& os, const elf_image& elf,
              const dwarf_context* dwarf = nullptr,
              const trace_options& opts = {});

} // namespace dump

} // namespace rtems::binfmt

#endif // RTEMS_ELF_DWARF_H
