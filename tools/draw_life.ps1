# Draws the microbes and fossils of tools/life_drawings.html, and the three girls of tools/girls.html, into
# data/evolution/pictures/own. It needs Microsoft Edge (a part of Windows) and ffmpeg.
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot
$own = Join-Path $root 'data\evolution\pictures\own'
New-Item -ItemType Directory -Force $own | Out-Null
$edge = "${env:ProgramFiles(x86)}\Microsoft\Edge\Application\msedge.exe"
$work = Join-Path $env:TEMP 'qc-life-drawings'
New-Item -ItemType Directory -Force $work | Out-Null

# Opens a page without a window and saves it as a picture with a clear background.
function Save-Page([string]$page, [int]$w, [int]$h, [string]$out) {
    $url = 'file:///' + ((Join-Path $PSScriptRoot $page) -replace '\\', '/')
    $words = '--headless=new', '--disable-gpu', '--hide-scrollbars', '--default-background-color=00000000',
        "--user-data-dir=`"$work\profile`"", "--window-size=$w,$h", "--screenshot=`"$out`"", "`"$url`""
    Start-Process $edge $words -Wait -WindowStyle Hidden
}
$sheet = Join-Path $work 'sheet.png'
$line = Select-String -Path (Join-Path $PSScriptRoot 'life_drawings.html') -Pattern '^const names = \[(.*)\];' | Select-Object -First 1
$names = $line.Matches[0].Groups[1].Value -replace '"', '' -split ','
Save-Page 'life_drawings.html' 3072 (512 * [math]::Ceiling($names.Count / 6)) $sheet
# ffmpeg cuts all cells in one run. 440 pixels are enough for the size in the game.
$cut = @('-v', 'error', '-y', '-i', $sheet)
for ($i = 0; $i -lt $names.Count; ++$i) {
    $x = 512 * ($i % 6); $y = 512 * [math]::Floor($i / 6)
    $cut += '-vf', "crop=512:512:${x}:${y},scale=440:440:flags=area", '-frames:v', '1', '-pix_fmt', 'ya8', '-compression_level', '9', '-pred', 'mixed', (Join-Path $own "$($names[$i]).png")
}
& ffmpeg @cut
if (Test-Path (Join-Path $PSScriptRoot 'girls.html')) {
    $girls = Join-Path $work 'girls.png'
    Save-Page 'girls.html' 1400 900 $girls
    & ffmpeg -v error -y -i $girls -compression_level 9 -pred mixed (Join-Path $own 'girls.png')
}
"$($names.Count) drawings in $own"
