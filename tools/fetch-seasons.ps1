# Builds the four files for the snow and the ice of the Earth from public data:
#
#   data/earth_seasons.bin    the air, the rain and the humidity over the land (means of 1981 to 2010) and the
#                             ice on the sea (mean of 1982 to 2010)
#   data/earth_glaciers.png   the glaciers, the ice sheets and the lakes
#   data/earth_ground.jpg     the ground below the snow that the colour map shows
#   data/earth_ice.jpg        a closed tile of pack ice
#
# The files are already in the repository, so you only need this script to rebuild them. It downloads 119 MB.
#
# Before you run it, build the project (build.ps1), because it needs the program maptool. It also reads the two
# large maps 8k_earth_daymap.jpg and h_earth.png in assets/textures (the map pack, or tools/fetch_data.py).
#
# Run it from the root of the repository:
#   powershell -ExecutionPolicy Bypass -File tools/fetch-seasons.ps1
#
# Sources
#   NOAA Physical Sciences Laboratory   GHCN_CAMS, temperature of the air over land (Fan and van den Dool, 2008)
#                                       OISST v2, sea ice (Reynolds and others, 2002)                 public domain
#   Deutscher Wetterdienst, GPCC        Precipitation Climatology 2022, rain gauges, 1981 to 2010        CC BY 4.0
#   CHELSA 2.1                          rain and humidity, 1981 to 2010 (Karger and others, 2017)              CC0
#   Natural Earth                       glaciers and ice shelves, 1 : 10 million                      public domain
#   NASA Earth Observatory              Blue Marble Next Generation, 12 months (Reto Stoeckli)        public domain
#   NASA Worldview (GIBS, ESDIS)        pack ice north of Alaska, Terra MODIS, 21 April 2016          public domain
#   Solar System Scope and NOAA ETOPO1  the two large maps, for the lakes and the ground    CC BY 4.0, public domain
# NASA and NOAA ask you to name them as the source, also where the data are in the public domain.
$ErrorActionPreference = 'Stop'

# A folder of its own for the downloads. They are data from outside, thus they never share a folder with the
# scripts that read them.
$work = Join-Path $env:TEMP 'qc-seasons'
New-Item -ItemType Directory -Force -Path $work | Out-Null

# Gets one file, if it is not there yet. The server of the NOAA is slow and often answers with an error, thus the
# function tries ten times and goes on where the last try stopped. `magic` = the first bytes that the file must
# have. An error page in HTML does not have them.
function Get-PublicFile([string]$name, [string]$url, [byte[]]$magic) {
    $file = Join-Path $work $name
    if (Test-Path $file) { Write-Host "Already here: $name"; return }
    $part = "$file.part" # the name changes only when the file is complete
    for ($try = 1; $try -le 10; ++$try) {
        Write-Host "Getting $name ($try) ..."
        # curl.exe is a part of Windows. -f = write no error pages, -C - = go on at the end of the file
        & curl.exe -fsSL -C - -m 280 -o $part $url
        if ($LASTEXITCODE -eq 0) {
            # Read only the start of the file, because it can be large
            $stream = [IO.File]::OpenRead($part)
            $head = New-Object byte[] $magic.Length
            [void]$stream.Read($head, 0, $head.Length)
            $stream.Close()
            if (($head -join ',') -ne ($magic -join ',')) {
                throw "$name has a wrong start. The address may have moved. Look at $part, and then delete it."
            }
            Move-Item $part $file
            return
        }
        # 33 = this server cannot go on in the middle of a file. The next try must then start with an empty file.
        if ($LASTEXITCODE -eq 33 -and (Test-Path $part)) { Remove-Item $part }
        Start-Sleep -Seconds 8
    }
    throw "$name : the server did not give the complete file. Start the script again later. It keeps what it has."
}

$netcdf = 0x43, 0x44, 0x46, 0x01 # "CDF" and 1: the NetCDF that tools/nc3.py reads without any package
$gzip = 0x1F, 0x8B
$jpeg = 0xFF, 0xD8, 0xFF
$json = , 0x7B # {

$noaa = 'https://downloads.psl.noaa.gov/Datasets'
Get-PublicFile 'air.nc' "$noaa/ghcncams/Derived/air.mon.ltm.1981-2010.nc" $netcdf
Get-PublicFile 'ice.nc' "$noaa/noaa.oisst.v2/icec.mnmean.nc" $netcdf

