# Builds the browser version with Emscripten. The result is in dist\web: four files that any web server
# can hold.
#
# STOPPED, December 2026. The browser version is no longer published, and the page of the project now
# offers the Windows release instead. This script works with the source of commit bb6653d. The present
# web/main.cpp does not compile, because it calls old functions of the class Weather.
#
# Usage:
#   powershell -ExecutionPolicy Bypass -File .\tools\build-web.ps1
#   powershell -ExecutionPolicy Bypass -File .\tools\build-web.ps1 -Serve     (opens a local server)
#   powershell -ExecutionPolicy Bypass -File .\tools\build-web.ps1 -Publish   (also copies to docs\play,
#                                                                              which no page links to now)
#
# You need the Emscripten SDK:
#   git clone https://github.com/emscripten-core/emsdk.git C:\Users\<you>\emsdk
#   C:\Users\<you>\emsdk\emsdk.bat install latest
#   C:\Users\<you>\emsdk\emsdk.bat activate latest
param(
    [string]$Emsdk = "$env:USERPROFILE\emsdk",  # the folder of the SDK
    [string]$BuildDir = "",                     # the build folder. Empty: a folder in the temporary folder
    [string]$Out = "",                          # where the files go. Empty: dist\web of the project
    [switch]$Clean,                             # configure again from the start
    [switch]$Serve,                             # start a local web server at the end
    [switch]$Publish                            # also copy to docs\play, which GitHub Pages shows
)
$ErrorActionPreference = 'Stop'
$proj = Split-Path $PSScriptRoot -Parent
if (-not $BuildDir) { $BuildDir = "$env:TEMP\QuantumCosmos-web" }
if (-not $Out) { $Out = "$proj\dist\web" }
if (-not (Test-Path "$Emsdk\upstream\emscripten\emcc.py")) {
    throw "No Emscripten SDK in $Emsdk. See the comment at the top of this file."
}

# The SDK needs three variables. emsdk_env.ps1 sets them, but only for its own session, thus set them here.
$env:EMSDK = $Emsdk
$env:EM_CONFIG = "$Emsdk\.emscripten"
$node = Get-ChildItem "$Emsdk\node" -Directory | Select-Object -Last 1
$env:PATH = "$Emsdk\upstream\emscripten;$node\bin;$env:PATH"
$toolchain = "$Emsdk\upstream\emscripten\cmake\Modules\Platform\Emscripten.cmake"

# CMake and Ninja come with Visual Studio, as in build.ps1. The question must name the C++ tools: with
# "-products *" vswhere also answers with SQL Server Management Studio, which holds no CMake.
$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
$vs = & $vswhere -latest -products Microsoft.VisualStudio.Product.Community `
      Microsoft.VisualStudio.Product.Professional Microsoft.VisualStudio.Product.Enterprise `
      -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
$cm = "$vs\Common7\IDE\CommonExtensions\Microsoft\CMake"
if (Test-Path "$cm\CMake\bin\cmake.exe") {
    $env:PATH = "$cm\CMake\bin;$cm\Ninja;$env:PATH"
} elseif (-not (Get-Command cmake -ErrorAction SilentlyContinue)) {
    throw "No CMake. Install Visual Studio with the workload Desktop development with C++, or put CMake on the PATH."
}

if ($Clean -and (Test-Path $BuildDir)) { Remove-Item $BuildDir -Recurse -Force }
if (-not (Test-Path "$BuildDir\build.ninja")) {
    cmake -S $proj -B $BuildDir -G Ninja -DCMAKE_BUILD_TYPE=Release -DQC_PORTABLE=ON `
          "-DCMAKE_TOOLCHAIN_FILE=$toolchain"
    if ($LASTEXITCODE) { exit 1 }
}
cmake --build $BuildDir
if ($LASTEXITCODE) { exit 1 }

# Emscripten writes three files: the page, the JavaScript glue and the WebAssembly, plus the data file.
New-Item -ItemType Directory -Path $Out -Force | Out-Null
Copy-Item "$BuildDir\quantumcosmos.*" $Out -Force
# index.html lets a server show the page without a name in the address.
Copy-Item "$Out\quantumcosmos.html" "$Out\index.html" -Force
Get-ChildItem $Out -File | ForEach-Object {
    "{0,-26} {1,8:N0} KB" -f $_.Name, ($_.Length / 1KB)
}

# GitHub Pages shows the folder docs of the branch main. Thus docs\play holds the playable version.
if ($Publish) {
    $play = "$proj\docs\play"
    New-Item -ItemType Directory -Path $play -Force | Out-Null
    # quantumcosmos.html stays out: index.html is the same page under the name that a server opens.
    Copy-Item "$Out\index.html", "$Out\quantumcosmos.js", "$Out\quantumcosmos.wasm", "$Out\quantumcosmos.data" $play -Force
    Write-Host "copied to docs\play"
    Write-Host "note: the page of the project does not link to docs\play any more" -ForegroundColor Yellow
}

if ($Serve) {
    Write-Host "http://localhost:8787/  (Ctrl+C stops the server)"
    python -m http.server 8787 --directory $Out
}
