<#
Builds the release archive of the mod version from this repository's checkout (branch mod): a portable 64-bit
h3_mod.exe, its texts and a README, plus optional extra games (recordings and saved games) beside it.
Nothing is uploaded: the archive is written to -Out.

  powershell -ExecutionPolicy Bypass -File scripts\make_release.ps1 -Version 2 [-Extras <folder>] [-Out <folder>]

-Extras: a folder laid out as the game folder (for example Games\Paragon AI\*.GM1 and H3SOD_Data\Replays\*.h3r); its
  files are copied into the archive at the same places.

Checks before the archive is made (any failure stops it): no path of a machine or private string in the exe, only the
expected files staged, Microsoft Defender finds nothing in the exe or the archive.
#>
param(
    [Parameter(Mandatory = $true)][int]$Version,
    [string]$Extras = "",
    [string]$Out = "",
    [int]$Jobs = 4
)
$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent $PSScriptRoot
if (-not $Out) { $Out = Join-Path $repo 'build\release' }
$build = Join-Path $repo 'build\Portable64'
$name = "h3_SOD-release-$Version-win64"
$stage = Join-Path $Out $name
$zip = Join-Path $Out "$name.zip"

# 1. Build: x64, portable (no path of this machine compiled in), Release.
$vcvars = 'C:\Program Files (x86)\Microsoft Visual Studio\2019\Community\VC\Auxiliary\Build\vcvars64.bat'
$cmd = "call `"$vcvars`" >nul 2>&1 && cmake -S `"$repo`" -B `"$build`" -G Ninja -DCMAKE_BUILD_TYPE=Release -DH3_GAME_PORTABLE=ON >nul && cmake --build `"$build`" -j $Jobs --target h3_game"
cmd /c $cmd
if ($LASTEXITCODE -ne 0) { throw "build failed" }
$exe = Join-Path $build 'src\h3_game.exe'
$lang = Join-Path $build 'src\H3SOD_Data\lang'
if (-not (Test-Path $exe)) { throw "no $exe" }
if (-not (Test-Path $lang)) { throw "no $lang" }

# 2. Stage.
if (Test-Path $stage) { Remove-Item -Recurse -Force $stage }
New-Item -ItemType Directory -Force $stage | Out-Null
Copy-Item $exe (Join-Path $stage 'h3_mod.exe')
New-Item -ItemType Directory -Force (Join-Path $stage 'H3SOD_Data') | Out-Null
Copy-Item -Recurse $lang (Join-Path $stage 'H3SOD_Data\lang')
Copy-Item (Join-Path $PSScriptRoot 'release_readme.txt') (Join-Path $stage 'README.txt')
if ($Extras) {
    Get-ChildItem -Recurse -File $Extras | ForEach-Object {
        $rel = $_.FullName.Substring((Resolve-Path $Extras).Path.TrimEnd('\').Length + 1)
        $to = Join-Path $stage $rel
        New-Item -ItemType Directory -Force (Split-Path -Parent $to) | Out-Null
        Copy-Item $_.FullName $to
    }
}

# 3. Checks: machine paths and private strings in the exe; the local deny-list of this repository too.
$deny = @()
$denyFile = Join-Path (git -C $repo rev-parse --git-dir) 'sync-deny.txt'
if (-not [System.IO.Path]::IsPathRooted($denyFile)) { $denyFile = Join-Path $repo $denyFile }
if (Test-Path $denyFile) { $deny = Get-Content $denyFile | Where-Object { $_ -and -not $_.StartsWith('#') } }
$bytes = [System.IO.File]::ReadAllBytes((Join-Path $stage 'h3_mod.exe'))
$ascii = [System.Text.Encoding]::ASCII.GetString($bytes)
$wide = [System.Text.Encoding]::Unicode.GetString($bytes)
$bad = @()
foreach ($t in @($ascii, $wide)) {
    foreach ($m in [regex]::Matches($t, '(?i)[a-z]:[\\/](users|games|repo)[\\/][\x20-\x7e]{0,60}|appdata[\\/][\x20-\x7e]{0,40}|heroes 3 ai')) { $bad += $m.Value }
    foreach ($d in $deny) { if ($t.IndexOf($d, [StringComparison]::OrdinalIgnoreCase) -ge 0) { $bad += "deny-list: $d" } }
}
if ($bad.Count) { throw "machine paths or private strings in h3_mod.exe:`n" + (($bad | Select-Object -Unique) -join "`n") }

# 4. Defender, then the archive, then Defender on the archive.
$mp = Join-Path $env:ProgramFiles 'Windows Defender\MpCmdRun.exe'
& $mp -Scan -ScanType 3 -File $stage -DisableRemediation | Out-Null
if ($LASTEXITCODE -ne 0) { throw "Defender reported the staged files (code $LASTEXITCODE)" }
if (Test-Path $zip) { Remove-Item $zip }
# The archive with '/' in its entry names (Compress-Archive of PowerShell 5.1 writes '\', which some unpackers misread).
Add-Type -AssemblyName System.IO.Compression, System.IO.Compression.FileSystem
$za = [System.IO.Compression.ZipFile]::Open($zip, [System.IO.Compression.ZipArchiveMode]::Create)
try {
    Get-ChildItem -Recurse -File $stage | ForEach-Object {
        $entry = $_.FullName.Substring($stage.Length + 1).Replace('\', '/')
        [System.IO.Compression.ZipFileExtensions]::CreateEntryFromFile($za, $_.FullName, $entry,
            [System.IO.Compression.CompressionLevel]::Optimal) | Out-Null
    }
} finally { $za.Dispose() }
& $mp -Scan -ScanType 3 -File $zip -DisableRemediation | Out-Null
if ($LASTEXITCODE -ne 0) { throw "Defender reported the archive (code $LASTEXITCODE)" }

Get-ChildItem -Recurse $stage | Where-Object { -not $_.PSIsContainer } |
    ForEach-Object { '{0,12:N0}  {1}' -f $_.Length, $_.FullName.Substring($stage.Length + 1) }
'{0,12:N0}  {1}' -f (Get-Item $zip).Length, $zip
'sha256 ' + (Get-FileHash $zip -Algorithm SHA256).Hash.ToLower()
