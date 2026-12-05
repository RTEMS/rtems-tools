/*
 * Copyright (c) 2018-2026, Chris Johns <chrisj@rtems.org>
 *
 * Permission to use, copy, modify, and/or distribute this software for any
 * purpose with or without fee is hereby granted, provided that the above
 * copyright notice and this permission notice appear in all copies.
 */

#include <algorithm>
#include <iomanip>
#include <iostream>
#include <sstream>

#include <rld.h>
#include <rld-path.h>
#include <rld-dwarf.h>
#include <rld-elf.h>
#include <rld-symbols.h>

namespace rld
{
  namespace dwarf
  {
    address::address (const sources& source, const dwarf_line& line)
      : addr (line.address),
        source (&source),
        source_index (line.file_index),
        source_line (static_cast<dwarf_signed> (line.line)),
        begin_statement (line.is_stmt),
        block (line.basic_block),
        end_sequence (line.end_sequence)
    {
    }

    address::address (const address& orig, const sources& source)
      : addr (orig.addr),
        source (&source),
        source_index (orig.source_index),
        source_line (orig.source_line),
        begin_statement (orig.begin_statement),
        block (orig.block),
        end_sequence (orig.end_sequence)
    {
    }

    address::address (const address& orig, dwarf_address addr)
      : addr (addr),
        source (orig.source),
        source_index (orig.source_index),
        source_line (orig.source_line),
        begin_statement (orig.begin_statement),
        block (orig.block),
        end_sequence (orig.end_sequence)
    {
    }

    address::address (const address& orig)
      : addr (orig.addr),
        source (orig.source),
        source_index (orig.source_index),
        source_line (orig.source_line),
        begin_statement (orig.begin_statement),
        block (orig.block),
        end_sequence (orig.end_sequence)
    {
    }

    address::address ()
      : addr (0),
        source (nullptr),
        source_index (0),
        source_line (-1),
        begin_statement (false),
        block (false),
        end_sequence (false)
    {
    }

    address::~address ()
    {
      source = nullptr;
      source_line = -1;
    }

    bool address::valid () const { return source != nullptr && source_line > 0; }
    dwarf_address address::location () const { return addr; }

    std::string
    address::path () const
    {
      if (source == nullptr)
        throw rld::error ("invalid source pointer", "dwarf:address:path");
      return (*source)[static_cast<int> (source_index)];
    }

    int address::line () const { return static_cast<int> (source_line); }
    bool address::is_a_begin_statement () const { return begin_statement; }
    bool address::is_in_a_block () const { return block; }
    bool address::is_an_end_sequence () const { return end_sequence; }

    address&
    address::operator = (const address& rhs)
    {
      if (this != &rhs)
      {
        addr = rhs.addr;
        source = rhs.source;
        source_index = rhs.source_index;
        source_line = rhs.source_line;
        begin_statement = rhs.begin_statement;
        block = rhs.block;
        end_sequence = rhs.end_sequence;
      }
      return *this;
    }

    bool address::operator < (const address& rhs) const { return addr < rhs.addr; }

    range::range (const dwarf_ranges* range) : range_ (range) {}
    range::range (const range& orig) : range_ (orig.range_) {}
    range::~range () {}

    dwarf_unsigned
    range::addr1 () const
    {
      if (range_ == nullptr)
        throw rld::error ("No valid range", "rld:dwarf:range:addr1");
      return range_->dwr_addr1;
    }

    dwarf_unsigned
    range::addr2 () const
    {
      if (range_ == nullptr)
        throw rld::error ("No valid range", "rld:dwarf:range:addr2");
      return range_->dwr_addr2;
    }

    dwarf_ranges_type
    range::type () const
    {
      if (range_ == nullptr)
        throw rld::error ("No valid range", "rld:dwarf:range:type");
      return range_->dwr_type;
    }

    bool range::empty () const { return type () == DW_RANGES_ENTRY && addr1 () == addr2 (); }
    bool range::end () const { return type () == DW_RANGES_END; }

    range&
    range::operator = (const range& rhs)
    {
      if (this != &rhs)
        range_ = rhs.range_;
      return *this;
    }

    void
    range::dump (std::ostream& out) const
    {
      dwarf_ranges_type type_ = type ();
      const char*       type_s = "invalid";
      const char*       type_labels[] = { "BOUNDED", "BASE", "END" };
      if (type_ <= DW_RANGES_END)
        type_s = type_labels[type_];
      out << type_s << '-'
          << std::hex << std::setfill ('0')
          << "0x" << std::setw (8) << addr1 ()
          << ":0x" << std::setw (8) << addr2 ()
          << std::dec << std::setfill (' ');
    }

    address_ranges::address_ranges (file& debug)
      : debug (debug),
        offset (0)
    {
    }

    address_ranges::address_ranges (debug_info_entry& die)
      : debug (die.get_debug ()),
        offset (0)
    {
      load (die, false);
    }

    address_ranges::address_ranges (file& debug, dwarf_offset offset)
      : debug (debug),
        offset (offset)
    {
      load (offset, false);
    }

    address_ranges::address_ranges (const address_ranges& orig)
      : debug (orig.debug),
        offset (orig.offset)
    {
      if (orig.offset != 0)
        load (orig.offset, false);
    }

    address_ranges::~address_ranges ()
    {
      dranges_storage_.clear ();
      ranges_.clear ();
    }

    bool
    address_ranges::load (debug_info_entry& die, bool error)
    {
      dwarf_unsigned ranges_off = 0;
      if (!die.attribute (DW_AT_ranges, ranges_off, error))
        return false;
      return load (ranges_off, error);
    }

    bool
    address_ranges::load (dwarf_offset offset_, bool error)
    {
      dranges_storage_.clear ();
      ranges_.clear ();
      offset = offset_;

      if (offset_ == 0 || debug.get_debug () == nullptr)
        return false;

      const auto* ctx = debug.get_debug ();
      auto sec = ctx->debug_ranges ();
      if (sec.empty ())
      {
        if (error)
          throw rld::error ("No .debug_ranges section", "rld:dwarf:address_ranges:load");
        return false;
      }

      rtems::binfmt::cursor cur (sec, ctx->is_little_endian ());
      if (!cur.seek (static_cast<size_t> (offset_)))
        return false;

      uint8_t addr_sz = 4;
      if (!debug.cu_entries ().empty ())
        addr_sz = debug.cu_entries ()[0].header.address_size;

      const uint64_t base_sel = (addr_sz == 8) ? ~0ULL : 0xFFFFFFFFULL;

      while (!cur.eof ())
      {
        uint64_t a1 = (addr_sz == 8) ? cur.read_int<uint64_t> ().value_or (0)
                                     : cur.read_int<uint32_t> ().value_or (0);
        uint64_t a2 = (addr_sz == 8) ? cur.read_int<uint64_t> ().value_or (0)
                                     : cur.read_int<uint32_t> ().value_or (0);

        dwarf_ranges r{};
        r.dwr_addr1 = a1;
        r.dwr_addr2 = a2;
        if (a1 == 0 && a2 == 0)
        {
          r.dwr_type = DW_RANGES_END;
          dranges_storage_.push_back (r);
          break;
        }
        else if (a1 == base_sel)
        {
          r.dwr_type = DW_RANGES_ADDRESS_SELECTION;
        }
        else
        {
          r.dwr_type = DW_RANGES_ENTRY;
        }
        dranges_storage_.push_back (r);
      }

      ranges_.reserve (dranges_storage_.size ());
      for (const auto& r : dranges_storage_)
        ranges_.push_back (range (&r));

      return !ranges_.empty ();
    }

