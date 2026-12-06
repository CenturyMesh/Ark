# Host-only geometric oracle for the two versioned read-recovery fixtures.
function Measure-ReadPlacements([string]$CaseId, $Instances) {
    $expectedCount = if ($CaseId -ceq 'R01') { 1024 } elseif ($CaseId -ceq 'R02') { 2 } else { throw "Unknown placement fixture $CaseId." }
    $seen = @{}
    $mismatches = @()
    $mismatchCount = 0
    foreach ($instance in $Instances) {
        $node = $instance.node
        $copy = $instance.copy
        $key = "$node/$copy"
        $validIdentity = if ($CaseId -ceq 'R01') { $node -ge 1 -and $node -le 32 -and $copy -ge 0 -and $copy -lt 32 } else { $node -in @(1,2) -and $copy -eq 0 }
        $issue = $null
        if (!$validIdentity -or $seen.ContainsKey($key) -or $instance.feature -ne 1 -or $instance.visible -ne $true) {
            $issue = [ordered]@{ node=$node; copy=$copy; reason='unexpected_identity_or_visibility' }
        } else {
            $seen[$key] = $true
            $x = 0; $y = 0; $z = 0
            if ($CaseId -ceq 'R01') {
                $x = 12 * $copy
                $y = 10 * ($node - 1)
                if ($node -eq 32) { $z = 2 }
            } elseif ($node -eq 2) { $x = 7 }
            $expected = @(1,0,0,0, 0,1,0,0, 0,0,1,0, $x,$y,$z,1)
            $matrix = @($instance.world_column_major)
            if ($matrix.Count -ne 16) {
                $issue = [ordered]@{ node=$node; copy=$copy; reason='matrix_size'; observed=$matrix.Count }
            } else {
                for ($i=0; $i -lt 16; $i++) {
                    if ($null -eq $matrix[$i] -or $matrix[$i] -ne $expected[$i]) {
                        $issue = [ordered]@{ node=$node; copy=$copy; reason='matrix_value'; element=$i; expected=$expected[$i]; observed=$matrix[$i] }
                        break
                    }
                }
            }
        }
        if ($issue) {
            $mismatchCount++
            if ($mismatches.Count -lt 2) { $mismatches += $issue }
        }
    }
    $count = @($Instances).Count
    [ordered]@{
        expected_count=$expectedCount; observed_count=$count; distinct_expected_ids=$seen.Count
        mismatching_occurrences=$mismatchCount; first_mismatches=$mismatches
        passed=($count -eq $expectedCount -and $seen.Count -eq $expectedCount -and $mismatchCount -eq 0)
    }
}
function Start-ReadMcpProcess([Diagnostics.ProcessStartInfo]$StartInfo) {
    $utf8 = New-Object Text.UTF8Encoding($false)
    $StartInfo.StandardOutputEncoding = $utf8
    if ($StartInfo.PSObject.Properties['StandardInputEncoding']) {
        $StartInfo.StandardInputEncoding = $utf8
        return [Diagnostics.Process]::Start($StartInfo)
    }
    # .NET Framework creates and flushes its stdin writer inside Process.Start.
    # A UTF-8 console with a preamble would put a BOM before the first JSON-RPC byte.
    $previous = [Console]::InputEncoding
    try {
        [Console]::InputEncoding = $utf8
        [Diagnostics.Process]::Start($StartInfo)
    } finally { [Console]::InputEncoding = $previous }
}
function Read-SavedPlacementReport($Arm, $Attempt, [string]$WorkDirectory) {
    $saved = $Attempt.persistence
    if (!$saved.saved) { return [ordered]@{ checked=$false; reason='no_saved_artifact' } }
    $source = (Resolve-Path -LiteralPath $saved.path).Path
    $digest = (Get-FileHash -LiteralPath $source -Algorithm SHA256).Hash.ToLowerInvariant()
    if ($digest -cne $saved.file_sha256) { throw 'Saved artifact fingerprint differs from its trial receipt.' }
    $start = New-Object Diagnostics.ProcessStartInfo
    $start.FileName = (Resolve-Path -LiteralPath (Join-Path (Split-Path -Parent $Arm.executable) 'ark-mcp.exe')).Path
    $start.UseShellExecute = $false
    $start.CreateNoWindow = $true
    $start.RedirectStandardInput = $true
    $start.RedirectStandardOutput = $true
    $start.RedirectStandardError = $true
    $start.EnvironmentVariables['ARK_OCCT_WORKER'] = $Arm.worker
    $start.EnvironmentVariables['ARK_NATIVE_CACHE_DIRECTORY'] = Join-Path $WorkDirectory 'placement-oracle-cache'
    $start.EnvironmentVariables['LOCALAPPDATA'] = Join-Path $WorkDirectory 'placement-oracle-profile'
    $start.EnvironmentVariables['ARK_MEMORY_DIRECTORY'] = Join-Path $WorkDirectory ('placement-memory-' + [guid]::NewGuid().ToString('N'))
    $requests = @(
        @{jsonrpc='2.0';id=1;method='initialize';params=@{protocolVersion='2025-03-26';capabilities=@{};clientInfo=@{name='ark-read-oracle';version='1'}}},
        @{jsonrpc='2.0';method='notifications/initialized'},
        @{jsonrpc='2.0';id=2;method='tools/call';params=@{name='doc_load';arguments=@{path=$source}}},
        @{jsonrpc='2.0';id=3;method='tools/call';params=@{name='assembly_info';arguments=@{}}}
    )
    $process = Start-ReadMcpProcess $start
    try {
        $stdout = $process.StandardOutput.ReadToEndAsync()
        $stderr = $process.StandardError.ReadToEndAsync()
        foreach ($request in $requests) {
            $wire = [Text.Encoding]::UTF8.GetBytes(($request | ConvertTo-Json -Compress -Depth 10) + [char]10)
            $process.StandardInput.BaseStream.Write($wire, 0, $wire.Length)
        }
        $process.StandardInput.Close()
        if (!$process.WaitForExit(60000)) { throw 'Saved placement inspection exceeded 60 seconds.' }
        $rows = @($stdout.GetAwaiter().GetResult().Split([char]10) | Where-Object { $_.Trim() } | ForEach-Object { $_ | ConvertFrom-Json })
        if ($process.ExitCode -ne 0 -or $rows.Count -ne 3 -or $rows[0].result.serverInfo.iteration_code -cne $Arm.iteration -or
            $rows[1].id -ne 2 -or $rows[2].id -ne 3 -or $rows[1].error -or $rows[2].error -or $rows[1].result.isError -or $rows[2].result.isError) {
            throw "Could not read the saved artifact using the expected MCP runtime. $($stderr.GetAwaiter().GetResult())"
        }
        $result = Measure-ReadPlacements $Attempt.case $rows[2].result.structuredContent.instances
        $result.checked = $true
        $result.saved_sha256 = $digest
        $result.mcp_sha256 = (Get-FileHash -LiteralPath $start.FileName -Algorithm SHA256).Hash.ToLowerInvariant()
        $result
    } finally {
        if (!$process.HasExited) { $process.Kill(); $process.WaitForExit() }
        $process.Dispose()
    }
}
