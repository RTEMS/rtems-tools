/*
 * Copyright (c) 2011-2026, Chris Johns <chrisj@rtems.org>
 *
 * Permission to use, copy, modify, and/or distribute this software for any
 * purpose with or without fee is hereby granted, provided that the above
 * copyright notice and this permission notice appear in all copies.
 */

#include <cstring>
#include <fcntl.h>
#include <unistd.h>
#include <sys/stat.h>

#include <rld.h>
#include <rld-elf.h>

namespace rld
{
  namespace elf
  {
    static unsigned int elf_object_class = ELFCLASSNONE;
    static unsigned int elf_object_machinetype = EM_NONE;
    static unsigned int elf_object_datatype = ELFDATANONE;

    relocation::relocation (const symbols::symbol& sym,
                            elf_addr               offset,
                            elf_xword              info,
                            elf_sxword             addend)
      : sym (&sym),
        offset_ (offset),
        info_ (info),
        addend_ (addend)
    {
    }

    relocation::relocation ()
      : sym (0),
        offset_ (0),
        info_ (0),
        addend_ (0)
    {
    }

    elf_addr relocation::offset () const { return offset_; }
    uint32_t relocation::type () const { return GELF_R_TYPE (info_); }
    elf_xword relocation::info () const { return info_; }
    elf_sxword relocation::addend () const { return addend_; }

    const symbols::symbol&
    relocation::symbol () const
    {
      if (sym)
        return *sym;
      throw rld::error ("no symbol", "elf:relocation");
    }

    section::section (file&              file_,
                      int                index_,
                      const std::string& name_,
                      elf_word           type,
                      elf_xword          alignment,
                      elf_xword          flags,
                      elf_addr           addr,
                      elf_off            offset,
                      elf_xword          size,
                      elf_word           link,
                      elf_word           info,
                      elf_xword          entry_size)
      : file_ (&file_),
        index_ (index_),
        name_ (name_),
        rela (false)
    {
      if (!file_.is_writable ())
        throw rld::error ("not writable",
                          "elf:section" + file_.name () + " (" + name_ + ')');

      shdr.sh_name = 0;
      shdr.sh_type = type;
      shdr.sh_flags = flags;
      shdr.sh_addr = addr;
      shdr.sh_offset = offset;
      shdr.sh_size = size;
      shdr.sh_link = link;
      shdr.sh_info = info;
      shdr.sh_addralign = alignment;
      shdr.sh_entsize = entry_size;

      if (type == SHT_NOBITS)
        add_data (ELF_T_BYTE, alignment, size);
    }

    section::section (file& file_, int index_)
      : file_ (&file_),
        index_ (index_),
        rela (false)
    {
      const auto& img = file_.native_image ();
      if (index_ < 0 || static_cast<size_t> (index_) >= img.sections ().size ())
        throw rld::error ("section index out of range", "elf:section:" + file_.name ());

      const auto& sh = img.sections ()[index_];
      shdr.sh_name = sh.name_idx;
      shdr.sh_type = sh.type;
      shdr.sh_flags = sh.flags;
      shdr.sh_addr = sh.addr;
      shdr.sh_offset = sh.offset;
      shdr.sh_size = sh.size;
      shdr.sh_link = sh.link;
      shdr.sh_info = sh.info;
      shdr.sh_addralign = sh.addralign;
      shdr.sh_entsize = sh.entsize;

      if (shdr.sh_type != SHT_NULL)
      {
        name_ = std::string (sh.name);
        data_.d_type = ELF_T_BYTE;
        data_.d_off = 0;
        data_.d_size = sh.data.size ();
        data_.d_align = sh.addralign;
        data_.d_version = EV_CURRENT;
        data_.d_buf = const_cast<std::byte*> (sh.data.data ());
      }

      if (rld::verbose () >= RLD_VERBOSE_FULL_DEBUG)
        std::cout << "elf::section: index=" << index ()
                  << " name='" << name () << "'"
                  << " size=" << size ()
                  << " align=" << alignment ()
                  << " flags=0x" << std::hex << flags () << std::dec
                  << std::endl;
    }

