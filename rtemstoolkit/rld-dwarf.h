/*
 * Copyright (c) 2018-2026, Chris Johns <chrisj@rtems.org>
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
 * @brief RTEMS Linker DWARF module provides access to DWARF debug information.
 */

#if !defined (_RLD_DWARF_H_)
#define _RLD_DWARF_H_

#include <cstdint>
#include <iostream>
#include <list>
#include <optional>
#include <string>
#include <vector>

#include <rld.h>
#include <rld-dwarf-types.h>
#include <elf_dwarf.h>

namespace rld
{
  namespace dwarf
  {
    /**
     * Forward declarations.
     */
    class sources;
    class debug_info_entry;
    class file;

    /**
     * Source location associated with a machine address.
     */
    class address
    {
    public:
      /**
       * Construct an address from a source file table and DWARF line entry.
       */
      address (const sources& source, const dwarf_line& line);

      /**
       * Copy an address binding it to a new source table.
       */
      address (const address& orig, const sources& source);

      /**
       * Copy an address overriding the machine address.
       */
      address (const address& orig, dwarf_address addr);

      /**
       * Copy constructor.
       */
      address (const address& orig);

      /**
       * Default constructor (invalid address).
       */
      address ();

      /**
       * Destructor.
       */
      ~address ();

      /**
       * Return true if the address has a valid source file and line number.
       */
      bool valid () const;

      /**
       * Return the machine address.
       */
      dwarf_address location () const;

      /**
       * Return the source file path.
       */
      std::string path () const;

      /**
       * Return the 1-based source line number.
       */
      int line () const;

      /**
       * Return true if this address marks the beginning of a statement.
       */
      bool is_a_begin_statement () const;

      /**
       * Return true if this address marks the beginning of a basic block.
       */
      bool is_in_a_block () const;

      /**
       * Return true if this address marks the end of a line sequence.
       */
      bool is_an_end_sequence () const;

      /**
       * Assignment operator.
       */
      address& operator = (const address& rhs);

      /**
       * Less-than comparison by machine address.
       */
      bool operator < (const address& rhs) const;

    private:
      dwarf_address  addr;            //< Machine address.
      sources const* source;          //< Source file table.
      dwarf_unsigned source_index;    //< Index in the source file table.
      dwarf_signed   source_line;     //< Source line number.
      bool           begin_statement; //< Statement boundary flag.
      bool           block;           //< Basic block boundary flag.
      bool           end_sequence;    //< End-of-sequence flag.
    };

    /**
     * Container of source-mapped addresses.
     */
    typedef std::vector < address > addresses;

    /**
     * A single DWARF address range entry.
     */
    class range
    {
    public:
      /**
       * Construct from a raw `dwarf_ranges` record.
       */
      range (const dwarf_ranges* range);

      /**
       * Copy constructor.
       */
      range (const range& orig);

      /**
       * Destructor.
       */
      ~range ();

      /**
       * Start address (or base address for `DW_RANGES_ADDRESS_SELECTION`).
       */
      dwarf_unsigned addr1 () const;

      /**
       * End address (exclusive).
       */
      dwarf_unsigned addr2 () const;

      /**
       * Range entry type.
       */
      dwarf_ranges_type type () const;

      /**
       * Return true if this is an empty range (`addr1 == addr2`).
       */
      bool empty () const;

      /**
       * Return true if this is the terminating `DW_RANGES_END` entry.
       */
      bool end () const;

      /**
       * Assignment operator.
       */
      range& operator = (const range& rhs);

      /**
       * Dump the range to an output stream.
       */
      void dump (std::ostream& out) const;

    private:
      const dwarf_ranges* range_; //< Pointer to underlying range record.
    };

    /**
     * Container of address ranges.
     */
    typedef std::vector < range > ranges;

    /**
     * Non-contiguous address range list loaded from `.debug_ranges`.
     */
    class address_ranges
    {
    public:
      /**
       * Construct an empty range list bound to a DWARF file.
       */
      address_ranges (file& debug);

