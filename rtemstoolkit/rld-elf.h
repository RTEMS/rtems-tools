/*
 * Copyright (c) 2011-2026, Chris Johns <chrisj@rtems.org>
 *
 * Permission to use, copy, modify, and/or distribute this software for any
 * purpose with or without fee is hereby granted, provided that the above
 * copyright notice and this permission notice appear in all copies.
 *
 * THE SOFTWARE IS PROVIDED "AS IS" AND THE AUTHOR DISCLAIMS ALL WARRANTIES
 * WITH REGARD TO THIS SOFTWARE INCLUDING ALL IMPLIED WARRANTIES OF
 * MERCHANTABILITY AND FITNESS. IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR
 * ANY SPECIAL, DIRECT, INDIRECT, OR CONSEQUENTIAL DAMAGES OR ANY DAMAGES
 * WHATSOEVER RESULTING FROM LOSS OF USE, DATA OR PROFITS, WHETHER IN AN
 * ACTION OF CONTRACT, NEGLIGENCE OR OTHER TORTIOUS ACTION, ARISING OUT OF
 * OR IN CONNECTION WITH THE USE OR PERFORMANCE OF THIS SOFTWARE.
 */
/**
 * @file
 *
 * @ingroup rtems-ld
 *
 * @brief RTEMS Linker ELF file manages access to ELF files.
 */

#if !defined (_RLD_ELF_H_)
#define _RLD_ELF_H_

#include <cstddef>
#include <list>
#include <map>
#include <optional>
#include <ostream>
#include <set>
#include <span>
#include <string>
#include <vector>

#include <rld.h>
#include <rld-elf-types.h>
#include <elf_dwarf.h>

namespace rld
{
  namespace elf
  {
    /**
     * Forward declarations.
     */
    class file;

    /**
     * Relocation record.
     */
    class relocation
    {
    public:
      /**
       * Construct a relocation record with a symbol.
       */
      relocation (const symbols::symbol& sym,
                  elf_addr               offset,
                  elf_xword              info,
                  elf_sxword             addend = 0);

      /**
       * Default constructor.
       */
      relocation ();

      /**
       * The offset in the section the relocation applies to.
       */
      elf_addr offset () const;

      /**
       * The relocation type.
       */
      uint32_t type () const;

      /**
       * The relocation info field.
       */
      elf_xword info () const;

      /**
       * The relocation addend value.
       */
      elf_sxword addend () const;

      /**
       * The symbol this relocation refers to.
       */
      const symbols::symbol& symbol () const;

    private:
      const symbols::symbol* sym;     //< The symbol the relocation refers to.
      elf_addr               offset_; //< The section offset.
      elf_xword              info_;   //< The ELF info field.
      elf_sxword             addend_; //< The constant addend.
    };

    /**
     * Container of relocations.
     */
    typedef std::vector < relocation > relocations;

    /**
     * An ELF section.
     */
    class section
    {
    public:
      /**
       * Construct a writable section in an ELF file.
       */
      section (file&              file_,
               int                index_,
               const std::string& name,
               elf_word           type,
               elf_xword          alignment,
               elf_xword          flags,
               elf_addr           addr,
               elf_off            offset,
               elf_xword          size,
               elf_word           link = 0,
               elf_word           info = 0,
               elf_xword          entry_size = 0);

      /**
       * Construct a section from an existing ELF file by index.
       */
      section (file& file_, int index);

      /**
       * Default constructor.
       */
      section ();

      /**
       * Add data to a writable section.
       */
      void add_data (elf_type  type,
                     elf_xword alignment,
                     elf_xword size,
                     void*     buffer = 0,
                     elf_off   offset = 0);

      /**
       * The section index.
       */
      int index () const;

      /**
       * The section name.
       */
      const std::string& name () const;

      /**
       * The section data descriptor.
       */
      elf_data* data ();

      /**
       * The section type (`sh_type`).
       */
      elf_word type () const;

      /**
       * The section flags (`sh_flags`).
       */
      elf_xword flags () const;

      /**
       * The section virtual address (`sh_addr`).
       */
      elf_addr address () const;

      /**
       * The section address alignment (`sh_addralign`).
       */
      elf_xword alignment () const;

      /**
       * The section file offset (`sh_offset`).
       */
      elf_off offset () const;

      /**
       * The section link (`sh_link`).
       */
      elf_word link () const;

      /**
       * The section info (`sh_info`).
       */
      elf_word info () const;

      /**
       * The section size in bytes (`sh_size`).
       */
      elf_xword size () const;

      /**
       * The section entry size (`sh_entsize`).
       */
      elf_xword entry_size () const;

      /**
       * Number of fixed-size entries in the section.
       */
      int entries () const;

      /**
       * Return true if the section's relocations include explicit addends (RELA).
       */
      bool get_reloc_type () const;

      /**
       * Set the section name string table index.
       */
      void set_name (unsigned int index);