    section::section ()
      : file_ (0),
        index_ (-1),
        rela (false)
    {
    }

    void
    section::add_data (elf_type  type,
                       elf_xword alignment,
                       elf_xword size,
                       void*     buffer,
                       elf_off   offset)
    {
      check_writable ("add_data");

      data_.d_type = type;
      data_.d_off = offset;
      data_.d_size = size;
      data_.d_align = alignment;
      data_.d_version = EV_CURRENT;
      if (buffer)
      {
        owned_buf_.resize (size);
        std::memcpy (owned_buf_.data (), buffer, size);
        data_.d_buf = owned_buf_.data ();
      }
      else
      {
        data_.d_buf = nullptr;
      }
      shdr.sh_size = size;
      shdr.sh_addralign = alignment;
    }

    int section::index () const { check ("index"); return index_; }
    const std::string& section::name () const { check ("name"); return name_; }
    elf_data* section::data () { check ("data"); return &data_; }
    elf_word section::type () const { check ("type"); return shdr.sh_type; }
    elf_xword section::flags () const { check ("flags"); return shdr.sh_flags; }
    elf_addr section::address () const { check ("address"); return shdr.sh_addr; }
    elf_xword section::alignment () const { check ("alignment"); return shdr.sh_addralign; }
    elf_off section::offset () const { check ("offset"); return shdr.sh_offset; }
    elf_word section::link () const { check ("link"); return shdr.sh_link; }
    elf_word section::info () const { check ("info"); return shdr.sh_info; }
    elf_xword section::size () const { check ("size"); return shdr.sh_size; }
    elf_xword section::entry_size () const { check ("entry_size"); return shdr.sh_entsize; }
    int section::entries () const { return entry_size () ? (size () / entry_size ()) : 0; }
    bool section::get_reloc_type () const { return rela; }

    void
    section::set_name (unsigned int index)
    {
      check_writable ("set_name");
      shdr.sh_name = index;
    }

    void section::set_reloc_type (bool rela_) { rela = rela_; }
    void section::add (const relocation& reloc) { relocs.push_back (reloc); }
    const relocations& section::get_relocations () const { return relocs; }

    void
    section::check (const char* where) const
    {
      if (!file_ || (index_ < 0))
      {
        std::string w = where;
        throw rld::error ("Section not initialised.", "section:check:" + w);
      }
    }

    void
    section::check_writable (const char* where) const
    {
      check (where);
      if (!file_->is_writable ())
        throw rld::error ("File is read-only.", "section:check:");
    }

    program_header::program_header () {}
    program_header::~program_header () {}

    void
    program_header::set (elf_word type,
                         elf_word flags,
                         elf_off offset,
                         elf_xword filesz,
                         elf_xword memsz,
                         elf_xword align,
                         elf_addr vaddr,
                         elf_addr paddr)
    {
      phdr.p_type = type;
      phdr.p_flags = flags;
      phdr.p_offset = offset;
      phdr.p_vaddr = vaddr;
      phdr.p_paddr = paddr;
      phdr.p_filesz = filesz;
      phdr.p_memsz = memsz;
      phdr.p_align = align;
    }

    file::file ()
      : fd_ (-1),
        owned_fd_ (false),
        refs (0),
        archive (false),
        writable (false),
        oclass (0),
        ehdr (0),
        phdr (0)
    {
    }

    file::~file ()
    {
      try
      {
        end ();
      }
      catch (rld::error& re)
      {
        std::cerr << "error: rld::elf::file::~file: "
                  << re.where << ": " << re.what
                  << std::endl;
      }
      catch (...)
      {
        std::cerr << "error: rld::elf::file::~file: unhandled exception"
                  << std::endl;
      }
    }

    void file::reference_obtain () { ++refs; }
    void file::reference_release () { if (refs > 0) --refs; }