    const ranges& address_ranges::get () const { return ranges_; }
    bool address_ranges::empty () const { return ranges_.empty (); }

    address_ranges&
    address_ranges::operator = (const address_ranges& rhs)
    {
      if (this != &rhs)
      {
        if (rhs.offset != 0)
          load (rhs.offset, false);
        else
        {
          offset = 0;
          dranges_storage_.clear ();
          ranges_.clear ();
        }
      }
      return *this;
    }

    void
    address_ranges::dump (std::ostream& out) const
    {
      bool first = true;
      out << '[';
      for (const auto& r : ranges_)
      {
        if (!first)
          out << ',';
        r.dump (out);
        first = false;
      }
      out << ']';
    }

    line_addresses::line_addresses (file& debug, debug_info_entry& die)
    {
      (void) debug;
      die.source_lines (lines_);
    }

    line_addresses::~line_addresses () { lines_.clear (); }
    size_t line_addresses::count () const { return lines_.size (); }

    const dwarf_line&
    line_addresses::operator [] (const int index) const
    {
      if (index < 0 || static_cast<size_t> (index) >= lines_.size ())
        throw rld::error ("index out of range", "line_addresses:indexing");
      return lines_[index];
    }

    sources::sources (file& debug, dwarf_offset die_offset, bool is_cu_offset)
      : debug (debug),
        die_offset (die_offset),
        is_cu_offset_ (is_cu_offset),
        loaded_ (false)
    {
    }

    sources::sources (const sources& orig)
      : debug (orig.debug),
        source_ (orig.source_),
        die_offset (orig.die_offset),
        is_cu_offset_ (orig.is_cu_offset_),
        loaded_ (orig.loaded_)
    {
    }

    sources::~sources () { dealloc (); }

    void
    sources::ensure_loaded () const
    {
      if (loaded_)
        return;
      loaded_ = true;
      if (is_cu_offset_)
      {
        const auto* raw = debug.find_cu_root_die (die_offset);
        if (raw != nullptr)
        {
          debug_info_entry die (debug, raw);
          if (die.valid (false))
            die.source_files (source_);
        }
      }
      else if (die_offset != 0)
      {
        debug_info_entry die (debug, die_offset);
        if (die.valid (false))
          die.source_files (source_);
      }
    }

    std::string
    sources::operator [] (const int index) const
    {
      ensure_loaded ();
      if (index < 0 || static_cast<size_t> (index) >= source_.size ())
        return "unknown";
      return source_[index].empty () ? "unknown" : source_[index];
    }

    void
    sources::dealloc ()
    {
      source_.clear ();
      loaded_ = false;
    }

    sources&
    sources::operator = (sources&& rhs)
    {
      if (this != &rhs)
      {
        source_ = std::move (rhs.source_);
        die_offset = rhs.die_offset;
        is_cu_offset_ = rhs.is_cu_offset_;
        loaded_ = rhs.loaded_;
        rhs.loaded_ = false;
      }
      return *this;
    }

    sources&
    sources::operator = (const sources& rhs)
    {
      if (this != &rhs)
      {
        source_ = rhs.source_;
        die_offset = rhs.die_offset;
        is_cu_offset_ = rhs.is_cu_offset_;
        loaded_ = rhs.loaded_;
      }
      return *this;
    }

    variable::variable (file& debug, debug_info_entry& die)
      : debug (debug),
        external_ (false),
        declaration_ (false),
        decl_line_ (0)
    {
      dwarf_bool db = false;
      if (die.attribute (DW_AT_external, db, false))
        external_ = db;
      if (die.attribute (DW_AT_declaration, db, false))
        declaration_ = db;

      die.attribute (DW_AT_name, name_, false);
      die.attribute (DW_AT_decl_file, decl_file_, false);
      die.attribute (DW_AT_decl_line, decl_line_, false);
    }

    variable::variable (const variable& orig)
      : debug (orig.debug),
        external_ (orig.external_),
        declaration_ (orig.declaration_),
        name_ (orig.name_),
        decl_file_ (orig.decl_file_),
        decl_line_ (orig.decl_line_)
    {
    }

    variable::~variable () {}

    std::string variable::name () const { return name_; }
    bool variable::is_external () const { return external_; }
    bool variable::is_declaration () const { return declaration_; }
    size_t variable::size () const { return 0; }

    variable&
    variable::operator = (const variable& rhs)
    {
      if (this != &rhs)
      {
        external_ = rhs.external_;
        declaration_ = rhs.declaration_;
        name_ = rhs.name_;
        decl_file_ = rhs.decl_file_;
        decl_line_ = rhs.decl_line_;
      }
      return *this;
    }

    void
    variable::dump (std::ostream& out) const
    {
      out << (name_.empty () ? "NO-NAME" : name_)
          << " ["
          << (char) (external_ ? 'E' : '-')
          << (char) (declaration_ ? 'D' : '-')
          << "] size=" << size ();
    }

    function::function (file& debug, debug_info_entry& die)
      : debug (debug),
        machine_code_ (false),
        external_ (false),
        declaration_ (false),
        prototyped_ (false),
        variadic_ (false),
        sig_loaded_ (false),
        sig_die_offset_ (die.offset ()),
        inline_ (DW_INL_not_inlined),
        entry_pc_ (0),
        has_entry_pc_ (false),
        pc_low_ (0),
        pc_high_ (0),
        ranges_ (debug),
        return_type_ ("void"),
        decl_line_ (0),
        call_line_ (0)
    {
      dwarf_bool db = false;
      if (die.attribute (DW_AT_external, db, false))
        external_ = db;
      if (die.attribute (DW_AT_declaration, db, false))
        declaration_ = db;
      if (die.attribute (DW_AT_entry_pc, entry_pc_, false))
        has_entry_pc_ = true;

      die.attribute (DW_AT_linkage_name, linkage_name_, false);
      die.attribute (DW_AT_call_file, decl_file_, false);
      die.attribute (DW_AT_call_line, decl_line_, false);
      die.attribute (DW_AT_call_file, call_file_, false);
      die.attribute (DW_AT_call_line, call_line_, false);

      if (!die.attribute (DW_AT_inline, inline_, false))
        inline_ = DW_INL_not_inlined;

      ranges_.load (die, false);
      if (ranges_.empty ())
      {
        bool is_address = false;
        if (die.get_lowpc (pc_low_) && die.get_highpc (pc_high_, is_address))
        {
          machine_code_ = true;
          if (!is_address)
            pc_high_ += pc_low_;
        }
      }
      else
      {
        for (const auto& r : ranges_.get ())
        {
          if (!r.end () && !r.empty ())
          {
            machine_code_ = true;
            break;
          }
        }
      }

      if (!die.attribute (DW_AT_name, name_, false))
      {
        bool found = false;
        dwarf_attribute abst_at{};
        if (die.attribute (DW_AT_abstract_origin, abst_at, false) && abst_at.uint_val != 0)
        {
          debug_info_entry abst_at_die (debug, abst_at.uint_val);
          if (abst_at_die.valid (false) && abst_at_die.attribute (DW_AT_name, name_, false))
          {
            found = true;
            sig_die_offset_ = abst_at_die.offset ();
            abst_at_die.attribute (DW_AT_inline, inline_, false);
            if (abst_at_die.attribute (DW_AT_external, db, false)) external_ = db;
            if (abst_at_die.attribute (DW_AT_declaration, db, false)) declaration_ = db;
            abst_at_die.attribute (DW_AT_linkage_name, linkage_name_, false);
            abst_at_die.attribute (DW_AT_decl_file, decl_file_, false);
            abst_at_die.attribute (DW_AT_decl_line, decl_line_, false);
          }
        }

        if (!found)
        {
          dwarf_attribute spec{};
          if (die.attribute (DW_AT_specification, spec, false) && spec.uint_val != 0)
          {
            debug_info_entry spec_die (debug, spec.uint_val);
            if (spec_die.valid (false) && spec_die.attribute (DW_AT_name, name_, false))
            {
              sig_die_offset_ = spec_die.offset ();
              if (spec_die.attribute (DW_AT_external, db, false)) external_ = db;
              if (spec_die.attribute (DW_AT_declaration, db, false)) declaration_ = db;
              spec_die.attribute (DW_AT_linkage_name, linkage_name_, false);
              spec_die.attribute (DW_AT_decl_file, decl_file_, false);
              spec_die.attribute (DW_AT_decl_line, decl_line_, false);
            }
          }
        }
      }
    }