      /**
       * Set whether the section's relocations are RELA (true) or REL (false).
       */
      void set_reloc_type (bool rela);

      /**
       * Add a relocation record to this section.
       */
      void add (const relocation& reloc);

      /**
       * Get the relocations attached to this section.
       */
      const relocations& get_relocations () const;

    private:
      /**
       * Verify the section has been initialised.
       */
      void check (const char* where) const;

      /**
       * Verify the owning file is writable.
       */
      void check_writable (const char* where) const;

      file*                 file_;      //< Owning ELF file.
      int                   index_;     //< Section index.
      std::string           name_;      //< Section name.
      elf_shdr              shdr;       //< ELF section header.
      elf_data              data_;      //< Section data descriptor.
      std::vector<uint8_t>  owned_buf_; //< Owned buffer for writable sections.
      bool                  rela;       //< True if relocations are SHT_RELA.
      relocations           relocs;     //< Relocations targeting this section.
    };

    /**
     * List of pointers to ELF sections.
     */
    typedef std::list < section* > sections;

    /**
     * Table of sections keyed by section name.
     */
    typedef std::map < std::string, section > section_table;

    /**
     * An ELF program header.
     */
    class program_header
    {
    public:
      /**
       * Construct an empty program header.
       */
      program_header ();

      /**
       * Destruct the program header.
       */
      ~program_header ();

      /**
       * Set the program header fields.
       */
      void set (elf_word type,
                elf_word flags,
                elf_off offset,
                elf_xword filesz,
                elf_xword memsz,
                elf_xword align,
                elf_addr vaddr,
                elf_addr paddr = 0);

    private:
      elf_phdr phdr; //< ELF program header structure.
    };

    /**
     * Container of program headers.
     */
    typedef std::list < program_header > program_headers;

    /**
     * An ELF file (standalone relocatable/executable object or AR archive).
     */
    class file
    {
    public:
      /**
       * Construct an uninitialised ELF file.
       */
      file ();

      /**
       * Destruct the ELF file, closing any open resources.
       */
      ~file ();

      /**
       * Open an ELF file by path.
       *
       * @param name The file path.
       * @param writable True to open for writing.
       */
      void open (const std::string& name, bool writable = false);

      /**
       * Begin an ELF session using an existing open file descriptor.
       *
       * @param name Display name for diagnostics.
       * @param fd Open file descriptor.
       * @param writable True if writable.
       */
      void begin (const std::string& name, int fd, const bool writable = false);

      /**
       * Begin an ELF session for a member inside an open archive.
       *
       * @param name Display name for diagnostics.
       * @param archive Parent archive file.
       * @param offset Byte offset of the member within the archive.
       * @param member_size Byte size of the archive member (0 reads to EOF).
       */
      void begin (const std::string& name, file& archive, off_t offset, size_t member_size = 0);

      /**
       * Begin a read-only ELF session over an existing memory span.
       *
       * @param name Display name for diagnostics.
       * @param view Zero-copy byte span covering the ELF or archive image.
       */
      void begin (const std::string& name, std::span<const std::byte> view);

      /**
       * End the ELF session and release resources.
       */
      void end ();

      /**
       * Write a writable ELF file to disk.
       */
      void write ();

      /**
       * Load the ELF header fields.
       */
      void load_header ();

      /**
       * Return the ELF machine architecture (`e_machine`).
       */
      unsigned int machinetype () const;

      /**
       * Return the ELF file type (`e_type`).
       */
      unsigned int type () const;

      /**
       * Return the ELF class (`ELFCLASS32` or `ELFCLASS64`).
       */
      unsigned int object_class () const;

      /**
       * Return the ELF data encoding (`ELFDATA2LSB` or `ELFDATA2MSB`).
       */
      unsigned int data_type () const;

      /**
       * Return true if the file is an AR archive.
       */
      bool is_archive () const;

      /**
       * Return true if the ELF file is an executable or shared object.
       */
      bool is_executable () const;

      /**
       * Return true if the ELF file is a relocatable object (`ET_REL`).
       */
      bool is_relocatable () const;

      /**
       * Return the number of sections in the ELF file.
       */
      int section_count () const;

      /**
       * Load all section headers into the internal section table.
       */
      void load_sections ();

      /**
       * Get pointers to all sections matching @p type (or all sections if 0).
       */
      void get_sections (sections& filtered_secs, unsigned int type);

      /**
       * Get a section by section header index.
       */
      section& get_section (int index);

      /**
       * Return the section header string table index (`e_shstrndx`).
       */
      int strings_section () const;

      /**
       * Extract a NUL-terminated string from section @p section at @p offset.
       */
      std::string get_string (int section, size_t offset);

      /**
       * Extract a NUL-terminated string from the section header string table.
       */
      std::string get_string (size_t offset);