    void
    file::open (const std::string& name__, bool writable_)
    {
      int flags = writable_ ? (O_RDWR | O_CREAT | O_TRUNC) : O_RDONLY;
      int fd = ::open (name__.c_str (), flags, 0666);
      if (fd < 0)
        throw rld::error ("Cannot open ELF file", "elf:file:open: " + name__);
      owned_fd_ = true;
      begin (name__, fd, writable_, 0, 0, 0);
    }

    void
    file::begin (const std::string& name__, int fd__, const bool writable_)
    {
      begin (name__, fd__, writable_, 0, 0, 0);
    }

    void
    file::begin (const std::string& name__, file& archive_, off_t offset, size_t member_size)
    {
      archive_.check ("begin:archive");
      if (archive_.writable)
        throw rld::error ("archive is writable", "elf:file:begin");

      /*
       * Zero-copy fast path: if the parent archive already holds its raw
       * file view in memory, slice directly into it without any pread/lseek
       * or heap allocation.
       */
      if (!archive_.image_view_.empty () && member_size > 0)
      {
        if (offset < 0 ||
            static_cast<size_t> (offset) + member_size > archive_.image_view_.size ())
          throw rld::error ("Invalid archive member bounds", "elf:file:begin: " + name__);

        begin (name__, archive_.image_view_.subspan (static_cast<size_t> (offset), member_size));
        return;
      }

      begin (name__, archive_.fd_, false, &archive_, offset, member_size);
    }

    void
    file::begin (const std::string& name__, std::span<const std::byte> view)
    {
      if (image_.has_value () || (fd_ >= 0 && !owned_fd_))
        throw rld::error ("Already called", "elf:file:begin");

      name_ = name__;
      writable = false;
      image_view_ = view;
      parse_read_only_view ();
    }

    void
    file::begin (const std::string& name__,
                 int                fd__,
                 const bool         writable_,
                 file*              archive_,
                 off_t              offset_,
                 size_t             member_size_)
    {
      if (fd__ < 0)
        throw rld::error ("No file descriptor", "elf:file:begin");

      if (image_.has_value () || (fd_ >= 0 && !owned_fd_))
        throw rld::error ("Already called", "elf:file:begin");

      if (archive_ && writable_)
        throw rld::error ("Cannot write into archives directly",
                          "elf:file:begin");

      fd_ = fd__;
      name_ = name__;
      writable = writable_;

      if (!writable_)
      {
        struct stat st{};
        if (::fstat (fd_, &st) < 0)
          throw rld::error ("fstat failed", "elf:file:begin: " + name_);

        const size_t file_size = static_cast<size_t> (st.st_size);
        size_t read_size = file_size;
        off_t read_offset = 0;

        if (archive_)
        {
          read_offset = offset_;
          if (read_offset < 0 || static_cast<size_t> (read_offset) > file_size)
            throw rld::error ("Invalid archive member offset", "elf:file:begin: " + name_);
          const size_t max_avail = file_size - static_cast<size_t> (read_offset);
          if (member_size_ > 0)
          {
            if (member_size_ > max_avail)
              throw rld::error ("Invalid archive member size", "elf:file:begin: " + name_);
            read_size = member_size_;
          }
          else
          {
            read_size = max_avail;
          }
        }

        raw_buffer_.resize (read_size);
        size_t total = 0;
        while (total < read_size)
        {
          ssize_t n = ::pread (fd_,
                               raw_buffer_.data () + total,
                               read_size - total,
                               read_offset + static_cast<off_t> (total));
          if (n <= 0)
            break;
          total += static_cast<size_t> (n);
        }
        raw_buffer_.resize (total);
        image_view_ = std::span<const std::byte> (raw_buffer_);
        parse_read_only_view ();
      }
    }

