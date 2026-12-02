[CmdletBinding()]
param([Parameter(Mandatory)][string]$Directory, [switch]$VerifySavedPlacements)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path -LiteralPath $Directory).Path
$manifest = Get-Content -LiteralPath (Join-Path $root 'manifest.json') -Raw -Encoding UTF8 | ConvertFrom-Json
. (Join-Path $PSScriptRoot 'agent_read_placements.ps1')
if ($VerifySavedPlacements -and $manifest.suite -ceq 'ark-agent-read-recovery-v1') {
    foreach ($arm in $manifest.builds) {
        if ((Get-FileHash -LiteralPath $arm.worker).Hash -ine $arm.worker_sha256) { throw "Native worker changed for $($arm.iteration)." }
        $mcp = Join-Path (Split-Path -Parent $arm.executable) 'ark-mcp.exe'
        if ($arm.mcp_sha256 -and (Get-FileHash -LiteralPath $mcp).Hash -ine $arm.mcp_sha256) { throw "MCP changed for $($arm.iteration)." }
    }
}
function Save-Json([string]$File, $Object) {
    $temp = $File + '.' + [guid]::NewGuid().ToString('N') + '.tmp'
    [IO.File]::WriteAllText($temp, ($Object | ConvertTo-Json -Depth 12), [Text.UTF8Encoding]::new($false))
    if ([IO.File]::Exists($File)) { [IO.File]::Replace($temp, $File, [Management.Automation.Language.NullString]::Value) }
    else { [IO.File]::Move($temp, $File) }
}
function Read-Lines([string]$File) {
    if (!(Test-Path -LiteralPath $File -PathType Leaf)) { return }
    $stream = [IO.File]::Open($File, [IO.FileMode]::Open, [IO.FileAccess]::Read, [IO.FileShare]::ReadWrite)
    $reader = [IO.StreamReader]::new($stream, [Text.Encoding]::UTF8)
    try { $text = $reader.ReadToEnd() } finally { $reader.Dispose() }
    $lines = $text.Split([char]10)
    for ($i=0; $i -lt $lines.Count; $i++) {
        if (!$lines[$i].Trim()) { continue }
        try { $lines[$i] | ConvertFrom-Json -ErrorAction Stop }
        catch {
            # The native harness flushes whole JSON lines. A crash can leave an incomplete tail.
            if ($i -ne $lines.Count-1 -or $text.EndsWith([string][char]10)) { throw }
            Write-Warning "Incomplete final record in $File."
        }
    }
}
function New-MemoryAudit {
    [ordered]@{executor_calls=0; named_batch_entries=0; direct_memory_calls=0; nested_memory_requests=0; capture_annotations=0}
}
function Measure-MemoryRequest($call, $audit, [bool]$nested) {
    if (!$call.tool) { return }
    $memory = $call.tool -cin @('memory_context','memory_record','memory_maintain')
    if ($nested) {
        $audit.named_batch_entries++
        if ($memory) { $audit.nested_memory_requests++ }
    } else {
        $audit.executor_calls++
        if ($memory) { $audit.direct_memory_calls++ }
        if ($null -ne $call.receipt.structuredContent.memory_capture) { $audit.capture_annotations++ }
    }
    if ($call.tool -ceq 'query_batch') {
        foreach ($query in $call.args.queries) { Measure-MemoryRequest $query $audit $true }
    }
}
function Is-TargetRead($caseId, $name, $arguments) {
    if ($caseId -eq 'R01') { return $name -eq 'assembly_info' -and @($arguments.PSObject.Properties).Count -eq 0 }
    return $name -eq 'collision_inspect' -and $arguments.mode -eq 'exact' -and $arguments.a.node -eq 1 -and $arguments.b.node -eq 2
}
function Has-Number($value, [double]$expected, [double]$tolerance=0) {
    $number = $value -is [int] -or $value -is [long] -or $value -is [double] -or $value -is [decimal]
    return $number -and [math]::Abs($value - $expected) -le $tolerance
}
function Has-TargetValue($caseId, $value) {
    if ($caseId -eq 'R02') {
        return Has-Number $value.common_volume_mm3 24 0.00001
    }
    if ($null -ne $value.'instances[1023].node') { return Has-Number $value.'instances[1023].node' 32 }
    if ($null -ne $value.'instances[1023]') { return Has-Number $value.'instances[1023]'.node 32 }
    if ($null -ne $value.'instances[1023:1024].node') { return Has-Number @($value.'instances[1023:1024].node')[0] 32 }
    if ($null -ne $value.'instances[1023:1024]') { return Has-Number @($value.'instances[1023:1024]')[0].node 32 }
    return @($value.instances).Count -gt 1023 -and (Has-Number $value.instances[1023].node 32)
}
function Get-ReadEvidence($attempt) {
    if ($attempt.suite -cne 'ark-agent-read-recovery-v1' -or $attempt.case -cnotin @('R01','R02')) { return $null }
    $probe = $false
    $matched = $false
    $handle = $null
    $revision = $null
    $readBytes = $null
    foreach ($call in $attempt.tool_receipts) {
        if ($call.tool -eq 'doc_apply' -and !$call.is_error) { break }
        if ($call.is_error) { continue }
        $data = $call.receipt.structuredContent
        if ($probe -and $null -ne $revision -and $data.revision -eq $revision) {
            if ($call.tool -eq 'query_batch' -and $handle -and $data.handle -ceq $handle -and $data.delivery -eq 'selection') {
                if (Has-TargetValue $attempt.case $data.values) { $matched = $true }
            }
            if ((Is-TargetRead $attempt.case $call.tool $call.args) -and (Has-TargetValue $attempt.case $data)) { $matched = $true }
        }
        if ($call.tool -ne 'query_batch') { continue }
        foreach ($row in $data.results) {
            $query = $call.args.queries[$row.query_index]
            if (!(Is-TargetRead $attempt.case $row.tool $row.args)) { continue }
            $result = $row.structuredContent
            if ($probe -and !$row.isError -and $null -ne $revision -and $data.revision -eq $revision -and (Has-TargetValue $attempt.case $result)) { $matched = $true }
            if ($attempt.case -eq 'R01') {
                $requested = $query.max_bytes -eq 256 -and !$query.paths -and !$query.fields
                if (!$requested -or $result.bytes -le 32768 -or ($result.delivery -ne 'outline' -and $result.error_code -ne 'QUERY_BATCH_ROW_TOO_LARGE')) { continue }
                $readBytes = $result.bytes
                $handle = $result.handle
            } else {
                if ($query.paths -cnotcontains 'overlap_volume_mm3' -or $query.paths -cnotcontains 'status' -or $result.error_code -ne 'QUERY_BATCH_PATH_MISSING') { continue }
                $handle = $result.read_query.page.handle
            }
            $probe = $true
            $revision = $data.revision
        }
    }
    [ordered]@{ prescribed_probe_observed=$probe; typed_recovery_before_write=$matched; source_result_bytes=$readBytes }
}
$journal = @(Read-Lines (Join-Path $root 'trials.jsonl'))
$exits = @{}
foreach ($exitRow in (Read-Lines (Join-Path $root 'exits.jsonl'))) { $exits[[int]$exitRow.trial] = $exitRow.exit_code }
$rows = @(
    foreach ($trial in $journal) {
        if ($trial.iteration -cnotmatch '^[0-9]{3}[A-G]$' -or $trial.iteration -cnotin @($manifest.builds.iteration) -or $trial.raw -cne ('trial-{0:d4}-{1}.jsonl' -f [int]$trial.trial,$trial.iteration)) { throw 'Invalid trial journal entry.' }
        $rawPath = Join-Path $root $trial.raw
        $attempts = @(Read-Lines $rawPath | Where-Object type -eq 'attempt')
        if ($attempts.Count -gt 1) { throw "Duplicate attempt in $($trial.raw)." }
        $row = [ordered]@{trial=$trial.trial; repetition=$trial.repetition; case=$trial.case; iteration=$trial.iteration; exit_code=$exits[[int]$trial.trial]; receipt_present=($attempts.Count -eq 1)}
        if ($attempts.Count) {
            $attempt = $attempts[0]
            $arm = @($manifest.builds | Where-Object iteration -ceq $trial.iteration)[0]
            if ($attempt.case -cne $trial.case -or $attempt.build.executable_sha256 -cne $arm.executable_sha256 -or $attempt.strategy -cne $manifest.strategy) { throw "Mismatched receipt in $($trial.raw)." }
            $usage = $attempt.usage
            $reported = $null
            if ($manifest.live -and $usage.reported_responses -gt 0) { $reported = $usage.total_tokens }
            $batchErrors = 0
            $audit = if ($attempt.PSObject.Properties['tool_receipts']) { New-MemoryAudit }
            foreach ($call in $attempt.tool_receipts) {
                Measure-MemoryRequest $call $audit $false
                if ($call.tool -eq 'query_batch' -and !$call.is_error) { $batchErrors += [int]$call.receipt.structuredContent.error_count }
            }
            $row.memory_audit = $audit
            $row.case_sha256 = $attempt.case_sha256
            $stream = [IO.File]::Open($rawPath, [IO.FileMode]::Open, [IO.FileAccess]::Read, [IO.FileShare]::ReadWrite)
            try { $row.receipt_sha256 = (Get-FileHash -InputStream $stream -Algorithm SHA256).Hash.ToLowerInvariant() } finally { $stream.Dispose() }
            $row.user_task_sha256 = $attempt.user_task_sha256
            $row.completed = $attempt.completed
            $row.native_checks_passed = $attempt.postconditions_passed
            $row.failed_checks = @($attempt.checks | Where-Object { $_ -and !$_.passed } | Select-Object id,expected,observed)
            $row.persisted_and_rechecked = $attempt.persisted
            $row.accepted_design = $attempt.accepted
            $row.timed_out = $attempt.timed_out
            $row.terminal_error = [bool]($attempt.error -or $attempt.baseline_error)
            $row.terminal_reason = if ($attempt.baseline_error) { 'baseline_error' } elseif ($attempt.timed_out) { 'host_deadline' } elseif ($attempt.error -match 'HTTP request timed out') { 'http_timeout' } elseif ($attempt.error) { 'execution_error' } else { $null }
            $row.tool_failures = $attempt.executor_tool_failures
            $row.batch_row_errors = $batchErrors
            $row.read_evidence = Get-ReadEvidence $attempt
            $row.accepted_task = $row.accepted_design
            if ($row.read_evidence) {
                $posePath = [IO.Path]::ChangeExtension($rawPath, '.placements.json')
                $poses = $null
                if ($VerifySavedPlacements) {
                    $poses = Read-SavedPlacementReport $arm $attempt $root
                    $poses.trial_receipt_sha256 = $row.receipt_sha256
                    Save-Json $posePath $poses
                } elseif (Test-Path -LiteralPath $posePath) {
                    $poses = Get-Content -LiteralPath $posePath -Raw -Encoding UTF8 | ConvertFrom-Json
                    if ($poses.trial_receipt_sha256 -cne $row.receipt_sha256) { throw "Placement check belongs to a different attempt in $($trial.raw)." }
                }
                $row.saved_placements = $poses
                if ($row.accepted_design) { $row.accepted_task = if ($poses.checked) { [bool]$poses.passed } else { $null } }
            }
            $row.elapsed_ms = $attempt.elapsed_ms
            $row.provider_requests = $attempt.performance.provider_requests
            $row.reported_responses = $usage.reported_responses
            $row.responses_without_usage = $usage.missing_responses
            $row.reported_total_tokens = $reported
            $row.complete_usage = [bool]($null -ne $reported -and $usage.missing_responses -eq 0 -and $usage.reported_responses -eq $attempt.performance.provider_requests)
        }
        [pscustomobject]$row
    }
)
$totals = @(
    foreach ($arm in $manifest.builds) {
        $started = @($rows | Where-Object iteration -ceq $arm.iteration)
        $receipts = @($started | Where-Object receipt_present)
        $accepted = @($receipts | Where-Object accepted_design).Count
        $measured = @($receipts | Where-Object { $null -ne $_.reported_total_tokens })
        $tokens = $null
        if ($measured.Count) { $tokens = ($measured | Measure-Object reported_total_tokens -Sum).Sum }
        $audited = @($receipts | Where-Object memory_audit)
        $memoryTotals = if ($audited.Count) {
            $combined = New-MemoryAudit
            foreach ($r in $audited) {
                foreach ($key in $r.memory_audit.Keys) { $combined[$key] += $r.memory_audit[$key] }
            }
            $combined
        }
        [ordered]@{
            iteration=$arm.iteration; planned=($manifest.cases.Count * $manifest.repetitions); started=$started.Count
            missing_receipts=($started.Count - $receipts.Count); accepted_designs=$accepted; failed_designs=($receipts.Count - $accepted)
            memory_audited_receipts=$audited.Count; memory_audit=$memoryTotals
            accepted_tasks=@($receipts | Where-Object accepted_task).Count
            placement_checks_completed=@($receipts | Where-Object { $_.saved_placements.checked }).Count
            prescribed_probes=@($receipts | Where-Object { $_.read_evidence.prescribed_probe_observed }).Count
            typed_recoveries=@($receipts | Where-Object { $_.read_evidence.typed_recovery_before_write }).Count
            accepted_with_typed_recovery=@($receipts | Where-Object { $_.accepted_design -and $_.read_evidence.typed_recovery_before_write }).Count
            accepted_tasks_with_typed_recovery=@($receipts | Where-Object { $_.accepted_task -and $_.read_evidence.typed_recovery_before_write }).Count
            reported_total_tokens=$tokens; attempts_with_complete_usage=@($receipts | Where-Object complete_usage).Count
        }
    }
)
$summary = [ordered]@{
    schema='ark.agent-comparison-summary.v1'; suite=$manifest.suite; live=$manifest.live; strategy=$manifest.strategy
    model=$manifest.model; reasoning_effort=$manifest.reasoning_effort; suite_sha256=$manifest.suite_sha256
    configuration_sha256=$manifest.configuration_sha256; builds=@($manifest.builds | Select-Object iteration,version,executable_sha256,worker_sha256)
    totals=$totals; attempts=$rows
}
Save-Json (Join-Path $root 'summary.json') $summary
$totals | ForEach-Object { [pscustomobject]$_ } | Format-Table iteration,planned,started,missing_receipts,accepted_designs,accepted_tasks,typed_recoveries,reported_total_tokens
