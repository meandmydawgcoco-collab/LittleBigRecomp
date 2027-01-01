# One click: builds LittleBigPlanet for Windows from YOUR OWN game, then puts "Play LittleBigPlanet"
# on the desktop. Started by "Build LittleBigPlanet.exe" (or .bat, in the source).
#
# BRING YOUR OWN GAME: nothing from the game is downloaded. It asks for your own disc (an .iso, or a
# folder with PS3_GAME in it) and your own decrypted EBOOT.elf. It never decrypts anything.
#
# Options: -Root <folder> -Firmware <RPCS3 folder> -Disc <iso or folder> -Eboot <EBOOT.elf> -Ref <tag or commit> -Yes
# Without -Root it asks where to install (C:\LittleBigPlanet-PC if you just press Enter).
param(
    [string]$Root = 'C:\LittleBigPlanet-PC',
    [string]$Firmware = '',
    [string]$Disc = '',
    [string]$Eboot = '',
    [string]$Ref = 'v0.1.30-beta',
    [switch]$Yes
)
$ErrorActionPreference = 'Stop'
$Repo = 'https://github.com/meandmydawgcoco-collab/LittleBigRecomp'

function Say([string]$t) { Write-Host $t -ForegroundColor Cyan }
function Fail([string]$t) {
    Write-Host ''
    Write-Host "Stopped: $t" -ForegroundColor Red
    if (-not $Yes) { Read-Host 'Press Enter to close' | Out-Null }
    exit 1
}
function Get-DiscId([string]$sfo, [string]$key = 'TITLE_ID') {
    # TITLE_ID (or another text) out of PARAM.SFO: header 0x14 bytes, then 16-byte entries (key, format, length, max, data)
    if (-not (Test-Path -LiteralPath $sfo)) { return $null }
    # .NET reads relative paths from the folder the script was started in, not PowerShell's: give it the full path
    $b = [IO.File]::ReadAllBytes((Resolve-Path -LiteralPath $sfo).ProviderPath)
    if ($b.Length -lt 0x14 -or [BitConverter]::ToUInt32($b, 0) -ne 0x46535000) { return $null }
    $keys = [BitConverter]::ToUInt32($b, 8); $data = [BitConverter]::ToUInt32($b, 12); $n = [BitConverter]::ToUInt32($b, 16)
    for ($i = 0; $i -lt $n; $i++) {
        $e = 0x14 + 16 * $i
        $k = $keys + [BitConverter]::ToUInt16($b, $e); $end = [Array]::IndexOf($b, [byte]0, [int]$k)
        if ([Text.Encoding]::ASCII.GetString($b, $k, $end - $k) -eq $key) {
            $v = $data + [BitConverter]::ToUInt32($b, $e + 12); $len = [BitConverter]::ToUInt32($b, $e + 4)
            return [Text.Encoding]::ASCII.GetString($b, $v, $len).TrimEnd([char]0)
        }
    }
    return $null
}
function Refresh-Path {
    $env:Path = [Environment]::GetEnvironmentVariable('Path', 'Machine') + ';' + [Environment]::GetEnvironmentVariable('Path', 'User')
}
function Ask([string]$question) {
    if ($Yes) { return $true }
    $a = Read-Host "$question (Y/N)"
    return $a -match '^[Yy]'
}
function Run([string]$what, [scriptblock]$cmd) {
    & $cmd
    if ($LASTEXITCODE -ne 0) { Fail "$what failed (code $LASTEXITCODE). The messages above say why." }
}