    void
    file::parse_read_only_view ()
    {
      if (image_view_.size () >= 8 &&
          std::memcmp (image_view_.data (), "!<arch>\n", 8) == 0)
      {
        archive = true;
        return;
      }

      archive = false;
      auto parsed = rtems::binfmt::elf_image::parse (image_view_);
      if (!parsed)
        throw rld::error ("Invalid ELF image", "elf:file:begin: " + name_);

      image_ = std::move (*parsed);
      oclass = image_->header ().elf_class;

      load_header ();

      if (rld::verbose () >= RLD_VERBOSE_TRACE)
        dump_trace (std::cout);
    }

    void
    file::end ()
    {
      if (refs > 0)
        throw rld::error ("References still held", "elf:file:end: " + name_);

      if (fd_ >= 0 || !image_view_.empty () || image_.has_value ())
      {
        if (ehdr)
        {
          delete ehdr;
          ehdr = 0;
        }
        if (phdr)
        {
          delete phdr;
          phdr = 0;
        }

        if (owned_fd_ && fd_ >= 0)
          ::close (fd_);

        fd_ = -1;
        owned_fd_ = false;
        name_.clear ();
        archive = false;
        oclass = 0;
        writable = false;
        secs.clear ();
        symbols.clear ();
        image_.reset ();
        image_view_ = {};
        raw_buffer_.clear ();
      }
    }

    void
    file::write ()
    {
      check_writable ("write");
    }

    void
    file::load_header ()
    {
      check ("load_header");

      if (!ehdr)
      {
        if (!writable)
          ehdr = new elf_ehdr;
        else
          throw rld::error ("No ELF header; set the header first",
                            "elf:file:load_header: " + name_);
      }

      const auto& h = image_->header ();
      for (size_t i = 0; i < 16; ++i)
        ehdr->e_ident[i] = h.ident[i];
      ehdr->e_type = h.type;
      ehdr->e_machine = h.machine;
      ehdr->e_version = h.version;
      ehdr->e_entry = h.entry;
      ehdr->e_phoff = h.phoff;
      ehdr->e_shoff = h.shoff;
      ehdr->e_flags = h.flags;
      ehdr->e_ehsize = h.ehsize;
      ehdr->e_phentsize = h.phentsize;
      ehdr->e_phnum = h.phnum;
      ehdr->e_shentsize = h.shentsize;
      ehdr->e_shnum = h.shnum;
      ehdr->e_shstrndx = h.shstrndx;
    }

    unsigned int file::machinetype () const { check_ehdr ("machinetype"); return ehdr->e_machine; }
    unsigned int file::type () const { check_ehdr ("type"); return ehdr->e_type; }
    unsigned int file::object_class () const { check ("object_class"); return oclass; }

    unsigned int
    file::data_type () const
    {
      check ("data_type");
      return image_->header ().data_encoding;
    }

    bool file::is_archive () const { check ("is_archive"); return archive; }
    bool file::is_executable () const { check_ehdr ("is_executable"); return ehdr->e_type != ET_REL; }
    bool file::is_relocatable () const { check_ehdr ("is_relocatable"); return ehdr->e_type == ET_REL; }
    int file::section_count () const { check_ehdr ("section_count"); return ehdr->e_shnum; }

    void
    file::load_sections ()
    {
      if (secs.empty ())
      {
        check ("load_sections_headers");
        for (int sn = 0; sn < section_count (); ++sn)
        {
          section sec (*this, sn);
          secs[sec.name ()] = sec;
        }
      }
    }

    void
    file::get_sections (sections& filtered_secs, unsigned int type)
    {
      load_sections ();
      for (section_table::iterator si = secs.begin (); si != secs.end (); ++si)
      {
        section& sec = (*si).second;
        if ((type == 0) || (sec.type () == type))
          filtered_secs.push_back (&sec);
      }
    }

    section&
    file::get_section (int index)
    {
      load_sections ();
      for (section_table::iterator si = secs.begin (); si != secs.end (); ++si)
      {
        section& sec = (*si).second;
        if (index == sec.index ())
          return sec;
      }
      throw rld::error ("section index '" + rld::to_string (index) + "' not found",
                        "elf:file:get_section: " + name_);
    }