    function::function (const function& orig)
      : debug (orig.debug),
        machine_code_ (orig.machine_code_),
        external_ (orig.external_),
        declaration_ (orig.declaration_),
        prototyped_ (orig.prototyped_),
        variadic_ (orig.variadic_),
        sig_loaded_ (orig.sig_loaded_),
        sig_die_offset_ (orig.sig_die_offset_),
        inline_ (orig.inline_),
        entry_pc_ (orig.entry_pc_),
        has_entry_pc_ (orig.has_entry_pc_),
        pc_low_ (orig.pc_low_),
        pc_high_ (orig.pc_high_),
        ranges_ (orig.ranges_),
        name_ (orig.name_),
        linkage_name_ (orig.linkage_name_),
        return_type_ (orig.return_type_),
        parameters_ (orig.parameters_),
        decl_file_ (orig.decl_file_),
        decl_line_ (orig.decl_line_),
        call_file_ (orig.call_file_),
        call_line_ (orig.call_line_)
    {
    }

    function::function (function&& orig) noexcept
      : debug (orig.debug),
        machine_code_ (orig.machine_code_),
        external_ (orig.external_),
        declaration_ (orig.declaration_),
        prototyped_ (orig.prototyped_),
        variadic_ (orig.variadic_),
        sig_loaded_ (orig.sig_loaded_),
        sig_die_offset_ (orig.sig_die_offset_),
        inline_ (orig.inline_),
        entry_pc_ (orig.entry_pc_),
        has_entry_pc_ (orig.has_entry_pc_),
        pc_low_ (orig.pc_low_),
        pc_high_ (orig.pc_high_),
        ranges_ (std::move (orig.ranges_)),
        name_ (std::move (orig.name_)),
        linkage_name_ (std::move (orig.linkage_name_)),
        return_type_ (std::move (orig.return_type_)),
        parameters_ (std::move (orig.parameters_)),
        decl_file_ (std::move (orig.decl_file_)),
        decl_line_ (orig.decl_line_),
        call_file_ (std::move (orig.call_file_)),
        call_line_ (orig.call_line_)
    {
    }

    function::~function () {}

    void
    function::ensure_signature_loaded () const
    {
      if (sig_loaded_)
        return;
      sig_loaded_ = true;

      if (sig_die_offset_ == 0)
        return;

      debug_info_entry sig_die (debug, sig_die_offset_);
      if (!sig_die.valid (false))
        return;

      /* Extract return type from DW_AT_type on sig_die */
      dwarf_attribute ret_attr{};
      if (sig_die.attribute (DW_AT_type, ret_attr, false) && ret_attr.uint_val != 0)
      {
        debug_info_entry ret_die (debug, ret_attr.uint_val);
        if (ret_die.valid (false))
          return_type_ = ret_die.type_name ();
      }

      /* Extract formal parameters from child DIEs */
      debug_info_entry child (debug);
      if (sig_die.get_child (child))
      {
        while (true)
        {
          dwarf_tag ctag = child.tag ();
          if (ctag == DW_TAG_formal_parameter)
          {
            parameter param;
            child.attribute (DW_AT_name, param.name, false);

            debug_info_entry param_die = child;
            dwarf_attribute orig_attr{};
            if (child.attribute (DW_AT_abstract_origin, orig_attr, false) && orig_attr.uint_val != 0)
            {
              debug_info_entry orig_die (debug, orig_attr.uint_val);
              if (orig_die.valid (false))
              {
                param_die = orig_die;
                if (param.name.empty ())
                  param_die.attribute (DW_AT_name, param.name, false);
              }
            }

            dwarf_attribute type_attr{};
            if (param_die.attribute (DW_AT_type, type_attr, false) && type_attr.uint_val != 0)
            {
              debug_info_entry type_die (debug, type_attr.uint_val);
              if (type_die.valid (false))
                param.type = type_die.type_name ();
            }
            if (param.type.empty ())
              param.type = "void";

            parameters_.push_back (std::move (param));
          }
          else if (ctag == DW_TAG_unspecified_parameters)
          {
            variadic_ = true;
          }

          debug_info_entry next (debug);
          if (!child.get_sibling (next))
            break;
          child = next;
        }
      }
    }

    std::string
    function::name () const
    {
      if (name_.empty () && !linkage_name_.empty ())
        rld::symbols::demangle_name (linkage_name_, name_);
      return name_;
    }

    std::string function::linkage_name () const { return linkage_name_; }

    std::string
    function::return_type () const
    {
      ensure_signature_loaded ();
      return return_type_;
    }

    const function::parameters&
    function::get_parameters () const
    {
      ensure_signature_loaded ();
      return parameters_;
    }

    bool
    function::is_variadic () const
    {
      ensure_signature_loaded ();
      return variadic_;
    }

    const address_ranges& function::get_ranges () const { return ranges_; }

    dwarf_unsigned
    function::pc_low () const
    {
      dwarf_address addr = pc_low_;
      if (!ranges_.empty ())
      {
        addr = ~0ULL;
        for (const auto& r : ranges_.get ())
        {
          if (!r.end () && !r.empty () && r.addr1 () < addr)
            addr = r.addr1 ();
        }
      }
      if (has_entry_pc_ && addr < entry_pc_)
        addr += entry_pc_;
      return addr;
    }

    dwarf_unsigned
    function::pc_high () const
    {
      dwarf_address addr = pc_high_;
      if (!ranges_.empty ())
      {
        addr = 0;
        for (const auto& r : ranges_.get ())
        {
          if (!r.end () && !r.empty () && r.addr2 () > addr)
            addr = r.addr2 ();
        }
      }
      if (has_entry_pc_ && addr < entry_pc_)
        addr += entry_pc_;
      return addr;
    }

