/* SPDX-License-Identifier: BSD-2-Clause */

/**
 * @file
 *
 * @ingroup rtems_rld
 *
 * @brief RTEMS Audit resolves symbol call trees, RTEMS SYSINIT records, and
 *        summarizes section usage (code, data, const, bss) across ELF objects
 *        and archives.
 */

/*
 * Copyright (c) 2026, Chris Johns <chrisj@rtems.org>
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

#if HAVE_CONFIG_H
#include "config.h"
#endif

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <map>
#include <memory>
#include <optional>
#include <ranges>
#include <set>
#include <span>
#include <sstream>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include <cxxabi.h>
#include <getopt.h>
#include <signal.h>
#include <unistd.h>

#include <rld.h>
#include <rld-cc.h>
#include <rld-dwarf.h>
#include <rld-elf.h>
#include <rld-files.h>
#include <rld-path.h>
#include <rld-process.h>
#include <rld-rtems.h>
#include <rld-symbols.h>

#ifndef HAVE_KILL
#define kill(p, s) raise(s)
#endif

namespace rtems::audit
{
  constexpr std::string_view sysinit_section_prefix = ".rtemsroset._Sysinit.content.";

  enum class output_format
  {
    txt,
    md,
    json
  };

  /**
   * Report detail levels:
   * - summary (default, no option):
   *     1. Section usage summary (code, data, const, bss, other, total)
   *     2. Unresolved symbols
   *     3. RTEMS Managers added & RTEMS SYSINIT table
   *     (no call tree)
   * - calltree / calls (--detail calltree | --detail calls):
   *     Adds the call tree (call signature + archive:object file)
   * - sections (--detail sections):
   *     Adds the table of ELF sections referenced in the call tree
   * - all / full (--detail all | --detail full):
   *     Full report with per-node section/size annotations in the call tree
   *     plus all tables.
   */
  enum class report_detail
  {
    summary,
    calltree,
    sections,
    all
  };

  enum class section_category
  {
    code,
    data,
    roconst,
    bss,
    other
  };

  [[nodiscard]] constexpr std::string_view
  to_string (section_category cat) noexcept
  {
    switch (cat)
    {
      case section_category::code:    return "code";
      case section_category::data:    return "data";
      case section_category::roconst: return "const";
      case section_category::bss:     return "bss";
      case section_category::other:   return "other";
    }
    return "other";
  }

  /**
   * Classify an ELF section into code, data, const, bss, or other
   * using ELF section type (sh_type) and flags (sh_flags), with name fallback.
   */
  [[nodiscard]] section_category
  classify_section (const rld::elf::section& sec)
  {
    const auto type  = sec.type ();
    const auto flags = sec.flags ();
    const auto& name = sec.name ();

    if ((flags & SHF_ALLOC) == 0)
      return section_category::other;

    if (type == SHT_NOBITS)
      return section_category::bss;

    if ((flags & SHF_EXECINSTR) != 0)
      return section_category::code;

    if ((flags & SHF_WRITE) != 0)
      return section_category::data;

    if (type == SHT_PROGBITS ||
        rld::starts_with (name, ".rodata") ||
        rld::starts_with (name, ".sdata2") ||
        rld::starts_with (name, ".sbss2"))
      return section_category::roconst;

    return section_category::other;
  }

  /**
   * Infer RTEMS manager / subsystem name from a SYSINIT section name or
   * initialization handler symbol name.
   */
  [[nodiscard]] std::string
  infer_rtems_manager (std::string_view handler_name, std::string_view sec_name)
  {
    std::string_view name = handler_name;
    while (name.starts_with ('_'))
      name.remove_prefix (1);

    if (auto pos = name.find ("_Manager_initialization"); pos != std::string_view::npos)
      return std::string (name.substr (0, pos));

    if (auto pos = name.find ("_Manager_init"); pos != std::string_view::npos)
      return std::string (name.substr (0, pos));

    if (auto pos = name.find ("_Initialize"); pos != std::string_view::npos && pos > 0)
      return std::string (name.substr (0, pos));

    if (auto pos = name.find ("_Init"); pos != std::string_view::npos && pos > 0)
      return std::string (name.substr (0, pos));

    if (!name.empty ())
      return std::string (name);

    return std::string (sec_name);
  }

  struct section_record
  {
    std::string      object_name;
    std::string      archive_name;
    std::string      section_name;
    int              section_index{0};
    section_category category{section_category::other};
    uint64_t         size{0};
    uint64_t         flags{0};
    uint32_t         type{0};

    [[nodiscard]] std::string
    unique_key () const
    {
      return std::format ("{}|{}|{}", archive_name, object_name, section_index);
    }
  };

  struct category_totals
  {
    uint64_t code_bytes{0};
    uint64_t data_bytes{0};
    uint64_t const_bytes{0};
    uint64_t bss_bytes{0};
    uint64_t other_bytes{0};

    size_t code_sections{0};
    size_t data_sections{0};
    size_t const_sections{0};
    size_t bss_sections{0};
    size_t other_sections{0};

    void
    add (section_category cat, uint64_t sz) noexcept
    {
      switch (cat)
      {
        case section_category::code:
          code_bytes += sz;
          ++code_sections;
          break;
        case section_category::data:
          data_bytes += sz;
          ++data_sections;
          break;
        case section_category::roconst:
          const_bytes += sz;
          ++const_sections;
          break;
        case section_category::bss:
          bss_bytes += sz;
          ++bss_sections;
          break;
        case section_category::other:
          other_bytes += sz;
          ++other_sections;
          break;
      }
    }

    [[nodiscard]] uint64_t
    total_alloc_bytes () const noexcept
    {
      return code_bytes + data_bytes + const_bytes + bss_bytes;
    }
  };

  struct symbol_ref_edge
  {
    std::string target_name;
    std::string target_demangled;
    std::string source_section;
    uint64_t    reloc_offset{0};
    uint32_t    reloc_type{0};
  };

  struct sysinit_record
  {
    std::string order_key;
    std::string section_name;
    int         section_index{0};
    uint64_t    section_size{0};
    std::string handler_symbol;
    std::string handler_demangled;
    std::string manager_name;
    std::string object_name;
    std::string archive_name;
  };

  struct call_node
  {
    std::string            name;
    std::string            demangled;
    std::string            signature;
    std::string            object_name;
    std::string            archive_name;
    std::string            section_name;
    section_category       category{section_category::other};
    uint64_t               symbol_size{0};
    uint64_t               section_size{0};
    bool                   resolved{false};
    bool                   cycle{false};
    bool                   is_sysinit{false};
    std::string            sysinit_order;
    std::string            sysinit_section;
    std::string            rtems_manager;
    std::string            target_section;
    std::vector<call_node> children;
  };

  /**
   * Format a human-readable function/symbol signature using DWARF subprogram
   * metadata when available, falling back to the demangled or mangled symbol name.
   */
  [[nodiscard]] std::string
  format_dwarf_signature (const rld::dwarf::function& fn, const std::string& fallback)
  {
    std::string fn_name = fn.name ();
    if (fn_name.empty ())
      fn_name = fallback;

    /*
     * If the demangled C++ name already includes parameter lists, keep it as-is
     * and prepend the return type if not already present.
     */
    const std::string ret = fn.return_type ();
    if (fn_name.find ('(') != std::string::npos)
    {
      if (!ret.empty () && ret != "void" && ret != fn_name && !fn_name.starts_with (ret))
        return std::format ("{} {}", ret, fn_name);
      return fn_name;
    }

    std::string sig;
    if (!ret.empty () && ret != fn_name)
      sig += ret + ' ';
    sig += fn_name;
    sig += " (";

    const auto& params = fn.get_parameters ();
    if (params.empty () && !fn.is_variadic ())
    {
      sig += "void";
    }
    else
    {
      for (size_t i = 0; i < params.size (); ++i)
      {
        if (i > 0)
          sig += ", ";
        sig += params[i].type;
        if (!params[i].name.empty ())
        {
          sig += ' ';
          sig += params[i].name;
        }
      }
      if (fn.is_variadic ())
      {
        if (!params.empty ())
          sig += ", ";
        sig += "...";
      }
    }
    sig += ')';
    return sig;
  }

  /**
   * Call graph built on rld::files::cache & rld::symbols::table.
   *
   * Demand-loads sections, relocations, DWARF signatures (if present), and
   * `.rtemsroset._Sysinit.content.*` records ONLY for the `rld::files::object*`
   * instances reached while walking the call tree.
   */
  class object_call_graph
  {
  public:
    struct defined_symbol_info
    {
      std::string                  name;
      std::string                  demangled;
      std::string                  signature;
      std::string                  object_name;
      std::string                  archive_name;
      std::string                  object_full_key;
      int                          section_index{0};
      std::string                  section_name;
      section_category             category{section_category::other};
      uint64_t                     value{0};
      uint64_t                     size{0};
      uint64_t                     section_size{0};
      std::vector<symbol_ref_edge> callees;
    };

    explicit object_call_graph (rld::symbols::table& symbols)
      : symbols_ (symbols)
    {
    }

    [[nodiscard]] const defined_symbol_info*
    find_symbol (const std::string& name)
    {
      if (auto it = globals_.find (name); it != globals_.end ())
        return &it->second;
      if (auto it = weaks_.find (name); it != weaks_.end ())
        return &it->second;
      if (auto it = locals_.find (name); it != locals_.end ())
        return &it->second;

      rld::symbols::symbol* sym = symbols_.find_global (name);
      if (sym == nullptr)
        sym = symbols_.find_weak (name);
      if (sym == nullptr)
        sym = symbols_.find_local (name);

      if (sym != nullptr && sym->object () != nullptr)
      {
        rld::files::object* def_obj = sym->object ();
        if (!indexed_objects_.contains (def_obj->name ().full ()))
          index_object (*def_obj);
      }

      if (auto it = globals_.find (name); it != globals_.end ())
        return &it->second;
      if (auto it = weaks_.find (name); it != weaks_.end ())
        return &it->second;
      if (auto it = locals_.find (name); it != locals_.end ())
        return &it->second;

      return nullptr;
    }

    [[nodiscard]] const std::vector<sysinit_record>&
    object_sysinits (const std::string& obj_full_key) const
    {
      static const std::vector<sysinit_record> empty_sysinits;
      if (auto it = object_sysinits_.find (obj_full_key); it != object_sysinits_.end ())
        return it->second;
      return empty_sysinits;
    }

    [[nodiscard]] size_t
    indexed_object_count () const noexcept
    {
      return indexed_objects_.size ();
    }

  private:
    void
    index_object (rld::files::object& obj)
    {
      const std::string obj_key = obj.name ().full ();
      if (!indexed_objects_.insert (obj_key).second)
        return;

      if (rld::verbose () >= RLD_VERBOSE_DETAILS)
        std::cout << "audit:indexing: " << obj_key << '\n';

      obj.open ();
      obj.begin ();

      try
      {
        rld::elf::file& ef = obj.elf ();
        ef.load_sections ();
        ef.load_symbols ();
        ef.load_relocations ();

        /*
         * Extract DWARF function signatures if debug info is present in the object.
         */
        std::unordered_map<std::string, std::string> dwarf_signatures;
        try
        {
          rld::dwarf::file df;
          df.begin (ef);
          df.load_debug ();
          for (auto& cu : df.get_cus ())
          {
            for (auto& fn : cu.get_functions ())
            {
              if (fn.is_declaration ())
                continue;
              const std::string link_name = fn.linkage_name ();
              const std::string plain_name = fn.name ();
              const std::string key = !link_name.empty () ? link_name : plain_name;
              if (!key.empty ())
              {
                std::string sig = format_dwarf_signature (fn, plain_name);
                if (fn.has_machine_code () && !fn.is_inlined ())
                {
                  dwarf_signatures[key] = sig;
                  if (!plain_name.empty () && plain_name != key)
                    dwarf_signatures[plain_name] = std::move (sig);
                }
                else
                {
                  dwarf_signatures.try_emplace (key, sig);
                  if (!plain_name.empty () && plain_name != key)
                    dwarf_signatures.try_emplace (plain_name, std::move (sig));
                }
              }
            }
          }
          df.end ();
        }
        catch (...)
        {
          /*
           * DWARF info is optional; fall back cleanly to ELF symbol/demangled name.
           */
        }

        const std::string obj_base = rld::path::basename (obj.name ().oname ());
        const std::string arc_base = !obj.name ().aname ().empty ()
                                       ? rld::path::basename (obj.name ().aname ())
                                       : std::string{};

        const int sec_count = ef.section_count ();

        rld::symbols::pointers syms;
        ef.get_symbols (syms, false, true, true, true);

        std::unordered_map<int, std::vector<defined_symbol_info>> by_section;

        for (rld::symbols::symbol* sym : syms)
        {
          if (sym == nullptr)
            continue;

          const int shndx = sym->section_index ();
          if (shndx <= 0 || shndx >= sec_count)
            continue;

          const int stype = sym->type ();
          if (stype == STT_SECTION || stype == STT_FILE)
            continue;

          rld::elf::section& sec = ef.get_section (shndx);

          defined_symbol_info info;
          info.name            = sym->name ();
          info.demangled       = sym->demangled ();
          if (auto sit = dwarf_signatures.find (info.name); sit != dwarf_signatures.end ())
            info.signature = sit->second;
          else if (auto dit = dwarf_signatures.find (info.demangled); dit != dwarf_signatures.end ())
            info.signature = dit->second;
          else
            info.signature = info.demangled;

          info.object_name     = obj_base;
          info.archive_name    = arc_base;
          info.object_full_key = obj_key;
          info.section_index   = shndx;
          info.section_name    = sec.name ();
          info.category        = classify_section (sec);
          info.value           = sym->value ();
          info.size            = sym->esym ().st_size;
          info.section_size    = sec.size ();

          by_section[shndx].push_back (std::move (info));
        }

        for (auto& [shndx, sec_syms] : by_section)
          std::ranges::sort (sec_syms, {}, &defined_symbol_info::value);

        /*
         * Check for RTEMS SYSINIT sections starting with:
         *   .rtemsroset._Sysinit.content.
         */
        std::vector<sysinit_record> sysinits;
        for (int idx = 0; idx < sec_count; ++idx)
        {
          rld::elf::section& sec = ef.get_section (idx);
          const std::string& sname = sec.name ();
          if (!rld::starts_with (sname, std::string (sysinit_section_prefix)))
            continue;

          const std::string order_suffix = sname.substr (sysinit_section_prefix.size ());
          const auto& relocs = sec.get_relocations ();

          for (const auto& rel : relocs)
          {
            const rld::symbols::symbol& target = rel.symbol ();
            std::string handler_name = target.name ();
            std::string handler_demangled = target.demangled ();

            if (target.type () == STT_SECTION &&
                target.section_index () > 0 &&
                target.section_index () < sec_count)
            {
              const uint64_t target_off = static_cast<uint64_t> (rel.addend ());
              if (auto sit = by_section.find (target.section_index ()); sit != by_section.end ())
              {
                for (const auto& candidate : sit->second)
                {
                  if (candidate.value == target_off)
                  {
                    handler_name = candidate.name;
                    handler_demangled = candidate.demangled;
                    break;
                  }
                }
              }
              if (handler_name.empty ())
              {
                rld::elf::section& tsec = ef.get_section (target.section_index ());
                handler_name = std::format ("{}@{}+0x{:x}", obj_base, tsec.name (), rel.addend ());
                handler_demangled = handler_name;
              }
            }

            if (handler_name.empty ())
              continue;

            sysinit_record srec;
            srec.order_key         = order_suffix;
            srec.section_name      = sname;
            srec.section_index     = idx;
            srec.section_size      = sec.size ();
            srec.handler_symbol    = handler_name;
            srec.handler_demangled = handler_demangled;
            srec.manager_name      = infer_rtems_manager (handler_name, sname);
            srec.object_name       = obj_base;
            srec.archive_name      = arc_base;
            sysinits.push_back (std::move (srec));
          }
        }

        if (!sysinits.empty ())
        {
          std::ranges::sort (sysinits, {}, &sysinit_record::order_key);
          object_sysinits_[obj_key] = std::move (sysinits);
        }

        /*
         * Attribute outgoing relocations in each section to the defining symbol(s)
         * in that section.
         */
        for (auto& [shndx, sec_syms] : by_section)
        {
          rld::elf::section& sec = ef.get_section (shndx);
          if (rld::starts_with (sec.name (), std::string (sysinit_section_prefix)))
            continue;

          const auto& relocs = sec.get_relocations ();

          for (const auto& rel : relocs)
          {
            const rld::symbols::symbol& target = rel.symbol ();
            std::string target_name = target.name ();
            std::string target_demangled = target.demangled ();

            if (target.type () == STT_SECTION &&
                target.section_index () > 0 &&
                target.section_index () < sec_count)
            {
              const uint64_t target_off = static_cast<uint64_t> (rel.addend ());
              bool matched = false;
              if (auto sit = by_section.find (target.section_index ()); sit != by_section.end ())
              {
                for (const auto& candidate : sit->second)
                {
                  if (candidate.value == target_off && !candidate.name.empty ())
                  {
                    target_name = candidate.name;
                    target_demangled = candidate.demangled;
                    matched = true;
                    break;
                  }
                }
              }
              if (!matched)
              {
                rld::elf::section& tsec = ef.get_section (target.section_index ());
                target_name = std::format ("{}@{}+0x{:x}", obj_base, tsec.name (), rel.addend ());
                target_demangled = target_name;
              }
            }

            if (target_name.empty ())
              continue;

            const uint64_t r_off = rel.offset ();
            defined_symbol_info* owner = nullptr;

            if (sec_syms.size () == 1)
            {
              owner = &sec_syms[0];
            }
            else
            {
              for (size_t i = 0; i < sec_syms.size (); ++i)
              {
                const uint64_t start = sec_syms[i].value;
                const uint64_t end   = (sec_syms[i].size > 0)
                                         ? (start + sec_syms[i].size)
                                         : ((i + 1 < sec_syms.size ())
                                              ? sec_syms[i + 1].value
                                              : sec.size ());
                if (r_off >= start && r_off < end)
                {
                  owner = &sec_syms[i];
                  break;
                }
              }
              if (owner == nullptr)
                owner = &sec_syms[0];
            }

            owner->callees.push_back (symbol_ref_edge{
              .target_name      = std::move (target_name),
              .target_demangled = std::move (target_demangled),
              .source_section   = sec.name (),
              .reloc_offset     = r_off,
              .reloc_type       = rel.type ()
            });
          }

          /*
           * Deduplicate outgoing edges per symbol while preserving call order.
           */
          for (auto& sinfo : sec_syms)
          {
            std::unordered_set<std::string> seen_targets;
            std::vector<symbol_ref_edge> unique_edges;
            for (auto& edge : sinfo.callees)
            {
              if (edge.target_name == sinfo.name)
                continue;
              if (seen_targets.insert (edge.target_name).second)
                unique_edges.push_back (std::move (edge));
            }
            sinfo.callees = std::move (unique_edges);
          }
        }

        /*
         * Register symbols in global/weak/local lookup tables.
         */
        for (rld::symbols::symbol* sym : syms)
        {
          if (sym == nullptr)
            continue;
          const int shndx = sym->section_index ();
          auto sec_it = by_section.find (shndx);
          if (sec_it == by_section.end ())
            continue;

          for (const auto& sinfo : sec_it->second)
          {
            if (sinfo.name != sym->name ())
              continue;

            if (sym->is_global ())
              globals_.try_emplace (sinfo.name, sinfo);
            else if (sym->is_weak ())
              weaks_.try_emplace (sinfo.name, sinfo);
            else
              locals_.try_emplace (sinfo.name, sinfo);
          }
        }
      }
      catch (...)
      {
        obj.end ();
        obj.close ();
        throw;
      }

      obj.end ();
      obj.close ();
    }

    rld::symbols::table&                                         symbols_;
    std::unordered_set<std::string>                              indexed_objects_;
    std::unordered_map<std::string, defined_symbol_info>         globals_;
    std::unordered_map<std::string, defined_symbol_info>         weaks_;
    std::unordered_map<std::string, defined_symbol_info>         locals_;
    std::unordered_map<std::string, std::vector<sysinit_record>> object_sysinits_;
  };

  struct audit_stats
  {
    size_t root_symbols{0};
    size_t object_files{0};
    size_t archives{0};
    size_t functions{0};
    size_t data_symbols{0};
    size_t symbols_referenced{0};
    size_t unresolved_symbols{0};
    size_t sysinit_handlers{0};
    size_t rtems_managers{0};
    size_t sections_referenced{0};
    size_t call_edges{0};
  };

  struct xref_entry
  {
    std::string              symbol;
    std::string              signature;
    std::string              object_name;
    std::string              archive_name;
    bool                     resolved{false};
    std::vector<std::string> related;
  };

  struct audit_report
  {
    std::vector<std::string>    root_symbols;
    std::vector<call_node>      trees;
    std::vector<sysinit_record> sysinit_records;
    std::vector<std::string>    rtems_managers;
    std::vector<section_record> unique_sections;
    std::vector<std::string>    unresolved_symbols;
    std::vector<xref_entry>     callees_xref;
    std::vector<xref_entry>     callers_xref;
    category_totals             summary;
    audit_stats                 stats;
  };

  class auditor
  {
  public:
    explicit auditor (object_call_graph& graph)
      : graph_ (graph)
    {
    }

    [[nodiscard]] audit_report
    run (const std::vector<std::string>& roots)
    {
      audit_report report;
      report.root_symbols = roots;

      std::unordered_set<std::string>       visited_global;
      std::unordered_set<std::string>       processed_sysinit_objs;
      std::unordered_set<std::string>       referenced_objects;
      std::unordered_set<std::string>       referenced_archives;
      std::unordered_set<std::string>       referenced_functions;
      std::unordered_set<std::string>       referenced_data_syms;
      std::map<std::string, section_record> collected_sections;
      std::map<std::string, sysinit_record> collected_sysinits;
      std::set<std::string>                 manager_set;
      std::set<std::string>                 unresolved_set;
      size_t                                edge_count = 0;

      for (const auto& root : roots)
      {
        std::unordered_set<std::string> active_stack;
        call_node node = build_tree (root,
                                     active_stack,
                                     visited_global,
                                     processed_sysinit_objs,
                                     referenced_objects,
                                     referenced_archives,
                                     referenced_functions,
                                     referenced_data_syms,
                                     collected_sections,
                                     collected_sysinits,
                                     manager_set,
                                     unresolved_set,
                                     edge_count);
        report.trees.push_back (std::move (node));
      }

      for (auto& [key, rec] : collected_sections)
      {
        report.summary.add (rec.category, rec.size);
        report.unique_sections.push_back (std::move (rec));
      }

      std::ranges::sort (report.unique_sections, [] (const section_record& a,
                                                     const section_record& b) {
        if (a.category != b.category)
          return a.category < b.category;
        if (a.object_name != b.object_name)
          return a.object_name < b.object_name;
        return a.section_name < b.section_name;
      });

      for (auto& [key, srec] : collected_sysinits)
        report.sysinit_records.push_back (std::move (srec));

      std::ranges::sort (report.sysinit_records, [] (const sysinit_record& a,
                                                     const sysinit_record& b) {
        if (a.order_key != b.order_key)
          return a.order_key < b.order_key;
        return a.handler_symbol < b.handler_symbol;
      });

      report.rtems_managers.assign (manager_set.begin (), manager_set.end ());
      report.unresolved_symbols.assign (unresolved_set.begin (), unresolved_set.end ());

      /*
       * Build cross-reference tables from the complete call graph:
       * 1. callees_xref: each call and the list of calls made in it
       * 2. callers_xref: each call and what calls it
       */
      struct xref_meta
      {
        std::string           signature;
        std::string           object_name;
        std::string           archive_name;
        bool                  resolved{false};
        std::set<std::string> callees;
        std::set<std::string> callers;
      };
      std::map<std::string, xref_meta> xref_map;

      auto ensure_xref_node = [&] (const call_node& n) -> xref_meta& {
        auto& m = xref_map[n.name];
        if (m.signature.empty ())
          m.signature = !n.signature.empty () ? n.signature : n.name;
        if (n.resolved)
        {
          m.resolved     = true;
          m.signature    = !n.signature.empty () ? n.signature : n.name;
          m.object_name  = n.object_name;
          m.archive_name = n.archive_name;
        }
        return m;
      };

      auto collect_xrefs = [&] (auto& self, const call_node& node) -> void {
        ensure_xref_node (node);
        for (const auto& child : node.children)
        {
          ensure_xref_node (child);
          xref_map[node.name].callees.insert (child.name);
          xref_map[child.name].callers.insert (node.name);
          self (self, child);
        }
      };

      for (const auto& tree : report.trees)
        collect_xrefs (collect_xrefs, tree);

      for (auto& [sym, meta] : xref_map)
      {
        if (meta.resolved)
        {
          xref_entry out_entry;
          out_entry.symbol       = sym;
          out_entry.signature    = meta.signature;
          out_entry.object_name  = meta.object_name;
          out_entry.archive_name = meta.archive_name;
          out_entry.resolved     = meta.resolved;
          out_entry.related.assign (meta.callees.begin (), meta.callees.end ());
          report.callees_xref.push_back (std::move (out_entry));
        }

        xref_entry in_entry;
        in_entry.symbol       = sym;
        in_entry.signature    = meta.signature;
        in_entry.object_name  = meta.object_name;
        in_entry.archive_name = meta.archive_name;
        in_entry.resolved     = meta.resolved;
        in_entry.related.assign (meta.callers.begin (), meta.callers.end ());
        report.callers_xref.push_back (std::move (in_entry));
      }

      report.stats.root_symbols        = report.root_symbols.size ();
      report.stats.object_files        = referenced_objects.size ();
      report.stats.archives            = referenced_archives.size ();
      report.stats.functions           = referenced_functions.size ();
      report.stats.data_symbols        = referenced_data_syms.size ();
      report.stats.symbols_referenced  = visited_global.size ();
      report.stats.unresolved_symbols  = report.unresolved_symbols.size ();
      report.stats.sysinit_handlers    = report.sysinit_records.size ();
      report.stats.rtems_managers      = report.rtems_managers.size ();
      report.stats.sections_referenced = report.unique_sections.size ();
      report.stats.call_edges          = edge_count;

      return report;
    }

  private:
    call_node
    build_tree (const std::string&                     sym_name,
                std::unordered_set<std::string>&       active_stack,
                std::unordered_set<std::string>&       visited_global,
                std::unordered_set<std::string>&       processed_sysinit_objs,
                std::unordered_set<std::string>&       referenced_objects,
                std::unordered_set<std::string>&       referenced_archives,
                std::unordered_set<std::string>&       referenced_functions,
                std::unordered_set<std::string>&       referenced_data_syms,
                std::map<std::string, section_record>& collected_sections,
                std::map<std::string, sysinit_record>& collected_sysinits,
                std::set<std::string>&                 manager_set,
                std::set<std::string>&                 unresolved_set,
                size_t&                                edge_count)
    {
      call_node node;
      node.name      = sym_name;
      node.demangled = sym_name;
      if (sym_name.starts_with ("_Z") || sym_name.starts_with ("_GLOBAL__sub_I_"))
        rld::symbols::demangle_name (sym_name, node.demangled);
      node.signature = node.demangled;

      if (active_stack.contains (sym_name))
      {
        node.resolved = true;
        node.cycle    = true;
        return node;
      }

      const auto* def = graph_.find_symbol (sym_name);
      if (def == nullptr)
      {
        node.resolved = false;
        unresolved_set.insert (sym_name);
        return node;
      }

      node.resolved     = true;
      node.demangled    = def->demangled;
      node.signature    = def->signature;
      node.object_name  = def->object_name;
      node.archive_name = def->archive_name;
      node.section_name = def->section_name;
      node.category     = def->category;
      node.symbol_size  = def->size;
      node.section_size = def->section_size;

      referenced_objects.insert (def->object_full_key);
      if (!def->archive_name.empty ())
        referenced_archives.insert (def->archive_name);

      if (def->category == section_category::code)
        referenced_functions.insert (sym_name);
      else
        referenced_data_syms.insert (sym_name);

      section_record sec_rec;
      sec_rec.object_name   = def->object_name;
      sec_rec.archive_name  = def->archive_name;
      sec_rec.section_name  = def->section_name;
      sec_rec.section_index = def->section_index;
      sec_rec.category      = def->category;
      sec_rec.size          = def->section_size;
      collected_sections.try_emplace (sec_rec.unique_key (), std::move (sec_rec));

      const bool first_visit = visited_global.insert (sym_name).second;
      if (!first_visit)
        return node;

      active_stack.insert (sym_name);

      /*
       * Whenever an object file is pulled into the build, check if that
       * object contains any .rtemsroset._Sysinit.content.* sections. Each
       * SYSINIT entry adds an ordered initialization handler to the build and
       * pulls in its RTEMS manager and transitive call tree.
       */
      if (processed_sysinit_objs.insert (def->object_full_key).second)
      {
        const auto& sysinits = graph_.object_sysinits (def->object_full_key);
        for (const auto& srec : sysinits)
        {
          section_record sys_sec;
          sys_sec.object_name   = srec.object_name;
          sys_sec.archive_name  = srec.archive_name;
          sys_sec.section_name  = srec.section_name;
          sys_sec.section_index = srec.section_index;
          sys_sec.category      = section_category::roconst;
          sys_sec.size          = srec.section_size;
          collected_sections.try_emplace (sys_sec.unique_key (), std::move (sys_sec));

          const std::string sys_key = std::format ("{}|{}|{}",
                                                   srec.order_key,
                                                   srec.handler_symbol,
                                                   srec.object_name);
          collected_sysinits.try_emplace (sys_key, srec);
          if (!srec.manager_name.empty ())
            manager_set.insert (srec.manager_name);

          ++edge_count;
          call_node sys_node = build_tree (srec.handler_symbol,
                                           active_stack,
                                           visited_global,
                                           processed_sysinit_objs,
                                           referenced_objects,
                                           referenced_archives,
                                           referenced_functions,
                                           referenced_data_syms,
                                           collected_sections,
                                           collected_sysinits,
                                           manager_set,
                                           unresolved_set,
                                           edge_count);
          sys_node.is_sysinit      = true;
          sys_node.sysinit_order   = srec.order_key;
          sys_node.sysinit_section = srec.section_name;
          sys_node.rtems_manager   = srec.manager_name;
          node.children.push_back (std::move (sys_node));
        }
      }

      for (const auto& edge : def->callees)
      {
        ++edge_count;
        call_node child = build_tree (edge.target_name,
                                      active_stack,
                                      visited_global,
                                      processed_sysinit_objs,
                                      referenced_objects,
                                      referenced_archives,
                                      referenced_functions,
                                      referenced_data_syms,
                                      collected_sections,
                                      collected_sysinits,
                                      manager_set,
                                      unresolved_set,
                                      edge_count);
        child.target_section = edge.source_section;
        node.children.push_back (std::move (child));
      }

      active_stack.erase (sym_name);
      return node;
    }

    object_call_graph& graph_;
  };

  /* ------------------------------------------------------------------------
   * Output Formatters (txt, md, json)
   *
   * Ordering & Detail Levels:
   * - Default (`report_detail::summary`, no option):
   *     1. Section Usage Summary (code, data, const, bss, other, total)
   *     2. Unresolved Symbols
   *     3. RTEMS Managers Added & RTEMS SYSINIT Table
   *     (no call tree)
   * - `report_detail::calltree` (`--detail calltree` | `--detail calls`):
   *     Adds the Call Tree (call signature + archive:object file).
   * - `report_detail::sections` (`--detail sections`):
   *     Adds the Sections Referenced table after the call tree.
   * - `report_detail::all` (`--detail all` | `--detail full`):
   *     Full report including per-node section/size annotations in the call tree.
   * ------------------------------------------------------------------------ */

  [[nodiscard]] std::string
  format_obj_label (const std::string& archive_name, const std::string& object_name)
  {
    if (archive_name.empty ())
      return object_name;
    return std::format ("{}:{}", archive_name, object_name);
  }

  [[nodiscard]] std::string
  json_escape (std::string_view sv)
  {
    std::string out;
    out.reserve (sv.size () + 8);
    for (unsigned char c : sv)
    {
      switch (c)
      {
        case '"':  out += "\\\""; break;
        case '\\': out += "\\\\"; break;
        case '\b': out += "\\b";  break;
        case '\f': out += "\\f";  break;
        case '\n': out += "\\n";  break;
        case '\r': out += "\\r";  break;
        case '\t': out += "\\t";  break;
        default:
          if (c < 0x20)
            out += std::format ("\\u{:04x}", static_cast<unsigned int> (c));
          else
            out.push_back (static_cast<char> (c));
          break;
      }
    }
    return out;
  }

  void
  render_txt_tree (std::ostream&      out,
                   const call_node&   node,
                   const std::string& prefix,
                   bool               is_last,
                   bool               is_root,
                   report_detail      detail)
  {
    out << prefix;
    if (!is_root)
      out << (is_last ? "`-- " : "|-- ");

    if (node.is_sysinit)
      out << "[SYSINIT " << node.sysinit_order << " | manager=" << node.rtems_manager << "] ";

    out << node.signature;
    if (node.signature != node.name && node.demangled == node.name)
      out << " [" << node.name << "]";

    if (node.cycle)
    {
      out << " (cycle)\n";
      return;
    }
    if (!node.resolved)
    {
      out << " [UNRESOLVED]\n";
      return;
    }

    const std::string obj_label = format_obj_label (node.archive_name, node.object_name);

    if (detail == report_detail::all)
    {
      out << " (" << to_string (node.category)
          << " | " << node.section_name
          << " | sym=" << node.symbol_size << "B"
          << ", sec=" << node.section_size << "B"
          << " | " << obj_label << ")\n";
    }
    else
    {
      out << " (" << obj_label << ")\n";
    }

    const std::string child_prefix = is_root
                                       ? std::string{}
                                       : (prefix + (is_last ? "    " : "|   "));
    for (size_t i = 0; i < node.children.size (); ++i)
    {
      render_txt_tree (out,
                       node.children[i],
                       child_prefix,
                       i + 1 == node.children.size (),
                       false,
                       detail);
    }
  }

  void
  render_txt (std::ostream& out, const audit_report& report, report_detail detail)
  {
    out << "RTEMS Audit - Symbol Call Tree & Section Usage\n"
        << "==============================================\n\n"
        << "Audit Reason: --call argument\n\n"
        << "Calls Traced:\n"
        << "-------------\n";
    for (const auto& sym : report.root_symbols)
      out << "  " << sym << '\n';
    out << '\n';

    /*
     * 1. Usage summary
     */
    out << "Section Usage Summary:\n"
        << "----------------------\n"
        << std::format ("  {:<8} {:>12} bytes  ({} sections)\n",
                        "code:", report.summary.code_bytes, report.summary.code_sections)
        << std::format ("  {:<8} {:>12} bytes  ({} sections)\n",
                        "data:", report.summary.data_bytes, report.summary.data_sections)
        << std::format ("  {:<8} {:>12} bytes  ({} sections)\n",
                        "const:", report.summary.const_bytes, report.summary.const_sections)
        << std::format ("  {:<8} {:>12} bytes  ({} sections)\n",
                        "bss:", report.summary.bss_bytes, report.summary.bss_sections)
        << std::format ("  {:<8} {:>12} bytes  ({} sections)\n",
                        "other:", report.summary.other_bytes, report.summary.other_sections)
        << "  ----------------------------------------\n"
        << std::format ("  {:<8} {:>12} bytes  (code + data + const + bss)\n",
                        "total:", report.summary.total_alloc_bytes ());

    /*
     * 2. Audit statistics table immediately after section usage summary
     */
    out << "\nAudit Statistics:\n"
        << "-----------------\n"
        << std::format ("  {:<24} {:>10}\n", "Calls traced:", report.stats.root_symbols)
        << std::format ("  {:<24} {:>10}\n", "Archives referenced:", report.stats.archives)
        << std::format ("  {:<24} {:>10}\n", "Object files:", report.stats.object_files)
        << std::format ("  {:<24} {:>10}\n", "Functions:", report.stats.functions)
        << std::format ("  {:<24} {:>10}\n", "Data symbols:", report.stats.data_symbols)
        << std::format ("  {:<24} {:>10}\n", "Symbols referenced:", report.stats.symbols_referenced)
        << std::format ("  {:<24} {:>10}\n", "Call edges:", report.stats.call_edges)
        << std::format ("  {:<24} {:>10}\n", "Sections referenced:", report.stats.sections_referenced)
        << std::format ("  {:<24} {:>10}\n", "SYSINIT handlers:", report.stats.sysinit_handlers)
        << std::format ("  {:<24} {:>10}\n", "RTEMS managers:", report.stats.rtems_managers)
        << std::format ("  {:<24} {:>10}\n", "Unresolved symbols:", report.stats.unresolved_symbols);

    /*
     * 3. Unresolved symbols
     */
    out << "\nUnresolved Symbols:\n"
        << "-------------------\n";
    if (report.unresolved_symbols.empty ())
    {
      out << "  (none)\n";
    }
    else
    {
      for (const auto& u : report.unresolved_symbols)
        out << "  " << u << '\n';
    }

    /*
     * 3. RTEMS Managers & SYSINIT table (always included in default summary and above)
     */
    out << "\nRTEMS Managers Added (via SYSINIT):\n"
        << "------------------------------------\n";
    if (report.rtems_managers.empty ())
    {
      out << "  (none)\n";
    }
    else
    {
      for (const auto& mgr : report.rtems_managers)
        out << "  - " << mgr << '\n';
    }

    out << "\nRTEMS SYSINIT Table:\n"
        << "--------------------\n";
    if (report.sysinit_records.empty ())
    {
      out << "  (none)\n";
    }
    else
    {
      size_t w_order   = std::string_view ("Order").size ();
      size_t w_manager = std::string_view ("Manager").size ();
      size_t w_handler = std::string_view ("Handler").size ();
      size_t w_object  = std::string_view ("Object").size ();

      for (const auto& s : report.sysinit_records)
      {
        w_order   = std::max (w_order, s.order_key.size ());
        w_manager = std::max (w_manager, s.manager_name.size ());
        w_handler = std::max (w_handler, s.handler_demangled.size ());
        w_object  = std::max (w_object, format_obj_label (s.archive_name, s.object_name).size ());
      }

      out << std::format ("{:<{}} {:<{}} {:<{}} {}\n",
                          "Order", w_order,
                          "Manager", w_manager,
                          "Handler", w_handler,
                          "Object")
          << std::format ("{} {} {} {}\n",
                          std::string (w_order, '-'),
                          std::string (w_manager, '-'),
                          std::string (w_handler, '-'),
                          std::string (w_object, '-'));
      for (const auto& s : report.sysinit_records)
      {
        out << std::format ("{:<{}} {:<{}} {:<{}} {}\n",
                            s.order_key, w_order,
                            s.manager_name, w_manager,
                            s.handler_demangled, w_handler,
                            format_obj_label (s.archive_name, s.object_name));
      }
    }

    /*
     * 4. Call Tree & Cross-Reference Tables (--detail calltree, sections, or all/full)
     */
    if (detail != report_detail::summary)
    {
      out << "\nCall Tree:\n"
          << "----------\n";
      for (const auto& tree : report.trees)
        render_txt_tree (out, tree, "", true, true, detail);

      out << "\nCross-Reference: Calls Made By Each Function (Caller -> Callees):\n"
          << "----------------------------------------------------------------\n";
      if (report.callees_xref.empty ())
      {
        out << "  (none)\n";
      }
      else
      {
        size_t w_caller = std::string_view ("Caller").size ();
        size_t w_object = std::string_view ("Object").size ();
        size_t w_calls  = std::string_view ("Calls Made").size ();

        for (const auto& entry : report.callees_xref)
        {
          const std::string& label = entry.symbol;
          w_caller = std::max (w_caller, label.size ());
          w_object = std::max (w_object, format_obj_label (entry.archive_name, entry.object_name).size ());
          if (entry.related.empty ())
          {
            w_calls = std::max (w_calls, std::string_view ("(none)").size ());
          }
          else
          {
            for (const auto& rel : entry.related)
              w_calls = std::max (w_calls, rel.size ());
          }
        }

        out << std::format ("{:<{}} {:<{}} {}\n",
                            "Caller", w_caller,
                            "Calls Made", w_calls,
                            "Object")
            << std::format ("{} {} {}\n",
                            std::string (w_caller, '-'),
                            std::string (w_calls, '-'),
                            std::string (w_object, '-'));
        for (const auto& entry : report.callees_xref)
        {
          const std::string& label = entry.symbol;
          const std::string obj_label = format_obj_label (entry.archive_name, entry.object_name);
          if (entry.related.empty ())
          {
            out << std::format ("{:<{}} {:<{}} {}\n", label, w_caller, "(none)", w_calls, obj_label);
          }
          else
          {
            for (size_t i = 0; i < entry.related.size (); ++i)
            {
              if (i == 0)
                out << std::format ("{:<{}} {:<{}} {}\n", label, w_caller, entry.related[i], w_calls, obj_label);
              else
                out << std::format ("{:<{}} {:<{}} {}\n", "", w_caller, entry.related[i], w_calls, "");
            }
          }
        }
      }

      out << "\nCross-Reference: Callers Of Each Function (Callee <- Callers):\n"
          << "--------------------------------------------------------------\n";
      if (report.callers_xref.empty ())
      {
        out << "  (none)\n";
      }
      else
      {
        size_t w_callee    = std::string_view ("Callee").size ();
        size_t w_object    = std::string_view ("Object").size ();
        size_t w_called_by = std::string_view ("Called By").size ();

        for (const auto& entry : report.callers_xref)
        {
          const std::string& label = entry.symbol;
          const std::string obj_label = entry.resolved
                                          ? format_obj_label (entry.archive_name, entry.object_name)
                                          : "[UNRESOLVED]";
          w_callee = std::max (w_callee, label.size ());
          w_object = std::max (w_object, obj_label.size ());
          if (entry.related.empty ())
          {
            w_called_by = std::max (w_called_by, std::string_view ("(root)").size ());
          }
          else
          {
            for (const auto& rel : entry.related)
              w_called_by = std::max (w_called_by, rel.size ());
          }
        }

        out << std::format ("{:<{}} {:<{}} {}\n",
                            "Callee", w_callee,
                            "Called By", w_called_by,
                            "Object")
            << std::format ("{} {} {}\n",
                            std::string (w_callee, '-'),
                            std::string (w_called_by, '-'),
                            std::string (w_object, '-'));
        for (const auto& entry : report.callers_xref)
        {
          const std::string& label = entry.symbol;
          const std::string obj_label = entry.resolved
                                          ? format_obj_label (entry.archive_name, entry.object_name)
                                          : "[UNRESOLVED]";
          if (entry.related.empty ())
          {
            out << std::format ("{:<{}} {:<{}} {}\n", label, w_callee, "(root)", w_called_by, obj_label);
          }
          else
          {
            for (size_t i = 0; i < entry.related.size (); ++i)
            {
              if (i == 0)
                out << std::format ("{:<{}} {:<{}} {}\n", label, w_callee, entry.related[i], w_called_by, obj_label);
              else
                out << std::format ("{:<{}} {:<{}} {}\n", "", w_callee, entry.related[i], w_called_by, "");
            }
          }
        }
      }
    }

    /*
     * 5. Sections table (--detail sections or --detail all/full)
     */
    if (detail == report_detail::sections || detail == report_detail::all)
    {
      out << "\nSections Referenced in Call Tree:\n"
          << "---------------------------------\n";
      if (report.unique_sections.empty ())
      {
        out << "  (none)\n";
      }
      else
      {
        size_t w_type    = std::string_view ("Type").size ();
        size_t w_size    = std::string_view ("Size (B)").size ();
        size_t w_section = std::string_view ("Section").size ();
        size_t w_object  = std::string_view ("Object").size ();

        for (const auto& sec : report.unique_sections)
        {
          w_type    = std::max (w_type, to_string (sec.category).size ());
          w_size    = std::max (w_size, std::to_string (sec.size).size ());
          w_section = std::max (w_section, sec.section_name.size ());
          w_object  = std::max (w_object, format_obj_label (sec.archive_name, sec.object_name).size ());
        }

        out << std::format ("{:<{}} {:>{}}  {:<{}} {}\n",
                            "Type", w_type,
                            "Size (B)", w_size,
                            "Section", w_section,
                            "Object")
            << std::format ("{} {}  {} {}\n",
                            std::string (w_type, '-'),
                            std::string (w_size, '-'),
                            std::string (w_section, '-'),
                            std::string (w_object, '-'));

        for (const auto& sec : report.unique_sections)
        {
          out << std::format ("{:<{}} {:>{}}  {:<{}} {}\n",
                              to_string (sec.category), w_type,
                              sec.size, w_size,
                              sec.section_name, w_section,
                              format_obj_label (sec.archive_name, sec.object_name));
        }
      }
    }
  }

  void
  render_md_tree (std::ostream&    out,
                  const call_node& node,
                  size_t           depth,
                  report_detail    detail)
  {
    std::string indent (depth * 2, ' ');
    out << indent << "- ";
    if (node.is_sysinit)
      out << "**[SYSINIT `" << node.sysinit_order << "` | Manager: `" << node.rtems_manager << "`]** ";

    out << "**`" << node.signature << "`**";
    if (node.signature != node.name && node.demangled == node.name)
      out << " (`" << node.name << "`)";

    if (node.cycle)
    {
      out << " — *(cycle)*\n";
      return;
    }
    if (!node.resolved)
    {
      out << " — **UNRESOLVED**\n";
      return;
    }

    const std::string obj_label = format_obj_label (node.archive_name, node.object_name);

    if (detail == report_detail::all)
    {
      out << std::format (" — `{}` | `{}` | sym: {} B, sec: {} B | `{}`\n",
                          to_string (node.category),
                          node.section_name,
                          node.symbol_size,
                          node.section_size,
                          obj_label);
    }
    else
    {
      out << std::format (" — `{}`\n", obj_label);
    }

    for (const auto& child : node.children)
      render_md_tree (out, child, depth + 1, detail);
  }

  void
  render_md (std::ostream& out, const audit_report& report, report_detail detail)
  {
    out << "# RTEMS Audit - Symbol Call Tree & Section Usage\n\n"
        << "_Audit Reason: `--call` argument_\n\n"
        << "## Calls Traced\n\n";
    for (const auto& sym : report.root_symbols)
      out << "- `" << sym << "`\n";
    out << "\n## Summary\n\n"
        << "| Category | Sections | Size (Bytes) |\n"
        << "| :--- | ---: | ---: |\n"
        << std::format ("| **code** | {} | {} |\n",
                        report.summary.code_sections, report.summary.code_bytes)
        << std::format ("| **data** | {} | {} |\n",
                        report.summary.data_sections, report.summary.data_bytes)
        << std::format ("| **const** | {} | {} |\n",
                        report.summary.const_sections, report.summary.const_bytes)
        << std::format ("| **bss** | {} | {} |\n",
                        report.summary.bss_sections, report.summary.bss_bytes)
        << std::format ("| **other** | {} | {} |\n",
                        report.summary.other_sections, report.summary.other_bytes)
        << std::format ("| **Total (Allocatable)** | **{}** | **{}** |\n\n",
                        report.summary.code_sections +
                          report.summary.data_sections +
                          report.summary.const_sections +
                          report.summary.bss_sections,
                        report.summary.total_alloc_bytes ());

    out << "## Audit Statistics\n\n"
        << "| Metric | Count |\n"
        << "| :--- | ---: |\n"
        << std::format ("| Calls traced | {} |\n", report.stats.root_symbols)
        << std::format ("| Archives referenced | {} |\n", report.stats.archives)
        << std::format ("| Object files | {} |\n", report.stats.object_files)
        << std::format ("| Functions | {} |\n", report.stats.functions)
        << std::format ("| Data symbols | {} |\n", report.stats.data_symbols)
        << std::format ("| Symbols referenced | {} |\n", report.stats.symbols_referenced)
        << std::format ("| Call edges | {} |\n", report.stats.call_edges)
        << std::format ("| Sections referenced | {} |\n", report.stats.sections_referenced)
        << std::format ("| SYSINIT handlers | {} |\n", report.stats.sysinit_handlers)
        << std::format ("| RTEMS managers | {} |\n", report.stats.rtems_managers)
        << std::format ("| Unresolved symbols | {} |\n\n", report.stats.unresolved_symbols);

    out << "## Unresolved Symbols\n\n";
    if (report.unresolved_symbols.empty ())
    {
      out << "_None_\n\n";
    }
    else
    {
      for (const auto& u : report.unresolved_symbols)
        out << "- `" << u << "`\n";
      out << '\n';
    }

    out << "## RTEMS Managers Added\n\n";
    if (report.rtems_managers.empty ())
    {
      out << "_None_\n\n";
    }
    else
    {
      for (const auto& mgr : report.rtems_managers)
        out << "- **`" << mgr << "`**\n";
      out << '\n';
    }

    out << "## RTEMS SYSINIT Records\n\n";
    if (report.sysinit_records.empty ())
    {
      out << "_None_\n";
    }
    else
    {
      out << "| Order | Manager | Handler | Section | Object |\n"
          << "| :--- | :--- | :--- | :--- | :--- |\n";
      for (const auto& s : report.sysinit_records)
      {
        out << std::format ("| `{}` | `{}` | `{}` | `{}` | `{}` |\n",
                            s.order_key,
                            s.manager_name,
                            s.handler_demangled,
                            s.section_name,
                            format_obj_label (s.archive_name, s.object_name));
      }
    }

    if (detail != report_detail::summary)
    {
      out << "\n## Call Tree\n\n";
      for (const auto& tree : report.trees)
        render_md_tree (out, tree, 0, detail);

      out << "\n## Cross-Reference: Calls Made By Each Function\n\n";
      if (report.callees_xref.empty ())
      {
        out << "_None_\n";
      }
      else
      {
        out << "| Caller | Calls Made | Object |\n"
            << "| :--- | :--- | :--- |\n";
        for (const auto& entry : report.callees_xref)
        {
          const std::string& label = entry.symbol;
          const std::string obj_label = format_obj_label (entry.archive_name, entry.object_name);
          std::string calls_list;
          if (entry.related.empty ())
          {
            calls_list = "_None_";
          }
          else
          {
            for (size_t i = 0; i < entry.related.size (); ++i)
            {
              if (i > 0)
                calls_list += ", ";
              calls_list += "`" + entry.related[i] + "`";
            }
          }
          out << std::format ("| `{}` | {} | `{}` |\n", label, calls_list, obj_label);
        }
      }

      out << "\n## Cross-Reference: Callers Of Each Function\n\n";
      if (report.callers_xref.empty ())
      {
        out << "_None_\n";
      }
      else
      {
        out << "| Callee | Called By | Object |\n"
            << "| :--- | :--- | :--- |\n";
        for (const auto& entry : report.callers_xref)
        {
          const std::string& label = entry.symbol;
          const std::string obj_label = entry.resolved
                                          ? ("`" + format_obj_label (entry.archive_name, entry.object_name) + "`")
                                          : "**UNRESOLVED**";
          std::string callers_list;
          if (entry.related.empty ())
          {
            callers_list = "_Root_";
          }
          else
          {
            for (size_t i = 0; i < entry.related.size (); ++i)
            {
              if (i > 0)
                callers_list += ", ";
              callers_list += "`" + entry.related[i] + "`";
            }
          }
          out << std::format ("| `{}` | {} | {} |\n", label, callers_list, obj_label);
        }
      }
    }

    if (detail == report_detail::sections || detail == report_detail::all)
    {
      out << "\n## Sections Referenced\n\n"
          << "| Type | Size (Bytes) | Section | Object |\n"
          << "| :--- | ---: | :--- | :--- |\n";

      for (const auto& sec : report.unique_sections)
      {
        out << std::format ("| `{}` | {} | `{}` | `{}` |\n",
                            to_string (sec.category),
                            sec.size,
                            sec.section_name,
                            format_obj_label (sec.archive_name, sec.object_name));
      }
    }
  }

  void
  render_json_node (std::ostream&    out,
                    const call_node& node,
                    size_t           indent,
                    report_detail    detail)
  {
    std::string pad (indent, ' ');
    std::string pad2 (indent + 2, ' ');

    out << pad << "{\n"
        << pad2 << "\"name\": \"" << json_escape (node.name) << "\",\n"
        << pad2 << "\"signature\": \"" << json_escape (node.signature) << "\",\n"
        << pad2 << "\"resolved\": " << (node.resolved ? "true" : "false") << ",\n"
        << pad2 << "\"cycle\": " << (node.cycle ? "true" : "false") << ",\n"
        << pad2 << "\"object\": \"" << json_escape (node.object_name) << "\",\n"
        << pad2 << "\"archive\": \"" << json_escape (node.archive_name) << "\",\n";

    if (detail == report_detail::all)
    {
      out << pad2 << "\"demangled\": \"" << json_escape (node.demangled) << "\",\n"
          << pad2 << "\"is_sysinit\": " << (node.is_sysinit ? "true" : "false") << ",\n";
      if (node.is_sysinit)
      {
        out << pad2 << "\"sysinit_order\": \"" << json_escape (node.sysinit_order) << "\",\n"
            << pad2 << "\"sysinit_section\": \"" << json_escape (node.sysinit_section) << "\",\n"
            << pad2 << "\"rtems_manager\": \"" << json_escape (node.rtems_manager) << "\",\n";
      }
      out << pad2 << "\"category\": \"" << to_string (node.category) << "\",\n"
          << pad2 << "\"section\": \"" << json_escape (node.section_name) << "\",\n"
          << pad2 << "\"symbol_size\": " << node.symbol_size << ",\n"
          << pad2 << "\"section_size\": " << node.section_size << ",\n";
    }

    out << pad2 << "\"calls\": [";

    if (node.children.empty ())
    {
      out << "]\n";
    }
    else
    {
      out << "\n";
      for (size_t i = 0; i < node.children.size (); ++i)
      {
        render_json_node (out, node.children[i], indent + 4, detail);
        out << (i + 1 < node.children.size () ? ",\n" : "\n");
      }
      out << pad2 << "]\n";
    }
    out << pad << "}";
  }

  void
  render_json (std::ostream& out, const audit_report& report, report_detail detail)
  {
    out << "{\n"
        << "  \"title\": \"RTEMS Audit - Symbol Call Tree & Section Usage\",\n"
        << "  \"audit_reason\": \"--call argument\",\n"
        << "  \"calls_traced\": [";
    for (size_t i = 0; i < report.root_symbols.size (); ++i)
    {
      out << "\"" << json_escape (report.root_symbols[i]) << "\""
          << (i + 1 < report.root_symbols.size () ? ", " : "");
    }
    out << "],\n"
        << "  \"summary\": {\n"
        << "    \"code\": { \"bytes\": " << report.summary.code_bytes
        << ", \"sections\": " << report.summary.code_sections << " },\n"
        << "    \"data\": { \"bytes\": " << report.summary.data_bytes
        << ", \"sections\": " << report.summary.data_sections << " },\n"
        << "    \"const\": { \"bytes\": " << report.summary.const_bytes
        << ", \"sections\": " << report.summary.const_sections << " },\n"
        << "    \"bss\": { \"bytes\": " << report.summary.bss_bytes
        << ", \"sections\": " << report.summary.bss_sections << " },\n"
        << "    \"other\": { \"bytes\": " << report.summary.other_bytes
        << ", \"sections\": " << report.summary.other_sections << " },\n"
        << "    \"total_alloc_bytes\": " << report.summary.total_alloc_bytes () << "\n"
        << "  },\n"
        << "  \"stats\": {\n"
        << "    \"calls_traced\": " << report.stats.root_symbols << ",\n"
        << "    \"archives\": " << report.stats.archives << ",\n"
        << "    \"object_files\": " << report.stats.object_files << ",\n"
        << "    \"functions\": " << report.stats.functions << ",\n"
        << "    \"data_symbols\": " << report.stats.data_symbols << ",\n"
        << "    \"symbols_referenced\": " << report.stats.symbols_referenced << ",\n"
        << "    \"call_edges\": " << report.stats.call_edges << ",\n"
        << "    \"sections_referenced\": " << report.stats.sections_referenced << ",\n"
        << "    \"sysinit_handlers\": " << report.stats.sysinit_handlers << ",\n"
        << "    \"rtems_managers\": " << report.stats.rtems_managers << ",\n"
        << "    \"unresolved_symbols\": " << report.stats.unresolved_symbols << "\n"
        << "  },\n";

    out << "  \"unresolved_symbols\": [";
    for (size_t i = 0; i < report.unresolved_symbols.size (); ++i)
    {
      out << "\"" << json_escape (report.unresolved_symbols[i]) << "\""
          << (i + 1 < report.unresolved_symbols.size () ? ", " : "");
    }
    out << "],\n";

    out << "  \"rtems_managers\": [";
    for (size_t i = 0; i < report.rtems_managers.size (); ++i)
    {
      out << "\"" << json_escape (report.rtems_managers[i]) << "\""
          << (i + 1 < report.rtems_managers.size () ? ", " : "");
    }
    out << "],\n";

    out << "  \"sysinit\": [\n";
    for (size_t i = 0; i < report.sysinit_records.size (); ++i)
    {
      const auto& s = report.sysinit_records[i];
      out << "    {\n"
          << "      \"order\": \"" << json_escape (s.order_key) << "\",\n"
          << "      \"manager\": \"" << json_escape (s.manager_name) << "\",\n"
          << "      \"handler\": \"" << json_escape (s.handler_symbol) << "\",\n"
          << "      \"handler_demangled\": \"" << json_escape (s.handler_demangled) << "\",\n"
          << "      \"section\": \"" << json_escape (s.section_name) << "\",\n"
          << "      \"object\": \"" << json_escape (s.object_name) << "\",\n"
          << "      \"archive\": \"" << json_escape (s.archive_name) << "\"\n"
          << "    }" << (i + 1 < report.sysinit_records.size () ? ",\n" : "\n");
    }
    out << "  ]";

    if (detail != report_detail::summary)
    {
      out << ",\n  \"call_tree\": [\n";
      for (size_t i = 0; i < report.trees.size (); ++i)
      {
        render_json_node (out, report.trees[i], 4, detail);
        out << (i + 1 < report.trees.size () ? ",\n" : "\n");
      }
      out << "  ]";

      out << ",\n  \"xref_callees\": [\n";
      for (size_t i = 0; i < report.callees_xref.size (); ++i)
      {
        const auto& e = report.callees_xref[i];
        out << "    {\n"
            << "      \"caller\": \"" << json_escape (e.symbol) << "\",\n"
            << "      \"signature\": \"" << json_escape (e.signature) << "\",\n"
            << "      \"object\": \"" << json_escape (e.object_name) << "\",\n"
            << "      \"archive\": \"" << json_escape (e.archive_name) << "\",\n"
            << "      \"calls\": [";
        for (size_t j = 0; j < e.related.size (); ++j)
        {
          out << "\"" << json_escape (e.related[j]) << "\""
              << (j + 1 < e.related.size () ? ", " : "");
        }
        out << "]\n    }" << (i + 1 < report.callees_xref.size () ? ",\n" : "\n");
      }
      out << "  ]";

      out << ",\n  \"xref_callers\": [\n";
      for (size_t i = 0; i < report.callers_xref.size (); ++i)
      {
        const auto& e = report.callers_xref[i];
        out << "    {\n"
            << "      \"callee\": \"" << json_escape (e.symbol) << "\",\n"
            << "      \"signature\": \"" << json_escape (e.signature) << "\",\n"
            << "      \"resolved\": " << (e.resolved ? "true" : "false") << ",\n"
            << "      \"object\": \"" << json_escape (e.object_name) << "\",\n"
            << "      \"archive\": \"" << json_escape (e.archive_name) << "\",\n"
            << "      \"called_by\": [";
        for (size_t j = 0; j < e.related.size (); ++j)
        {
          out << "\"" << json_escape (e.related[j]) << "\""
              << (j + 1 < e.related.size () ? ", " : "");
        }
        out << "]\n    }" << (i + 1 < report.callers_xref.size () ? ",\n" : "\n");
      }
      out << "  ]";
    }

    if (detail == report_detail::sections || detail == report_detail::all)
    {
      out << ",\n  \"sections\": [\n";
      for (size_t i = 0; i < report.unique_sections.size (); ++i)
      {
        const auto& s = report.unique_sections[i];
        out << "    {\n"
            << "      \"type\": \"" << to_string (s.category) << "\",\n"
            << "      \"size\": " << s.size << ",\n"
            << "      \"section\": \"" << json_escape (s.section_name) << "\",\n"
            << "      \"object\": \"" << json_escape (s.object_name) << "\",\n"
            << "      \"archive\": \"" << json_escape (s.archive_name) << "\"\n"
            << "    }" << (i + 1 < report.unique_sections.size () ? ",\n" : "\n");
      }
      out << "  ]";
    }

    out << "\n}\n";
  }

  /* ------------------------------------------------------------------------
   * Symbol File Parser & Toolchain/BSP Path Helpers (using rld.h & rld-cc.h)
   * ------------------------------------------------------------------------ */

  void
  load_symbols_from_file (const std::string&        file_path,
                          std::vector<std::string>& symbols_out)
  {
    std::ifstream in (file_path);
    if (!in)
      throw rld::error ("cannot open symbol list file: " + file_path, "options");

    std::string line;
    while (std::getline (in, line))
    {
      if (auto comment_pos = line.find ('#'); comment_pos != std::string::npos)
        line.erase (comment_pos);

      const std::string trimmed = rld::trim (line);
      if (!trimmed.empty ())
        symbols_out.push_back (trimmed);
    }
  }

  [[nodiscard]] output_format
  parse_format (std::string_view fmt, const std::string& output_path)
  {
    if (!fmt.empty ())
    {
      if (fmt == "txt" || fmt == "text")
        return output_format::txt;
      if (fmt == "md" || fmt == "markdown")
        return output_format::md;
      if (fmt == "json")
        return output_format::json;
      throw rld::error ("invalid output format: " + std::string (fmt), "options");
    }

    if (!output_path.empty () && output_path != "-")
    {
      const std::string ext = rld::tolower (rld::path::extension (output_path));
      if (ext == ".json")
        return output_format::json;
      if (ext == ".md" || ext == ".markdown")
        return output_format::md;
    }
    return output_format::txt;
  }

  [[nodiscard]] report_detail
  parse_detail (std::string_view spec, output_format fmt)
  {
    if (spec.empty ())
      return (fmt == output_format::json) ? report_detail::all : report_detail::summary;
    if (spec == "summary" || spec == "default")
      return report_detail::summary;
    if (spec == "calltree" || spec == "call-tree" || spec == "calls" || spec == "tree")
      return report_detail::calltree;
    if (spec == "sections" || spec == "section")
      return report_detail::sections;
    if (spec == "all" || spec == "full")
      return report_detail::all;
    throw rld::error ("invalid detail level: " + std::string (spec) +
                        " (expected: summary, calltree, sections, all, or full)",
                      "options");
  }

  /**
   * Parse the default RTEMS libraries list (comma or space separated).
   */
  [[nodiscard]] std::vector<std::string>
  parse_rtems_lib_list (const std::string& spec)
  {
    std::vector<std::string> result;
    rld::strings items;

    std::string normalized = rld::find_replace (spec, ",", " ");
    rld::split (items, normalized, ' ', true, true, false);

    for (auto& item : items)
    {
      if (item.empty ())
        continue;
      if (!rld::starts_with (item, "lib"))
        item = "lib" + item;
      if (rld::path::extension (item) != ".a")
        item += ".a";
      if (std::ranges::find (result, item) == result.end ())
        result.push_back (std::move (item));
    }
    return result;
  }

  /**
   * Resolve the target C compiler path when --cc (-C) is not explicitly set:
   * - If --rtems-tools is given, look under <rtems-tools>/bin/<arch>-rtems<ver>-gcc
   * - Else if --rtems is given, look under <rtems>/bin/<arch>-rtems<ver>-gcc
   * - Else rely on exec-prefix in PATH (detected from arch/bsp or object files).
   */
  void
  configure_toolchain (const std::string&      rtems_path,
                       const std::string&      rtems_tools_path,
                       const std::string&      rtems_arch_bsp,
                       const rld::path::paths& objects)
  {
    std::string arch;
    if (!rtems_arch_bsp.empty ())
    {
      rld::strings parts;
      rld::split (parts, rtems_arch_bsp, '/');
      if (!parts.empty () && !parts[0].empty ())
        arch = parts[0];
    }

    if (!rld::cc::is_cc_set () && !rld::cc::is_exec_prefix_set ())
    {
      if (!arch.empty ())
        rld::cc::set_exec_prefix (arch);
      else if (!objects.empty ())
        rld::cc::set_exec_prefix (rld::elf::machine_type ());
    }

    if (!rld::cc::is_cc_set ())
    {
      const std::string tools_root = !rtems_tools_path.empty ()
                                       ? rtems_tools_path
                                       : rtems_path;
      const std::string prefix = rld::cc::get_exec_prefix ();

      if (!tools_root.empty () && !prefix.empty ())
      {
        std::string bin_dir;
        rld::path::path_join (tools_root, "bin", bin_dir);

        const std::string cc_exe =
          prefix + "-rtems" + rld::rtems::version () + "-gcc";

        std::string cc_candidate;
        rld::path::path_join (bin_dir, cc_exe, cc_candidate);

        if (rld::path::check_file (cc_candidate))
        {
          rld::cc::set_cc (cc_candidate);
        }
        else if (!rtems_tools_path.empty ())
        {
          throw rld::error ("compiler not found under --rtems-tools/bin: " + cc_candidate,
                            "options");
        }
      }
    }
  }

  /**
   * Append the RTEMS BSP library directory (<rtems>/<arch>-rtems<ver>/<bsp>/lib
   * or <rtems>/<arch>/<bsp>/lib) onto libpaths.
   */
  void
  add_rtems_bsp_libpath (const std::string& rtems_path,
                         const std::string& rtems_arch_bsp,
                         rld::path::paths&  libpaths)
  {
    const std::string root = !rtems_path.empty () ? rtems_path : rld::get_prefix ();
    if (!root.empty () && !rtems_arch_bsp.empty ())
    {
      rld::strings parts;
      rld::split (parts, rtems_arch_bsp, '/');

      std::vector<std::string> candidate_bsp_dirs;
      if (parts.size () == 2 && !parts[0].empty () && !parts[1].empty ())
      {
        std::string target_dir;
        rld::path::path_join (root,
                              parts[0] + "-rtems" + rld::rtems::version (),
                              target_dir);
        std::string versioned_bsp_dir;
        rld::path::path_join (target_dir, parts[1], versioned_bsp_dir);
        candidate_bsp_dirs.push_back (versioned_bsp_dir);
      }

      std::string plain_bsp_dir;
      rld::path::path_join (root, rtems_arch_bsp, plain_bsp_dir);
      candidate_bsp_dirs.push_back (plain_bsp_dir);

      for (const auto& bsp_dir : candidate_bsp_dirs)
      {
        std::string bsp_lib_dir;
        rld::path::path_join (bsp_dir, "lib", bsp_lib_dir);

        if (rld::path::check_directory (bsp_lib_dir))
        {
          if (std::ranges::find (libpaths, bsp_lib_dir) == libpaths.end ())
            libpaths.push_back (bsp_lib_dir);
        }
      }
    }
  }

  /**
   * Append the default RTEMS library set (default: librtemscpu.a, librtemsbsp.a,
   * or overridden via --rtems-libs) onto libraries. Ignored when --no-stdlibs (-n)
   * is active.
   */
  void
  add_rtems_default_libs (const std::vector<std::string>& rtems_default_libs,
                          bool                            rtems_libs_overridden,
                          rld::path::paths&               libpaths,
                          rld::path::paths&               libraries)
  {
    for (const auto& archive_name : rtems_default_libs)
    {
      if (rld::verbose () >= RLD_VERBOSE_INFO)
        std::cout << "rtems::stdlib: " << archive_name << '\n';

      std::string found_path;
      rld::path::find_file (found_path, archive_name, libpaths);
      if (!found_path.empty ())
      {
        if (std::ranges::find (libraries, found_path) == libraries.end ())
          libraries.push_back (found_path);
      }
      else if (rtems_libs_overridden)
      {
        throw rld::error ("RTEMS library not found: " + archive_name,
                          "getting default RTEMS libs");
      }
    }
  }
} // namespace rtems::audit