    int file::strings_section () const { check_ehdr ("strings_sections"); return ehdr->e_shstrndx; }

    std::string
    file::get_string (int section_idx, size_t offset)
    {
      check ("get_string");
      const auto& all_secs = image_->sections ();
      if (section_idx < 0 || static_cast<size_t> (section_idx) >= all_secs.size ())
        throw rld::error ("invalid string section", "elf:file:get_string: " + name_);
      return std::string (rtems::binfmt::elf_image::extract_string (
          all_secs[section_idx].data, offset));
    }

    std::string
    file::get_string (size_t offset)
    {
      return get_string (strings_section (), offset);
    }

    void
    file::load_symbols ()
    {
      if (symbols.empty ())
      {
        if (rld::verbose () >= RLD_VERBOSE_FULL_DEBUG)
          std::cout << "elf:symbol: " << name () << std::endl;

        for (const auto& sh : image_->sections ())
        {
          if (sh.type != SHT_SYMTAB)
            continue;
          auto parsed_syms = image_->read_symbols (sh);
          if (!parsed_syms)
            throw rld::error ("failed reading symbols", "elf:file:load_symbols: " + name_);

          for (size_t s = 0; s < parsed_syms->size (); ++s)
          {
            const auto& ps = (*parsed_syms)[s];
            elf_sym esym{};
            esym.st_name = 0;
            esym.st_info = ps.info;
            esym.st_other = ps.other;
            esym.st_shndx = ps.shndx;
            esym.st_value = ps.value;
            esym.st_size = ps.size;

            symbols.emplace_back (static_cast<int> (s), std::string (ps.name), esym);
          }
        }
      }
    }

    void
    file::get_symbols (symbols::pointers& filtered_syms,
                       bool               unresolved,
                       bool               local,
                       bool               weak,
                       bool               global)
    {
      load_symbols ();
      std::set<int> relocation_syms;
      if (unresolved)
        get_relocation_symbols (relocation_syms);

      filtered_syms.clear ();
      for (symbols::bucket::iterator si = symbols.begin (); si != symbols.end (); ++si)
      {
        symbols::symbol& sym = *si;
        int stype = sym.type ();
        int sbind = sym.binding ();
        bool add = false;

        if ((stype == STT_NOTYPE) && (sbind == STB_GLOBAL) && (sym.section_index () == SHN_UNDEF))
        {
          if (unresolved && relocation_syms.count (sym.index ()) != 0)
            add = true;
        }
        else
        {
          if (((stype == STT_NOTYPE) || (stype == STT_OBJECT) ||
               (stype == STT_TLS) || (stype == STT_FUNC)) &&
              ((weak && (sbind == STB_WEAK)) ||
               (!unresolved && ((local && (sbind == STB_LOCAL)) ||
                                (global && (sbind == STB_GLOBAL))))))
            add = true;
        }
        if (add)
          filtered_syms.push_back (&sym);
      }
    }

    const symbols::symbol&
    file::get_symbol (const int index) const
    {
      for (symbols::bucket::const_iterator si = symbols.begin (); si != symbols.end (); ++si)
      {
        if (index == si->index ())
          return *si;
      }
      throw rld::error ("symbol index '" + rld::to_string (index) + "' not found",
                        "elf:file:get_symbol: " + name_);
    }