      /**
       * Construct and load ranges from a DIE's `DW_AT_ranges` attribute.
       */
      address_ranges (debug_info_entry& die);

      /**
       * Construct and load ranges from a `.debug_ranges` offset.
       */
      address_ranges (file& debug, dwarf_offset offset);

      /**
       * Copy constructor.
       */
      address_ranges (const address_ranges& orig);

      /**
       * Destructor.
       */
      ~address_ranges ();

      /**
       * Load ranges from a DIE's `DW_AT_ranges` attribute.
       */
      bool load (debug_info_entry& die, bool error = true);

      /**
       * Load ranges from a `.debug_ranges` section offset.
       */
      bool load (dwarf_offset offset, bool error = true);

      /**
       * Get the loaded range entries.
       */
      const ranges& get () const;

      /**
       * Return true if no range entries were loaded.
       */
      bool empty () const;

      /**
       * Assignment operator.
       */
      address_ranges& operator = (const address_ranges& rhs);

      /**
       * Dump the range list to an output stream.
       */
      void dump (std::ostream& out) const;

    private:
      file&                     debug;            //< Owning DWARF file.
      dwarf_offset              offset;           //< Offset in `.debug_ranges`.
      std::vector<dwarf_ranges> dranges_storage_; //< Backing storage for range records.
      ranges                    ranges_;          //< Range wrapper objects.
    };

    /**
     * Line number table rows for a compilation unit DIE.
     */
    class line_addresses
    {
    public:
      /**
       * Parse the `.debug_line` program referenced by @p die.
       */
      line_addresses (file& debug, debug_info_entry& die);

      /**
       * Destructor.
       */
      ~line_addresses ();

      /**
       * Return the number of line table rows.
       */
      size_t count () const;

      /**
       * Index into the line table rows.
       */
      const dwarf_line& operator [] (const int index) const;

    private:
      std::vector<dwarf_line> lines_; //< Decoded line table rows.
    };

    /**
     * Source file table for a compilation unit (loaded lazily on first lookup).
     */
    class sources
    {
    public:
      /**
       * Construct a source file table for a CU or DIE offset.
       */
      sources (file& debug, dwarf_offset die_offset, bool is_cu_offset = false);

      /**
       * Copy constructor.
       */
      sources (const sources& orig);

      /**
       * Destructor.
       */
      ~sources ();

      /**
       * Look up the source file path for 1-based file index @p index.
       */
      std::string operator [] (const int index) const;

      /**
       * Release cached source file paths.
       */
      void dealloc ();

      /**
       * Move assignment operator.
       */
      sources& operator = (sources&& rhs);

      /**
       * Copy assignment operator.
       */
      sources& operator = (const sources& rhs);

    private:
      /**
       * Load the `.debug_line` file table on first access.
       */
      void ensure_loaded () const;

      file&                            debug;         //< Owning DWARF file.
      mutable std::vector<std::string> source_;       //< Cached source paths.
      dwarf_offset                     die_offset;    //< CU or DIE offset.
      bool                             is_cu_offset_; //< True if die_offset is a CU offset.
      mutable bool                     loaded_;       //< True once loaded.
    };

    /**
     * A DWARF variable (`DW_TAG_variable`).
     */
    class variable
    {
    public:
      /**
       * Construct a variable from its DIE.
       */
      variable (file& debug, debug_info_entry& die);

      /**
       * Copy constructor.
       */
      variable (const variable& orig);

      /**
       * Destructor.
       */
      ~variable ();

      /**
       * Variable name.
       */
      std::string name () const;

      /**
       * Return true if the variable has external linkage (`DW_AT_external`).
       */
      bool is_external () const;

      /**
       * Return true if the DIE is a non-defining declaration (`DW_AT_declaration`).
       */
      bool is_declaration () const;

      /**
       * Variable byte size.
       */
      size_t size () const;

      /**
       * Assignment operator.
       */
      variable& operator = (const variable& rhs);

      /**
       * Dump variable metadata to an output stream.
       */
      void dump (std::ostream& out) const;

