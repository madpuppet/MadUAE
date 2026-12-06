#include "common.h"
#include "AmigaBuild.h"
#include "AmigaElf.h"
#include "AdfWriter.h"
#include "SourceFileManager.h"
#include "UaeBridge.h"
#include "Application.h"
#include "LogManager.h"
#include <fstream>
#include <sstream>
#include <thread>
#include <memory>
#include <algorithm>

namespace fs = std::filesystem;

namespace
{
    std::string Trim(const std::string& s)
    {
        size_t a = s.find_first_not_of(" \t\r\n");
        if (a == std::string::npos)
            return "";
        size_t b = s.find_last_not_of(" \t\r\n");
        return s.substr(a, b - a + 1);
    }

    std::vector<std::string> SplitArgs(const std::string& s)
    {
        std::vector<std::string> out;
        std::istringstream in(s);
        std::string a;
        while (in >> a)
            out.push_back(a);
        return out;
    }

    bool ReadFileBytes(const fs::path& path, std::vector<u8>& out)
    {
        std::ifstream f(path, std::ios::binary);
        if (!f)
            return false;
        out.assign(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
        return true;
    }

    std::string Lower(std::string s)
    {
        for (auto& c : s)
            c = (char)tolower((u8)c);
        return s;
    }

    void LogLines(const std::string& text)
    {
        std::istringstream in(text);
        std::string line;
        while (std::getline(in, line))
        {
            if (!line.empty() && line.back() == '\r')
                line.pop_back();
            if (!line.empty())
                Log(LogGroup::Build, line + "\n");
        }
    }

    // run a tool, wait for it, log what it printed. Returns true if it exited with 0.
    bool RunTool(const std::vector<std::string>& args)
    {
        std::string cmd;
        for (auto& a : args)
        {
            if (!cmd.empty())
                cmd += ' ';
            if (a.empty() || a.find_first_of(" \t") != std::string::npos)
                cmd += "\"" + a + "\"";
            else
                cmd += a;
        }

        SDL_PropertiesID props = SDL_CreateProperties();
        SDL_SetStringProperty(props, SDL_PROP_PROCESS_CREATE_CMDLINE_STRING, cmd.c_str());
        SDL_SetNumberProperty(props, SDL_PROP_PROCESS_CREATE_STDIN_NUMBER, SDL_PROCESS_STDIO_NULL);
        SDL_SetNumberProperty(props, SDL_PROP_PROCESS_CREATE_STDOUT_NUMBER, SDL_PROCESS_STDIO_APP);
        SDL_SetBooleanProperty(props, SDL_PROP_PROCESS_CREATE_STDERR_TO_STDOUT_BOOLEAN, true);
        SDL_SetBooleanProperty(props, SDL_PROP_PROCESS_CREATE_BACKGROUND_BOOLEAN, true);
        SDL_Process* process = SDL_CreateProcessWithProperties(props);
        SDL_DestroyProperties(props);
        if (!process)
        {
            Log(LogGroup::Build, "Can't run {}: {}\n", args[0], SDL_GetError());
            return false;
        }

        size_t size = 0;
        int exitCode = -1;
        void* output = SDL_ReadProcess(process, &size, &exitCode);
        if (output)
        {
            LogLines(std::string((const char*)output, size));
            SDL_free(output);
        }
        SDL_DestroyProcess(process);
        return exitCode == 0;
    }

    fs::file_time_type FileTime(const fs::path& p)
    {
        std::error_code ec;
        auto t = fs::last_write_time(p, ec);
        return ec ? (fs::file_time_type::min)() : t;
    }
}

//----------------------------------------------------------------------------------------------------------------------------------
// paths and projects
//----------------------------------------------------------------------------------------------------------------------------------
fs::path AmigaBuild::DataDir()
{
    const char* base = SDL_GetBasePath();
    return base ? fs::path(base) / "data" : fs::path("data");
}

fs::path AmigaBuild::ToolchainDir()
{
    // a release: install.bat puts it in tools\ next to MadUAE.exe. A source checkout: MadUAE runs from release\ and
    // tools\setup_toolchain.ps1 puts it in the checkout's tools\.
    const char* base = SDL_GetBasePath();
    fs::path exeDir = base ? fs::path(base) : fs::current_path();
    fs::path installed = (exeDir / "tools" / "m68k-amiga-elf").lexically_normal();
    std::error_code ec;
    if (fs::exists(installed / "opt" / "bin" / "m68k-amiga-elf-gcc.exe", ec))
        return installed;
    fs::path checkout = (exeDir / ".." / "tools" / "m68k-amiga-elf").lexically_normal();
    if (fs::exists(checkout / "opt" / "bin" / "m68k-amiga-elf-gcc.exe", ec))
        return checkout;
    return installed;
}

bool AmigaBuild::FindProject(const fs::path& file, AmigaProject& project, std::string& error)
{
    std::error_code ec;
    fs::path dir = fs::absolute(file, ec).parent_path();
    while (!dir.empty())
    {
        fs::path pf = dir / ProjectFileName;
        if (fs::exists(pf, ec))
        {
            project = AmigaProject();
            project.m_dir = dir;
            project.m_name = dir.filename().string();
            std::ifstream in(pf);
            std::string line;
            while (std::getline(in, line))
            {
                size_t hash = line.find('#');
                if (hash != std::string::npos)
                    line = line.substr(0, hash);
                size_t eq = line.find('=');
                if (eq == std::string::npos)
                    continue;
                std::string key = Lower(Trim(line.substr(0, eq)));
                std::string value = Trim(line.substr(eq + 1));
                if (key == "name" && !value.empty())
                    project.m_name = value;
                else if (key == "disk")
                    project.m_dosDisk = Lower(value) == "dos";
                else if (key == "cflags")
                    project.m_cflags = value;
                else if (key == "asmflags")
                    project.m_asmflags = value;
            }
            return true;
        }
        fs::path parent = dir.parent_path();
        if (parent == dir)
            break;
        dir = parent;
    }
    error = std::format("{} isn't in a MadUAE project (no {} in its folder or above it). Use File > New Amiga Project.", file.string(), ProjectFileName);
    return false;
}

std::vector<std::string> AmigaBuild::TemplateNames()
{
    std::vector<std::string> names;
    std::error_code ec;
    for (auto& e : fs::directory_iterator(DataDir() / "templates", ec))
    {
        if (e.is_directory())
            names.push_back(e.path().filename().string());
    }
    std::sort(names.begin(), names.end());
    return names;
}

bool AmigaBuild::CreateProject(const fs::path& dir, const std::string& templateName, std::string& error)
{
    fs::path src = DataDir() / "templates" / templateName;
    std::error_code ec;
    if (!fs::is_directory(src, ec))
    {
        error = "no template " + src.string();
        return false;
    }
    if (fs::exists(dir / ProjectFileName, ec))
    {
        error = dir.string() + " already holds a MadUAE project";
        return false;
    }
    fs::create_directories(dir, ec);
    fs::copy(src, dir, fs::copy_options::recursive | fs::copy_options::skip_existing, ec);
    if (ec)
    {
        error = "copying the template failed: " + ec.message();
        return false;
    }

    // name the program after the folder
    fs::path pf = dir / ProjectFileName;
    std::ifstream in(pf);
    std::stringstream text;
    std::string line;
    std::string name = dir.filename().string();
    for (auto& c : name)
    {
        if (c == ' ' || c == '/' || c == ':' || c == '#')
            c = '_';
    }
    if (name.size() > 24)
        name.resize(24);
    while (std::getline(in, line))
    {
        if (line.rfind("name =", 0) == 0 || line.rfind("name=", 0) == 0)
            line = "name = " + name;
        text << line << "\n";
    }
    in.close();
    std::ofstream out(pf);
    out << text.str();
    return true;
}

//----------------------------------------------------------------------------------------------------------------------------------
// build
//----------------------------------------------------------------------------------------------------------------------------------
void AmigaBuild::Build(const fs::path& file, bool run)
{
    LogManager::Instance().Clear(LogGroup::Build);
    if (m_building.exchange(true))
    {
        Log(LogGroup::Build, "A build is already running\n");
        return;
    }

    AmigaProject project;
    std::string error;
    if (!AmigaBuild::FindProject(file, project, error))
    {
        Log(LogGroup::Build, "{}\n", error);
        m_building = false;
        return;
    }

    std::thread([this, project, run]()
        {
            u64 start = SDL_GetTicks();
            bool ok = DoBuild(project);
            u64 ms = SDL_GetTicks() - start;
            if (!ok)
            {
                Log(LogGroup::Build, "Build FAILED ({} ms)\n", ms);
                m_building = false;
                return;
            }

            std::string error;
            auto program = std::make_shared<ElfProgram>();
            if (!program->Load(project.Elf(), error))
            {
                Log(LogGroup::Build, "Debug info: {}\n", error);
                program.reset();
            }
            Log(LogGroup::Build, "Build succeeded: {} ({} ms)\n", project.Adf().string(), ms);

            fs::path adf = project.Adf();
            UaeBridge::Instance().SendToUI([program, adf, run]()
                {
                    SourceFileManager::Instance().SetProgram(program);
                    if (run)
                        SourceFileManager::Instance().Run(adf);
                });
            m_building = false;
        }).detach();
}

bool AmigaBuild::DoBuild(const AmigaProject& project)
{
    fs::path tc = ToolchainDir();
    fs::path bin = tc / "opt" / "bin";
    fs::path gcc = bin / "m68k-amiga-elf-gcc.exe";
    fs::path gxx = bin / "m68k-amiga-elf-g++.exe";
    fs::path vasm = tc / "vasmm68k_mot.exe";
    fs::path elf2hunk = tc / "elf2hunk.exe";
    fs::path sysInclude = tc / "opt" / "m68k-amiga-elf" / "sys-include";
    std::error_code ec;
    if (!fs::exists(gcc, ec) || !fs::exists(vasm, ec) || !fs::exists(elf2hunk, ec))
    {
        Log(LogGroup::Build, "The m68k toolchain isn't installed in {}. Run install.bat next to MadUAE.exe (or tools\\setup_toolchain.ps1 in a source checkout).\n", tc.string());
        return false;
    }

    const fs::path& dir = project.m_dir;
    fs::path linkScript = dir / "support" / "link.ld";
    fs::path bootblock = dir / "support" / "bootblock.asm";
    if (!fs::exists(linkScript, ec))
    {
        Log(LogGroup::Build, "{} is missing (it comes with the project templates)\n", linkScript.string());
        return false;
    }

    Log(LogGroup::Build, "Building {} in {}\n", project.m_name, dir.string());
    fs::create_directories(project.ObjDir(), ec);
    fs::create_directories(project.OutDir(), ec);

    // the sources, and the newest header (a changed header rebuilds everything)
    struct Source { fs::path m_path; fs::path m_obj; std::string m_ext; };
    std::vector<Source> sources;
    auto newestHeader = FileTime(dir / AmigaBuild::ProjectFileName);
    for (auto it = fs::recursive_directory_iterator(dir, ec); it != fs::recursive_directory_iterator(); it.increment(ec))
    {
        if (ec)
            break;
        const fs::path& p = it->path();
        std::string name = p.filename().string();
        if (it->is_directory())
        {
            std::string lname = Lower(name);
            if (lname == "obj" || lname == "out" || lname[0] == '.')
                it.disable_recursion_pending();
            continue;
        }
        std::string ext = Lower(p.extension().string());
        if (ext == ".h" || ext == ".hpp" || ext == ".i" || ext == ".inc")
        {
            newestHeader = (std::max)(newestHeader, FileTime(p));
            continue;
        }
        if (ext != ".c" && ext != ".cpp" && ext != ".cc" && ext != ".cxx" && ext != ".s" && ext != ".asm")
            continue;
        if (fs::equivalent(p, bootblock, ec))
            continue;

        // obj/<relative path with the folders flattened>.o
        std::string rel = fs::relative(p, dir, ec).generic_string();
        std::replace(rel.begin(), rel.end(), '/', '_');
        sources.push_back({ p, project.ObjDir() / (rel + ".o"), ext });
    }
    std::sort(sources.begin(), sources.end(), [](const Source& a, const Source& b) { return a.m_path < b.m_path; });
    if (sources.empty())
    {
        Log(LogGroup::Build, "No source files in {}\n", dir.string());
        return false;
    }

    std::vector<std::string> includes = { "-I" + dir.string(), "-I" + (dir / "support").string(), "-I" + sysInclude.string() };

    std::vector<std::string> objects;
    int compiled = 0;
    for (auto& src : sources)
    {
        objects.push_back(src.m_obj.string());
        auto objTime = FileTime(src.m_obj);
        if (fs::exists(src.m_obj, ec) && objTime >= FileTime(src.m_path) && objTime >= newestHeader)
            continue;

        Log(LogGroup::Build, "{}\n", fs::relative(src.m_path, dir, ec).string());
        std::vector<std::string> args;
        if (src.m_ext == ".asm")
        {
            args = { vasm.string(), "-m68000", "-Felf", "-dwarf=3", "-quiet", "-x", "-nowarn=62" };
            for (auto& a : SplitArgs(project.m_asmflags))
                args.push_back(a);
        }
        else
        {
            bool cpp = src.m_ext == ".cpp" || src.m_ext == ".cc" || src.m_ext == ".cxx";
            args = { (cpp ? gxx : gcc).string(), "-c", "-m68000", "-g", "-gdwarf-4", "-nostdlib", "-ffreestanding",
                "-fomit-frame-pointer", "-ffunction-sections", "-fdata-sections", "-Wall", "-Wno-volatile-register-var" };
            if (cpp)
            {
                for (auto a : { "-fno-exceptions", "-fno-rtti", "-fno-use-cxa-atexit", "-fno-threadsafe-statics" })
                    args.push_back(a);
            }
            for (auto& a : SplitArgs(project.m_cflags))
                args.push_back(a);
        }
        args.insert(args.end(), includes.begin(), includes.end());
        args.push_back("-o");
        args.push_back(src.m_obj.string());
        args.push_back(src.m_path.string());     // absolute, so the debug info names the file in full
        if (!RunTool(args))
        {
            fs::remove(src.m_obj, ec);
            return false;
        }
        compiled++;
    }

    // link (always: cheap, and the inputs may have been removed)
    Log(LogGroup::Build, "Linking {}\n", project.Elf().filename().string());
    std::vector<std::string> link = { gcc.string(), "-m68000", "-nostdlib", "-g",
        "-Wl,--emit-relocs,--gc-sections,--no-warn-rwx-segments,-Map=" + (project.OutDir() / (project.m_name + ".map")).string(),
        "-T", linkScript.string() };
    link.insert(link.end(), objects.begin(), objects.end());
    link.push_back("-o");
    link.push_back(project.Elf().string());
    if (!RunTool(link))
        return false;

    if (!RunTool({ elf2hunk.string(), project.Elf().string(), project.Exe().string() }))
        return false;

    std::vector<u8> exe;
    if (!ReadFileBytes(project.Exe(), exe))
    {
        Log(LogGroup::Build, "Can't read {}\n", project.Exe().string());
        return false;
    }
    Log(LogGroup::Build, "{}: {} bytes\n", project.Exe().filename().string(), exe.size());

    // the disk
    std::string error;
    if (project.m_dosDisk)
    {
        std::vector<Adf::File> files;
        files.push_back({ project.m_name, exe });
        std::string startup = project.m_name + "\n";
        files.push_back({ "s/startup-sequence", std::vector<u8>(startup.begin(), startup.end()) });
        if (!Adf::WriteOFS(project.Adf(), project.m_name, files, error))
        {
            Log(LogGroup::Build, "Writing the disk failed: {}\n", error);
            return false;
        }
    }
    else
    {
        if (!fs::exists(bootblock, ec))
        {
            Log(LogGroup::Build, "{} is missing: a trackloader disk needs it (or set disk = dos)\n", bootblock.string());
            return false;
        }
        fs::path bootBin = project.ObjDir() / "bootblock.bin";
        if (!RunTool({ vasm.string(), "-m68000", "-Fbin", "-quiet", "-x", "-o", bootBin.string(), bootblock.string() }))
            return false;
        std::vector<u8> boot;
        if (!ReadFileBytes(bootBin, boot) || !Adf::WriteTrackloader(project.Adf(), boot, exe, error))
        {
            Log(LogGroup::Build, "Writing the disk failed: {}\n", error);
            return false;
        }
    }
    (void)compiled;
    return true;
}