    void
    file::get_relocation_symbols (std::set<int>& indices)
    {
      const auto& all_secs = image_->sections ();
      const bool is64 = image_->is_64bit ();
      const bool le = image_->is_little_endian ();

      for (const auto& sh : all_secs)
      {
        if (sh.type != SHT_REL && sh.type != SHT_RELA)
          continue;

        const bool is_rela = (sh.type == SHT_RELA);
        const size_t ent_sz = sh.entsize
                                ? static_cast<size_t> (sh.entsize)
                                : (is64 ? (is_rela ? 24 : 16) : (is_rela ? 12 : 8));
        const size_t rels = ent_sz ? (sh.data.size () / ent_sz) : 0;
        rtems::binfmt::cursor cur (sh.data, le);

        for (size_t r = 0; r < rels; ++r)
        {
          if (is64)
          {
            auto off = cur.read_int<uint64_t> ();
            auto info = cur.read_int<uint64_t> ();
            if (!off || !info) error ("relocation read");
            if (is_rela) (void) cur.skip (8);
            indices.insert (static_cast<int> (*info >> 32));
          }
          else
          {
            auto off = cur.read_int<uint32_t> ();
            auto info = cur.read_int<uint32_t> ();
            if (!off || !info) error ("relocation read");
            if (is_rela) (void) cur.skip (4);
            indices.insert (static_cast<int> (*info >> 8));
          }
        }
      }
    }

    void
    file::load_relocations ()
    {
      sections rel_secs;
      get_sections (rel_secs, SHT_REL);
      get_sections (rel_secs, SHT_RELA);

      const bool is64 = image_->is_64bit ();
      const bool le = image_->is_little_endian ();

      for (sections::iterator si = rel_secs.begin (); si != rel_secs.end (); ++si)
      {
        section& sec = *(*si);
        section& targetsec = get_section (sec.info ());
        const auto& sh = image_->sections ()[sec.index ()];
        rtems::binfmt::cursor cur (sh.data, le);
        int rels = sec.entries ();
        bool rela = (sec.type () == SHT_RELA);

        targetsec.set_reloc_type (rela);

        for (int r = 0; r < rels; ++r)
        {
          elf_addr r_off = 0;
          elf_xword r_info = 0;
          elf_sxword r_addend = 0;
          int sym_idx = 0;

          if (is64)
          {
            r_off = cur.read_int<uint64_t> ().value_or (0);
            uint64_t raw_info = cur.read_int<uint64_t> ().value_or (0);
            if (rela) r_addend = static_cast<int64_t> (cur.read_int<uint64_t> ().value_or (0));
            sym_idx = static_cast<int> (raw_info >> 32);
            r_info = raw_info;
          }
          else
          {
            r_off = cur.read_int<uint32_t> ().value_or (0);
            uint32_t raw_info = cur.read_int<uint32_t> ().value_or (0);
            if (rela) r_addend = static_cast<int32_t> (cur.read_int<uint32_t> ().value_or (0));
            sym_idx = static_cast<int> (raw_info >> 8);
            r_info = GELF_R_INFO (sym_idx, raw_info & 0xffu);
          }

          const symbols::symbol& sym = get_symbol (sym_idx);
          relocation reloc (sym, r_off, r_info, r_addend);
          targetsec.add (reloc);
        }
      }
    }

    void
    file::clear_relocations ()
    {
      for (auto& kv : secs)
      {
        section& sec = kv.second;
        const_cast<relocations&> (sec.get_relocations ()).clear ();
      }
    }

    void
    file::set_header (elf_half      type,
                      int           class_,
                      elf_half      machinetype,
                      unsigned char datatype)
    {
      check_writable ("set_header");
      if (ehdr)
        throw rld::error ("ELF header already set", "elf:file:set_header: " + name_);
      ehdr = new elf_ehdr;
      ehdr->e_type = type;
      ehdr->e_machine = machinetype;
      ehdr->e_flags = 0;
      ehdr->e_ident[EI_DATA] = datatype;
      ehdr->e_version = EV_CURRENT;
      oclass = class_;
    }

    void file::add (section& sec) { check_writable ("add"); secs[sec.name ()] = sec; }
    void file::add (program_header& phdr) { check_writable ("add"); phdrs.push_back (phdr); }

    const rtems::binfmt::elf_image&
    file::native_image () const
    {
      if (!image_)
        throw rld::error ("No ELF image loaded", "elf:file:native_image: " + name_);
      return *image_;
    }