    bool function::has_entry_pc () const { return has_entry_pc_; }
    bool function::has_machine_code () const { return machine_code_; }
    bool function::is_external () const { return external_; }
    bool function::is_declaration () const { return declaration_; }
    bool function::is_inlined () const { return inline_ == DW_INL_inlined || inline_ == DW_INL_declared_inlined; }

    function::inlined
    function::get_inlined () const
    {
      switch (inline_)
      {
        case DW_INL_inlined: return inl_inline;
        case DW_INL_declared_not_inlined: return inl_declared_not_inlined;
        case DW_INL_declared_inlined: return inl_declared_inlined;
        default: return inl_not_inlined;
      }
    }

    std::string function::call_file () const { return call_file_; }

    bool
    function::inside (dwarf_address addr) const
    {
      if (!has_machine_code ())
        return false;
      if (name_.empty () && linkage_name_.empty ())
        return false;
      return addr >= pc_low () && addr <= pc_high ();
    }

    size_t
    function::size () const
    {
      size_t s = 0;
      if (has_machine_code () && (!name_.empty () || !linkage_name_.empty ()))
      {
        if (ranges_.empty ())
          s = pc_high () - pc_low ();
        else
        {
          for (const auto& r : ranges_.get ())
          {
            if (!r.end () && !r.empty ())
              s += r.addr2 () - r.addr1 ();
          }
        }
      }
      return s;
    }

    function&
    function::operator = (const function& rhs)
    {
      if (this != &rhs)
      {
        machine_code_ = rhs.machine_code_;
        external_ = rhs.external_;
        declaration_ = rhs.declaration_;
        prototyped_ = rhs.prototyped_;
        variadic_ = rhs.variadic_;
        sig_loaded_ = rhs.sig_loaded_;
        sig_die_offset_ = rhs.sig_die_offset_;
        inline_ = rhs.inline_;
        entry_pc_ = rhs.entry_pc_;
        has_entry_pc_ = rhs.has_entry_pc_;
        pc_low_ = rhs.pc_low_;
        pc_high_ = rhs.pc_high_;
        ranges_ = rhs.ranges_;
        name_ = rhs.name_;
        linkage_name_ = rhs.linkage_name_;
        return_type_ = rhs.return_type_;
        parameters_ = rhs.parameters_;
        decl_file_ = rhs.decl_file_;
        decl_line_ = rhs.decl_line_;
        call_file_ = rhs.call_file_;
        call_line_ = rhs.call_line_;
      }
      return *this;
    }

    void
    function::dump (std::ostream& out) const
    {
      std::string n = name ();
      out << (n.empty () ? "NO-NAME" : n)
          << " ["
          << (char) (machine_code_ ? 'M' : '-')
          << (char) (external_ ? 'E' : '-')
          << (char) (declaration_ ? 'D' : '-')
          << (char) (is_inlined () ? 'I' : '-')
          << (char) (has_entry_pc_ ? 'P' : '-')
          << "] size=" << size ()
          << std::hex << std::setfill ('0')
          << " pc_low=0x" << pc_low_
          << " pc_high=0x" << pc_high_
          << std::dec << std::setfill (' ');
    }

    bool
    function_compare::operator () (const function& a, const function& b) const
    {
      switch (by)
      {
        case fc_by_size: return a.size () < b.size ();
        case fc_by_address: return a.pc_low () < b.pc_low ();
        case fc_by_name:
        default: return a.name () < b.name ();
      }
    }

    function_compare::function_compare (const sort_by by) : by (by) {}

    debug_info_entry::debug_info_entry (file& debug)
      : debug (debug), die (nullptr), tag_ (0), offset_ (0) {}

    debug_info_entry::debug_info_entry (file& debug, dwarf_die die)
      : debug (debug), die (die), tag_ (0), offset_ (0) { update (); }

    debug_info_entry::debug_info_entry (file& debug, dwarf_offset offset__)
      : debug (debug), die (nullptr), tag_ (0), offset_ (offset__) { update (); }

    debug_info_entry::debug_info_entry (const debug_info_entry& orig)
      : debug (orig.debug), die (orig.die), tag_ (orig.tag_), offset_ (orig.offset_) {}

    debug_info_entry::~debug_info_entry () { dealloc (); }

    void
    debug_info_entry::update ()
    {
      if (die != nullptr)
      {
        offset_ = die->offset;
        tag_ = static_cast<dwarf_tag> (die->tag);
      }
      else if (offset_ != 0)
      {
        die = debug.find_die (offset_);
        if (die != nullptr)
          tag_ = static_cast<dwarf_tag> (die->tag);
      }
    }

    bool
    debug_info_entry::valid (bool fatal) const
    {
      bool invalid = (die == nullptr || offset_ == 0);
      if (invalid && fatal)
        throw rld::error ("no DIE or offset", "debug_info_entry:valid");
      return !invalid;
    }

    dwarf_die debug_info_entry::get () const { return die; }

    debug_info_entry&
    debug_info_entry::operator = (const debug_info_entry& rhs)
    {
      if (this != &rhs)
      {
        die = rhs.die;
        tag_ = rhs.tag_;
        offset_ = rhs.offset_;
      }
      return *this;
    }

    debug_info_entry&
    debug_info_entry::operator = (dwarf_offset offset__)
    {
      die = nullptr;
      tag_ = 0;
      offset_ = offset__;
      if (offset_ != 0)
        update ();
      return *this;
    }

    bool
    debug_info_entry::operator == (const debug_info_entry& rhs) const
    {
      return die == rhs.die && offset_ == rhs.offset_;
    }

    bool debug_info_entry::operator == (const dwarf_die rhs) const { return die == rhs; }
    dwarf_tag debug_info_entry::tag () { if (tag_ == 0 && die) tag_ = static_cast<dwarf_tag> (die->tag); return tag_; }
    dwarf_offset debug_info_entry::offset () { return offset_; }

    bool
    debug_info_entry::get_lowpc (dwarf_address& addr, bool error) const
    {
      dwarf_attribute attr{};
      if (!attribute (DW_AT_low_pc, attr, error))
        return false;
      addr = attr.uint_val;
      return true;
    }

    bool
    debug_info_entry::get_highpc (dwarf_address& addr,
                                  bool&          is_address,
                                  bool           error) const
    {
      dwarf_attribute attr{};
      if (!attribute (DW_AT_high_pc, attr, error))
        return false;
      addr = attr.uint_val;
      is_address = (attr.form == DW_FORM_addr ||
                    (attr.form >= DW_FORM_addrx && attr.form <= 0x2c));
      return true;
    }

    bool
    debug_info_entry::attribute (dwarf_attr       attr,
                                 dwarf_attribute& value,
                                 bool             error) const
    {
      if (!die)
      {
        if (error) throw rld::error ("invalid DIE", "debug_info_entry:attribute");
        return false;
      }
      for (const auto& a : die->attributes)
      {
        if (a.name == attr)
        {
          value = a;
          return true;
        }
      }
      if (error)
        throw rld::error ("attribute not found", "debug_info_entry:attribute");
      return false;
    }

    bool
    debug_info_entry::attribute (dwarf_attr  attr,
                                 dwarf_bool& value,
                                 bool        error) const
    {
      dwarf_attribute a{};
      if (!attribute (attr, a, error))
        return false;
      value = (a.uint_val != 0);
      return true;
    }

