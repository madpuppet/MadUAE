#pragma once
//==================================================================================================================================
// Builds Amiga programs with the m68k-amiga-elf toolchain (tools/m68k-amiga-elf, fetched by tools/setup_toolchain.ps1):
//
//   project folder (has maduae.project)
//     *.c *.cpp -> m68k-amiga-elf-gcc / g++    *.s -> gcc (GNU as)    *.asm -> vasmm68k_mot      => obj/*.o
//     link with support/link.ld (at 0, relocations kept)                                         => out/<name>.elf
//     elf2hunk                                                                                    => out/<name>.exe
//     trackloader disk (support/bootblock.asm + the exe) or AmigaOS disk (exe + s/startup-sequence) => out/<name>.adf
//
// The ELF keeps the debug info: after a build SourceFileManager holds it, and binds it to the running program when the
// program's startup code reports where it was loaded (see UaeProgramInfo).
//
// Builds run on a worker thread; the output goes to the Build Output window.
//==================================================================================================================================
#include "Singleton.h"
#include <atomic>
#include <filesystem>
#include <string>
#include <vector>

struct AmigaProject
{
    std::filesystem::path m_dir;
    std::string m_name = "program";
    bool m_dosDisk = false;             // disk = dos (AmigaOS disk) or trackloader
    std::string m_cflags = "-O2";
    std::string m_asmflags;

    std::filesystem::path OutDir() const { return m_dir / "out"; }
    std::filesystem::path ObjDir() const { return m_dir / "obj"; }
    std::filesystem::path Elf() const { return OutDir() / (m_name + ".elf"); }
    std::filesystem::path Exe() const { return OutDir() / (m_name + ".exe"); }
    std::filesystem::path Adf() const { return OutDir() / (m_name + ".adf"); }
};

class AmigaBuild : public Singleton<AmigaBuild>
{
public:
    static constexpr const char* ProjectFileName = "maduae.project";

    // the project a file belongs to: the nearest folder at or above it holding maduae.project
    static bool FindProject(const std::filesystem::path& file, AmigaProject& project, std::string& error);

    // build the project 'file' belongs to on a worker thread. run: boot the disk in the emulator when it built.
    void Build(const std::filesystem::path& file, bool run);
    bool IsBuilding() const { return m_building; }

    // copy a template (data/templates/<name>) into an empty or new folder
    static bool CreateProject(const std::filesystem::path& dir, const std::string& templateName, std::string& error);
    static std::vector<std::string> TemplateNames();

    static std::filesystem::path ToolchainDir();
    static std::filesystem::path DataDir();

protected:
    bool DoBuild(const AmigaProject& project);

    std::atomic<bool> m_building{ false };
};
