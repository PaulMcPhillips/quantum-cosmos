# Builds the program with the Visual Studio C++ tools. Usage: ./build.ps1 [-Test] [-Robot] [-Run]
# -Test  runs the unit tests of the physics.
# -Robot runs the tests of the complete program: a robot uses the menus. This needs a graphics card.
# -Run   starts the program.
# -NoShortcut  does not write the shortcuts on the desktop.
# -Portable  builds a program for other computers. It does not write the path of this project into the
#            program. Use it for a package that you give away. Such a program finds its data only in its
#            own folder or in the current folder.
param([switch]$Test, [switch]$Robot, [switch]$Run, [switch]$NoShortcut, [switch]$Portable,
      [string]$BuildDir = "$PSScriptRoot\build")
# Windows tools fail when a path has more than 260 characters. A long project path needs a short build folder.
if (-not $PSBoundParameters.ContainsKey("BuildDir") -and $PSScriptRoot.Length -gt 110) { $BuildDir = "$env:TEMP\QuantumCosmos-build"; Write-Host "The project path is long. The build folder is $BuildDir" }
$ErrorActionPreference = 'Stop'
$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
$vs = & $vswhere -latest -products Microsoft.VisualStudio.Product.Community Microsoft.VisualStudio.Product.Professional Microsoft.VisualStudio.Product.Enterprise -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (-not $vs) { throw 'Install Visual Studio with the "Desktop development with C++" workload.' }
# Select the newest Windows SDK that has its files on the disk.
$sdk = Get-ChildItem "${env:ProgramFiles(x86)}\Windows Kits\10\Lib" -Directory | Where-Object { Test-Path "$($_.FullName)\ucrt\x64\ucrt.lib" } | Sort-Object { [version]$_.Name } | Select-Object -Last 1
$env:PATH = "$(Split-Path $vswhere);$env:PATH"
# Load the compiler variables into this session.
cmd /c "`"$vs\VC\Auxiliary\Build\vcvars64.bat`" $($sdk.Name) >nul && set" | ForEach-Object { if ($_ -match '^([^=]+)=(.*)$') { Set-Item "env:$($matches[1])" $matches[2] } }
# On some PCs the registry value KitsRoot10 is missing. Then vcvars64 does not find the C runtime
# (UCRT), and the linker reports "cannot open file ucrtd.lib". Add the two folders here.
if ($env:LIB -notmatch '\\ucrt\\x64') {
    $kit = "${env:ProgramFiles(x86)}\Windows Kits\10"
    $env:LIB = "$kit\Lib\$($sdk.Name)\ucrt\x64;$env:LIB"
    $env:INCLUDE = "$kit\Include\$($sdk.Name)\ucrt;$env:INCLUDE"
}
$cm = "$vs\Common7\IDE\CommonExtensions\Microsoft\CMake"
$env:PATH = "$cm\CMake\bin;$cm\Ninja;$env:PATH"
$portableFlag = if ($Portable) { "ON" } else { "OFF" }
if (-not (Test-Path "$BuildDir\build.ninja")) { cmake -S $PSScriptRoot -B $BuildDir -G Ninja -DCMAKE_BUILD_TYPE=Release "-DQC_PORTABLE=$portableFlag"; if ($LASTEXITCODE) { exit 1 } }
cmake --build $BuildDir; if ($LASTEXITCODE) { exit 1 }
# Put a shortcut on the desktop and let it point to the new programs. One click then starts the newest build.
# The working folder is the project, thus the programs find data, shaders and the saved systems.
if (-not $NoShortcut) {
    $desktop = [Environment]::GetFolderPath('Desktop')
    $links = @{ "Quantum Cosmos.lnk" = "QuantumCosmos.exe"; "Cosmos Editor.lnk" = "CosmosEditor.exe" }
    foreach ($name in $links.Keys) {
        $exe = Join-Path $BuildDir $links[$name]
        if (-not $desktop -or -not (Test-Path $exe)) { continue }
        $link = (New-Object -ComObject WScript.Shell).CreateShortcut((Join-Path $desktop $name))
        $link.TargetPath = $exe
        $link.WorkingDirectory = $PSScriptRoot
        $link.IconLocation = "$exe,0"
        $link.Description = "Quantum Cosmos, build of $(Get-Date -Format 'yyyy-MM-dd HH:mm')"
        $link.Save()
    }
    Write-Host "The shortcuts on the desktop point to $BuildDir"
}
if ($Test) { ctest --test-dir $BuildDir -LE robot -j 4 --output-on-failure; if ($LASTEXITCODE) { exit 1 } }
if ($Robot) { ctest --test-dir $BuildDir -L robot -j 2 --output-on-failure; if ($LASTEXITCODE) { exit 1 } }
if ($Run) { Push-Location $PSScriptRoot; & "$BuildDir\QuantumCosmos.exe"; Pop-Location }