Get-PublicFile 'gauges.nc.gz' ('https://opendata.dwd.de/climate_environment/GPCC/gpcc_normals_v2022/' +
    'normals_1981_2010_v2022_10.nc.gz') $gzip

$natural = 'https://raw.githubusercontent.com/nvkelso/natural-earth-vector/master/geojson'
Get-PublicFile 'glaciers.geojson' "$natural/ne_10m_glaciated_areas.geojson" $json
Get-PublicFile 'shelves.geojson' "$natural/ne_10m_antarctic_ice_shelves_polys.geojson" $json

$marble = 'https://assets.science.nasa.gov/content/dam/science/esd/eo/images/bmng/bmng-base'
$names = 'january', 'february', 'march', 'april', 'may', 'june', 'july', 'august', 'september', 'october',
         'november', 'december'
$months = for ($m = 1; $m -le 12; ++$m) {
    $number = '{0:00}' -f $m
    Get-PublicFile "$number.jpg" "$marble/$($names[$m - 1])/world.2004$number.3x5400x2700.jpg" $jpeg
    Join-Path $work "$number.jpg"
}

# A square of 630 km on the polar map EPSG:3413, with 500 m for each pixel
Get-PublicFile 'pack.jpg' ('https://wvs.earthdata.nasa.gov/api/v1/snapshot?REQUEST=GetSnapshot&TIME=2016-04-21' +
    '&BBOX=-1920000,-260000,-1290000,370000&CRS=EPSG:3413&LAYERS=MODIS_Terra_CorrectedReflectance_TrueColor' +
    '&FORMAT=image/jpeg&WIDTH=1260&HEIGHT=1260') $jpeg

# The program for the pictures. The variable MAPTOOL can name another one, as in fetch_data.py.
$tool = $env:MAPTOOL
foreach ($folder in 'build', "$env:TEMP\QuantumCosmos-build") {
    if (-not $tool -and (Test-Path "$folder\maptool.exe")) { $tool = "$folder\maptool.exe" }
}
if (-not $tool) { throw 'maptool is not available. Build the project first (build.ps1).' }
$day = 'assets/textures/8k_earth_daymap.jpg'
$ground = 'assets/textures/h_earth.png'
foreach ($map in $day, $ground) { if (-not (Test-Path $map)) { throw "$map is missing. Get the map pack first." } }

# Runs one program and stops the script when the program reports an error.
function Invoke-Step([string]$what, [string]$program, [string[]]$options) {
    Write-Host "Building $what ..."
    & $program @options
    if ($LASTEXITCODE -ne 0) { throw "$what : the program stopped with the code $LASTEXITCODE" }
}

# CHELSA has cells of 1 km, and two variables need 4 GB. This program gets only the small pictures inside of the files.
foreach ($map in 'pr', 'hurs') {
    if (Test-Path "$work\$map.u16") { Write-Host "Already here: $map.u16" }
    else { Invoke-Step "the map $map of CHELSA" 'python' @('-I', 'tools/chelsa.py', $map, '675', "$work\$map.u16") }
}
Invoke-Step 'data/earth_seasons.bin' 'python' @('-I', 'tools/make_seasons.py', "$work\air.nc", "$work\ice.nc",
    'data/earth_height.bin', "$work\gauges.nc.gz", "$work\pr.u16", "$work\hurs.u16", 'data/earth_seasons.bin')
Invoke-Step 'the map of the lakes' $tool @('lakes', "$work\lakes.pgm", '2880', '1440', $day, $ground)
Invoke-Step 'data/earth_glaciers.png' 'python' @('-I', 'tools/make_glaciers.py', "$work\lakes.pgm",
    "$work\glaciers.geojson", "$work\shelves.geojson", 'data/earth_glaciers.png')
Invoke-Step 'data/earth_ground.jpg' $tool (@('ground', 'data/earth_ground.jpg', '4096', '2048', $day) + $months)
Invoke-Step 'data/earth_ice.jpg' $tool @('ice', 'data/earth_ice.jpg', '1024', "$work\pack.jpg")
Write-Host 'Done. "qc_tests seasons" checks the first two files. Look at the ground and at the ice in the game.'
