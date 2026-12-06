#include "common.h"
#include "AmigaElf.h"
#include <fstream>
#include <algorithm>

// ELF32 big endian (m68k). Only what MadUAE needs: section headers, .symtab, .rela.text and .debug_line.
namespace
{
    constexpr u32 SHT_SYMTAB = 2;
    constexpr u32 SHT_RELA = 4;
    constexpr u32 SHT_NOBITS = 8;

    // a bounds checked reader over a byte range of the file
    struct Reader
    {
        const std::vector<u8>& d;
        u32 pos;
        u32 end;
        bool bad = false;

        bool Has(u32 n) { if (pos + n > end || pos + n < pos) { bad = true; return false; } return true; }
        u8 U8() { if (!Has(1)) return 0; return d[pos++]; }
        u16 U16() { if (!Has(2)) return 0; u16 v = (u16)((d[pos] << 8) | d[pos + 1]); pos += 2; return v; }
        u32 U32() { if (!Has(4)) return 0; u32 v = ((u32)d[pos] << 24) | ((u32)d[pos + 1] << 16) | ((u32)d[pos + 2] << 8) | d[pos + 3]; pos += 4; return v; }
        u64 Uleb()
        {
            u64 v = 0;
            int shift = 0;
            while (true)
            {
                u8 b = U8();
                if (bad)
                    return 0;
                if (shift < 64)
                    v |= (u64)(b & 0x7f) << shift;
                shift += 7;
                if (!(b & 0x80))
                    return v;
            }
        }
        i64 Sleb()
        {
            i64 v = 0;
            int shift = 0;
            u8 b;
            do
            {
                b = U8();
                if (bad)
                    return 0;
                if (shift < 64)
                    v |= (i64)(b & 0x7f) << shift;
                shift += 7;
            } while (b & 0x80);
            if (shift < 64 && (b & 0x40))
                v |= -((i64)1 << shift);
            return v;
        }
        std::string CStr()
        {
            std::string s;
            while (true)
            {
                u8 c = U8();
                if (bad || c == 0)
                    return s;
                s.push_back((char)c);
            }
        }
        void Skip(u64 n) { if (n > end - pos) { bad = true; pos = end; } else pos += (u32)n; }
    };

    std::string StrAt(const std::vector<u8>& d, const ElfSection* sec, u32 offset)
    {
        if (!sec || offset >= sec->m_size)
            return "";
        u32 p = sec->m_offset + offset;
        u32 end = sec->m_offset + sec->m_size;
        std::string s;
        while (p < end && d[p])
            s.push_back((char)d[p++]);
        return s;
    }

    std::string JoinPath(const std::string& dir, const std::string& name)
    {
        if (dir.empty() || name.empty())
            return name;
        std::filesystem::path p(name);
        if (p.is_absolute() || (name.size() > 1 && name[1] == ':'))
            return name;
        return (std::filesystem::path(dir) / name).string();
    }
}

