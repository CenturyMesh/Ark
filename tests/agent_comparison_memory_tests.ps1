$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$directory = (New-Item -ItemType Directory -Path (Join-Path $root ('out/comparison-memory-test-' + [guid]::NewGuid().ToString('N')))).FullName
$runner = Join-Path $root 'benchmarks/compare_agent_outcomes.ps1'
$probe = @'
$outFile = $args[[array]::IndexOf($args, '--out') + 1]
$stem = [IO.Path]::GetFileNameWithoutExtension($outFile)
$expected = Join-Path (Split-Path -Parent $outFile) "$stem-memory"
if ($env:ARK_MEMORY_DIRECTORY -ne $expected -or (Test-Path -LiteralPath $expected)) {
    throw "Inherited or reused project memory for $stem."
}
New-Item -ItemType Directory -Path $expected | Out-Null
[IO.File]::WriteAllText((Join-Path $expected 'witness'), $stem)
$build = Get-Content -Raw (Join-Path $PSScriptRoot 'app-version.json') | ConvertFrom-Json
if ($args -contains '--preflight') {
    $result = @{passed=!$build.reject_preflight}
} else {
    $case = $args[[array]::IndexOf($args, '--cases') + 1]
    $result = @{type='attempt';case=$case;case_sha256=$case;user_task_sha256=$case;strategy='Single'
        tool_receipts=@();build=@{iteration=$build.iteration_code;executable_sha256=(Get-FileHash (Join-Path $PSScriptRoot 'probe.cmd')).Hash.ToLowerInvariant()}}
}
[IO.File]::WriteAllText($outFile, ($result | ConvertTo-Json -Compress))
'@
$executables = foreach ($iteration in @('085A','086D')) {
    $arm = (New-Item -ItemType Directory -Path (Join-Path $directory $iteration)).FullName
    [IO.File]::WriteAllText((Join-Path $arm 'app-version.json'), (@{iteration_code=$iteration;version='0.0.0'} | ConvertTo-Json))
    [IO.File]::WriteAllText((Join-Path $arm 'ark-occt-worker.exe'), 'synthetic identity')
    [IO.File]::WriteAllText((Join-Path $arm 'witness.ps1'), $probe)
    $launcher = Join-Path $arm 'probe.cmd'
    [IO.File]::WriteAllText($launcher, '@powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0witness.ps1" %*')
    $launcher
}
$suite = Join-Path $directory 'suite.json'
[IO.File]::WriteAllText($suite, '{"id":"memory-scope-test","cases":[{"id":"one"},{"id":"two"}]}')
$options = @{BaselineExecutable=$executables[0];CandidateExecutable=$executables[1];Suite=$suite;Repetitions=1}
$previous = $env:ARK_MEMORY_DIRECTORY
try {
    $caller = (New-Item -ItemType Directory -Path (Join-Path $directory 'caller')).FullName
    [IO.File]::WriteAllText((Join-Path $caller 'sentinel'), 'caller-owned')
    $env:ARK_MEMORY_DIRECTORY = $caller
    $success = Join-Path $directory 'success'
    & $runner @options -OutDirectory $success | Out-Host
    $witnesses = @(Get-ChildItem -LiteralPath $success -Recurse -File -Filter 'witness')
    if ($witnesses.Count -ne 6 -or $env:ARK_MEMORY_DIRECTORY -cne $caller -or
        @(Get-ChildItem -LiteralPath $caller).Count -ne 1 -or [IO.File]::ReadAllText((Join-Path $caller 'sentinel')) -cne 'caller-owned') {
        throw 'Preflights, attempts or caller memory were not isolated.'
    }

    $env:ARK_MEMORY_DIRECTORY = $null
    $identity = Join-Path (Split-Path -Parent $executables[1]) 'app-version.json'
    [IO.File]::WriteAllText($identity, '{"iteration_code":"086D","version":"0.0.0","reject_preflight":true}')
    $rejected = $false
    try { & $runner @options -OutDirectory (Join-Path $directory 'failure') | Out-Host }
    catch {
        if ($_.Exception.Message -notlike 'Native preflight failed for 086D*') { throw }
        $rejected = $true
    }
    if (!$rejected -or $null -ne $env:ARK_MEMORY_DIRECTORY) { throw 'Preflight failure did not restore unset caller memory.' }
} finally {
    $env:ARK_MEMORY_DIRECTORY = $previous
}
