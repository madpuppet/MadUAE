#!/bin/sh
# Builds a MadUAE project in Debug|x64. Usage: tools/build.sh [project-or-solution] [extra msbuild args]
MSBUILD="$("/c/Program Files (x86)/Microsoft Visual Studio/Installer/vswhere.exe" -latest -prerelease -products '*' -requires Microsoft.Component.MSBuild -find 'MSBuild\**\Bin\MSBuild.exe' | head -1)"
cd "$(dirname "$0")/.."
TARGET="${1:-MadUAE.sln}"; shift
"$MSBUILD" "$TARGET" -p:Configuration=Debug -p:Platform=x64 '-p:SolutionDir=C:\Projects\MadUAE\' -m -v:m -nologo "$@"