static struct option audit_opts[] = {
  { "help",        no_argument,       nullptr, 'h' },
  { "version",     no_argument,       nullptr, 'V' },
  { "verbose",     no_argument,       nullptr, 'v' },
  { "output",      required_argument, nullptr, 'o' },
  { "out-format",  required_argument, nullptr, 'O' },
  { "detail",      required_argument, nullptr, 'D' },
  { "call",        required_argument, nullptr, 'S' },
  { "symbol-file", required_argument, nullptr, 'f' },
  { "lib-path",    required_argument, nullptr, 'L' },
  { "lib",         required_argument, nullptr, 'l' },
  { "rtems-libs",  required_argument, nullptr, 'R' },
  { "no-stdlibs",  no_argument,       nullptr, 'n' },
  { "cc",          required_argument, nullptr, 'C' },
  { "exec-prefix", required_argument, nullptr, 'E' },
  { "cflags",      required_argument, nullptr, 'c' },
  { "rtems",       required_argument, nullptr, 'r' },
  { "rtems-tools", required_argument, nullptr, 't' },
  { "rtems-bsp",   required_argument, nullptr, 'B' },
  { nullptr,       0,                 nullptr,  0  }
};

static void
usage (int exit_code)
{
  std::cout << "rtems-audit [options] [symbols...] [objects/archives...]\n"
            << "Options and arguments:\n"
            << " -h                : help (also --help)\n"
            << " -V                : print version number and exit (also --version)\n"
            << " -v                : verbose (can supply multiple times) (also --verbose)\n"
            << " -o file           : audit output file, defaults to stdout (also --output)\n"
            << " -O format         : output format: txt, md, json (also --out-format)\n"
            << " -D level          : report detail level: summary (default for txt/md), calltree,\n"
            << "                     sections, all, full (default for json) (also --detail)\n"
            << " --call sym        : root symbol to audit, may be repeated\n"
            << " -f file           : file containing root symbols, one per line (also --symbol-file)\n"
            << " -L path           : path to a library, add multiple for more paths (also --lib-path)\n"
            << " -l lib            : add lib to the libraries searched (also --lib)\n"
            << " -R libs           : override default RTEMS libraries (default: librtemscpu,librtemsbsp)\n"
            << "                     (also --rtems-libs; ignored if -n / --no-stdlibs is set)\n"
            << " -n                : do not search standard RTEMS/GCC libraries (also --no-stdlibs)\n"
            << " -C file           : execute file as the target C compiler (also --cc)\n"
            << " -E prefix         : the RTEMS tool prefix (also --exec-prefix)\n"
            << " -c cflags         : C compiler flags (also --cflags)\n"
            << " -r path           : RTEMS BSP install path (also --rtems)\n"
            << " -t path           : RTEMS tools install path (also --rtems-tools)\n"
            << " -B bsp            : RTEMS arch/bsp (also --rtems-bsp)\n"
            << "Detail Levels:\n"
            << " summary           - Usage summary, unresolved symbols, RTEMS managers, and SYSINIT table (default)\n"
            << " calltree | calls  - Adds the call tree (call signature + archive:object)\n"
            << " sections          - Adds the table of ELF sections referenced in the call tree\n"
            << " all | full        - Full report with per-node sections/sizes in the call tree\n"
            << "Output Formats:\n"
            << " txt               - Plain text report (default)\n"
            << " md                - Markdown report\n"
            << " json              - Structured JSON report\n";
  ::exit (exit_code);
}