    bool
    debug_info_entry::attribute (dwarf_attr      attr,
                                 dwarf_unsigned& value,
                                 bool            error) const
    {
      dwarf_attribute a{};
      if (!attribute (attr, a, error))
        return false;
      value = a.uint_val;
      return true;
    }

    bool
    debug_info_entry::attribute (dwarf_attr   attr,
                                 std::string& value,
                                 bool         error) const
    {
      value.clear ();
      dwarf_attribute a{};
      if (!attribute (attr, a, error))
        return false;
      value = std::string (a.str_val);
      return true;
    }

    std::string
    debug_info_entry::type_name (int depth) const
    {
      if (!die || depth > 32)
        return "void";

      const dwarf_tag t = static_cast<dwarf_tag> (die->tag);

      switch (t)
      {
        case DW_TAG_base_type:
        case DW_TAG_typedef:
        case DW_TAG_class_type:
        {
          std::string n;
          if (attribute (DW_AT_name, n, false) && !n.empty ())
            return n;
          return "void";
        }

        case DW_TAG_structure_type:
        {
          std::string n;
          if (attribute (DW_AT_name, n, false) && !n.empty ())
            return "struct " + n;
          return "struct";
        }

        case DW_TAG_union_type:
        {
          std::string n;
          if (attribute (DW_AT_name, n, false) && !n.empty ())
            return "union " + n;
          return "union";
        }

        case DW_TAG_enumeration_type:
        {
          std::string n;
          if (attribute (DW_AT_name, n, false) && !n.empty ())
            return "enum " + n;
          return "int";
        }

        case DW_TAG_const_type:
        {
          dwarf_attribute target{};
          if (attribute (DW_AT_type, target, false) && target.uint_val != 0)
          {
            debug_info_entry target_die (debug, target.uint_val);
            if (target_die.valid (false))
            {
              std::string base = target_die.type_name (depth + 1);
              if (!base.empty () && base.back () == '*')
                return base + " const";
              return "const " + base;
            }
          }
          return "const void";
        }

        case DW_TAG_volatile_type:
        {
          dwarf_attribute target{};
          if (attribute (DW_AT_type, target, false) && target.uint_val != 0)
          {
            debug_info_entry target_die (debug, target.uint_val);
            if (target_die.valid (false))
              return "volatile " + target_die.type_name (depth + 1);
          }
          return "volatile void";
        }

        case DW_TAG_restrict_type:
        {
          dwarf_attribute target{};
          if (attribute (DW_AT_type, target, false) && target.uint_val != 0)
          {
            debug_info_entry target_die (debug, target.uint_val);
            if (target_die.valid (false))
              return target_die.type_name (depth + 1) + " restrict";
          }
          return "void* restrict";
        }

        case DW_TAG_pointer_type:
        {
          dwarf_attribute target{};
          if (attribute (DW_AT_type, target, false) && target.uint_val != 0)
          {
            debug_info_entry target_die (debug, target.uint_val);
            if (target_die.valid (false))
            {
              if (target_die.tag () == DW_TAG_subroutine_type)
                return "void*";
              return target_die.type_name (depth + 1) + "*";
            }
          }
          return "void*";
        }

        case DW_TAG_array_type:
        {
          dwarf_attribute target{};
          if (attribute (DW_AT_type, target, false) && target.uint_val != 0)
          {
            debug_info_entry target_die (debug, target.uint_val);
            if (target_die.valid (false))
              return target_die.type_name (depth + 1) + "*";
          }
          return "void*";
        }

        case DW_TAG_subroutine_type:
          return "void";

        case DW_TAG_subprogram:
        case DW_TAG_formal_parameter:
        case DW_TAG_variable:
        case DW_TAG_member:
        {
          dwarf_attribute target{};
          if (attribute (DW_AT_type, target, false) && target.uint_val != 0)
          {
            debug_info_entry target_die (debug, target.uint_val);
            if (target_die.valid (false))
              return target_die.type_name (depth + 1);
          }
          return "void";
        }

        default:
          return "void";
      }
    }

    bool
    debug_info_entry::source_lines (std::vector<dwarf_line>& lines) const
    {
      lines.clear ();
      dwarf_unsigned stmt_list = 0;
      if (!attribute (DW_AT_stmt_list, stmt_list, false))
        return false;

      const auto* cu = debug.find_cu_for_die (offset_);
      const auto* ctx = debug.get_debug ();
      if (!cu || !ctx)
        return false;

      auto tbl = ctx->parse_line_table (stmt_list, cu->header.address_size);
      if (!tbl)
        return false;

      lines = std::move (tbl->rows);
      return true;
    }

    void
    debug_info_entry::source_files (std::vector<std::string>& sources_out) const
    {
      sources_out.clear ();
      dwarf_unsigned stmt_list = 0;
      if (!attribute (DW_AT_stmt_list, stmt_list, false))
        return;

      const auto* cu = debug.find_cu_for_die (offset_);
      const auto* ctx = debug.get_debug ();
      if (!cu || !ctx)
        return;

      auto tbl = ctx->parse_line_table (stmt_list, cu->header.address_size);
      if (!tbl)
        return;

      std::string comp_dir;
      attribute (DW_AT_comp_dir, comp_dir, false);

      for (const auto& f : tbl->files)
      {
        if (f.name.empty ())
        {
          sources_out.emplace_back ();
          continue;
        }
        std::string full;
        if (f.name[0] == '/')
        {
          full = std::string (f.name);
        }
        else if (f.dir_index < tbl->include_directories.size () &&
                 !tbl->include_directories[f.dir_index].empty ())
        {
          std::string dir (tbl->include_directories[f.dir_index]);
          if (dir[0] != '/' && !comp_dir.empty ())
            full = comp_dir + '/' + dir + '/' + std::string (f.name);
          else
            full = dir + '/' + std::string (f.name);
        }
        else if (!comp_dir.empty ())
        {
          full = comp_dir + '/' + std::string (f.name);
        }
        else
        {
          full = std::string (f.name);
        }
        sources_out.push_back (std::move (full));
      }
    }

    bool
    debug_info_entry::ranges (std::vector<dwarf_ranges>& ranges_out) const
    {
      address_ranges ar (debug);
      if (!ar.load (const_cast<debug_info_entry&> (*this), false))
        return false;
      for (const auto& r : ar.get ())
      {
        dwarf_ranges dr{};
        dr.dwr_addr1 = r.addr1 ();
        dr.dwr_addr2 = r.addr2 ();
        dr.dwr_type = r.type ();
        ranges_out.push_back (dr);
      }
      return !ranges_out.empty ();
    }

    bool
    debug_info_entry::get_child (debug_info_entry& child_die)
    {
      const auto* child = debug.find_child_die (die);
      if (!child)
        return false;
      child_die = debug_info_entry (debug, child);
      return true;
    }

    bool debug_info_entry::has_child () const { return debug.find_child_die (die) != nullptr; }

    bool
    debug_info_entry::get_sibling (debug_info_entry& sibling_die)
    {
      const auto* sib = debug.find_sibling_die (die);
      if (!sib)
        return false;
      sibling_die = debug_info_entry (debug, sib);
      return true;
    }

    bool debug_info_entry::has_sibling () const { return debug.find_sibling_die (die) != nullptr; }
    file& debug_info_entry::get_debug () const { return debug; }
    void debug_info_entry::dealloc () { die = nullptr; }

