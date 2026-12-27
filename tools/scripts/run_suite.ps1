# The sampled diff suite (or a filter; H3_FULL=1 for the full one) plus h3_unit; the check after every merge.
# Usage: powershell -ExecutionPolicy Bypass -File tools\scripts\run_suite.ps1 [-Filter "Diff_A|Diff_B"] [-Out path]
#        [-Minutes 0] [-Workers 0] [-HangMinutes 30] [-Serial "Diff_X|Diff_Y"] [-Exe path] [-OneProcess]
# Default: run_suite.py - K parallel worker processes at Idle priority over one work queue (longest tests first),
# a test with no result for -HangMinutes is killed and recorded as HUNG, a worker that dies records its test as CRASHED,
# and the rest of the list goes on. -Minutes is an overall limit (0: none). -OneProcess: the old run, one harness
# process under one watchdog of -Minutes (45 when 0); also taken when the harness is too old for --list / --stdin.
# -Exe: another checkout's h3_difftest.exe (the freeze worktree's); its checkout is the current directory of the run.
# Run it in the background; it prints the failures, the summary line, the exit code and h3_unit's summary.
param([string]$Filter = '', [string]$Out = '', [int]$Minutes = 0, [int]$Workers = 0, [double]$HangMinutes = 30,
      [string]$Serial = '', [string]$Exe = '', [switch]$OneProcess)
$root = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
$env:H3_ORIGINAL_DIR = Join-Path $root 'Original'
$env:H3_GOG_EXE = Join-Path $root 'Reference\GOG_Complete\Heroes3_GOG_Complete.exe'
# A worktree has no git-ignored game data: fall back to the main checkout's.
if (-not (Test-Path $env:H3_ORIGINAL_DIR)) { $env:H3_ORIGINAL_DIR = (Join-Path (Split-Path (git -C $PSScriptRoot rev-parse --path-format=absolute --git-common-dir) -Parent) 'Original') }
if (-not (Test-Path $env:H3_GOG_EXE)) { $env:H3_GOG_EXE = (Join-Path (Split-Path (git -C $PSScriptRoot rev-parse --path-format=absolute --git-common-dir) -Parent) 'Reference\GOG_Complete\Heroes3_GOG_Complete.exe') }
if (-not $Out) { $Out = Join-Path $env:TEMP 'h3_suite.txt' }
$exe = if ($Exe) { $Exe } else { Join-Path $root 'build\Release\tests\h3_difftest.exe' }
$root = Split-Path -Parent (Split-Path -Parent (Split-Path -Parent (Split-Path -Parent $exe)))  # the exe's checkout
if (-not $OneProcess) {
    $a = @('-I', (Join-Path $PSScriptRoot 'run_suite.py'), '--out', $Out, '--exe', $exe, '--minutes', $Minutes,
           '--workers', $Workers, '--hang-minutes', $HangMinutes)
    if ($Filter) { $a += @('--filter', $Filter) }
    if ($Serial) { $a += @('--serial', $Serial) }
    & python @a
    "run_suite.py exit $LASTEXITCODE (worker outputs: $Out.w<N>.txt / .err)"
    if ($LASTEXITCODE -eq 3) { $OneProcess = $true }  # an older harness: the one-process run
}
if ($OneProcess) {
    if ($Minutes -le 0) { $Minutes = 45 }
    $sp = @{ FilePath = $exe; WorkingDirectory = $root; RedirectStandardOutput = $Out;
             RedirectStandardError = "$Out.err"; PassThru = $true; WindowStyle = 'Hidden' }
    if ($Filter) { $sp.ArgumentList = $Filter }
    $p = Start-Process @sp
    try { $p.PriorityClass = 'Idle' } catch {}  # the machine stays in use: tests only take idle CPU
    $h = $p.Handle  # keeps the exit code readable after the process ends
    if (-not $p.WaitForExit($Minutes * 60000)) { Stop-Process -Id $p.Id -Force; 'TIMEOUT (killed)' }
    # The harness restarts itself with the image's address range reserved: a leftover child of this exe (after a
    # time-out or a crash of the parent) would keep the exe locked and run on.
    # Children are found by their parent too: a copy of the exe run from elsewhere (buildullrun) has another path.
    $all = @(Get-CimInstance Win32_Process -Filter "Name='h3_difftest.exe'")
    $kill = @($all | Where-Object { $_.ExecutablePath -eq $exe -or $_.ParentProcessId -eq $p.Id } | ForEach-Object { $_.ProcessId })
    $kill += @($all | Where-Object { $kill -contains $_.ParentProcessId } | ForEach-Object { $_.ProcessId })
    $kill | Select-Object -Unique | ForEach-Object { Stop-Process -Id $_ -Force -ErrorAction SilentlyContinue }
    "difftest exit $($p.ExitCode) (-1073741819 = access violation: see $Out.err, rerun with H3_LOG_EXCEPTIONS=1)"
}
Select-String -Path $Out -Pattern '^\[ FAIL|^[0-9]+ passed|^hung:|^crashed:' | ForEach-Object { $_.Line } | Select-Object -Last 12
& (Join-Path $root 'build\Release\tests\h3_unit.exe') | Select-Object -Last 1