    private:
      file&          debug;        //< Owning DWARF file.
      bool           external_;    //< External linkage flag.
      bool           declaration_; //< Declaration-only flag.
      std::string    name_;        //< Variable name.
      std::string    decl_file_;   //< Declaration file.
      dwarf_unsigned decl_line_;   //< Declaration line.
    };

    /**
     * Container of DWARF variables.
     */
    typedef std::vector < variable > variables;

    /**
     * A DWARF subprogram, entry point, or inlined subroutine.
     */
    class function
    {
    public:
      /**
       * DWARF inlining classification (`DW_AT_inline`).
       */
      enum inlined {
        inl_not_inlined = 0,
        inl_inline = 1,
        inl_declared_not_inlined = 2,
        inl_declared_inlined = 3
      };

      /**
       * Formal parameter name and resolved C/C++ type string.
       */
      struct parameter
      {
        std::string name; //< Parameter identifier (may be empty).
        std::string type; //< Resolved type name.
      };

      /**
       * Container of formal parameters.
       */
      typedef std::vector < parameter > parameters;

      /**
       * Construct a function from its DIE, resolving `DW_AT_abstract_origin`
       * and `DW_AT_specification` references when present.
       */
      function (file& debug, debug_info_entry& die);

      /**
       * Copy constructor.
       */
      function (const function& orig);

      /**
       * Move constructor.
       */
      function (function&& orig) noexcept;

      /**
       * Destructor.
       */
      ~function ();

      /**
       * Function name (demangled from `linkage_name` if `DW_AT_name` is absent).
       */
      std::string name () const;

      /**
       * Mangled linkage name (`DW_AT_linkage_name`).
       */
      std::string linkage_name () const;

      /**
       * Resolved return type name (defaults to `"void"`).
       */
      std::string return_type () const;

      /**
       * Formal parameter list (loaded lazily on demand).
       */
      const parameters& get_parameters () const;

      /**
       * Return true if the function accepts variadic arguments (`...`).
       */
      bool is_variadic () const;

      /**
       * Address ranges covered by this function.
       */
      const address_ranges& get_ranges () const;

      /**
       * Lowest machine code address of the function.
       */
      dwarf_unsigned pc_low () const;

      /**
       * Highest machine code address of the function.
       */
      dwarf_unsigned pc_high () const;

      /**
       * Return true if `DW_AT_entry_pc` is present.
       */
      bool has_entry_pc () const;

      /**
       * Return true if the function has concrete machine code bounds.
       */
      bool has_machine_code () const;

      /**
       * Return true if the function has external linkage (`DW_AT_external`).
       */
      bool is_external () const;

      /**
       * Return true if the DIE is a declaration (`DW_AT_declaration`).
       */
      bool is_declaration () const;

      /**
       * Return true if `DW_AT_inline` indicates an inlined function.
       */
      bool is_inlined () const;

      /**
       * Return the raw `DW_AT_inline` classification.
       */
      inlined get_inlined () const;

      /**
       * Call-site file for inlined subroutines (`DW_AT_call_file`).
       */
      std::string call_file () const;

      /**
       * Return true if @p addr falls within `[pc_low(), pc_high()]`.
       */
      bool inside (dwarf_address addr) const;

      /**
       * Total machine code size in bytes across all ranges.
       */
      size_t size () const;

      /**
       * Assignment operator.
       */
      function& operator = (const function& rhs);

      /**
       * Dump function metadata to an output stream.
       */
      void dump (std::ostream& out) const;

    private:
      /**
       * Lazily decode return type and formal parameters from `sig_die_offset_`.
       */
      void ensure_signature_loaded () const;