    void
    debug_info_entry::dump (std::ostream& out,
                            std::string   prefix,
                            bool          newline)
    {
      if (!die)
        return;
      out << prefix << "DIE @ 0x" << std::hex << offset_ << std::dec
          << " tag=0x" << std::hex << tag_ << std::dec;
      if (newline)
        out << std::endl;
    }

    void
    die_dump_children (debug_info_entry& die,
                       std::ostream&     out,
                       std::string       prefix,
                       int               depth,
                       int               nesting)
    {
      debug_info_entry child (die.get_debug ());
      if (die.get_child (child))
        die_dump (child, out, prefix, depth, nesting);
    }

    void
    die_dump (debug_info_entry& die,
              std::ostream&     out,
              std::string       prefix,
              int               depth,
              int               nesting)
    {
      ++nesting;
      while (true)
      {
        char v = die.has_sibling () || die.has_child () ? '+' : ' ';
        die.dump (out, prefix + v);
        if (depth < 0 || nesting < depth)
          die_dump_children (die, out, prefix + "+   ", depth, nesting);
        debug_info_entry next (die.get_debug ());
        if (!die.get_sibling (next))
          break;
        die = next;
      }
    }

    compilation_unit::compilation_unit (file&             debug,
                                        debug_info_entry& die,
                                        dwarf_unsigned    offset)
      : debug (debug),
        offset_ (offset),
        cu_loaded_ (false),
        lines_loaded_ (false),
        functions_loaded_ (false),
        variables_loaded_ (false),
        pc_low_ (0),
        pc_high_ (0),
        ranges_ (debug),
        die_offset (die.offset ()),
        source_ (debug, offset, true)
    {
      ensure_cu_loaded ();
    }

    compilation_unit::compilation_unit (file&        debug,
                                        dwarf_offset cu_offset)
      : debug (debug),
        offset_ (cu_offset),
        cu_loaded_ (false),
        lines_loaded_ (false),
        functions_loaded_ (false),
        variables_loaded_ (false),
        pc_low_ (0),
        pc_high_ (0),
        ranges_ (debug),
        die_offset (0),
        source_ (debug, cu_offset, true)
    {
    }

    compilation_unit::compilation_unit (const compilation_unit& orig)
      : debug (orig.debug),
        offset_ (orig.offset_),
        cu_loaded_ (orig.cu_loaded_),
        lines_loaded_ (orig.lines_loaded_),
        functions_loaded_ (orig.functions_loaded_),
        variables_loaded_ (orig.variables_loaded_),
        name_ (orig.name_),
        producer_ (orig.producer_),
        pc_low_ (orig.pc_low_),
        pc_high_ (orig.pc_high_),
        ranges_ (orig.ranges_),
        die_offset (orig.die_offset),
        source_ (orig.source_),
        functions_ (orig.functions_)
    {
      for (const auto& line : orig.addr_lines_)
        addr_lines_.push_back (address (line, source_));
      if (!addr_lines_.empty ())
        std::stable_sort (addr_lines_.begin (), addr_lines_.end ());
    }

    compilation_unit::~compilation_unit () {}

    debug_info_entry
    compilation_unit::root_die () const
    {
      if (die_offset != 0)
        return debug_info_entry (debug, die_offset);
      const auto* raw = debug.find_cu_root_die (offset_);
      if (raw != nullptr)
      {
        die_offset = raw->offset;
        return debug_info_entry (debug, raw);
      }
      return debug_info_entry (debug);
    }

    void
    compilation_unit::ensure_cu_loaded () const
    {
      if (cu_loaded_)
        return;
      cu_loaded_ = true;

      debug_info_entry die = root_die ();
      if (!die.valid (false))
        return;

      die.attribute (DW_AT_name, name_, false);
      die.attribute (DW_AT_producer, producer_, false);
      ranges_.load (die, false);

      if (ranges_.empty ())
      {
        bool is_address = false;
        die.get_lowpc (pc_low_);
        if (die.get_highpc (pc_high_, is_address))
        {
          if (!is_address)
            pc_high_ += pc_low_;
        }
        else
          pc_high_ = ~0U;
      }
      else
      {
        pc_low_ = ~0U;
        for (const auto& r : ranges_.get ())
        {
          if (!r.end () && !r.empty () && r.addr1 () < pc_low_)
            pc_low_ = r.addr1 ();
        }
        pc_high_ = 0U;
        for (const auto& r : ranges_.get ())
        {
          if (!r.end () && !r.empty () && r.addr2 () > pc_high_)
            pc_high_ = r.addr2 ();
        }
      }
    }

    void
    compilation_unit::ensure_lines_loaded () const
    {
      if (lines_loaded_)
        return;
      ensure_cu_loaded ();
      lines_loaded_ = true;

      debug_info_entry die = root_die ();
      if (!die.valid (false))
        return;

      line_addresses lines (debug, die);
      dwarf_address  pc = 0;
      bool           seq_check = true;
      dwarf_address  seq_base = 0;

      for (size_t l = 0; l < lines.count (); ++l)
      {
        address       daddr (source_, lines[static_cast<int> (l)]);
        dwarf_address loc = daddr.location ();
        if (pc == 0)
        {
          if (!seq_check)
          {
            seq_check = daddr.is_an_end_sequence ();
            continue;
          }
          if (loc == 0)
          {
            seq_check = false;
            continue;
          }
        }
        if (loc == 0 && seq_base == 0)
          seq_base = pc;
        if (seq_base != 0)
          loc += seq_base;
        if (daddr.is_an_end_sequence ())
          seq_base = 0;
        address addr (daddr, loc);
        if (loc >= pc_low_ && loc <= pc_high_)
        {
          pc = loc;
          addr_lines_.push_back (addr);
        }
      }

      if (!addr_lines_.empty ())
        std::stable_sort (addr_lines_.begin (), addr_lines_.end ());
    }

    void compilation_unit::load_types () {}

    void
    compilation_unit::load_variables ()
    {
      if (variables_loaded_)
        return;
      variables_loaded_ = true;

      debug_info_entry die = root_die ();
      debug_info_entry child (debug);
      if (die.get_child (child))
        load_variables (child);
    }

    void
    compilation_unit::load_variables (debug_info_entry& die)
    {
      while (true)
      {
        if (die.tag () == DW_TAG_variable)
          functions_.emplace_back (debug, die);
        debug_info_entry next (die.get_debug ());
        if (die.get_child (next))
          load_variables (next);
        if (!die.get_sibling (next))
          break;
        die = next;
      }
    }

    void
    compilation_unit::load_functions ()
    {
      if (functions_loaded_)
        return;
      functions_loaded_ = true;

      debug_info_entry die = root_die ();
      debug_info_entry child (debug);
      if (die.get_child (child))
        load_functions (child);
    }

    void
    compilation_unit::load_functions (debug_info_entry& die)
    {
      while (true)
      {
        const dwarf_tag t = die.tag ();
        if (t == DW_TAG_subprogram ||
            t == DW_TAG_entry_point ||
            t == DW_TAG_inlined_subroutine)
        {
          functions_.emplace_back (debug, die);
        }
        debug_info_entry next (die.get_debug ());
        if (die.get_child (next))
          load_functions (next);
        if (!die.get_sibling (next))
          break;
        die = next;
      }
    }