Write-Host 'Build LittleBigPlanet for Windows  (BRING YOUR OWN GAME)' -ForegroundColor Yellow
Write-Host '--------------------------------------------------------'
if (-not $PSBoundParameters.ContainsKey('Root') -and -not $Yes) {
    $default = $Root
    do {
        $a = Read-Host "Where should it go? Press Enter for $default, or type a folder (for example D:\Games\LittleBigPlanet)"
        $Root = if ($a.Trim()) { $a.Trim().Trim('"') } else { $default }
        $bad = $Root -match '[\[\]*?]'
        if ($bad) { Write-Host '  Not that one: the build tools can''t work in a folder with [ ] in its name. (Your disc can be in one.)' -ForegroundColor Yellow }
    } while ($bad)
}
# (the build tools look up the real folder, and take [ ] in it for a pattern: a link doesn't help there)
if ($Root -match '[\[\]*?]') { Fail "the folder '$Root' has [ ] in its name, which the build tools can't handle. Start this again with another folder. (Your disc can be in one.)" }
# The build tools can't handle a space in a folder's name, and RecompLauncher's own folder has one ("Recomp Games").
# The game still goes in the folder asked for; it's only reached through a link without a space, at the top of that drive.
function Get-LinkTarget([string]$d) {
    $i = Get-Item -LiteralPath $d -Force -ErrorAction SilentlyContinue
    if ($i -and $i.LinkType -eq 'Junction') { return ([string]@($i.Target)[0]).TrimEnd('\') }
    return $null
}
function Get-RootWithoutSpace([string]$real) {
    if ($real -notmatch '^[A-Za-z]:\\') { return $null }
    New-Item -ItemType Directory -Force -Path $real | Out-Null
    foreach ($n in '', '-2', '-3', '-4', '-5') {
        $link = $real.Substring(0, 3) + 'LittleBigPlanet-PC' + $n
        if ((Get-LinkTarget $link) -eq $real) { return $link }          # from last time
        if (Get-Item -LiteralPath $link -Force -ErrorAction SilentlyContinue) { continue }   # something else has that name
        cmd /d /c "mklink /J `"$link`" `"$real`"" 2>$null | Out-Null
        $global:LASTEXITCODE = 0
        if ((Get-LinkTarget $link) -eq $real) { return $link }
        return $null                                                    # not a drive that can have links
    }
    return $null
}
$RealRoot = $Root
if ($Root -match ' ') {
    $RealRoot = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($Root).TrimEnd('\')
    $Root = Get-RootWithoutSpace $RealRoot
    if (-not $Root) {
        Fail ("the folder '$RealRoot' has a space in its name, which the build tools can't handle, and a link without one " +
              "couldn't be made on that drive. Start this again and pick a folder without a space, for example C:\LittleBigPlanet-PC.")
    }
}
$Src = Join-Path $Root 'LittleBigRecomp'
Write-Host "It goes in $RealRoot. The first build takes about 10 minutes, plus any downloads."
if ($Root -ne $RealRoot) { Write-Host "(That name has a space in it, which the build tools can't handle, so they use the link ${Root}: leave it there.)" }
Write-Host ''

# ---- 0. your own files, asked for and checked before anything long starts --------------------------
# Each question comes back after a wrong answer, and says what was wrong. What an earlier run got is kept.
Add-Type -AssemblyName System.Windows.Forms
function Get-DiscProblem([string]$d) {
    # what is wrong with a picked disc, or nothing
    if (Test-Path -LiteralPath $d -PathType Container) {
        $sfo = Join-Path $d 'PS3_GAME\PARAM.SFO'
        if (-not (Test-Path -LiteralPath $sfo)) { return "that folder has no PS3_GAME in it. Pick the folder that contains PS3_GAME." }
        $id = Get-DiscId $sfo
        if ($id -and $id -ne 'BCES00141') { return "that disc is $id. The port only works with the European disc (BCES00141) for now." }
        # there are two European discs with the same number; the first one has another program on it (#12)
        $version = Get-DiscId $sfo 'VERSION'
        if ($version -and $version -ne '02.00') { return "that is the European disc, but version $version. The port needs version 02.00, a later print of the same disc: its program is a different one, and the port is made from that." }
    } elseif (-not (Test-Path -LiteralPath $d)) { return 'that file isn''t there.' }
    elseif ((Get-Item -LiteralPath $d).Length -lt 100MB) { return 'that file is far too small to be the disc.' }
    return $null
}
function Remove-WrongDisc([string]$disc) {
    # what is wrong with the disc in the game's folder, or nothing. A wrong one goes, so the next run asks again:
    # a link is only unlinked (the player's own folder stays), an extracted copy is set aside
    $why = Get-DiscProblem $disc
    if (-not $why) { return $null }
    if ((Get-Item -LiteralPath $disc -Force).Attributes -band [IO.FileAttributes]::ReparsePoint) {
        [IO.Directory]::Delete($disc)
    } else {
        $n = 1; while (Test-Path -LiteralPath "$disc.wrong$n") { $n++ }
        [IO.Directory]::Move($disc, "$disc.wrong$n")
        $why += " (Its copy is now '$disc.wrong$n': you can delete it.)"
    }
    return $why
}
function Get-CodeAt([string]$e, [int]$at) {
    # 8 bytes of a file as hex, or '' when it's too short
    $b = New-Object byte[] 8
    $f = [IO.File]::OpenRead((Resolve-Path -LiteralPath $e).ProviderPath)
    try { [void]$f.Seek($at, 'Begin'); $n = $f.Read($b, 0, 8) } finally { $f.Close() }
    if ($n -ne 8) { return '' }
    return (($b | ForEach-Object { $_.ToString('x2') }) -join '')
}
function Get-EbootProblem([string]$e) {
    if (-not (Test-Path -LiteralPath $e)) { return 'that file isn''t there.' }
    $h = New-Object byte[] 4
    $f = [IO.File]::OpenRead((Resolve-Path -LiteralPath $e).ProviderPath)
    try { [void]$f.Read($h, 0, 4) } finally { $f.Close() }
    if ($h[0] -eq 0x7F -and $h[1] -eq 0x45 -and $h[2] -eq 0x4C -and $h[3] -eq 0x46) {
        # which game and version it is: the same two places as in tools\relift.py (DISC_CODE), said here at once
        # instead of after the disc is extracted
        $c = (Get-CodeAt $e 0x135654) + ' ' + (Get-CodeAt $e 0x13078)
        if ($c -eq '83ba00042f9d0000 7c6c42e6485f596d') { return $null }
        $how = 'In RPCS3: Utilities > Decrypt PS3 Binaries, then pick PS3_GAME\USRDIR\EBOOT.BIN inside your disc''s own folder. The new EBOOT.elf appears next to it.'
        if ($c -eq '8069002848480401 7c0802a6fbe10088') {
            return "that one is LittleBigPlanet, but from the 1.30 update (dev_hdd0\game\BCES00141 in RPCS3). It needs the disc's own. $how"
        }
        $size = '{0:N0}' -f (Get-Item -LiteralPath $e).Length
        return "that .elf is from another game, another region's disc or an update ($size bytes; the right one has 9,954,440). It needs the one from the European disc (BCES00141). $how"
    }
    if ($h[0] -eq 0x53 -and $h[1] -eq 0x43 -and $h[2] -eq 0x45) { return 'that is the EBOOT.BIN as it is on the disc, still encrypted. It needs the decrypted one (.elf).' }
    return 'that file isn''t an .elf.'
}
function Get-Flash([string]$folder) {
    # the PS3 system files in an RPCS3 folder, or in a dev_flash folder itself
    if (-not $folder) { return $null }
    $d = if ((Split-Path $folder -Leaf) -eq 'dev_flash') { $folder } else { Join-Path $folder 'dev_flash' }
    if (Test-Path -LiteralPath (Join-Path $d 'sys\external')) { return $d }
    return $null
}
function Find-Rpcs3 {
    # portable RPCS3 is often at the top of another drive (D:\rpcs3-...): the launcher looks there too
    $drives = Get-PSDrive -PSProvider FileSystem -ErrorAction SilentlyContinue | ForEach-Object { $_.Root }
    foreach ($place in @("$env:USERPROFILE\Downloads", "$env:USERPROFILE\Desktop", "$env:USERPROFILE\Documents") + $drives) {
        $hit = Get-ChildItem $place -Directory -Filter 'rpcs3*' -ErrorAction SilentlyContinue |
            Where-Object { (Get-Flash $_.FullName) -or (Test-Path (Join-Path $_.FullName "config\vfs.yml")) } | Select-Object -First 1
        if ($hit) { return $hit.FullName }
    }
    return $null
}
function Pick-File([string]$title, [string]$filter) {
    $f = New-Object System.Windows.Forms.OpenFileDialog
    $f.Title = $title; $f.Filter = $filter
    if ($f.ShowDialog() -eq 'OK') { return $f.FileName }
    return $null
}
function Pick-Folder([string]$title) {
    $d = New-Object System.Windows.Forms.FolderBrowserDialog
    $d.Description = $title
    if ($d.ShowDialog() -eq 'OK') { return $d.SelectedPath }
    return $null
}
# asks until the answer has no problem; Cancel stops
function Pick-Good([scriptblock]$pick, [scriptblock]$problem, [string]$none) {
    while ($true) {
        $p = & $pick
        if (-not $p) { Fail $none }
        $why = & $problem $p
        if (-not $why) { return $p }
        Write-Host "  Not that one: $why" -ForegroundColor Yellow
        if (-not (Ask '  Pick another one?')) { Fail $none }
    }
}
$getLevels = $null
if (-not $Yes) {
    Say 'Three things of your own are needed. They''re all checked now, then the rest runs by itself:'
    Write-Host '  1. your LittleBigPlanet disc, the European one (BCES00141): an .iso, or a folder with PS3_GAME in it'
    Write-Host '  2. that disc''s EBOOT, decrypted (EBOOT.elf)'
    Write-Host '  3. the PS3 firmware, installed in RPCS3 (free: rpcs3.net, then File > Install Firmware)'
    Write-Host ''
    if (Test-Path (Join-Path $Src 'disc\PS3_GAME')) {
        $why = Remove-WrongDisc (Join-Path $Src 'disc')
        if ($why) { Write-Host "  1. The disc from last time can't be used: $why" -ForegroundColor Yellow }
    }
    if (Test-Path (Join-Path $Src 'disc\PS3_GAME')) { Write-Host '  1. Disc: already there from last time' -ForegroundColor Green }
    else {
        if (-not $Disc) {
            if (Ask '  1. Is your disc an .iso file? (N = a folder with PS3_GAME in it)') {
                $Disc = Pick-Good { Pick-File 'Your own LittleBigPlanet disc (.iso)' 'Disc image (*.iso)|*.iso' } { param($p) Get-DiscProblem $p } 'no disc was picked.'
            } else {
                $Disc = Pick-Good { Pick-Folder 'The folder of your extracted disc (it has PS3_GAME in it)' } { param($p) Get-DiscProblem $p } 'no disc was picked.'
            }
        }
        Write-Host "  1. Disc: $Disc" -ForegroundColor Green
    }
    if (Test-Path (Join-Path $Src 'game\EBOOT.elf')) { Write-Host '  2. EBOOT.elf: already there from last time' -ForegroundColor Green }
    else {
        if (-not $Eboot) {
            Write-Host '  2. Now pick your decrypted EBOOT.elf (from the disc itself, not from the 1.30 update).'
            $Eboot = Pick-Good { Pick-File 'Your decrypted EBOOT.elf' 'Decrypted EBOOT (*.elf)|*.elf|All files (*.*)|*.*' } { param($p) Get-EbootProblem $p } 'no EBOOT.elf was picked.'
        }
        Write-Host "  2. EBOOT.elf: $Eboot" -ForegroundColor Green
    }
    if ($env:PS3_DEV_FLASH -or (Test-Path (Join-Path $Root 'dev_flash'))) { Write-Host '  3. PS3 firmware: found' -ForegroundColor Green }
    else {
        if (-not (Get-Flash $Firmware)) { $Firmware = Find-Rpcs3 }
        while (-not $Firmware) {
            Write-Host '  3. RPCS3 wasn''t found in Downloads, Desktop, Documents or at the top of a drive.' -ForegroundColor Yellow
            if (-not (Ask '  Pick the RPCS3 folder now? (N = later, but the game won''t start without the firmware)')) { break }
            $picked = Pick-Folder 'The RPCS3 folder (it has dev_flash in it)'
            if ($picked -and (Get-Flash $picked)) { $Firmware = $picked }
            elseif ($picked) { Write-Host '  That RPCS3 has no firmware yet: in RPCS3, File > Install Firmware. Then pick it again.' -ForegroundColor Yellow }
        }
        if ($Firmware) { Write-Host "  3. PS3 firmware: $Firmware" -ForegroundColor Green }
    }
    if (-not (Test-Path (Join-Path $Src 'levels\list.tsv'))) {
        Write-Host ''
        Write-Host 'The menu''s Levels page can download and play levels other players made. It needs a list of them first.'
        $getLevels = Ask 'Get that list at the end? It adds half an hour to 2 hours (or later: run "Get Community Levels")'
    }
    Write-Host ''
    Say 'That''s everything. If a tool is missing it asks once more, then you can leave it alone.'
}

# ---- 1. the tools the build needs --------------------------------------------------------------
$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
function Has-VS {
    if (-not (Test-Path $vswhere)) { return $false }
    $p = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
    return [bool]$p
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
# The Vulkan SDK, wherever it was installed: its installer sets VULKAN_SDK for new windows, not for this one. Only
# one with the headers counts, as an install that didn't finish leaves its folder behind (#14).
function Has-Vulkan {
    $dirs = @($env:VULKAN_SDK, [Environment]::GetEnvironmentVariable('VULKAN_SDK', 'Machine'),
        [Environment]::GetEnvironmentVariable('VULKAN_SDK', 'User'))
    $dirs += @(Get-ChildItem 'C:\VulkanSDK' -Directory -ErrorAction SilentlyContinue |
        Sort-Object { try { [version]$_.Name } catch { [version]'0.0' } } -Descending | ForEach-Object { $_.FullName })
    foreach ($d in $dirs) {
        if ($d -and (Test-Path "$d\Include\vulkan\vulkan.h")) { $env:VULKAN_SDK = $d; return $true }
    }
    return $false
}

function Get-PeMachine([string]$exe) {
    # 0x8664 = a 64-bit program, 0x14C = 32-bit
    $f = [IO.File]::OpenRead($exe)
    try {
        $r = New-Object IO.BinaryReader($f)
        $f.Position = 0x3C; $pe = $r.ReadInt32()
        $f.Position = $pe + 4; return $r.ReadUInt16()
    } finally { $f.Close() }
}
# LLVM's own clang-cl (never Visual Studio's, #12), wherever it was installed. Sets $script:LlvmBin to a
# 64-bit one, and $script:Llvm32 to a 32-bit one if that's all there is.
function Find-LLVM {
    $script:LlvmBin = $null; $script:Llvm32 = $null
    $dirs = @()
    if ($env:LBP_LLVM_BIN) { $dirs += $env:LBP_LLVM_BIN }
    foreach ($k in 'HKLM:\SOFTWARE\LLVM\LLVM', 'HKCU:\SOFTWARE\LLVM\LLVM', 'HKLM:\SOFTWARE\WOW6432Node\LLVM\LLVM') {
        $v = (Get-ItemProperty -Path $k -ErrorAction SilentlyContinue).'(default)'
        if ($v) { $dirs += (Join-Path $v 'bin') }
    }
    $dirs += "$env:ProgramFiles\LLVM\bin"
    if ($env:LOCALAPPDATA) { $dirs += "$env:LOCALAPPDATA\Programs\LLVM\bin" }
    $dirs += "${env:ProgramFiles(x86)}\LLVM\bin"
    foreach ($c in (Get-Command clang-cl.exe -All -CommandType Application -ErrorAction SilentlyContinue)) {
        if ($c.Source -notmatch 'Microsoft Visual Studio') { $dirs += (Split-Path $c.Source) }
    }
    foreach ($d in $dirs) {
        $exe = Join-Path $d 'clang-cl.exe'
        if (-not (Test-Path $exe)) { continue }
        try { $m = Get-PeMachine $exe } catch { continue }
        if ($m -eq 0x8664) { $script:LlvmBin = $d; $env:LBP_LLVM_BIN = $d; return $true }
        if (-not $script:Llvm32) { $script:Llvm32 = $d }
    }
    return $false
}

$missing = @()
if (-not (Get-Command git -ErrorAction SilentlyContinue)) { $missing += , @('Git', 'Git.Git', '') }
if (-not (Find-Python)) { $missing += , @('Python 3.12', 'Python.Python.3.12', '') }
if (-not (Has-VS)) {
    $missing += , @('Visual Studio 2022 Build Tools, C++ (a big download, about 3 GB)', 'Microsoft.VisualStudio.2022.BuildTools',
        '--passive --wait --add Microsoft.VisualStudio.Workload.VCTools --includeRecommended')
}
if (-not (Find-LLVM) -and -not $script:Llvm32) { $missing += , @('LLVM (clang-cl)', 'LLVM.LLVM', '') }
if (-not (Has-Vulkan)) { $missing += , @('Vulkan SDK', 'KhronosGroup.VulkanSDK', '') }

if ($missing.Count) {
    Say 'These free tools are needed and missing:'
    foreach ($m in $missing) { Write-Host "  - $($m[0])" }
    if (-not (Get-Command winget -ErrorAction SilentlyContinue)) {
        Fail 'winget (App Installer, from the Microsoft Store) is needed to install them. Install it, or install the tools above yourself, then run this again.'
    }
    if (-not (Ask 'Install them now with winget? Windows may ask for permission for some')) { Fail 'the tools are needed to build.' }
    foreach ($m in $missing) {
        Say "Installing $($m[0])..."
        $wargs = @('install', '--id', $m[1], '-e', '--accept-source-agreements', '--accept-package-agreements')
        if ($m[2]) { $wargs += @('--override', $m[2]) }
        & winget @wargs
    }
    Refresh-Path
}
if (-not (Get-Command git -ErrorAction SilentlyContinue) -and (Test-Path "$env:ProgramFiles\Git\cmd\git.exe")) { $env:Path = "$env:ProgramFiles\Git\cmd;$env:Path" }
if (-not (Get-Command git -ErrorAction SilentlyContinue)) { Fail 'Git still isn''t there. Restart the PC and run this again.' }
$py = Find-Python
if (-not $py) { Fail 'Python 3.10 or newer still isn''t there. Restart the PC and run this again.' }
if (-not (Has-VS)) { Fail 'Visual Studio''s C++ tools still aren''t there. Restart the PC and run this again.' }
if (-not (Find-LLVM)) {
    if ($script:Llvm32) { Fail "the LLVM in $($script:Llvm32) is the 32-bit one, and the game needs the 64-bit one. Uninstall LLVM (Settings > Apps), then run: winget install LLVM.LLVM --architecture x64   and run this again." }
    Fail 'LLVM''s clang-cl.exe wasn''t found anywhere (looked in C:\Program Files\LLVM\bin, the LLVM installer''s registry entry and PATH). Run: winget uninstall LLVM.LLVM   then: winget install LLVM.LLVM --architecture x64   and run this again.'
}
Say "Using LLVM from $script:LlvmBin"
if (-not (Has-Vulkan)) {
    Fail 'the Vulkan SDK still isn''t there, so its install didn''t finish. Install it from https://vulkan.lunarg.com/sdk/home#windows (the defaults are fine), then run this again.'
}
Say "Using the Vulkan SDK from $env:VULKAN_SDK"
function Invoke-Python { & (Get-Command $py[0] -CommandType Application | Select-Object -First 1).Source $py[1..9] @args }

# ---- 2. the source --------------------------------------------------------------------------------
New-Item -ItemType Directory -Force $Root | Out-Null
New-Item -ItemType Directory -Force $Src | Out-Null
# A download that was stopped halfway (the window closed, no internet for a moment) leaves lock files or half a folder
# behind, and git then refuses every later run (#12). So: up to three tries, clearing up more each time. Only git's own
# data and ps3recomp are ever cleared, never your disc, EBOOT.elf, settings or saves.
function Remove-Tree([string]$d) { cmd /d /c "if exist `"$d`" rmdir /s /q `"$d`" 2>nul"; $global:LASTEXITCODE = 0 }
function Clear-GitLocks {
    $busy = [bool](Get-Process git -ErrorAction SilentlyContinue)
    Get-ChildItem -LiteralPath '.git' -Recurse -Force -File -Filter '*.lock' -ErrorAction SilentlyContinue |
        Where-Object { -not $busy -or $_.LastWriteTime -lt (Get-Date).AddMinutes(-2) } |
        Remove-Item -Force -ErrorAction SilentlyContinue
}
function Get-Release([int]$try) {
    if ($try -eq 3) { Remove-Tree '.git' }
    if (-not (Test-Path '.git')) {
        git init --quiet
        if ($LASTEXITCODE -ne 0) { return $false }
        git remote add origin $Repo
    }
    Clear-GitLocks
    git rev-parse --quiet --verify "$Ref^{commit}" | Out-Null
    if ($LASTEXITCODE -ne 0) {
        git -c core.longpaths=true fetch --progress --tags $Repo '+refs/heads/*:refs/remotes/origin/*' | Out-Host
        if ($LASTEXITCODE -ne 0) { return $false }
    }
    git -c core.longpaths=true -c advice.detachedHead=false checkout --quiet --force $Ref | Out-Host
    return ($LASTEXITCODE -eq 0)
}
function Get-Emulator([int]$try) {
    # a ps3recomp that isn't git's own (unzipped by hand, or half gone) is in the way
    if ($try -eq 3 -or -not (Test-Path 'ps3recomp\.git') -or -not (Test-Path '.git\modules\ps3recomp\HEAD')) {
        Remove-Tree 'ps3recomp'; Remove-Tree '.git\modules\ps3recomp'
    }
    Clear-GitLocks
    git submodule --quiet sync | Out-Host
    git -c core.longpaths=true submodule update --init --force --progress --depth 1 | Out-Host   # (only this version, not its history: a third of the download)
    if ($LASTEXITCODE -ne 0) { return $false }
    $want = git rev-parse HEAD:ps3recomp
    $have = git -C ps3recomp rev-parse HEAD
    return ($want -and $want -eq $have -and (Test-Path 'ps3recomp\requirements.txt'))
}
function Get-Part([string]$what, [scriptblock]$get) {
    foreach ($try in 1..3) {
        if (& $get $try) { return }
        if ($try -lt 3) { Write-Host "$what didn't work. Clearing up and trying again..." -ForegroundColor Yellow; Start-Sleep 3 }
    }
    Fail "$what failed three times. The messages above say why. Is the internet working, and is there room on the drive? Then run this again: it repairs a half-finished download by itself."
}
Push-Location $Src
# .NET file calls use the process's folder: keep it the same as PowerShell's
[Environment]::CurrentDirectory = (Get-Location).ProviderPath
try {
    Say "Downloading the source ($Ref)..."
    Get-Part 'Downloading the source' { param($try) Get-Release $try }
    Say 'Downloading the emulator part...'
    Get-Part 'Downloading the emulator part' { param($try) Get-Emulator $try }
    Say 'Setting up Python...'
    Run 'Installing Python packages' { Invoke-Python -m pip install --quiet --disable-pip-version-check -r ps3recomp\requirements.txt }

    # ---- 3. your own game -------------------------------------------------------------------------
    if (-not (Test-Path 'disc\PS3_GAME')) {
        if (-not $Disc) { Fail 'no disc was given (-Disc).' }
        if (Test-Path 'disc') { cmd /d /c 'rmdir disc 2>nul'; $global:LASTEXITCODE = 0 }   # an empty one, or a link to nothing
        Remove-Tree 'disc.part'                                                          # half a disc, from a run that was stopped
        if (Test-Path -LiteralPath $Disc -PathType Container) {
            if (-not (Test-Path -LiteralPath (Join-Path $Disc 'PS3_GAME'))) { Fail "'$Disc' has no PS3_GAME folder in it." }
            Say 'Linking your extracted disc...'
            cmd /d /c mklink /J disc "$Disc" 2>$null | Out-Null
            # a junction can only point at a local drive (#12): from a network drive the disc is copied instead
            if (-not (Test-Path 'disc\PS3_GAME')) {
                if (Test-Path 'disc') { cmd /d /c rmdir disc 2>$null | Out-Null }
                Say "That drive can't be linked to, so your disc is copied instead (a few GB, a few minutes)..."
                robocopy "$Disc" disc.part /E /NFL /NDL /NJH /NJS /NP /R:1 /W:1 | Out-Null
                if ($LASTEXITCODE -ge 8) { Fail "the disc couldn't be copied from '$Disc'." }
                $global:LASTEXITCODE = 0
                Rename-Item 'disc.part' 'disc'
            }
        } else {
            Say 'Extracting your disc...'
            Run 'Extracting the disc' { Invoke-Python tools\extract_iso.py "$Disc" disc.part }
            Rename-Item 'disc.part' 'disc'
        }
        if (-not (Test-Path 'disc\PS3_GAME')) { Fail 'the disc has no PS3_GAME folder. Is it LittleBigPlanet?' }
    }
    # the port is built from one disc's code (Europe, BCES00141): say so now, not halfway through the build
    $why = Remove-WrongDisc (Join-Path $Src 'disc')
    if ($why) {
        Fail ("this disc can't be used: $why Run this again and pick the right one. Other discs are asked for in " +
              'github.com/meandmydawgcoco-collab/LittleBigRecomp/issues')
    }
    if (-not (Test-Path 'game\EBOOT.elf')) {
        if (-not $Eboot) { Fail 'no EBOOT.elf was given (-Eboot).' }
        $why = Get-EbootProblem $Eboot
        if ($why) { Fail "${Eboot}: $why" }
        New-Item -ItemType Directory -Force game | Out-Null
        Copy-Item -LiteralPath $Eboot 'game\EBOOT.elf'
    }

    # the disc's own EBOOT, not the 1.30 update's (what RPCS3 runs once the update's in): the lift fails halfway
    # with any other one. A wrong one is set aside, so the next run asks again
    Invoke-Python tools\relift.py check
    if ($LASTEXITCODE -ne 0) {
        Move-Item -Force 'game\EBOOT.elf' 'game\EBOOT.elf.not-the-disc'
        Fail 'that EBOOT.elf can''t be used (the line above says why). Run this again and pick the one from your disc.'
    }

    # ---- 4. build ---------------------------------------------------------------------------------
    Say 'Turning the game''s code into C++ (about 2 minutes)...'
    Run 'Lifting the game' { Invoke-Python tools\relift.py }
    Say 'Building (about 5 minutes, longer on a slow PC)...'
    Run 'The build' { cmd /d /c 'tools\build.bat' }
    if (-not (Test-Path 'build\LittleBigRecomp.exe')) { Fail 'the build made no game.' }
} finally { Pop-Location }

# ---- 5. the Play button ---------------------------------------------------------------------------
$play = Join-Path $Root 'Play LittleBigPlanet.exe'
Copy-Item (Join-Path $Src 'build\launcher\Play LittleBigPlanet.exe') $play -Force
$desk = [Environment]::GetFolderPath('Desktop')
$lnk = (New-Object -ComObject WScript.Shell).CreateShortcut((Join-Path $desk 'Play LittleBigPlanet.lnk'))
$lnk.TargetPath = $play; $lnk.WorkingDirectory = $Root; $lnk.Save()
# the community levels' one click, beside the Play button (the menu's Levels page points at it)
Copy-Item (Join-Path $Src 'oneclick\get-levels.ps1') (Join-Path $Root 'get-levels.ps1') -Force
$lv = Join-Path $PSScriptRoot 'Get Community Levels.exe'   # in the download; the source has a .bat instead
if (Test-Path $lv) {
    if ($PSScriptRoot -ne $Root -and $PSScriptRoot -ne $RealRoot) { Copy-Item $lv $Root -Force }
    Remove-Item (Join-Path $Root 'Get Community Levels.bat') -ErrorAction SilentlyContinue
} else { Copy-Item (Join-Path $Src 'oneclick\Get Community Levels.bat') $Root -Force }

# the launcher finds the PS3 firmware in dev_flash next to it, or in an RPCS3 folder in one of these places
$fw = $env:PS3_DEV_FLASH
if (-not $fw -and (Test-Path (Join-Path $Root 'dev_flash'))) { $fw = Join-Path $Root 'dev_flash' }
if (-not $fw -and $Firmware) {
    $flash = if ((Split-Path $Firmware -Leaf) -eq 'dev_flash') { $Firmware } else { Join-Path $Firmware 'dev_flash' }
    if (Test-Path -LiteralPath $flash) {
        # a link, not a copy: dev_flash next to "Play LittleBigPlanet" is the first place the launcher looks
        cmd /d /c "mklink /J `"$(Join-Path $Root 'dev_flash')`" `"$flash`"" | Out-Null
        if (Test-Path (Join-Path $Root 'dev_flash')) { $fw = $flash; Say "Using the PS3 system files in $flash" }
    } else { Write-Host "No dev_flash in $Firmware, so it looks in the usual places instead." -ForegroundColor Yellow }
}
if (-not $fw) {
    $fw = Find-Rpcs3
}
Write-Host ''
Write-Host 'Done! "Play LittleBigPlanet" is on your desktop.' -ForegroundColor Green
if (-not $fw) {
    Write-Host 'One thing left: the PS3 system files. Install the PS3 firmware in RPCS3 once (File > Install Firmware).' -ForegroundColor Yellow
    Write-Host 'If "Play LittleBigPlanet" can''t find RPCS3 by itself, it asks for its folder the first time.' -ForegroundColor Yellow
}
# ---- 6. the community levels' list, once ----------------------------------------------------------
if (-not (Test-Path (Join-Path $Src 'levels\list.tsv'))) {
    if ($null -eq $getLevels) { $getLevels = [bool]$Yes }
    if ($getLevels) {
        & (Join-Path $Root 'get-levels.ps1') -Root $Root -Yes
    } else { Write-Host "Later: run `"Get Community Levels`" in $RealRoot" }
}
if (-not $Yes) { Read-Host 'Press Enter to close' | Out-Null }