      file&               debug;            //< Owning DWARF file.
      bool                machine_code_;    //< True if concrete PC bounds exist.
      bool                external_;        //< External linkage flag.
      bool                declaration_;     //< Declaration-only flag.
      bool                prototyped_;      //< Prototyped flag.
      mutable bool        variadic_;        //< True if DW_TAG_unspecified_parameters exists.
      mutable bool        sig_loaded_;      //< True once signature DIE has been decoded.
      dwarf_offset        sig_die_offset_;  //< DIE offset holding type & parameter children.
      dwarf_unsigned      inline_;          //< DW_AT_inline value.
      dwarf_unsigned      entry_pc_;        //< DW_AT_entry_pc value.
      bool                has_entry_pc_;    //< True if entry_pc_ is valid.
      dwarf_unsigned      pc_low_;          //< Low PC address.
      dwarf_unsigned      pc_high_;         //< High PC address.
      address_ranges      ranges_;          //< Non-contiguous ranges.
      mutable std::string name_;            //< Function name.
      std::string         linkage_name_;    //< Mangled linkage name.
      mutable std::string return_type_;     //< Return type name.
      mutable parameters  parameters_;      //< Formal parameters.
      std::string         decl_file_;       //< Declaration file.
      dwarf_unsigned      decl_line_;       //< Declaration line.
      std::string         call_file_;       //< Inlined call file.
      dwarf_unsigned      call_line_;       //< Inlined call line.
    };

    /**
     * Container of DWARF functions.
     */
    typedef std::vector < function > functions;

    /**
     * Comparator for sorting @ref function objects by name, size, or address.
     */
    struct function_compare
    {
      enum sort_by
      {
        fc_by_name,
        fc_by_size,
        fc_by_address
      };

      const sort_by by;

      bool operator () (const function& a, const function& b) const;
      function_compare (sort_by by = fc_by_name);
    };

    /**
     * Wrapper around a DWARF Debug Information Entry (DIE).
     */
    class debug_info_entry
    {
    public:
      /**
       * Construct an empty DIE wrapper.
       */
      debug_info_entry (file& debug);

      /**
       * Construct a wrapper from a raw `dwarf_die` pointer.
       */
      debug_info_entry (file& debug, dwarf_die die);

      /**
       * Construct a wrapper by resolving a `.debug_info` section offset.
       */
      debug_info_entry (file& debug, dwarf_offset offset);

      /**
       * Copy constructor.
       */
      debug_info_entry (const debug_info_entry& orig);

      /**
       * Destructor.
       */
      ~debug_info_entry ();

      /**
       * Return true if the DIE pointer and offset are valid.
       */
      bool valid (bool fatal = true) const;

      /**
       * Return the underlying raw `dwarf_die` pointer.
       */
      dwarf_die get () const;

      /**
       * Implicit conversion to raw `dwarf_die`.
       */
      operator dwarf_die () const { return die; }

      /**
       * Copy assignment operator.
       */
      debug_info_entry& operator = (const debug_info_entry& rhs);

      /**
       * Rebind this wrapper to a new `.debug_info` offset.
       */
      debug_info_entry& operator = (dwarf_offset offset);

      /**
       * Equality comparison against another wrapper.
       */
      bool operator == (const debug_info_entry& rhs) const;

      /**
       * Equality comparison against a raw `dwarf_die`.
       */
      bool operator == (const dwarf_die rhs) const;

      /**
       * Return the DWARF tag (`DW_TAG_*`).
       */
      dwarf_tag tag ();

      /**
       * Return the `.debug_info` offset of this DIE.
       */
      dwarf_offset offset ();

      /**
       * Read `DW_AT_low_pc`.
       */
      bool get_lowpc (dwarf_address& addr, bool error = false) const;

      /**
       * Read `DW_AT_high_pc`, setting @p is_address if encoded as an address
       * rather than an offset from `low_pc`.
       */
      bool get_highpc (dwarf_address& addr,
                       bool&          is_address,
                       bool           error = false) const;

      /**
       * Look up raw attribute @p attr on this DIE.
       */
      bool attribute (dwarf_attr       attr,
                      dwarf_attribute& value,
                      bool             error = true) const;

      /**
       * Look up boolean attribute @p attr on this DIE.
       */
      bool attribute (dwarf_attr  attr,
                      dwarf_bool& value,
                      bool        error = true) const;

      /**
       * Look up unsigned integer attribute @p attr on this DIE.
       */
      bool attribute (dwarf_attr      attr,
                      dwarf_unsigned& value,
                      bool            error = true) const;