    std::string
    compilation_unit::name () const
    {
      ensure_cu_loaded ();
      return name_;
    }

    std::string
    compilation_unit::producer () const
    {
      ensure_cu_loaded ();
      return producer_;
    }

    unsigned int
    compilation_unit::pc_low () const
    {
      ensure_cu_loaded ();
      return static_cast<unsigned int> (pc_low_);
    }

    unsigned int
    compilation_unit::pc_high () const
    {
      ensure_cu_loaded ();
      return static_cast<unsigned int> (pc_high_);
    }

    bool
    compilation_unit::get_source (const dwarf_address addr, address& addr_line)
    {
      ensure_cu_loaded ();
      if (!inside (addr))
        return false;

      ensure_lines_loaded ();
      if (!addr_lines_.empty ())
      {
        address last_loc;
        for (const auto& loc : addr_lines_)
        {
          if (addr <= loc.location ())
          {
            addr_line = (addr == loc.location ()) ? loc : last_loc;
            return addr_line.valid ();
          }
          last_loc = loc;
        }
      }
      return false;
    }

    const addresses&
    compilation_unit::get_addresses () const
    {
      ensure_lines_loaded ();
      return addr_lines_;
    }

    functions&
    compilation_unit::get_functions ()
    {
      if (!functions_loaded_)
        load_functions ();
      return functions_;
    }

    bool
    compilation_unit::inside (dwarf_unsigned addr) const
    {
      ensure_cu_loaded ();
      return addr >= pc_low_ && addr < pc_high_;
    }

    compilation_unit&
    compilation_unit::operator = (const compilation_unit& rhs)
    {
      if (this != &rhs)
      {
        offset_ = rhs.offset_;
        cu_loaded_ = rhs.cu_loaded_;
        lines_loaded_ = rhs.lines_loaded_;
        functions_loaded_ = rhs.functions_loaded_;
        variables_loaded_ = rhs.variables_loaded_;
        name_ = rhs.name_;
        producer_ = rhs.producer_;
        source_ = rhs.source_;
        addr_lines_.clear ();
        for (const auto& line : rhs.addr_lines_)
          addr_lines_.push_back (address (line, source_));
        pc_low_ = rhs.pc_low_;
        pc_high_ = rhs.pc_high_;
        ranges_ = rhs.ranges_;
        die_offset = rhs.die_offset;
        functions_ = rhs.functions_;
      }
      return *this;
    }

    void
    compilation_unit::dump_die (std::ostream&     out,
                                const std::string prefix,
                                int               depth)
    {
      debug_info_entry die = root_die ();
      out << "CU @ 0x" << std::hex << offset_ << std::dec << std::endl;
      die_dump (die, out, prefix, depth);
    }

    source_flags::source_flags (const std::string& source) : source (source) {}

    bool
    source_flags_compare::operator () (const source_flags& a,
                                       const source_flags& b) const
    {
      if (by_basename)
        return rld::path::basename (a.source) < rld::path::basename (b.source);
      return a.source < b.source;
    }

    source_flags_compare::source_flags_compare (bool by_basename) : by_basename (by_basename) {}
    producer_source::producer_source (const std::string& producer) : producer (producer) {}
    producer_source::producer_source () {}

    file::file ()
      : cu_headers_loaded_ (false),
        functions_loaded_ (false),
        variables_loaded_ (false),
        elf_ (nullptr)
    {
    }

    file::~file ()
    {
      try
      {
        end ();
      }
      catch (...)
      {
      }
    }

    void
    file::begin (rld::elf::file& elf__)
    {
      if (rld::verbose () >= RLD_VERBOSE_FULL_DEBUG)
        std::cout << "dwarf::begin: " << elf__.name () << std::endl;

      if (ctx_.has_value () || elf_ != nullptr)
        throw rld::error ("Already called", "dwarf:file:begin");

      if (elf__.is_writable ())
        throw rld::error ("Cannot write DWARF info", "dwarf:file:begin");

      auto created = rtems::binfmt::dwarf_context::create (elf__.native_image ());
      if (!created)
        throw rld::error ("DWARF init failed", "dwarf:file:begin");

      ctx_ = std::move (*created);
      elf__.reference_obtain ();
      elf_ = &elf__;
      cu_headers_loaded_ = false;
      functions_loaded_ = false;
      variables_loaded_ = false;
      cu_entries_.clear ();

      validate_format ();
    }

    void
    file::end ()
    {
      if (ctx_.has_value () || elf_ != nullptr)
      {
        cus.clear ();
        cu_entries_.clear ();
        cu_headers_loaded_ = false;
        functions_loaded_ = false;
        variables_loaded_ = false;
        ctx_.reset ();
        if (elf_)
          elf_->reference_release ();
        elf_ = nullptr;
      }
    }

    void
    file::validate_format () const
    {
      check ("validate_format");
      if (!ctx_->has_debug_info ())
        return;

      ensure_cu_headers ();

      for (const auto& entry : cu_entries_)
      {
        const auto& hdr = entry.header;
        if (hdr.version < 2 || hdr.version > 5)
          throw rld::error ("Unsupported DWARF version", "dwarf:file:validate_format");
        if (hdr.address_size != 4 && hdr.address_size != 8)
          throw rld::error ("Invalid DWARF address size", "dwarf:file:validate_format");
        if (hdr.next_cu_offset <= hdr.unit_offset)
          throw rld::error ("Invalid DWARF CU length", "dwarf:file:validate_format");
      }
    }

    void
    file::ensure_cu_headers () const
    {
      if (cu_headers_loaded_ || !ctx_ || !ctx_->has_debug_info ())
        return;

      auto cu_hdrs = ctx_->compilation_units ();
      if (!cu_hdrs)
        throw rld::error ("DWARF CU parse failed", "dwarf:file:ensure_cu_headers");

      cu_entries_.clear ();
      cu_entries_.reserve (cu_hdrs->size ());

      for (const auto& hdr : *cu_hdrs)
      {
        cu_index_entry entry;
        entry.header = hdr;
        entry.dies_loaded = false;
        cu_entries_.push_back (std::move (entry));
      }

      cu_headers_loaded_ = true;
    }

    const file::cu_index_entry*
    file::ensure_cu_dies (const cu_index_entry& entry) const
    {
      auto& mutable_entry = const_cast<cu_index_entry&> (entry);
      if (!mutable_entry.dies_loaded)
      {
        mutable_entry.dies_loaded = true;
        if (ctx_)
        {
          auto dies = ctx_->parse_cu_dies (mutable_entry.header);
          if (dies)
          {
            mutable_entry.dies = std::move (*dies);
            const size_t n = mutable_entry.dies.size ();
            mutable_entry.child_indices.assign (n, -1);
            mutable_entry.sibling_indices.assign (n, -1);

            /*
             * Build O(1) first-child and next-sibling lookup tables in a
             * single linear pass over the flat depth-first DIE array.
             */
            struct stack_frame
            {
              int32_t parent_idx;
              int32_t last_child_idx;
            };
            std::vector<stack_frame> stack;
            stack.reserve (32);

            for (size_t i = 0; i < n; ++i)
            {
              const auto& d = mutable_entry.dies[i];
              if (d.tag == 0)
              {
                if (!stack.empty ())
                  stack.pop_back ();
                continue;
              }

              if (!stack.empty ())
              {
                auto& top = stack.back ();
                if (top.last_child_idx < 0)
                  mutable_entry.child_indices[top.parent_idx] = static_cast<int32_t> (i);
                else
                  mutable_entry.sibling_indices[top.last_child_idx] = static_cast<int32_t> (i);
                top.last_child_idx = static_cast<int32_t> (i);
              }

              if (d.has_children)
                stack.push_back ({ static_cast<int32_t> (i), -1 });
            }
          }
        }
      }
      return &mutable_entry;
    }

