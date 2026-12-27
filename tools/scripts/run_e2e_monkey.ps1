# The end-to-end twin play (parity P2, re/notes/parity-p2.md): Diff_E2EMenu's cases - by default the monkey cases -
# for a list of seeds, each run under a watchdog at Idle priority. On a time-out only the started process tree is
# killed (taskkill /T /F /PID); nothing is killed by name or path. A long nightly set:
#   powershell -ExecutionPolicy Bypass -File tools\scripts\run_e2e_monkey.ps1 -Cases 38,39,40,41 -Seeds 1..50 -Full
# The cases' own seeds (as the sampled suite runs them): -Seeds -1. One case (the stand's existing cases too):
#   powershell -ExecutionPolicy Bypass -File tools\scripts\run_e2e_monkey.ps1 -Cases 0 -Seeds 0
# Each run's output goes to <Out>\case<N>_seed<S>.txt; a diverging run's step list to <Out>\steps\ (minimize it with
# tools\scripts\e2e_minimize.py). The summary is <Out>\summary.txt: one line per run.
param([int[]]$Cases = @(38, 39, 40, 41), [int[]]$Seeds = @(1), [switch]$Full, [int]$Minutes = 60, [string]$Out = '',
      [int]$Steps = 0, [string]$Exe = '')
$root = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
$env:H3_AV_MUTE = '1'
$env:H3_ORIGINAL_DIR = Join-Path $root 'Original'
$env:H3_GOG_EXE = Join-Path $root 'Reference\GOG_Complete\Heroes3_GOG_Complete.exe'
# A worktree has no git-ignored game data: the main checkout's.
$main = Split-Path (git -C $PSScriptRoot rev-parse --path-format=absolute --git-common-dir) -Parent
if (-not (Test-Path $env:H3_ORIGINAL_DIR)) { $env:H3_ORIGINAL_DIR = Join-Path $main 'Original' }
if (-not (Test-Path $env:H3_GOG_EXE)) { $env:H3_GOG_EXE = Join-Path $main 'Reference\GOG_Complete\Heroes3_GOG_Complete.exe' }
if (-not $Exe) { $Exe = Join-Path $root 'build\Release\tests\h3_difftest.exe' }
if (-not $Out) { $Out = Join-Path $root 'build\e2e_monkey' }
New-Item -ItemType Directory -Force -Path $Out | Out-Null
$Out = (Resolve-Path $Out).Path  # the runs' working directory is $Out: the paths below must not be relative
New-Item -ItemType Directory -Force -Path (Join-Path $Out 'steps') | Out-Null
$env:H3_E2E_MONKEY_OUT = Join-Path $Out 'steps'
if ($Full) { $env:H3_FULL = '1' } else { Remove-Item Env:H3_FULL -ErrorAction SilentlyContinue }
if ($Steps -gt 0) { $env:H3_E2E_MONKEY_STEPS = "$Steps" }
# Diff_E2EMenu's own limit for its case child, a little under the watchdog's.
$env:H3_E2E_MENU_LIMIT = "$([Math]::Max(60, $Minutes * 60 - 30))"
$summary = Join-Path $Out 'summary.txt'
foreach ($case in $Cases) {
    foreach ($seed in $Seeds) {
        $env:H3_E2E_MENU_ONLY = "$case"
        # A seed below 0: the case's own (the sampled suite's).
        if ($seed -lt 0) { Remove-Item Env:H3_E2E_MONKEY_SEED -ErrorAction SilentlyContinue } else { $env:H3_E2E_MONKEY_SEED = "$seed" }
        $log = Join-Path $Out "case${case}_seed${seed}.txt"
        $start = Get-Date
        $p = Start-Process -FilePath $Exe -ArgumentList '--gog', 'Diff_E2EMenu' -WorkingDirectory $Out `
            -RedirectStandardOutput $log -RedirectStandardError "$log.err" -PassThru -WindowStyle Hidden
        try { $p.PriorityClass = 'Idle' } catch {}
        $h = $p.Handle  # keeps the exit code readable
        $verdict = ''
        Wait-Process -Id $p.Id -Timeout ($Minutes * 60) -ErrorAction SilentlyContinue
        if (-not $p.HasExited) {
            & taskkill /T /F /PID $p.Id | Out-Null
            $verdict = 'TIMEOUT (killed)'
        } else {
            $verdict = if ($p.ExitCode -eq 0) { 'pass' } else { "FAIL (exit $($p.ExitCode))" }
        }
        $took = [Math]::Round(((Get-Date) - $start).TotalMinutes, 1)
        $first = Select-String -Path $log -Pattern '^\s+DIFF: ' | Select-Object -First 1
        $played = Select-String -Path $log -Pattern 'monkey: \d+ steps played' | Select-Object -Last 1
        $line = "case $case seed $seed : $verdict, $took min" +
                $(if ($played) { "; " + $played.Line.Trim() } else { '' }) +
                $(if ($first) { "; first " + $first.Line.Trim() } else { '' })
        Add-Content -Path $summary -Value $line
        $line
    }
}