      /**
       * Look up string attribute @p attr on this DIE.
       */
      bool attribute (dwarf_attr   attr,
                      std::string& value,
                      bool         error = true) const;

      /**
       * Recursively reconstruct a C/C++ type name for this DIE (chasing
       * pointers, const/volatile/restrict qualifiers, typedefs, structs, etc.).
       */
      std::string type_name (int depth = 0) const;

      /**
       * Decode `.debug_line` rows referenced by `DW_AT_stmt_list`.
       */
      bool source_lines (std::vector<dwarf_line>& lines) const;

      /**
       * Decode `.debug_line` source file paths referenced by `DW_AT_stmt_list`.
       */
      void source_files (std::vector<std::string>& sources) const;

      /**
       * Decode `.debug_ranges` entries referenced by `DW_AT_ranges`.
       */
      bool ranges (std::vector<dwarf_ranges>& ranges) const;

      /**
       * Set @p child_die to the first child of this DIE in O(1) time.
       */
      bool get_child (debug_info_entry& child_die);

      /**
       * Return true if this DIE has at least one child.
       */
      bool has_child () const;

      /**
       * Set @p sibling_die to the next sibling of this DIE in O(1) time.
       */
      bool get_sibling (debug_info_entry& sibling_die);

      /**
       * Return true if this DIE has a next sibling.
       */
      bool has_sibling () const;

      /**
       * Return the owning DWARF @ref file.
       */
      file& get_debug () const;

      /**
       * Reset the internal DIE pointer.
       */
      void dealloc ();

      /**
       * Dump a single-line summary of this DIE.
       */
      void dump (std::ostream& out,
                 std::string   prefix,
                 bool          newline = true);

    private:
      /**
       * Resolve `die` and `tag_` from `offset_`.
       */
      void update ();

      file&        debug;   //< Owning DWARF file.
      dwarf_die    die;     //< Raw DIE pointer.
      dwarf_tag    tag_;    //< Cached DWARF tag.
      dwarf_offset offset_; //< Offset in `.debug_info`.
    };

    /**
     * Recursively dump the children of @p die.
     */
    void die_dump_children (debug_info_entry& die,
                            std::ostream&     out,
                            std::string       prefix,
                            int               depth = -1,
                            int               nesting = 0);

    /**
     * Recursively dump @p die and its siblings/children.
     */
    void die_dump (debug_info_entry& die,
                   std::ostream&     out,
                   std::string       prefix,
                   int               depth = -1,
                   int               nesting = 0);

    /**
     * A DWARF compilation unit (`DW_TAG_compile_unit`).
     */
    class compilation_unit
    {
    public:
      /**
       * Construct a compilation unit from its root DIE and unit offset.
       */
      compilation_unit (file&             debug,
                        debug_info_entry& die,
                        dwarf_unsigned    offset);

      /**
       * Construct a compilation unit lazily from its `.debug_info` unit offset.
       */
      compilation_unit (file&        debug,
                        dwarf_offset cu_offset);

      /**
       * Copy constructor.
       */
      compilation_unit (const compilation_unit& orig);

      /**
       * Destructor.
       */
      ~compilation_unit ();

      /**
       * Load types in this compilation unit.
       */
      void load_types ();

      /**
       * Load variables in this compilation unit.
       */
      void load_variables ();

      /**
       * Load subprograms and inlined subroutines in this compilation unit.
       */
      void load_functions ();

      /**
       * Compilation unit source file name (`DW_AT_name`).
       */
      std::string name () const;

      /**
       * Compiler producer string (`DW_AT_producer`).
       */
      std::string producer () const;

      /**
       * Lowest PC address covered by this compilation unit.
       */
      unsigned int pc_low () const;

      /**
       * Highest PC address covered by this compilation unit.
       */
      unsigned int pc_high () const;

      /**
       * Sorted source-mapped line addresses for this compilation unit.
       */
      const addresses& get_addresses () const;

      /**
       * Resolve machine address @p addr to a source file and line.
       */
      bool get_source (const dwarf_address addr,
                       address&            addr_line);

