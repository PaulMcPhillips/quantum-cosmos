# Builds data/earth_climate.bin from the two public climate files.
#
# The file is already in the repository, so you only need this script to rebuild it, or to move to a
# newer mean. Both sources are public domain, from the Physical Sciences Laboratory of NOAA, and both
# are NetCDF version 3, which tools/nc3.py reads without any package.
#
# Run it from the root of the repository:
#   powershell -ExecutionPolicy Bypass -File tools/fetch-climate.ps1
$ErrorActionPreference = 'Stop'

# A folder of its own for the downloads. They are data from outside, thus they never share a folder
# with the scripts that read them.
$work = Join-Path $env:TEMP 'qc-earthdata'
New-Item -ItemType Directory -Force -Path $work | Out-Null

$sources = @(
    @{ name = 'sst.nc';  url = 'https://downloads.psl.noaa.gov/Datasets/noaa.oisst.v2/sst.ltm.1981-2010.nc' },
    @{ name = 'rain.nc'; url = 'https://downloads.psl.noaa.gov/Datasets/gpcp/precip.mon.ltm.1981-2010.nc' }
)

foreach ($s in $sources) {
    $file = Join-Path $work $s.name
    if (Test-Path $file) {
        Write-Host "Already here: $($s.name)"
    } else {
        Write-Host "Getting $($s.name) ..."
        Invoke-WebRequest -Uri $s.url -OutFile $file
    }
    # Every NetCDF 3 file starts with these four bytes. A page of HTML does not.
    $head = [System.IO.File]::ReadAllBytes($file)[0..3]
    if ($head[0] -ne 0x43 -or $head[1] -ne 0x44 -or $head[2] -ne 0x46) {
        throw "$($s.name) is not a NetCDF 3 file. The address may have moved."
    }
}

Write-Host 'Building data/earth_climate.bin ...'
python -I tools/make_climate.py (Join-Path $work 'sst.nc') (Join-Path $work 'rain.nc') data/earth_climate.bin
Write-Host 'Done. Run "qc_tests earth" to check it against the measurements.'