    void
    file::dump_trace (std::ostream& out,
                      bool          header,
                      bool          sections,
                      bool          symbols_flag) const
    {
      if (!image_)
        return;
      rtems::binfmt::dump::trace_options opts{
        .elf_header = header,
        .section_headers = sections,
        .symbols = symbols_flag,
        .dwarf_info = false,
        .dwarf_line = false
      };
      rtems::binfmt::dump::dump_all (out, *image_, nullptr, opts);
    }

    const std::string& file::name () const { return name_; }
    bool file::is_writable () const { return writable; }

    size_t
    file::machine_size () const
    {
      return (object_class () == ELFCLASS64) ? sizeof (uint64_t) : sizeof (uint32_t);
    }

    bool file::is_little_endian () const { return data_type () == ELFDATA2LSB; }

    void
    file::check (const char* where) const
    {
      if (!image_.has_value () && image_view_.empty () && fd_ < 0)
        throw rld::error ("No ELF file or file descriptor", std::string ("elf:file:") + where);
    }

    void
    file::check_ehdr (const char* where) const
    {
      check (where);
      if (!ehdr)
        throw rld::error ("no elf header", std::string ("elf:file:") + where);
    }

    void
    file::check_phdr (const char* where) const
    {
      check (where);
      if (!phdr)
        throw rld::error ("no elf program header", std::string ("elf:file:") + where);
    }

    void
    file::check_writable (const char* where) const
    {
      check (where);
      if (!writable)
        throw rld::error ("not writable", std::string ("elf:file:") + where);
    }

    void
    file::error (const char* where) const
    {
      throw rld::error (std::string (where) + ": " + name_, "elf:file");
    }

    const std::string
    machine_type (unsigned int machinetype)
    {
      struct types_and_labels
      {
        const char*  name;
        unsigned int machinetype;
      };
      types_and_labels types_to_labels[] =
      {
        { "aarch64",    EM_AARCH64 },
        { "arm",        EM_ARM },
        { "i386",       EM_386 },
        { "m32r",       EM_M32R },
        { "m68k",       EM_68K },
        { "m68k",       EM_COLDFIRE },
        { "mips",       EM_MIPS },
        { "microblaze", EM_MICROBLAZE },
        { "powerpc",    EM_PPC },
        { "powerpc",    EM_PPC64 },
        { "riscv",      EM_RISCV },
        { "sparc",      EM_SPARC },
        { "sparc64",    EM_SPARC },
        { 0,            EM_NONE }
      };

      for (int m = 0; types_to_labels[m].machinetype != EM_NONE; ++m)
      {
        if (machinetype == types_to_labels[m].machinetype)
          return types_to_labels[m].name;
      }

      std::ostringstream what;
      what << "unknown machine type: " << machinetype;
      throw rld::error (what, "machine-type");
    }

    const std::string machine_type () { return machine_type (elf_object_machinetype); }
    unsigned int object_class () { return elf_object_class; }
    unsigned int object_machine_type () { return elf_object_machinetype; }
    unsigned int object_datatype () { return elf_object_datatype; }

    void
    check_file (const file& file)
    {
      if (elf_object_machinetype == EM_NONE)
        elf_object_machinetype = file.machinetype ();
      else if (file.machinetype () != elf_object_machinetype)
      {
        std::ostringstream oss;
        oss << "elf:check_file:" << file.name ()
            << ": " << elf_object_machinetype << '/' << file.machinetype ();
        throw rld::error ("Mixed machine types not supported.", oss.str ());
      }

      if (elf_object_class == ELFCLASSNONE)
        elf_object_class = file.object_class ();
      else if (file.object_class () != elf_object_class)
        throw rld::error ("Mixed classes not allowed (32bit/64bit).",
                          "elf:check_file: " + file.name ());

      if (elf_object_datatype == ELFDATANONE)
        elf_object_datatype = file.data_type ();
      else if (elf_object_datatype != file.data_type ())
        throw rld::error ("Mixed data types not allowed (LSB/MSB).",
                          "elf:check_file: " + file.name ());
    }
  }
}