      /**
       * Return all functions in this compilation unit (loaded on demand).
       */
      functions& get_functions ();

      /**
       * Return true if @p addr lies within `[pc_low(), pc_high())`.
       */
      bool inside (dwarf_unsigned addr) const;

      /**
       * Assignment operator.
       */
      compilation_unit& operator = (const compilation_unit& rhs);

      /**
       * Dump the DIE tree of this compilation unit.
       */
      void dump_die (std::ostream&     out,
                     const std::string prefix = " ",
                     int               depth = -1);

    private:
      /**
       * Return the root `DW_TAG_compile_unit` DIE.
       */
      debug_info_entry root_die () const;

      /**
       * Lazily load CU attributes and PC bounds.
       */
      void ensure_cu_loaded () const;

      /**
       * Lazily decode the `.debug_line` table for this CU.
       */
      void ensure_lines_loaded () const;

      /**
       * Recursively collect variable DIEs.
       */
      void load_variables (debug_info_entry& die);

      /**
       * Recursively collect function DIEs.
       */
      void load_functions (debug_info_entry& die);

      file&                  debug;             //< Owning DWARF file.
      dwarf_unsigned         offset_;           //< CU header offset in `.debug_info`.
      mutable bool           cu_loaded_;        //< True once CU attributes are loaded.
      mutable bool           lines_loaded_;     //< True once line table is decoded.
      bool                   functions_loaded_; //< True once functions are loaded.
      bool                   variables_loaded_; //< True once variables are loaded.
      mutable std::string    name_;             //< CU name.
      mutable std::string    producer_;         //< Compiler producer string.
      mutable dwarf_unsigned pc_low_;           //< Low PC bound.
      mutable dwarf_unsigned pc_high_;          //< High PC bound.
      mutable address_ranges ranges_;           //< CU address ranges.
      mutable dwarf_offset   die_offset;        //< Root DIE offset.
      mutable sources        source_;           //< Source file table.
      mutable addresses      addr_lines_;       //< Sorted line addresses.
      functions              functions_;        //< Loaded functions.
    };

    /**
     * Container of compilation units.
     */
    typedef std::list < compilation_unit > compilation_units;

    /**
     * Source file and compiler flags extracted from `DW_AT_producer`.
     */
    struct source_flags
    {
      std::string  source; //< Source file path.
      rld::strings flags;  //< Compiler flags.
      source_flags (const std::string& source);
    };

    /**
     * Container of @ref source_flags records.
     */
    typedef std::vector < source_flags > sources_flags;

    /**
     * Comparator for sorting @ref source_flags by full path or basename.
     */
    struct source_flags_compare
    {
      const bool by_basename;
      bool operator () (const source_flags& a, const source_flags& b) const;
      source_flags_compare (bool by_basename = true);
    };

    /**
     * Compiler producer string and the source files built with it.
     */
    struct producer_source
    {
      std::string   producer; //< Compiler producer banner.
      sources_flags sources;  //< Sources built with this producer.
      producer_source (const std::string& producer);
      producer_source ();
    };

    /**
     * Container of @ref producer_source records.
     */
    typedef std::list < producer_source > producer_sources;

    /**
     * DWARF debug session bound to a read-only `rld::elf::file`.
     */
    class file
    {
    public:
      /**
       * Cached compilation unit header, flat DIE array, and O(1) child/sibling
       * navigation tables.
       */
      struct cu_index_entry
      {
        rtems::binfmt::dwarf_cu               header;          //< CU header.
        std::vector<rtems::binfmt::dwarf_die> dies;            //< Flat depth-first DIEs.
        std::vector<int32_t>                  child_indices;   //< First-child index per DIE.
        std::vector<int32_t>                  sibling_indices; //< Next-sibling index per DIE.
        bool                                  dies_loaded{false}; //< True once DIEs are parsed.
      };

      /**
       * Construct an uninitialised DWARF file.
       */
      file ();

      /**
       * Destruct the DWARF file and end any active session.
       */
      ~file ();

      /**
       * Begin a DWARF debug session on an open read-only @p elf file.
       */
      void begin (rld::elf::file& elf);