    void
    file::dump (std::ostream&     out,
                const std::string prefix,
                int               depth)
    {
      (void) prefix;
      (void) depth;
      dump_trace (out, true, false);
    }

    void
    file::dump_trace (std::ostream& out,
                      bool          info,
                      bool          lines) const
    {
      if (!ctx_)
        return;
      if (info)
        rtems::binfmt::dump::dump_dwarf_info (out, *ctx_);
      if (lines)
        rtems::binfmt::dump::dump_dwarf_lines (out, *ctx_);
    }

    void
    file::load_debug ()
    {
      check ("load_debug");
      if (!ctx_->has_debug_info ())
        return;

      ensure_cu_headers ();
      cus.clear ();

      for (const auto& entry : cu_entries_)
      {
        if (entry.header.unit_offset < entry.header.next_cu_offset)
          cus.emplace_back (*this, entry.header.unit_offset);
      }

      if (rld::verbose () >= RLD_VERBOSE_TRACE)
        dump_trace (std::cout);
    }

    const rtems::binfmt::dwarf_die*
    file::find_cu_root_die (dwarf_offset cu_offset) const
    {
      const auto* cu = find_cu_for_die (cu_offset);
      if (!cu || cu->header.unit_offset != cu_offset)
        return nullptr;
      cu = ensure_cu_dies (*cu);
      if (cu && !cu->dies.empty ())
        return &cu->dies[0];
      return nullptr;
    }

    const file::cu_index_entry*
    file::find_cu_for_die (dwarf_offset offset) const
    {
      ensure_cu_headers ();
      if (cu_entries_.empty ())
        return nullptr;

      /* Binary search: cu_entries_ is sorted by ascending unit_offset */
      auto it = std::upper_bound (
        cu_entries_.begin (),
        cu_entries_.end (),
        offset,
        [] (dwarf_offset off, const cu_index_entry& e) {
          return off < e.header.unit_offset;
        });

      if (it == cu_entries_.begin ())
        return nullptr;
      --it;
      if (offset >= it->header.unit_offset && offset < it->header.next_cu_offset)
        return &(*it);
      return nullptr;
    }

    const rtems::binfmt::dwarf_die*
    file::find_die (dwarf_offset offset) const
    {
      const auto* cu = find_cu_for_die (offset);
      if (!cu)
        return nullptr;
      cu = ensure_cu_dies (*cu);
      if (cu->dies.empty ())
        return nullptr;

      /* Binary search: cu->dies is sorted by ascending DIE offset */
      auto it = std::lower_bound (
        cu->dies.begin (),
        cu->dies.end (),
        offset,
        [] (const rtems::binfmt::dwarf_die& d, dwarf_offset off) {
          return d.offset < off;
        });

      if (it != cu->dies.end () && it->offset == offset)
        return &(*it);
      return nullptr;
    }

    const rtems::binfmt::dwarf_die*
    file::find_child_die (const rtems::binfmt::dwarf_die* parent) const
    {
      if (!parent || !parent->has_children)
        return nullptr;
      const auto* cu = find_cu_for_die (parent->offset);
      if (!cu)
        return nullptr;
      cu = ensure_cu_dies (*cu);

      const auto* base = cu->dies.data ();
      const size_t n = cu->dies.size ();
      if (parent < base || parent >= base + n)
        return nullptr;

      const size_t idx = static_cast<size_t> (parent - base);
      const int32_t child_idx = cu->child_indices[idx];
      return (child_idx >= 0) ? &cu->dies[static_cast<size_t> (child_idx)] : nullptr;
    }

    const rtems::binfmt::dwarf_die*
    file::find_sibling_die (const rtems::binfmt::dwarf_die* current) const
    {
      if (!current)
        return nullptr;
      const auto* cu = find_cu_for_die (current->offset);
      if (!cu)
        return nullptr;
      cu = ensure_cu_dies (*cu);

      const auto* base = cu->dies.data ();
      const size_t n = cu->dies.size ();
      if (current < base || current >= base + n)
        return nullptr;

      const size_t idx = static_cast<size_t> (current - base);
      const int32_t sib_idx = cu->sibling_indices[idx];
      return (sib_idx >= 0) ? &cu->dies[static_cast<size_t> (sib_idx)] : nullptr;
    }

    void file::load_types () { for (auto& cu : cus) cu.load_types (); }

    void
    file::load_variables ()
    {
      if (variables_loaded_)
        return;
      variables_loaded_ = true;
      for (auto& cu : cus)
        cu.load_variables ();
    }

    void
    file::load_functions ()
    {
      if (functions_loaded_)
        return;
      functions_loaded_ = true;
      for (auto& cu : cus)
        cu.load_functions ();
    }

    bool
    file::get_source (const unsigned int addr,
                      std::string&       source_file,
                      int&               source_line)
    {
      source_file = "unknown";
      source_line = -1;
      address match;

      for (auto& cu : cus)
      {
        address line;
        if (cu.get_source (addr, line))
        {
          if (!match.valid () || match.is_an_end_sequence () || !line.is_an_end_sequence ())
            match = line;
        }
      }

      if (match.valid ())
      {
        source_file = match.path ();
        source_line = match.line ();
        return true;
      }
      return false;
    }

    bool
    file::get_function (const unsigned int addr, std::string& name)
    {
      name = "unknown";
      for (auto& cu : cus)
      {
        if (!cu.inside (addr))
          continue;
        for (auto& func : cu.get_functions ())
        {
          if (func.inside (addr))
          {
            name = func.name ();
            return true;
          }
        }
      }
      return false;
    }

    void
    file::get_producer_sources (producer_sources& producers)
    {
      for (auto& cu : cus)
      {
        std::string     producer = cu.producer ();
        producer_source new_producer;
        source_flags    sf (cu.name ());
        rld::strings    parts;
        rld::split (parts, producer);

        for (const auto& s : parts)
        {
          if (s[0] == '-')
            sf.flags.push_back (s);
          else
            new_producer.producer += ' ' + s;
        }

        bool add = true;
        for (auto& p : producers)
        {
          if (p.producer == new_producer.producer)
          {
            p.sources.push_back (sf);
            add = false;
            break;
          }
        }
        if (add)
        {
          new_producer.sources.push_back (sf);
          producers.push_back (new_producer);
        }
      }
    }

    dwarf file::get_debug () { return ctx_ ? &(*ctx_) : nullptr; }
    compilation_units& file::get_cus () { return cus; }

    const std::string&
    file::name () const
    {
      if (!elf_)
        throw rld::error ("No begin called", "dwarf:file:name");
      return elf_->name ();
    }

    void
    file::check (const char* where) const
    {
      if (!ctx_.has_value () || !elf_)
        throw rld::error ("No DWARF or ELF file", std::string ("dwarf:file:") + where);
    }
  }
}
