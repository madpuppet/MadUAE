# Downloads the m68k Amiga cross toolchain MadUAE builds with into tools\m68k-amiga-elf\.
#
# The toolchain comes from Bartman/Abyss's "Amiga C/C++ Compile, Debug & Profile" VS Code extension
# (https://github.com/BartmanAbyss/vscode-amiga-debug, GPL-3.0), folder bin/win32:
#   opt\bin\m68k-amiga-elf-gcc/g++/ld/objcopy/objdump/readelf/addr2line...   GCC 15.2 for m68k-amiga-elf
#   vasmm68k_mot.exe   68000 assembler (Motorola syntax)
#   elf2hunk.exe       ELF -> Amiga hunk executable
#   exe2adf.exe, Shrinkler.exe, gnumake.exe
# Only that folder is fetched (git sparse checkout of one pinned commit), without winuae-gdb.exe.
#
# usage: powershell -File tools\setup_toolchain.ps1 [-Force]

param([switch]$Force)

$ErrorActionPreference = "Stop"
$repo = "https://github.com/BartmanAbyss/vscode-amiga-debug.git"
$commit = "055097bba74dd1b2f764dcb90781d2017bd1d499"     # master on 6 Dec 2026 (extension 1.8.2)

$tools = $PSScriptRoot
$dest = Join-Path $tools "m68k-amiga-elf"
$work = Join-Path $tools "m68k-amiga-elf.download"

if ((Test-Path (Join-Path $dest "opt\bin\m68k-amiga-elf-gcc.exe")) -and -not $Force) {
    Write-Host "Toolchain already installed in $dest (use -Force to fetch it again)"
    exit 0
}

if (Test-Path $work) { Remove-Item $work -Recurse -Force }
New-Item -ItemType Directory $work | Out-Null

Push-Location $work
try {
    git init -q
    git remote add origin $repo
    git config core.sparseCheckout true
    git sparse-checkout set --no-cone "/bin/win32/" "!/bin/win32/winuae-gdb.exe"
    Write-Host "Fetching $commit (bin/win32 only)..."
    git fetch -q --depth 1 --filter=blob:none origin $commit
    git checkout -q FETCH_HEAD
    if ($LASTEXITCODE -ne 0) { throw "git checkout failed" }
}
finally {
    Pop-Location
}

if (Test-Path $dest) { Remove-Item $dest -Recurse -Force }
Move-Item (Join-Path $work "bin\win32") $dest
Remove-Item $work -Recurse -Force
Set-Content (Join-Path $dest "SOURCE.txt") "$repo`r`nbin/win32 at commit $commit`r`n"

& (Join-Path $dest "opt\bin\m68k-amiga-elf-gcc.exe") --version | Select-Object -First 1
Write-Host "Toolchain installed in $dest"