      /**
       * End the DWARF debug session and release cached DIEs.
       */
      void end ();

      /**
       * Parse compilation unit headers and populate the compilation unit list.
       */
      void load_debug ();

      /**
       * Load types across all compilation units.
       */
      void load_types ();

      /**
       * Load functions across all compilation units.
       */
      void load_functions ();

      /**
       * Load variables across all compilation units.
       */
      void load_variables ();

      /**
       * Resolve machine address @p address to a source file and line number.
       */
      bool get_source (const unsigned int address,
                       std::string&       source_file,
                       int&               source_line);

      /**
       * Collect compiler producer strings and source files across all CUs.
       */
      void get_producer_sources (producer_sources& producers);

      /**
       * Look up a global variable by name.
       */
      variable& get_variable (std::string& name);

      /**
       * Return true if a function with @p name exists.
       */
      bool function_valid (std::string& name);

      /**
       * Look up a function by name.
       */
      function& get_function (std::string& name);

      /**
       * Look up the function enclosing machine address @p address.
       */
      bool get_function (const unsigned int address,
                         std::string&       name);

      /**
       * Return the underlying `rtems::binfmt::dwarf_context` pointer.
       */
      dwarf get_debug ();

      /**
       * Return the list of compilation units.
       */
      compilation_units& get_cus ();

      /**
       * Implicit conversion to `dwarf` context pointer.
       */
      operator dwarf () { return get_debug (); }

      /**
       * Return the underlying ELF file name.
       */
      const std::string& name () const;

      /**
       * Dump DWARF debug info to @p out.
       */
      void dump (std::ostream&     out,
                 const std::string prefix = " ",
                 int               depth = -1);

      /**
       * Dump readelf-style `.debug_info` and/or `.debug_line` traces.
       */
      void dump_trace (std::ostream& out,
                       bool          info = true,
                       bool          lines = true) const;

      /**
       * Return the indexed compilation unit entries.
       */
      const std::vector<cu_index_entry>& cu_entries () const { return cu_entries_; }

      /**
       * Find the root DIE for the compilation unit at @p cu_offset.
       */
      const rtems::binfmt::dwarf_die* find_cu_root_die (dwarf_offset cu_offset) const;

      /**
       * Binary-search a DIE by its `.debug_info` offset.
       */
      const rtems::binfmt::dwarf_die* find_die (dwarf_offset offset) const;

      /**
       * Return the first child DIE of @p parent in O(1) time.
       */
      const rtems::binfmt::dwarf_die* find_child_die (const rtems::binfmt::dwarf_die* parent) const;

      /**
       * Return the next sibling DIE of @p current in O(1) time.
       */
      const rtems::binfmt::dwarf_die* find_sibling_die (const rtems::binfmt::dwarf_die* current) const;

      /**
       * Binary-search the compilation unit containing `.debug_info` offset @p offset.
       */
      const cu_index_entry* find_cu_for_die (dwarf_offset offset) const;

    private:
      /**
       * Verify that `begin()` has been called.
       */
      void check (const char* where) const;

      /**
       * Validate DWARF CU headers (version, address size, lengths).
       */
      void validate_format () const;

      /**
       * Parse compilation unit headers on demand.
       */
      void ensure_cu_headers () const;

      /**
       * Parse DIEs and build O(1) child/sibling index tables for @p entry on demand.
       */
      const cu_index_entry* ensure_cu_dies (const cu_index_entry& entry) const;

      std::optional<rtems::binfmt::dwarf_context> ctx_;               //< DWARF section context.
      mutable std::vector<cu_index_entry>         cu_entries_;        //< Indexed CUs.
      mutable bool                                cu_headers_loaded_{false}; //< True once CU headers parsed.
      bool                                        functions_loaded_{false};  //< True once functions loaded.
      bool                                        variables_loaded_{false};  //< True once variables loaded.
      rld::elf::file*                             elf_;               //< Associated ELF file.
      compilation_units                           cus;                //< Compilation units.
    };
  }
}

#endif
