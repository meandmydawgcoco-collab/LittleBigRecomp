# One click: gets the list of community levels for the menu's Levels page (F1, or View + Menu).
# Started by "Get Community Levels", which the builder puts beside "Play LittleBigPlanet.exe".
#
# The list is made from the copy of the LittleBigPlanet level server that archive.org keeps: it reads
# through its 2.65 GB database over the net, keeps what it needs and writes levels\list.tsv (about 8 MB,
# tens of thousands of levels). Levels themselves are downloaded one at a time when you pick them in the
# menu. If it's stopped, run it again: it goes on where it stopped.
#
# Options: -Root <the folder with "Play LittleBigPlanet.exe"> -Yes (don't ask, don't wait at the end)
param(
    [string]$Root = '',
    [switch]$Yes
)
$ErrorActionPreference = 'Stop'

function Say([string]$t) { Write-Host $t -ForegroundColor Cyan }
function Done([int]$code) {
    if (-not $Yes) { Read-Host 'Press Enter to close' | Out-Null }
    exit $code
}
function Fail([string]$t) {
    Write-Host ''
    Write-Host "Stopped: $t" -ForegroundColor Red
    Done 1
}
function Find-Python {
    foreach ($c in @(@('py', '-3'), @('python'))) {
        try {
            $v = & $c[0] $c[1..9] -c 'import sys; print(sys.version_info >= (3, 10))' 2>$null
            if ($v -eq 'True') { return , $c }
        } catch { }
    }
    return $null
}
# the game's folder: its tools are in LittleBigRecomp\tools (the one-click install), or right here (a checkout)
function Game-Folder([string]$dir) {
    if (-not $dir) { return $null }
    foreach ($d in @((Join-Path $dir 'LittleBigRecomp'), $dir, (Split-Path $dir -Parent))) {
        if ($d -and (Test-Path (Join-Path $d 'tools\levels_fetch.py'))) { return (Resolve-Path $d).ProviderPath }
    }
    return $null
}

Write-Host 'Get the community levels for LittleBigPlanet' -ForegroundColor Yellow
Write-Host '--------------------------------------------'
$game = Game-Folder $Root
if (-not $game) { $game = Game-Folder $PSScriptRoot }
if (-not $game) { $game = Game-Folder 'C:\LittleBigPlanet-PC' }
if (-not $game -and -not $Yes) {
    $a = Read-Host 'Where is LittleBigPlanet installed (the folder with "Play LittleBigPlanet.exe")?'
    $game = Game-Folder $a.Trim().Trim('"')
}
if (-not $game) { Fail 'LittleBigPlanet wasn''t found. Build it first with "Build LittleBigPlanet".' }
$py = Find-Python
if (-not $py) { Fail 'Python 3.10 or newer is needed. "Build LittleBigPlanet" installs it.' }
function Invoke-Python { & (Get-Command $py[0] -CommandType Application | Select-Object -First 1).Source $py[1..9] @args }

$levels = Join-Path $game 'levels'
$list = Join-Path $levels 'list.tsv'
$db = Join-Path $levels 'levels.db'
New-Item -ItemType Directory -Force $levels | Out-Null
if ((Test-Path $list) -and -not (Test-Path $db)) {
    Say "You already have the list ($list)."
    Say 'To make it again, delete it and run this again.'
    Done 0
}
Say 'Reading archive.org''s copy of the level server (2.65 GB over the net; half an hour to 2 hours, it depends on how busy archive.org is).'
Say 'If it stops, run this again: it goes on where it stopped.'
Invoke-Python (Join-Path $game 'tools\levels_fetch.py') $db
if ($LASTEXITCODE -ne 0) { Fail 'reading the level server stopped (the line above says why). Run this again to go on.' }
Say 'Writing the list of levels this version can open...'
Invoke-Python (Join-Path $game 'tools\levels_list.py') $db $list 800
if ($LASTEXITCODE -ne 0 -or -not (Test-Path $list)) { Fail 'the list couldn''t be written (the line above says why).' }
Remove-Item $db -Force -ErrorAction SilentlyContinue
$n = (Get-Content $list -Encoding UTF8 | Measure-Object -Line).Lines
Write-Host ''
Write-Host "Done! $n levels are ready. In the game press F1 (or View + Menu on a controller), then go to Levels." -ForegroundColor Green
Done 0
