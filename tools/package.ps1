# Builds the package of Quantum Cosmos for other computers. It makes two zip files in the folder "dist":
#   QuantumCosmos-<version>-win64.zip   the two programs and the folders that they read
#   QuantumCosmos-<version>-maps.zip    the maps of the planets and moons (only when you have them)
#
# Usage:
#   powershell -ExecutionPolicy Bypass -File .\tools\package.ps1
#   powershell -ExecutionPolicy Bypass -File .\tools\package.ps1 -Version 1.2.0 -NoMaps
#
# The script builds with -Portable. Such a program holds no path of this computer, thus it finds its files
# only beside the exe or in the current folder. This is what a package needs.
param(
    [string]$Version = "",     # the version for the file names. Empty: read it from CMakeLists.txt
    [string]$Out = "",         # the folder for the zip files. Empty: the folder "dist" of the project
    [string]$BuildDir = "",    # the build folder. Empty: a folder "package-build" in the temporary folder
    [switch]$NoMaps,           # do not make the second zip, also when the maps are here
    [switch]$NoBuild           # use the programs that are already in the build folder
)
$ErrorActionPreference = 'Stop'
$proj = Split-Path $PSScriptRoot -Parent

# The version comes from the line "project(QuantumCosmos VERSION 1.1.0 ...)" in CMakeLists.txt.
if (-not $Version) {
    $line = Select-String -Path "$proj\CMakeLists.txt" -Pattern 'project\(QuantumCosmos VERSION ([0-9.]+)'
    if (-not $line) { throw "CMakeLists.txt has no line project(QuantumCosmos VERSION ...)." }
    $Version = $line.Matches[0].Groups[1].Value
}
if (-not $Out) { $Out = "$proj\dist" }
if (-not $BuildDir) { $BuildDir = "$env:TEMP\QuantumCosmos-package-build" }
# The file names use only the first two numbers of the version: 1.1.0 gives QuantumCosmos-1.1-win64.zip.
$short = ($Version -split '\.')[0..1] -join '.'
Write-Host "Quantum Cosmos $Version -> $Out"

# 1. Build the two programs without the path of this project.
if (-not $NoBuild) {
    & "$proj\build.ps1" -Portable -NoShortcut -BuildDir $BuildDir
    if ($LASTEXITCODE) { throw "The build failed." }
}
foreach ($exe in "QuantumCosmos.exe", "CosmosEditor.exe") {
    if (-not (Test-Path "$BuildDir\$exe")) { throw "$BuildDir\$exe is missing. Build without -NoBuild." }
}

# 2. Collect the files in an empty folder.
$dst = "$Out\QuantumCosmos-$short"
if (Test-Path $dst) { Remove-Item $dst -Recurse -Force }
New-Item -ItemType Directory -Path $dst -Force | Out-Null
Copy-Item "$BuildDir\QuantumCosmos.exe" $dst
Copy-Item "$BuildDir\CosmosEditor.exe" $dst
Copy-Item "$proj\shaders" $dst -Recurse   # the programs translate these at the first start
Copy-Item "$proj\data" $dst -Recurse      # the measured data: planets, stars, nuclides, cells, climate
Copy-Item "$proj\wiki" $dst -Recurse      # the articles that F2 shows
if (Test-Path "$dst\data\raw") { Remove-Item "$dst\data\raw" -Recurse -Force }  # only downloads of the tool
# fetch_data.py lets people download the maps themselves. It makes the folder assets\textures itself, thus
# the package holds no such folder: the map pack brings it, and no file is in both zip files.
New-Item -ItemType Directory -Path "$dst\tools" -Force | Out-Null
Copy-Item "$proj\tools\fetch_data.py" "$dst\tools"
# The README of the project. The package holds no pictures, thus their links must lead to GitHub.
$web = "https://raw.githubusercontent.com/PaulMcPhillips/quantum-cosmos/main/docs/"
(Get-Content "$proj\README.md" -Raw -Encoding UTF8).Replace("](docs/", "]($web").Replace(
    "](third_party/LICENCES.txt)", "](LICENCES-libraries.txt)") | Set-Content "$dst\README-full.md" -Encoding UTF8
Copy-Item "$proj\LICENSE" $dst
# The licences of GLFW, GLM and Dear ImGui ask that their text travels with each copy of a program.
Copy-Item "$proj\third_party\LICENCES.txt" "$dst\LICENCES-libraries.txt"
# The short text for the package. The template holds {VERSION} in two places.
(Get-Content "$PSScriptRoot\package-readme.txt" -Raw).Replace("{VERSION}", $short) |
    Set-Content "$dst\README.txt" -Encoding UTF8

# 3. One zip of the programs.
$zip = "$Out\QuantumCosmos-$short-win64.zip"
if (Test-Path $zip) { Remove-Item $zip -Force }
Compress-Archive -Path "$dst\*" -DestinationPath $zip -CompressionLevel Optimal
$mb = { param($p) [math]::Round((Get-Item $p).Length / 1MB, 1) }
Write-Host ("program zip: {0} MB, {1} files" -f (& $mb $zip), (Get-ChildItem $dst -Recurse -File).Count)

# 4. One zip of the maps, when this computer has them.
$tex = "$proj\assets\textures"
$maps = if (Test-Path $tex) { Get-ChildItem $tex -File | Where-Object Name -ne "README.md" } else { @() }
if ($NoMaps -or $maps.Count -eq 0) {
    Write-Host "no map pack (the folder assets\textures is empty; see tools/fetch_data.py)"
} else {
    $mapZip = "$Out\QuantumCosmos-$short-maps.zip"
    if (Test-Path $mapZip) { Remove-Item $mapZip -Force }
    # The template for the text of the map pack also holds {VERSION}.
    $mapText = "$Out\README-maps.txt"
    (Get-Content "$PSScriptRoot\package-readme-maps.txt" -Raw).Replace("{VERSION}", $short) |
        Set-Content $mapText -Encoding UTF8
    Compress-Archive -Path "$proj\assets", $mapText -DestinationPath $mapZip -CompressionLevel Optimal
    Remove-Item $mapText -Force
    Write-Host ("map zip:     {0} MB, {1} maps" -f (& $mb $mapZip), $maps.Count)
}
Write-Host "done"
