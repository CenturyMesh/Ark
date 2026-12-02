param([Parameter(Mandatory)][string]$McpExecutable)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
. (Join-Path $root 'benchmarks/agent_read_placements.ps1')
$exe = (Resolve-Path -LiteralPath $McpExecutable).Path
$runtime = Split-Path -Parent $exe
$identity = Get-Content -Raw -Encoding UTF8 (Join-Path $runtime 'app-version.json') | ConvertFrom-Json
$iteration = $identity.iteration_code
if ($identity.sequence -lt 85) { throw 'Read-recovery controls require the 085A batch contract or later.' }
$directory = (New-Item -ItemType Directory -Path (Join-Path $root ('out/read-comparison-test-' + [guid]::NewGuid().ToString('N')))).FullName
$suite = Get-Content -Encoding UTF8 -Raw (Join-Path $root 'benchmarks/agent_read_recovery_v1.json') | ConvertFrom-Json
$encoding = New-Object Text.UTF8Encoding($false)
function Json-Line($object) { ($object | ConvertTo-Json -Compress -Depth 40) + [Environment]::NewLine }
function Call-Tool($process, $tool, $arguments) {
    $request = @{jsonrpc='2.0';id=1;method='tools/call';params=@{name=$tool;arguments=$arguments}}
    $process.StandardInput.WriteLine(($request | ConvertTo-Json -Compress -Depth 40))
    $read = $process.StandardOutput.ReadLineAsync()
    if (!$read.Wait(30000) -or !$read.Result) { throw "No MCP response from $tool." }
    $reply = $read.Result | ConvertFrom-Json
    if ($reply.error -or $reply.result.isError) { throw "$tool failed: $($read.Result)" }
    [pscustomobject]@{tool=$tool;args=$arguments;receipt=$reply.result;is_error=$false}
}
# These test receipts use the native MCP tool responses. Their synthetic transport
# and outcome flags exercise the scorer independently of provider behaviour.
$trial = 0
foreach ($case in $suite.cases) {
    $start = New-Object Diagnostics.ProcessStartInfo
    $start.FileName = $exe
    $start.UseShellExecute = $false
    $start.CreateNoWindow = $true
    $start.RedirectStandardInput = $true
    $start.RedirectStandardOutput = $true
    $start.EnvironmentVariables['ARK_OCCT_WORKER'] = Join-Path $runtime 'ark-occt-worker.exe'
    $start.EnvironmentVariables['ARK_NATIVE_CACHE_DIRECTORY'] = Join-Path $directory 'cache'
    $start.EnvironmentVariables['LOCALAPPDATA'] = Join-Path $directory 'profile'
    $start.EnvironmentVariables['ARK_MEMORY_DIRECTORY'] = Join-Path $directory "$($case.id)-memory"
    $previousEncoding = [Console]::InputEncoding
    try {
        [Console]::InputEncoding = New-Object Text.UTF8Encoding($true)
        $process = Start-ReadMcpProcess $start
        if ([Console]::InputEncoding.GetPreamble().Length -ne 3) { throw 'MCP startup changed the caller encoding.' }
    } finally { [Console]::InputEncoding = $previousEncoding }
    try {
        $recall = Call-Tool $process 'memory_context' @{scope='shared';operation='wakeup'}
        if ($recall.receipt.structuredContent.records.Count -ne 0) { throw "Memory leaked into $($case.id)." }
        $marker = Call-Tool $process 'memory_record' @{scope='shared';key='isolation-control';kind='evidence';title='Synthetic case marker'
            content=$case.id;source='test:read-comparison';source_fingerprint=('a' * 64);expected_revision=0}
        if ($marker.receipt.structuredContent.record.revision -ne 1) { throw "Memory marker was not created in $($case.id)." }
        $revision = (Call-Tool $process 'doc_info' @{detail='revision'}).receipt.structuredContent.revision
        $setup = Call-Tool $process 'doc_apply' @{expected_revision=$revision;commands=$case.baseline;detail='changes'}
        $revision = $setup.receipt.structuredContent.revision
        if ($case.id -eq 'R01') {
            $query = @{tool='assembly_info';args=@{};max_bytes=256}
            $path = 'instances[1023].node'
        } else {
            $query = @{tool='collision_inspect';args=@{a=@{node=1};b=@{node=2};mode='exact'};paths=@('status','overlap_volume_mm3')}
            $path = 'common_volume_mm3'
        }
        $probe = Call-Tool $process 'query_batch' @{queries=@($query)}
        $body = $probe.receipt.structuredContent.results[0].structuredContent
        if ($identity.sequence -ge 86) {
            $handle = if ($case.id -eq 'R01') { $body.handle } else { $body.read_query.page.handle }
            if (!$handle) { throw "Missing retained handle for $($case.id)." }
            $selection = @{page=@{handle=$handle;paths=@($path)}}
        } else {
            $selection = @{queries=@(@{tool=$query.tool;args=$query.args;paths=@($path)})}
        }
        $recovered = Call-Tool $process 'query_batch' $selection
        $edit = Call-Tool $process 'doc_apply' @{expected_revision=$revision;commands=$case.reference;detail='changes'}
        $inventory = (Call-Tool $process 'assembly_info' @{}).receipt.structuredContent
        $good = Measure-ReadPlacements $case.id $inventory.instances
        if (!$good.passed) { throw "Reference poses failed for $($case.id)." }
        # A lateral shift keeps the original Z sentinel or the 2 mm gap while changing the task.
        $wrong = if ($case.id -eq 'R01') { @(@{op='assembly.edit';id='Row 32';p=@{ty=312}}) } else {
            @(@{op='assembly.edit';id='Fixed';p=@{ty=2}}, @{op='assembly.edit';id='Free';p=@{ty=2}})
        }
        $null = Call-Tool $process 'doc_apply' @{expected_revision=$inventory.revision;commands=@($wrong);detail='changes'}
        $shifted = (Call-Tool $process 'assembly_info' @{}).receipt.structuredContent
        $bad = Measure-ReadPlacements $case.id $shifted.instances
        $expectedFailures = if ($case.id -eq 'R01') { 32 } else { 2 }
        if ($bad.passed -or $bad.mismatching_occurrences -ne $expectedFailures -or $bad.first_mismatches[0].element -ne 13) {
            throw "Lateral motion passed, or the wrong placement was blamed for $($case.id)."
        }
        foreach ($order in @('before','after')) {
            $trial++
            $calls = if ($order -eq 'before') { @($probe,$recovered,$edit) } else { @($probe,$edit,$recovered) }
            # Also exercise a requested nested memory operation which the host rejected.
            $rejectedBatch = @{tool='query_batch';args=@{queries=@(@{tool='query_batch';args=@{queries=@(@{tool='memory_context'})}})};is_error=$true}
            $calls += @($recall,$marker,$rejectedBatch)
            $attempt = @{type='attempt';case=$case.id;suite=$suite.id;strategy='Single';build=@{executable_sha256='test-control'}
                         accepted=$true;completed=$true;persisted=$true;tool_receipts=$calls}
            $raw = 'trial-{0:d4}-{1}.jsonl' -f $trial,$iteration
            $record = @{trial=$trial;repetition=$trial;case=$case.id;iteration=$iteration;raw=$raw}
            [IO.File]::AppendAllText((Join-Path $directory 'trials.jsonl'), (Json-Line $record), $encoding)
            [IO.File]::WriteAllText((Join-Path $directory $raw), (Json-Line $attempt), $encoding)
        }
    } finally {
        $process.StandardInput.Close()
        if (!$process.WaitForExit(5000)) { $process.Kill(); $process.WaitForExit() }
        $process.Dispose()
    }
}
$trial++
$missing = @{trial=$trial;repetition=3;case='R02';iteration=$iteration;raw=('trial-{0:d4}-{1}.jsonl' -f $trial,$iteration)}
[IO.File]::AppendAllText((Join-Path $directory 'trials.jsonl'), (Json-Line $missing), $encoding)
$manifest = @{suite=$suite.id;live=$false;strategy='Single';cases=$suite.cases.id;repetitions=3;builds=@(@{iteration=$iteration;executable_sha256='test-control'})}
[IO.File]::WriteAllText((Join-Path $directory 'manifest.json'), (Json-Line $manifest), $encoding)
& (Join-Path $root 'benchmarks/summarize_agent_outcomes.ps1') -Directory $directory | Out-Host
$result = Get-Content -Encoding UTF8 -Raw (Join-Path $directory 'summary.json') | ConvertFrom-Json
$totals = $result.totals[0]
if ($totals.started -ne 5 -or $totals.missing_receipts -ne 1 -or $totals.prescribed_probes -ne 4 -or $totals.typed_recoveries -ne 2 -or $null -ne $totals.reported_total_tokens) {
    throw "Read/control, write barrier, missing receipt or unknown usage failed in $directory."
}
if ($result.attempts[0].read_evidence.source_result_bytes -le 32768 -or !$result.attempts[0].read_evidence.typed_recovery_before_write -or !$result.attempts[2].read_evidence.typed_recovery_before_write) {
    throw "Missing native target value in $directory."
}
if ($totals.memory_audited_receipts -ne 4 -or $totals.memory_audit.direct_memory_calls -ne 8 -or $totals.memory_audit.nested_memory_requests -ne 4) {
    throw "Missing direct or nested project-memory requests in $directory."
}
Write-Output "$iteration native controls passed. Large read delivered $($result.attempts[0].read_evidence.source_result_bytes) source bytes, both target values recovered before the edit."