static void
fatal_signal (int signum)
{
  signal (signum, SIG_DFL);
  rld::process::temporaries_clean_up ();
  kill (getpid (), signum);
}

static void
setup_signals ()
{
  if (signal (SIGINT, SIG_IGN) != SIG_IGN)
    signal (SIGINT, fatal_signal);
#ifdef SIGHUP
  if (signal (SIGHUP, SIG_IGN) != SIG_IGN)
    signal (SIGHUP, fatal_signal);
#endif
  if (signal (SIGTERM, SIG_IGN) != SIG_IGN)
    signal (SIGTERM, fatal_signal);
#ifdef SIGPIPE
  if (signal (SIGPIPE, SIG_IGN) != SIG_IGN)
    signal (SIGPIPE, fatal_signal);
#endif
#ifdef SIGCHLD
  signal (SIGCHLD, SIG_DFL);
#endif
}

int
main (int argc, char* argv[])
{
  int ec = 0;

  setup_signals ();

  try
  {
    rld::files::cache        cache;
    rld::path::paths         libpaths;
    rld::path::paths         libs;
    rld::path::paths         objects;
    rld::path::paths         libraries;
    rld::symbols::table      symbols;
    std::vector<std::string> root_symbols;
    std::vector<std::string> rtems_default_libs = { "librtemscpu.a", "librtemsbsp.a" };
    bool                     rtems_libs_overridden = false;
    std::string              rtems_path;
    std::string              rtems_tools_path;
    std::string              rtems_arch_bsp;
    std::string              output;
    std::string              output_type;
    std::string              detail_spec;
    bool                     standard_libs = true;

    rld::set_cmdline (argc, argv);
    libpaths.push_back (".");

    while (true)
    {
      int opt = ::getopt_long (argc, argv, "hvVo:O:D:S:f:L:l:R:nC:E:c:r:t:B:", audit_opts, nullptr);
      if (opt < 0)
        break;

      switch (opt)
      {
        case 'V':
          std::cout << "rtems-audit (RTEMS Symbol Auditor) " << rld::version ()
                    << ", RTEMS revision " << rld::rtems::version ()
                    << '\n';
          ::exit (0);
          break;

        case 'v':
          rld::verbose_inc ();
          break;

        case 'o':
          if (!output.empty ())
            std::cerr << "warning: output already set\n";
          output = optarg;
          break;

        case 'O':
          output_type = optarg;
          break;

        case 'D':
          detail_spec = optarg;
          break;

        case 'S':
          root_symbols.emplace_back (optarg);
          break;

        case 'f':
          rtems::audit::load_symbols_from_file (optarg, root_symbols);
          break;

        case 'l':
          libs.push_back (optarg);
          break;

        case 'R':
          rtems_default_libs = rtems::audit::parse_rtems_lib_list (optarg);
          rtems_libs_overridden = true;
          break;

        case 'L':
        {
          std::string lp (optarg);
          while (!lp.empty () &&
                 (lp.back () == '/' || lp.back () == '\\'))
            lp.pop_back ();
          libpaths.push_back (std::move (lp));
          break;
        }

        case 'n':
          standard_libs = false;
          break;

        case 'C':
          if (rld::cc::is_exec_prefix_set ())
            std::cerr << "warning: exec-prefix ignored when CC provided\n";
          rld::cc::set_cc (optarg);
          break;

        case 'E':
          if (rld::cc::is_cc_set ())
            std::cerr << "warning: exec-prefix ignored when CC provided\n";
          rld::cc::set_exec_prefix (optarg);
          break;

        case 'c':
          rld::cc::set_flags (optarg, rld::cc::ft_cflags);
          break;

        case 'r':
          rtems_path = optarg;
          break;

        case 't':
          rtems_tools_path = optarg;
          break;

        case 'B':
          rtems_arch_bsp = optarg;
          break;

        case '?':
          usage (3);
          break;

        case 'h':
          usage (0);
          break;
      }
    }

    rld::set_progname (argv[0]);

    argc -= optind;
    argv += optind;

    if (rld::verbose ())
    {
      std::cout << "RTEMS Audit " << rld::version () << '\n'
                << ' ' << rld::get_cmdline () << '\n';
    }

    const auto fmt    = rtems::audit::parse_format (output_type, output);
    const auto detail = rtems::audit::parse_detail (detail_spec, fmt);

    /*
     * Positional arguments can be either optional object/archive files or
     * root symbol names.
     */
    while (argc--)
    {
      std::string arg (*argv++);
      const std::string ext = rld::tolower (rld::path::extension (arg));
      const bool looks_like_obj = (ext == ".o" || ext == ".a" ||
                                   ext == ".lo" || ext == ".obj" ||
                                   ext == ".lib" || ext == ".elf" ||
                                   ext == ".exe");

      if (rld::path::check_file (arg) || looks_like_obj)
        objects.push_back (std::move (arg));
      else
        root_symbols.push_back (std::move (arg));
    }

    if (root_symbols.empty ())
      throw rld::error ("no symbols specified (use --call, -f, or positional symbol names)", "options");

    if (!rtems_arch_bsp.empty ())
    {
      const std::string& prefix = rld::get_prefix ();
      if (rtems_path.empty () && prefix.empty ())
        throw rld::error ("No RTEMS path provided with arch/bsp", "options");
      if (!rtems_path.empty ())
        rld::rtems::set_path (rtems_path);
      else
        rld::rtems::set_path (prefix);
      rld::rtems::set_arch_bsp (rtems_arch_bsp);
    }

    /*
     * Add any optional object/archive files on the command line and open cache.
     */
    if (!objects.empty ())
      cache.add (objects);

    cache.open ();

    /*
     * Configure compiler path:
     * - If --cc is not set, check --rtems-tools/bin if --rtems-tools is set,
     *   otherwise check --rtems/bin if --rtems is set.
     */
    rtems::audit::configure_toolchain (rtems_path,
                                       rtems_tools_path,
                                       rtems_arch_bsp,
                                       objects);

    /*
     * Always add the BSP library directory (<rtems>/<arch>-rtems<ver>/<bsp>/lib)
     * to libpaths when --rtems / --rtems-bsp are provided so user-supplied -l
     * libraries (such as -l rtemsdefaultconfig) and default RTEMS libraries are
     * searched across all paths including the BSP directory.
     */
    rtems::audit::add_rtems_bsp_libpath (rtems_path, rtems_arch_bsp, libpaths);

    if (standard_libs)
      rld::cc::get_standard_libpaths (libpaths);

    /*
     * When standard_libs is true (i.e. -n / --no-stdlibs was NOT specified),
     * load the default RTEMS libraries (librtemscpu, librtemsbsp, or the list
     * overridden via --rtems-libs / -R) and the standard compiler/libc
     * libraries. If --no-stdlibs is set, both are ignored.
     */
    if (standard_libs)
    {
      rtems::audit::add_rtems_default_libs (rtems_default_libs,
                                            rtems_libs_overridden,
                                            libpaths,
                                            libraries);
      rld::cc::get_standard_libs (libraries, libpaths);
    }

    /*
     * Search for explicit -l libraries across all configured library paths
     * (including -L paths, BSP lib path, and toolchain lib paths).
     */
    if (!libs.empty ())
    {
      rld::path::paths user_libraries;
      rld::files::find_libraries (user_libraries, libpaths, libs);
      for (const auto& ulib : user_libraries)
      {
        if (std::ranges::find (libraries, ulib) == libraries.end ())
          libraries.push_back (ulib);
      }
    }

    if (!libraries.empty ())
      cache.add_libraries (libraries);

    if (cache.object_count () == 0)
      throw rld::error ("no object files or libraries found to audit", "options");

    try
    {
      cache.archives_begin ();
      cache.load_symbols (symbols);

      rtems::audit::object_call_graph graph (symbols);
      rtems::audit::auditor audit_engine (graph);
      const auto report = audit_engine.run (root_symbols);

      if (rld::verbose ())
      {
        std::cout << "audit:objects parsed on demand: "
                  << graph.indexed_object_count ()
                  << " / " << cache.object_count () << '\n';
      }

      std::ostringstream rendered;
      switch (fmt)
      {
        case rtems::audit::output_format::txt:
          rtems::audit::render_txt (rendered, report, detail);
          break;
        case rtems::audit::output_format::md:
          rtems::audit::render_md (rendered, report, detail);
          break;
        case rtems::audit::output_format::json:
          rtems::audit::render_json (rendered, report, detail);
          break;
      }

      if (output.empty () || output == "-")
      {
        std::cout << rendered.str ();
      }
      else
      {
        std::ofstream fout (output, std::ios::binary);
        if (!fout)
          throw rld::error ("cannot open output file: " + output, "output");
        fout << rendered.str ();
      }
    }
    catch (...)
    {
      cache.archives_end ();
      throw;
    }

    cache.archives_end ();
  }
  catch (rld::error& re)
  {
    std::cerr << "error: " << re.where << ": " << re.what << '\n';
    ec = 10;
  }
  catch (std::exception& e)
  {
    int   status = 0;
    char* realname = abi::__cxa_demangle (e.what (), nullptr, nullptr, &status);
    std::cerr << "error: exception: " << (realname ? realname : e.what ()) << " [";
    ::free (realname);
    const std::type_info& ti = typeid (e);
    realname = abi::__cxa_demangle (ti.name (), nullptr, nullptr, &status);
    std::cerr << (realname ? realname : ti.name ()) << "] " << e.what () << '\n' << std::flush;
    ::free (realname);
    ec = 11;
  }
  catch (...)
  {
    std::cerr << "error: unhandled exception\n";
    ec = 12;
  }

  return ec;
}