bool ElfProgram::Load(const std::filesystem::path& path, std::string& error)
{
    m_path = path;
    std::ifstream f(path, std::ios::binary);
    if (!f)
    {
        error = "can't open " + path.string();
        return false;
    }
    m_data.assign(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
    if (m_data.size() < 52 || memcmp(m_data.data(), "\x7f" "ELF", 4) != 0 || m_data[4] != 1 || m_data[5] != 2)
    {
        error = path.string() + " is not a 32 bit big endian ELF file";
        return false;
    }
    if (Get16(18) != 4)     // EM_68K
    {
        error = path.string() + " is not an m68k ELF file";
        return false;
    }

    u32 shoff = Get32(32);
    u32 shentsize = Get16(46);
    u32 shnum = Get16(48);
    u32 shstrndx = Get16(50);
    if (shentsize < 40 || (u64)shoff + (u64)shnum * shentsize > m_data.size())
    {
        error = path.string() + ": bad section header table";
        return false;
    }

    m_sections.resize(shnum);
    for (u32 i = 0; i < shnum; i++)
    {
        u32 o = shoff + i * shentsize;
        auto& s = m_sections[i];
        s.m_type = Get32(o + 4);
        s.m_flags = Get32(o + 8);
        s.m_addr = Get32(o + 12);
        s.m_offset = Get32(o + 16);
        s.m_size = Get32(o + 20);
        s.m_link = Get32(o + 24);
        s.m_info = Get32(o + 28);
        if (s.m_type != SHT_NOBITS && (u64)s.m_offset + s.m_size > m_data.size())
        {
            error = path.string() + ": a section lies outside the file";
            return false;
        }
    }
    const ElfSection* shstr = shstrndx < shnum ? &m_sections[shstrndx] : nullptr;
    for (u32 i = 0; i < shnum; i++)
        m_sections[i].m_name = StrAt(m_data, shstr, Get32(shoff + i * shentsize));

    // symbols
    for (auto& sec : m_sections)
    {
        if (sec.m_type != SHT_SYMTAB)
            continue;
        const ElfSection* strtab = sec.m_link < shnum ? &m_sections[sec.m_link] : nullptr;
        for (u32 o = sec.m_offset; o + 16 <= sec.m_offset + sec.m_size; o += 16)
        {
            ElfSymbol sym;
            sym.m_name = StrAt(m_data, strtab, Get32(o));
            sym.m_value = Get32(o + 4);
            sym.m_size = Get32(o + 8);
            sym.m_type = m_data[o + 12] & 15;
            sym.m_section = Get16(o + 14);
            if (!sym.m_name.empty())
                m_symbols.push_back(std::move(sym));
        }
    }

    // relocations in the code (kept by the linker's --emit-relocs): their bytes differ once the program is loaded
    const ElfSection* text = FindSection(".text");
    for (auto& sec : m_sections)
    {
        if (sec.m_type != SHT_RELA || sec.m_info >= shnum || &m_sections[sec.m_info] != text)
            continue;
        for (u32 o = sec.m_offset; o + 12 <= sec.m_offset + sec.m_size; o += 12)
            m_textRelocs.push_back(Get32(o));
    }
    std::sort(m_textRelocs.begin(), m_textRelocs.end());

    for (auto& sec : m_sections)
    {
        if (sec.m_name == ".debug_line")
        {
            if (!ParseLineTable(sec, error))
                return false;
        }
    }

    m_sectionDelta.assign(m_sections.size(), 0);
    return true;
}

const ElfSymbol* ElfProgram::FindSymbol(const std::string& name) const
{
    for (auto& s : m_symbols)
    {
        if (s.m_name == name)
            return &s;
    }
    return nullptr;
}

const ElfSection* ElfProgram::FindSection(const std::string& name) const
{
    for (auto& s : m_sections)
    {
        if (s.m_name == name)
            return &s;
    }
    return nullptr;
}

int ElfProgram::SectionIndexOf(u32 linkAddr) const
{
    for (int i = 0; i < (int)m_sections.size(); i++)
    {
        auto& s = m_sections[i];
        if (s.IsAlloc() && linkAddr >= s.m_addr && linkAddr < s.m_addr + s.m_size)
            return i;
    }
    return -1;
}

u32 ElfProgram::ToRuntime(u32 linkAddr) const
{
    int sec = SectionIndexOf(linkAddr);
    if (sec < 0)
        return linkAddr;
    return (u32)((i64)linkAddr + m_sectionDelta[sec]);
}

bool ElfProgram::MatchesMemory(u32 linkAddr, const std::vector<u8>& runtime) const
{
    int si = SectionIndexOf(linkAddr);
    if (si < 0 || m_sections[si].m_type == SHT_NOBITS)
        return false;
    auto& sec = m_sections[si];
    u32 count = (std::min<u32>)((u32)runtime.size(), sec.m_addr + sec.m_size - linkAddr);
    for (u32 i = 0; i < count; i++)
    {
        u32 a = linkAddr + i;
        // inside a 32 bit relocation?
        auto it = std::upper_bound(m_textRelocs.begin(), m_textRelocs.end(), a);
        if (it != m_textRelocs.begin() && a < *(it - 1) + 4)
            continue;
        if (m_data[sec.m_offset + (a - sec.m_addr)] != runtime[i])
            return false;
    }
    return count > 0;
}

//----------------------------------------------------------------------------------------------------------------------------------
// DWARF .debug_line (versions 2-5, 32 bit DWARF)
//----------------------------------------------------------------------------------------------------------------------------------
bool ElfProgram::ParseLineTable(const ElfSection& sec, std::string& error)
{
    const ElfSection* lineStr = FindSection(".debug_line_str");
    const ElfSection* str = FindSection(".debug_str");

    u32 pos = sec.m_offset;
    u32 secEnd = sec.m_offset + sec.m_size;
    while (pos + 4 <= secEnd)
    {
        Reader r{ m_data, pos, secEnd };
        u32 unitLength = r.U32();
        if (unitLength == 0xffffffff)
        {
            error = "64 bit DWARF is not supported";
            return false;
        }
        u32 unitEnd = r.pos + unitLength;
        if (unitEnd > secEnd || unitEnd < r.pos)
        {
            error = ".debug_line: bad unit length";
            return false;
        }
        r.end = unitEnd;
        pos = unitEnd;

        int version = r.U16();
        if (version < 2 || version > 5)
            continue;       // skip units we can't read
        int addrSize = 4;
        if (version >= 5)
        {
            addrSize = r.U8();
            r.U8();     // segment selector size
        }
        u32 headerLength = r.U32();
        u32 programStart = r.pos + headerLength;
        int minInst = r.U8();
        if (version >= 4)
            r.U8();     // max ops per instruction (VLIW only)
        bool defaultIsStmt = r.U8() != 0;
        int lineBase = (i8)r.U8();
        int lineRange = r.U8();
        int opcodeBase = r.U8();
        std::vector<int> stdLengths(opcodeBase > 0 ? opcodeBase : 1, 0);
        for (int i = 1; i < opcodeBase; i++)
            stdLengths[i] = r.U8();
        if (lineRange == 0)
            continue;

        // directories and files -> indices into m_files
        std::vector<std::string> dirs;
        std::vector<int> files;
        auto addFile = [&](const std::string& dir, const std::string& name)
            {
                std::string full = JoinPath(dir, name);
                auto it = std::find(m_files.begin(), m_files.end(), full);
                if (it == m_files.end())
                {
                    m_files.push_back(full);
                    files.push_back((int)m_files.size() - 1);
                }
                else
                {
                    files.push_back((int)(it - m_files.begin()));
                }
            };

        if (version < 5)
        {
            dirs.push_back("");     // 0 = the compilation directory (not read: MadUAE compiles with absolute paths)
            while (!r.bad)
            {
                std::string d = r.CStr();
                if (d.empty())
                    break;
                dirs.push_back(d);
            }
            files.push_back(-1);    // file numbers start at 1
            while (!r.bad)
            {
                std::string name = r.CStr();
                if (name.empty())
                    break;
                u64 dirIndex = r.Uleb();
                r.Uleb();   // mtime
                r.Uleb();   // length
                addFile(dirIndex < dirs.size() ? dirs[(size_t)dirIndex] : "", name);
            }
        }
        else
        {
            // entry formats: (content type, form) pairs
            auto readEntries = [&](bool isFile)
                {
                    int formatCount = r.U8();
                    std::vector<std::pair<u64, u64>> formats;
                    for (int i = 0; i < formatCount; i++)
                    {
                        u64 type = r.Uleb();
                        u64 form = r.Uleb();
                        formats.push_back({ type, form });
                    }
                    u64 count = r.Uleb();
                    for (u64 e = 0; e < count && !r.bad; e++)
                    {
                        std::string name;
                        u64 dirIndex = 0;
                        for (auto& [type, form] : formats)
                        {
                            std::string sval;
                            u64 uval = 0;
                            switch (form)
                            {
                            case 0x08: sval = r.CStr(); break;                              // DW_FORM_string
                            case 0x1f: sval = StrAt(m_data, lineStr, r.U32()); break;      // DW_FORM_line_strp
                            case 0x0e: sval = StrAt(m_data, str, r.U32()); break;          // DW_FORM_strp
                            case 0x0b: uval = r.U8(); break;                                // DW_FORM_data1
                            case 0x05: uval = r.U16(); break;                               // DW_FORM_data2
                            case 0x06: uval = r.U32(); break;                               // DW_FORM_data4
                            case 0x07: r.Skip(8); break;                                    // DW_FORM_data8
                            case 0x1e: r.Skip(16); break;                                   // DW_FORM_data16 (MD5)
                            case 0x0f: uval = r.Uleb(); break;                              // DW_FORM_udata
                            case 0x09: r.Skip(r.Uleb()); break;                             // DW_FORM_block
                            default: r.bad = true; break;
                            }
                            if (type == 1)          // DW_LNCT_path
                                name = sval;
                            else if (type == 2)     // DW_LNCT_directory_index
                                dirIndex = uval;
                        }
                        if (isFile)
                            addFile(dirIndex < dirs.size() ? dirs[(size_t)dirIndex] : "", name);
                        else
                            dirs.push_back(name);
                    }
                };
            readEntries(false);
            readEntries(true);
        }
        if (r.bad)
        {
            error = ".debug_line: bad header";
            return false;
        }

        // the line number program
        r.pos = programStart;
        u32 address = 0;
        int file = 1;
        int line = 1;
        bool isStmt = defaultIsStmt;
        auto emit = [&](bool endSeq)
            {
                ElfLineRow row;
                row.m_addr = address;
                row.m_file = (file >= 0 && file < (int)files.size()) ? files[file] : -1;
                row.m_line = line;
                row.m_isStmt = isStmt;
                row.m_endSequence = endSeq;
                m_lines.push_back(row);
            };
        auto reset = [&]()
            {
                address = 0;
                file = 1;
                line = 1;
                isStmt = defaultIsStmt;
            };

        while (r.pos < unitEnd && !r.bad)
        {
            int op = r.U8();
            if (op >= opcodeBase)
            {
                int adj = op - opcodeBase;
                address += (adj / lineRange) * minInst;
                line += lineBase + adj % lineRange;
                emit(false);
            }
            else if (op == 0)
            {
                u64 len = r.Uleb();
                u32 next = r.pos + (u32)len;
                int sub = len ? r.U8() : 0;
                switch (sub)
                {
                case 1: emit(true); reset(); break;                                 // end_sequence
                case 2: address = addrSize == 4 ? r.U32() : (u32)r.U16(); break;   // set_address
                default: break;                                                     // define_file, discriminator...
                }
                r.pos = next;
            }
            else
            {
                switch (op)
                {
                case 1: emit(false); break;                                         // copy
                case 2: address += (u32)(r.Uleb() * minInst); break;               // advance_pc
                case 3: line += (int)r.Sleb(); break;                               // advance_line
                case 4: file = (int)r.Uleb(); break;                                // set_file
                case 5: r.Uleb(); break;                                            // set_column
                case 6: isStmt = !isStmt; break;                                    // negate_stmt
                case 7: break;                                                      // set_basic_block
                case 8: address += ((255 - opcodeBase) / lineRange) * minInst; break;  // const_add_pc
                case 9: address += r.U16(); break;                                  // fixed_advance_pc
                case 10: case 11: break;                                            // prologue_end, epilogue_begin
                default:
                    for (int i = 0; i < stdLengths[op]; i++)
                        r.Uleb();
                    break;
                }
            }
        }
    }
    return true;
}
