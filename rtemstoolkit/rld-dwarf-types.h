/*
 * Copyright (c) 2018-2026, Chris Johns <chrisj@rtems.org>
 *
 * Permission to use, copy, modify, and/or distribute this software for any
 * purpose with or without fee is hereby granted, provided that the above
 * copyright notice and this permission notice appear in all copies.
 */

#if !defined (_RLD_DWARF_TYPES_H_)
#define _RLD_DWARF_TYPES_H_

#include <cstdint>
#include <cstddef>
#include <elf_dwarf.h>

/* Standard DWARF 4 & 5 Tag, Attribute, Form, and Inline Constants */
#ifndef DW_TAG_compile_unit
#define DW_TAG_array_type             0x01
#define DW_TAG_class_type             0x02
#define DW_TAG_entry_point            0x03
#define DW_TAG_enumeration_type       0x04
#define DW_TAG_formal_parameter       0x05
#define DW_TAG_label                  0x0a
#define DW_TAG_lexical_block          0x0b
#define DW_TAG_member                 0x0d
#define DW_TAG_pointer_type           0x0f
#define DW_TAG_compile_unit           0x11
#define DW_TAG_structure_type         0x13
#define DW_TAG_subroutine_type        0x15
#define DW_TAG_typedef                0x16
#define DW_TAG_union_type             0x17
#define DW_TAG_unspecified_parameters 0x18
#define DW_TAG_inlined_subroutine     0x1d
#define DW_TAG_base_type              0x24
#define DW_TAG_const_type             0x26
#define DW_TAG_subprogram             0x2e
#define DW_TAG_variable               0x34
#define DW_TAG_volatile_type          0x35
#define DW_TAG_restrict_type          0x37
#endif

#ifndef DW_TAG_union_type
#define DW_TAG_union_type             0x17
#endif
#ifndef DW_TAG_unspecified_parameters
#define DW_TAG_unspecified_parameters 0x18
#endif
#ifndef DW_TAG_restrict_type
#define DW_TAG_restrict_type          0x37
#endif

#ifndef DW_AT_name
#define DW_AT_sibling                 0x01
#define DW_AT_location                0x02
#define DW_AT_name                    0x03
#define DW_AT_byte_size               0x0b
#define DW_AT_stmt_list               0x10
#define DW_AT_low_pc                  0x11
#define DW_AT_high_pc                 0x12
#define DW_AT_language                0x13
#define DW_AT_comp_dir                0x1b
#define DW_AT_const_value             0x1c
#define DW_AT_inline                  0x20
#define DW_AT_producer                0x25
#define DW_AT_abstract_origin         0x31
#define DW_AT_decl_file               0x3a
#define DW_AT_decl_line               0x3b
#define DW_AT_declaration             0x3c
#define DW_AT_external                0x3f
#define DW_AT_specification           0x47
#define DW_AT_type                    0x49
#define DW_AT_entry_pc                0x52
#define DW_AT_ranges                  0x55
#define DW_AT_call_file               0x58
#define DW_AT_call_line               0x59
#define DW_AT_linkage_name            0x6e
#define DW_AT_str_offsets_base        0x72
#define DW_AT_addr_base               0x73
#endif

#ifndef DW_FORM_addr
#define DW_FORM_addr                  0x01
#define DW_FORM_block2                0x03
#define DW_FORM_block4                0x04
#define DW_FORM_data2                 0x05
#define DW_FORM_data4                 0x06
#define DW_FORM_data8                 0x07
#define DW_FORM_string                0x08
#define DW_FORM_block                 0x09
#define DW_FORM_block1                0x0a
#define DW_FORM_data1                 0x0b
#define DW_FORM_flag                  0x0c
#define DW_FORM_sdata                 0x0d
#define DW_FORM_strp                  0x0e
#define DW_FORM_udata                 0x0f
#define DW_FORM_ref_addr              0x10
#define DW_FORM_ref1                  0x11
#define DW_FORM_ref2                  0x12
#define DW_FORM_ref4                  0x13
#define DW_FORM_ref8                  0x14
#define DW_FORM_ref_udata             0x15
#define DW_FORM_indirect              0x16
#define DW_FORM_sec_offset            0x17
#define DW_FORM_exprloc               0x18
#define DW_FORM_flag_present          0x19
#define DW_FORM_strx                  0x1a
#define DW_FORM_addrx                 0x1b
#define DW_FORM_line_strp             0x1f
#define DW_FORM_ref_sig8              0x20
#define DW_FORM_implicit_const        0x21
#define DW_FORM_loclistx              0x22
#define DW_FORM_rnglistx              0x23
#define DW_FORM_strx1                 0x25
#define DW_FORM_addrx1                0x29
#endif

#ifndef DW_INL_not_inlined
#define DW_INL_not_inlined            0x00
#define DW_INL_inlined                0x01
#define DW_INL_declared_not_inlined   0x02
#define DW_INL_declared_inlined       0x03
#endif

namespace rld
{
  namespace dwarf
  {
    typedef rtems::binfmt::dwarf_context*    dwarf;
    typedef const rtems::binfmt::dwarf_die*  dwarf_die;
    typedef rtems::binfmt::dwarf_line_entry  dwarf_line;
    typedef void*                            dwarf_pointer;
    typedef uint64_t                         dwarf_address;
    typedef uint64_t                         dwarf_offset;
    typedef uint16_t                         dwarf_half;
    typedef int64_t                          dwarf_signed;
    typedef uint64_t                         dwarf_unsigned;
    typedef bool                             dwarf_bool;
    typedef uint64_t                         dwarf_sig8;
    typedef uint16_t                         dwarf_tag;
    typedef rtems::binfmt::dwarf_attribute   dwarf_attribute;
    typedef uint16_t                         dwarf_attr;

    enum dwarf_ranges_type
    {
      DW_RANGES_ENTRY = 0,
      DW_RANGES_ADDRESS_SELECTION = 1,
      DW_RANGES_END = 2
    };

    struct dwarf_ranges
    {
      dwarf_unsigned    dwr_addr1{0};
      dwarf_unsigned    dwr_addr2{0};
      dwarf_ranges_type dwr_type{DW_RANGES_END};
    };

    enum dwarf_form_class
    {
      DW_FORM_CLASS_UNKNOWN = 0,
      DW_FORM_CLASS_ADDRESS,
      DW_FORM_CLASS_CONSTANT
    };
  }
}

#endif
