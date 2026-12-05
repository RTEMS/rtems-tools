/*
 * Copyright (c) 2011-2026, Chris Johns <chrisj@rtems.org>
 *
 * Permission to use, copy, modify, and/or distribute this software for any
 * purpose with or without fee is hereby granted, provided that the above
 * copyright notice and this permission notice appear in all copies.
 */

#if !defined (_RLD_ELF_TYPES_H_)
#define _RLD_ELF_TYPES_H_

#include <cstdint>
#include <cstddef>

/* Standard ELF Constants (replacing libelf.h / gelf.h) */
#ifndef EV_NONE
#define EV_NONE    0
#define EV_CURRENT 1
#endif

#ifndef ELFCLASSNONE
#define ELFCLASSNONE 0
#define ELFCLASS32   1
#define ELFCLASS64   2
#endif

#ifndef ELFDATANONE
#define ELFDATANONE 0
#define ELFDATA2LSB 1
#define ELFDATA2MSB 2
#endif

#ifndef EI_DATA
#define EI_DATA 5
#endif

#ifndef ET_NONE
#define ET_NONE 0
#define ET_REL  1
#define ET_EXEC 2
#define ET_DYN  3
#define ET_CORE 4
#endif

#ifndef EM_NONE
#define EM_NONE       0
#define EM_SPARC      2
#define EM_386        3
#define EM_68K        4
#define EM_MIPS       8
#define EM_PPC        20
#define EM_PPC64      21
#define EM_ARM        40
#define EM_COLDFIRE   52
#define EM_X86_64     62
#define EM_M32R       88
#define EM_AARCH64    183
#define EM_MICROBLAZE 189
#define EM_RISCV      243
#endif

#ifndef SHT_NULL
#define SHT_NULL     0
#define SHT_PROGBITS 1
#define SHT_SYMTAB   2
#define SHT_STRTAB   3
#define SHT_RELA     4
#define SHT_HASH     5
#define SHT_DYNAMIC  6
#define SHT_NOTE     7
#define SHT_NOBITS   8
#define SHT_REL      9
#define SHT_DYNSYM   11
#endif

#ifndef SHF_WRITE
#define SHF_WRITE            0x1
#define SHF_ALLOC            0x2
#define SHF_EXECINSTR        0x4
#define SHF_MERGE            0x10
#define SHF_STRINGS          0x20
#define SHF_INFO_LINK        0x40
#define SHF_LINK_ORDER       0x80
#define SHF_OS_NONCONFORMING 0x100
#define SHF_GROUP            0x200
#define SHF_TLS              0x400
#define SHF_MASKOS           0x0ff00000
#define SHF_AMD64_LARGE      0x10000000
#define SHF_ENTRYSECT        0x10000000
#define SHF_COMDEF           0x80000000
#define SHF_ORDERED          0x40000000
#define SHF_MASKPROC         0xf0000000
#endif

#ifndef SHN_UNDEF
#define SHN_UNDEF  0
#define SHN_ABS    0xfff1
#define SHN_COMMON 0xfff2
#endif

#ifndef STB_LOCAL
#define STB_LOCAL  0
#define STB_GLOBAL 1
#define STB_WEAK   2
#define STB_LOOS   10
#define STB_HIOS   12
#define STB_LOPROC 13
#define STB_HIPROC 15
#endif

#ifndef STT_NOTYPE
#define STT_NOTYPE         0
#define STT_OBJECT         1
#define STT_FUNC           2
#define STT_SECTION        3
#define STT_FILE           4
#define STT_COMMON         5
#define STT_TLS            6
#define STT_LOOS           10
#define STT_GNU_IFUNC      10
#define STT_HIOS           12
#define STT_LOPROC         13
#define STT_ARM_TFUNC      13
#define STT_SPARC_REGISTER 13
#define STT_ARM_16BIT      14
#define STT_HIPROC         15
#endif

#ifndef GELF_R_SYM
#define GELF_R_SYM(info)  ((info) >> 32)
#define GELF_R_TYPE(info) ((uint32_t)(info))
#define GELF_R_INFO(s, t) (((uint64_t)(s) << 32) + ((t) & 0xffffffffULL))
#endif

#ifndef GELF_ST_BIND
#define GELF_ST_BIND(info) ((info) >> 4)
#define GELF_ST_TYPE(info) ((info) & 0xf)
#define GELF_ST_INFO(b, t) (((b) << 4) + ((t) & 0xf))
#endif

namespace rld
{
  namespace elf
  {
    typedef uint64_t elf_addr;
    typedef uint16_t elf_half;
    typedef uint64_t elf_off;
    typedef int32_t  elf_sword;
    typedef int64_t  elf_sxword;
    typedef uint32_t elf_word;
    typedef uint64_t elf_xword;

    enum elf_type
    {
      ELF_T_BYTE = 0,
      ELF_T_ADDR,
      ELF_T_DYN,
      ELF_T_EHDR,
      ELF_T_HALF,
      ELF_T_OFF,
      ELF_T_PHDR,
      ELF_T_RELA,
      ELF_T_REL,
      ELF_T_SHDR,
      ELF_T_SWORD,
      ELF_T_SYM,
      ELF_T_WORD,
      ELF_T_XWORD,
      ELF_T_SXWORD
    };

    struct elf_data
    {
      elf_type  d_type{ELF_T_BYTE};
      void*     d_buf{nullptr};
      elf_xword d_size{0};
      elf_off   d_off{0};
      elf_xword d_align{1};
      unsigned  d_version{EV_CURRENT};
    };

    struct elf_ehdr
    {
      unsigned char e_ident[16]{};
      elf_half      e_type{ET_NONE};
      elf_half      e_machine{EM_NONE};
      elf_word      e_version{EV_CURRENT};
      elf_addr      e_entry{0};
      elf_off       e_phoff{0};
      elf_off       e_shoff{0};
      elf_word      e_flags{0};
      elf_half      e_ehsize{0};
      elf_half      e_phentsize{0};
      elf_half      e_phnum{0};
      elf_half      e_shentsize{0};
      elf_half      e_shnum{0};
      elf_half      e_shstrndx{0};
    };

    struct elf_shdr
    {
      elf_word  sh_name{0};
      elf_word  sh_type{SHT_NULL};
      elf_xword sh_flags{0};
      elf_addr  sh_addr{0};
      elf_off   sh_offset{0};
      elf_xword sh_size{0};
      elf_word  sh_link{0};
      elf_word  sh_info{0};
      elf_xword sh_addralign{0};
      elf_xword sh_entsize{0};
    };

    struct elf_phdr
    {
      elf_word  p_type{0};
      elf_word  p_flags{0};
      elf_off   p_offset{0};
      elf_addr  p_vaddr{0};
      elf_addr  p_paddr{0};
      elf_xword p_filesz{0};
      elf_xword p_memsz{0};
      elf_xword p_align{0};
    };

    struct elf_sym
    {
      elf_word      st_name{0};
      unsigned char st_info{0};
      unsigned char st_other{0};
      elf_half      st_shndx{0};
      elf_addr      st_value{0};
      elf_xword     st_size{0};
    };

    struct elf_rel
    {
      elf_addr  r_offset{0};
      elf_xword r_info{0};
    };

    struct elf_rela
    {
      elf_addr   r_offset{0};
      elf_xword  r_info{0};
      elf_sxword r_addend{0};
    };
  }
}

#endif
