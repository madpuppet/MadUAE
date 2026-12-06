@echo off
rem Installs the m68k toolchain MadUAE builds Amiga programs with into tools\m68k-amiga-elf, next to MadUAE.exe.
rem
rem Put MadUAE-toolchain-windows-x64.zip (from the same GitHub release as MadUAE) in this folder, or the one above it,
rem and run this. Without the zip it downloads it from the latest MadUAE release.

setlocal
cd /d "%~dp0"

set ZIP=MadUAE-toolchain-windows-x64.zip
set URL=https://github.com/madpuppet/MadUAE/releases/latest/download/%ZIP%
set GCC=tools\m68k-amiga-elf\opt\bin\m68k-amiga-elf-gcc.exe
set TAR=%SystemRoot%\System32\tar.exe
set CURL=%SystemRoot%\System32\curl.exe

if exist "%GCC%" (
    echo The toolchain is already installed in %CD%\tools\m68k-amiga-elf.
    choice /m "Install it again"
    if errorlevel 2 goto done
)

if not exist "%TAR%" (
    echo This needs Windows 10 or later: %TAR% is missing.
    goto failed
)

set SRC=
if exist "%ZIP%" set SRC=%ZIP%
if not defined SRC if exist "..\%ZIP%" set SRC=..\%ZIP%
if not defined SRC (
    echo %ZIP% isn't here. Downloading it from %URL%
    "%CURL%" -L --fail -o "%ZIP%" "%URL%"
    if errorlevel 1 (
        if exist "%ZIP%" del "%ZIP%"
        echo The download failed. Download %ZIP% from the MadUAE release page, put it in this folder and run install.bat again.
        goto failed
    )
    set SRC=%ZIP%
)

echo Installing the toolchain from %SRC% ...
if exist tools\m68k-amiga-elf rmdir /s /q tools\m68k-amiga-elf
if not exist tools mkdir tools
"%TAR%" -x -f "%SRC%" -C tools
if errorlevel 1 goto failed
if not exist "%GCC%" (
    echo %SRC% doesn't hold the toolchain.
    goto failed
)

"%GCC%" --version | findstr /b m68k
echo.
echo Installed in %CD%\tools\m68k-amiga-elf. MadUAE's File ^> New Amiga Project and Build menu are ready to use.
goto done

:failed
echo.
echo The toolchain was not installed.
pause
exit /b 1

:done
pause
exit /b 0