      /**
       * Load the symbol table from `SHT_SYMTAB`.
       */
      void load_symbols ();

      /**
       * Filter loaded symbols by resolution state and binding.
       */
      void get_symbols (rld::symbols::pointers& filtered_syms,
                        bool                    unresolved = false,
                        bool                    local = false,
                        bool                    weak = true,
                        bool                    global = true);

      /**
       * Get a symbol by its symbol table index.
       */
      const symbols::symbol& get_symbol (const int index) const;

      /**
       * Load all `SHT_REL` and `SHT_RELA` relocation sections.
       */
      void load_relocations ();

      /**
       * Clear all loaded relocations from sections.
       */
      void clear_relocations ();

      /**
       * Initialise the ELF header for a writable ELF file.
       */
      void set_header (elf_half      type,
                       int           class_,
                       elf_half      machinetype,
                       unsigned char datatype);

      /**
       * Add a section to a writable ELF file.
       */
      void add (section& sec);

      /**
       * Add a program header to a writable ELF file.
       */
      void add (program_header& phdr);

      /**
       * Access the underlying zero-copy `rtems::binfmt::elf_image`.
       */
      const rtems::binfmt::elf_image& native_image () const;

      /**
       * Return true if a parsed `elf_image` is currently loaded.
       */
      bool has_native_image () const { return image_.has_value (); }

      /**
       * Return the raw byte span backing the image or archive.
       */
      std::span<const std::byte> raw_view () const { return image_view_; }

      /**
       * Dump a readelf-style trace of the ELF header, sections, and symbols.
       */
      void dump_trace (std::ostream& out,
                       bool          header = true,
                       bool          sections = true,
                       bool          symbols = true) const;

      /**
       * Return the file name.
       */
      const std::string& name () const;

      /**
       * Return true if the file was opened writable.
       */
      bool is_writable () const;

      /**
       * Increment the external reference count on this ELF file.
       */
      void reference_obtain ();

      /**
       * Decrement the external reference count on this ELF file.
       */
      void reference_release ();

      /**
       * Return the pointer size in bytes for the ELF class (4 or 8).
       */
      size_t machine_size () const;

      /**
       * Return true if the ELF file is little-endian.
       */
      bool is_little_endian () const;

    private:
      /**
       * Internal helper to begin an ELF or archive session from a file descriptor.
       */
      void begin (const std::string& name,
                  int                fd,
                  const bool         writable,
                  file*              archive,
                  off_t              offset,
                  size_t             member_size);

      /**
       * Parse `image_view_` as either an AR archive or an `elf_image`.
       */
      void parse_read_only_view ();

      /**
       * Verify the file has an active backing image or descriptor.
       */
      void check (const char* where) const;

      /**
       * Verify the file is writable.
       */
      void check_writable (const char* where) const;

      /**
       * Verify the ELF header has been loaded.
       */
      void check_ehdr (const char* where) const;

      /**
       * Verify the ELF program header has been loaded.
       */
      void check_phdr (const char* where) const;

      /**
       * Collect symbol indices referenced by any relocation entry.
       */
      void get_relocation_symbols (std::set<int>& indices);

      /**
       * Throw a formatted `rld::error`.
       */
      void error (const char* where) const;

      int                                     fd_;          //< File descriptor (-1 if view-backed).
      bool                                    owned_fd_;    //< True if fd_ should be closed on end().
      int                                     refs;         //< Active reference count.
      std::string                             name_;        //< File or member name.
      bool                                    archive;      //< True if this file is an AR archive.
      bool                                    writable;     //< True if opened writable.
      std::vector<std::byte>                  raw_buffer_;  //< Owned buffer read from fd_.
      std::span<const std::byte>              image_view_;  //< Active byte span of file/member.
      std::optional<rtems::binfmt::elf_image> image_;       //< Parsed zero-copy ELF image.
      unsigned int                            oclass;       //< ELF class (32/64).
      elf_ehdr*                               ehdr;         //< ELF header.
      elf_phdr*                               phdr;         //< ELF program header.
      section_table                           secs;         //< Loaded sections keyed by name.
      program_headers                         phdrs;        //< Program headers.
      rld::symbols::bucket                    symbols;      //< Loaded symbols.
    };

    /**
     * Return the RTEMS architecture name for an ELF machine type.
     */
    const std::string machine_type (unsigned int machinetype);

    /**
     * Return the RTEMS architecture name detected from checked object files.
     */
    const std::string machine_type ();

    /**
     * Return the ELF class detected from checked object files.
     */
    unsigned int object_class ();

    /**
     * Return the ELF machine type detected from checked object files.
     */
    unsigned int object_machine_type ();

    /**
     * Return the ELF data encoding detected from checked object files.
     */
    unsigned int object_datatype ();

    /**
     * Validate that an ELF file's machine, class, and endianness match
     * previously checked files.
     */
    void check_file (const file& file);
  }
}

#endif
