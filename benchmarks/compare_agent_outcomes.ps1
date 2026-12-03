[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$BaselineExecutable,
    [Parameter(Mandatory)][string]$CandidateExecutable,
    [Parameter(Mandatory)][string]$OutDirectory,
    [string]$Suite,
    [string]$Configuration,
    [string[]]$Cases,
    [ValidateSet('Single','Focused','Parallel')][string]$Strategy = 'Single',
    [ValidateRange(1,10000)][int]$Repetitions = 3,
    [switch]$Live
)
$ErrorActionPreference = 'Stop'
$encoding = New-Object System.Text.UTF8Encoding($false)
function Read-Json([string]$Path) {
    Get-Content -LiteralPath $Path -Raw -Encoding UTF8 | ConvertFrom-Json
}
function File-Hash([string]$Path) {
    (Get-FileHash -LiteralPath $Path -Algorithm SHA256).Hash.ToLowerInvariant()
}
function Read-Build([string]$Path, [string]$Expected) {
    $exe = (Resolve-Path -LiteralPath $Path).Path
    $dir = Split-Path -Parent $exe
    $identity = Read-Json (Join-Path $dir 'app-version.json')
    if ($identity.iteration_code -cne $Expected) { throw "Expected $Expected at $exe, found $($identity.iteration_code)." }
    $worker = (Resolve-Path -LiteralPath (Join-Path $dir 'ark-occt-worker.exe')).Path
    $mcpSha = $null
    if ($suiteDefinition.id -ceq 'ark-agent-read-recovery-v1') { $mcpSha = File-Hash (Join-Path $dir 'ark-mcp.exe') }
    [ordered]@{
        iteration=$Expected; version=$identity.version; executable=$exe; executable_sha256=(File-Hash $exe)
        worker=$worker; worker_sha256=(File-Hash $worker); mcp_sha256=$mcpSha
    }
}
if (!$Suite) { $Suite = Join-Path $PSScriptRoot 'agent_read_recovery_v1.json' }
if (!$Configuration) { $Configuration = Join-Path $PSScriptRoot 'offline.json' }
$suitePath = (Resolve-Path -LiteralPath $Suite).Path
$configPath = (Resolve-Path -LiteralPath $Configuration).Path
$suiteDefinition = Read-Json $suitePath
$config = Read-Json $configPath
if ($Live -and $config.assistant.provider -eq 'offline') { throw 'Select a real provider configuration for a live trial.' }
$caseIds = @($suiteDefinition.cases.id)
if ($Cases) {
    foreach ($caseId in $Cases) { if ($caseIds -cnotcontains $caseId) { throw "Unknown case $caseId." } }
    $caseIds = @($caseIds | Where-Object { $Cases -ccontains $_ })
}
$arms = @((Read-Build $BaselineExecutable '085A'), (Read-Build $CandidateExecutable '086D'))
$dir = (New-Item -ItemType Directory -Path $OutDirectory).FullName
$manifest = [ordered]@{
    schema='ark.agent-comparison.v1'; suite=$suiteDefinition.id; suite_sha256=(File-Hash $suitePath)
    configuration_sha256=(File-Hash $configPath); live=[bool]$Live; strategy=$Strategy
    repetitions=$Repetitions; cases=$caseIds; builds=$arms; provider=$config.assistant.provider
    model=$config.assistant.model; reasoning_effort=$config.assistant.reasoning_effort
    memory_scope='fresh_directory_per_preflight_and_trial'
}
[IO.File]::WriteAllText((Join-Path $dir 'manifest.json'), ($manifest | ConvertTo-Json -Depth 6), $encoding)
$oldWorker = $env:ARK_OCCT_WORKER
$oldCache = $env:ARK_NATIVE_CACHE_DIRECTORY
$oldMemory = $env:ARK_MEMORY_DIRECTORY
try {
    foreach ($arm in $arms) {
        $env:ARK_OCCT_WORKER = $arm.worker
        $env:ARK_NATIVE_CACHE_DIRECTORY = Join-Path $dir "preflight-$($arm.iteration)-cache"
        $env:ARK_MEMORY_DIRECTORY = Join-Path $dir "preflight-$($arm.iteration)-memory"
        $preflight = Join-Path $dir "preflight-$($arm.iteration).json"
        & $arm.executable --preflight --suite $suitePath --out $preflight > $null
        if ($LASTEXITCODE -ne 0 -or !(Read-Json $preflight).passed) { throw "Native preflight failed for $($arm.iteration). See $preflight." }
    }
    $keys = @{}
    $processErrors = 0
    $trial = 0
    for ($rep=1; $rep -le $Repetitions; $rep++) {
        for ($caseIndex=0; $caseIndex -lt $caseIds.Count; $caseIndex++) {
            $caseId = $caseIds[$caseIndex]
            for ($slot=0; $slot -lt 2; $slot++) {
                $arm = $arms[($slot + $caseIndex + $rep - 1) % 2]
                if ((File-Hash $suitePath) -cne $manifest.suite_sha256 -or (File-Hash $configPath) -cne $manifest.configuration_sha256) {
                    throw 'The suite or provider configuration changed during the comparison.'
                }
                $trial++
                $stem = 'trial-{0:d4}-{1}' -f $trial,$arm.iteration
                $raw = Join-Path $dir "$stem.jsonl"
                $entry = [ordered]@{trial=$trial; repetition=$rep; case=$caseId; iteration=$arm.iteration; raw="$stem.jsonl"}
                $env:ARK_OCCT_WORKER = $arm.worker
                $env:ARK_NATIVE_CACHE_DIRECTORY = Join-Path $dir "$stem-cache"
                $env:ARK_MEMORY_DIRECTORY = Join-Path $dir "$stem-memory"
                $options = @('--suite',$suitePath,'--config',$configPath,'--strategies',$Strategy,
                             '--cases',$caseId,'--repetitions','1','--out',$raw)
                if ($Live) { $options += '--live' }
                Write-Host "Trial $trial  $($arm.iteration)  $caseId  $Strategy  repetition $rep"
                # Register the attempt before starting the process. A cancelled run remains in the manifest of trials.
                [IO.File]::AppendAllText((Join-Path $dir 'trials.jsonl'), (($entry | ConvertTo-Json -Compress) + [Environment]::NewLine), $encoding)
                & $arm.executable @options > (Join-Path $dir "$stem.log")
                $code = $LASTEXITCODE
                $exitData = @{ trial=$trial; exit_code=$code } | ConvertTo-Json -Compress
                [IO.File]::AppendAllText((Join-Path $dir 'exits.jsonl'), ($exitData + [Environment]::NewLine), $encoding)
                $attempt = @()
                if ($code -in @(0,2) -and (Test-Path -LiteralPath $raw -PathType Leaf)) {
                    $attempt = @(Get-Content -LiteralPath $raw -Encoding UTF8 | ForEach-Object { $_ | ConvertFrom-Json } | Where-Object type -eq 'attempt')
                }
                if ($attempt.Count -gt 1) { throw "Duplicate attempt in $stem." }
                if (!$attempt.Count -or $code -notin @(0,2)) {
                    $processErrors++
                    Write-Warning "Harness failure (exit $code) in $stem. The started trial and its raw output are retained."
                    continue
                }
                $row = $attempt[0]
                if ($row.build.iteration -cne $arm.iteration -or $row.build.executable_sha256 -cne $arm.executable_sha256 -or $row.case -cne $caseId -or $row.strategy -cne $Strategy) {
                    throw "Mismatched attempt identity in $stem."
                }
                if ($row.baseline_error) { continue } # Setup failed before a prompt was produced.
                $fingerprint = @($row.case_sha256,$row.user_task_sha256,$row.provider,$row.model,$row.reasoning_effort,$row.transport) -join '|'
                if ($keys.ContainsKey($caseId) -and $keys[$caseId] -cne $fingerprint) { throw "Inputs changed between matching attempts for $caseId." }
                $keys[$caseId] = $fingerprint
            }
        }
    }
} finally {
    $env:ARK_OCCT_WORKER = $oldWorker
    $env:ARK_NATIVE_CACHE_DIRECTORY = $oldCache
    $env:ARK_MEMORY_DIRECTORY = $oldMemory
}
& (Join-Path $PSScriptRoot 'summarize_agent_outcomes.ps1') -Directory $dir -VerifySavedPlacements
if ($processErrors) { throw "$processErrors benchmark process failure(s) are recorded in $dir." }
