#pragma once
//==================================================================================================================================
// Reads the debug side of a program built with the m68k-amiga-elf toolchain: the linked ELF (the file elf2hunk turned into the
// Amiga executable). It gives the sections (link addresses), the symbol table, the relocations of the text section and the
// DWARF line table (.debug_line, versions 2 to 5), which is what source level breakpoints and stepping need.
//
// Addresses here are link addresses: the program is linked at 0 and relocated when it loads. The program's startup code
// reports where each section ended up (see UaeProgramInfo), and MakeDisassembly() turns everything into runtime addresses.
//==================================================================================================================================
#include <filesystem>
#include <string>
#include <vector>

struct ElfSection
{
    std::string m_name;
    u32 m_type = 0;
    u32 m_flags = 0;
    u32 m_addr = 0;
    u32 m_offset = 0;
    u32 m_size = 0;
    u32 m_link = 0;
    u32 m_info = 0;
    bool IsAlloc() const { return (m_flags & 2) != 0; }         // SHF_ALLOC: part of the loaded program
};

struct ElfSymbol
{
    std::string m_name;
    u32 m_value = 0;
    u32 m_size = 0;
    int m_section = 0;          // section header index (0 = undefined, >= 0xff00 special)
    u8 m_type = 0;              // STT_FUNC 2, STT_OBJECT 1, STT_NOTYPE 0
};

struct ElfLineRow
{
    u32 m_addr = 0;
    int m_file = 0;             // index into ElfProgram::m_files
    int m_line = 0;
    bool m_isStmt = true;
    bool m_endSequence = false;
};

class ElfProgram
{
public:
    bool Load(const std::filesystem::path& path, std::string& error);

    std::filesystem::path m_path;
    std::vector<u8> m_data;
    std::vector<ElfSection> m_sections;
    std::vector<ElfSymbol> m_symbols;
    std::vector<std::string> m_files;           // source files named in the line table (as the compiler wrote them)
    std::vector<ElfLineRow> m_lines;            // line table rows, in sequence order
    std::vector<u32> m_textRelocs;              // link addresses of the 32 bit relocations in the code section

    const ElfSymbol* FindSymbol(const std::string& name) const;
    const ElfSection* FindSection(const std::string& name) const;
    int SectionIndexOf(u32 linkAddr) const;     // the loaded section holding linkAddr, -1 if none

    // true if 'runtime' (bytes read at the runtime address of 'linkAddr') matches the ELF contents, ignoring bytes that
    // relocations change
    bool MatchesMemory(u32 linkAddr, const std::vector<u8>& runtime) const;

    // per section header index: runtime address - link address (0 if the section wasn't reported)
    std::vector<i64> m_sectionDelta;
    u32 ToRuntime(u32 linkAddr) const;

protected:
    bool ParseLineTable(const ElfSection& sec, std::string& error);
    u16 Get16(u32 offset) const { return (u16)((m_data[offset] << 8) | m_data[offset + 1]); }
    u32 Get32(u32 offset) const { return ((u32)m_data[offset] << 24) | ((u32)m_data[offset + 1] << 16) | ((u32)m_data[offset + 2] << 8) | m_data[offset + 3]; }
};
