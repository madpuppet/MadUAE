# Packages the m68k toolchain for a MadUAE release: MadUAE-toolchain-windows-x64.zip, holding one folder, m68k-amiga-elf\.
# The release's install.bat unpacks it into tools\ next to MadUAE.exe.
#
# Fetches the toolchain first with setup_toolchain.ps1 if tools\m68k-amiga-elf isn't there. Leaves out what MadUAE's
# build never runs, to keep the download small: gdb (MadUAE debugs in the emulator), lto-dump and lto1 (no -flto).
#
# usage: pwsh -File tools\package_toolchain.ps1 [-Output MadUAE-toolchain-windows-x64.zip]

param([string]$Output = "MadUAE-toolchain-windows-x64.zip")

$ErrorActionPreference = "Stop"
$tools = $PSScriptRoot
$src = Join-Path $tools "m68k-amiga-elf"

if (-not (Test-Path (Join-Path $src "opt\bin\m68k-amiga-elf-gcc.exe"))) {
    & (Join-Path $tools "setup_toolchain.ps1")
    if ($LASTEXITCODE) { throw "setup_toolchain.ps1 failed" }
}

$stage = Join-Path $tools "m68k-amiga-elf.package"
if (Test-Path $stage) { Remove-Item $stage -Recurse -Force }
New-Item -ItemType Directory $stage | Out-Null
$dest = Join-Path $stage "m68k-amiga-elf"
Copy-Item $src $dest -Recurse

$drop = @(
    "opt\bin\m68k-amiga-elf-gdb.exe",
    "opt\bin\m68k-amiga-elf-lto-dump.exe",
    "opt\libexec\gcc\m68k-amiga-elf\15.2.0\lto1.exe"
)
foreach ($d in $drop) {
    $p = Join-Path $dest $d
    if (Test-Path $p) { Remove-Item $p -Force }
}

$source = (Get-Content (Join-Path $src "SOURCE.txt")) -join "`r`n"
Set-Content (Join-Path $dest "README.txt") @"
The m68k Amiga cross toolchain MadUAE builds with: GCC 15.2 (m68k-amiga-elf), binutils, vasm, elf2hunk, the AmigaOS
NDK headers and a few tools. install.bat puts this folder in tools\ next to MadUAE.exe.

It is the bin\win32 folder of Bartman/Abyss's vscode-amiga-debug extension, from:
$source
without gdb, lto-dump and lto1 (so -flto isn't available).

Licences: GCC and binutils are GPL-3.0; their source is at https://gcc.gnu.org and https://sourceware.org/binutils, and
the build scripts for these binaries are in the repository above. vasm is free for non-commercial use (see
vasm-LICENSE). The AmigaOS NDK headers (opt\m68k-amiga-elf\sys-include) are included as that repository ships them.
"@

$out = [System.IO.Path]::GetFullPath($Output, (Get-Location).Path)
if (Test-Path $out) { Remove-Item $out -Force }

# Windows' own bsdtar writes zips (Git for Windows' GNU tar, often first on the PATH, doesn't)
$tar = Join-Path $env:SystemRoot "System32\tar.exe"
& $tar -a -c -f $out -C $stage "m68k-amiga-elf"
if ($LASTEXITCODE) { throw "tar failed" }
Remove-Item $stage -Recurse -Force

"{0}: {1:N1} MB" -f $out, ((Get-Item $out).Length / 1MB)
