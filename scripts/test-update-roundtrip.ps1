[CmdletBinding(DefaultParameterSetName='Local')]
param(
    [Parameter(Mandatory=$true)][string]$BaselineManifest,
    [Parameter(Mandatory=$true, ParameterSetName='Local')][string]$CandidateManifest,
    [Parameter(Mandatory=$true, ParameterSetName='Online')][switch]$StableChannel,
    [switch]$ProbeGraphics
)
$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest
$repository = Split-Path $PSScriptRoot -Parent
Import-Module (Join-Path $repository 'updates/Ark.Update.psm1') -Force -DisableNameChecking

function Read-PackagePair([string]$ManifestPath) {
    $resolved = (Resolve-Path -LiteralPath $ManifestPath).Path
    $manifest = Read-ArkJson $resolved 64KB
    Assert-ArkManifest $manifest $manifest.version
    $archive = Join-Path (Split-Path $resolved -Parent) $manifest.package.name
    Assert-ArkPackageHash $archive $manifest
    return @{ manifest=$manifest; archive=$archive }
}

# The first batch creates the actual .ark in a single baseline session. Later
# batches address the live Studio instance launched by the installed launcher.
function Invoke-DrawingTools([string]$Runtime, [object[]]$Calls, [string]$Endpoint) {
    $start = New-Object Diagnostics.ProcessStartInfo
    $start.FileName = Join-Path $Runtime 'ark-mcp.exe'
    $start.WorkingDirectory = $workspace
    $start.UseShellExecute = $false
    $start.CreateNoWindow = $true
    $start.RedirectStandardInput = $true
    $start.RedirectStandardOutput = $true
    $start.RedirectStandardError = $true
    $start.StandardOutputEncoding = [Text.Encoding]::UTF8
    if ($Endpoint) { $start.Arguments = '--connect ' + (ConvertTo-ArkWindowsArgument $Endpoint) }
    # Windows PowerShell can emit the console encoding's BOM when it opens
    # redirected stdin, before the JSON-RPC writer gets the stream.
    $previousInputEncoding = [Console]::InputEncoding
    try {
        [Console]::InputEncoding = [Text.UTF8Encoding]::new($false)
        $client = [Diagnostics.Process]::Start($start)
    } finally { [Console]::InputEncoding = $previousInputEncoding }
    try {
        $stdout = $client.StandardOutput.ReadToEndAsync()
        $stderr = $client.StandardError.ReadToEndAsync()
        $writer = [IO.StreamWriter]::new($client.StandardInput.BaseStream, [Text.UTF8Encoding]::new($false))
        try {
            for ($i = 0; $i -lt $Calls.Count; $i++) {
                $message = @{jsonrpc='2.0'; id=($i+1); method='tools/call'; params=$Calls[$i]}
                $writer.WriteLine(($message | ConvertTo-Json -Depth 12 -Compress))
            }
        } finally { $writer.Dispose() }
        if (-not $client.WaitForExit(60000)) { throw 'Packaged MCP timed out during the drawing check.' }
        if ($client.ExitCode -ne 0) { throw "Packaged MCP failed: $($stderr.GetAwaiter().GetResult())" }
        $replies = @($stdout.GetAwaiter().GetResult() -split '\r?\n' | Where-Object { $_ } | ForEach-Object { $_ | ConvertFrom-Json })
        if ($replies.Count -ne $Calls.Count) { throw 'Unexpected number of MCP replies.' }
        for ($i = 0; $i -lt $replies.Count; $i++) {
            $reply = $replies[$i]
            if ($reply.id -ne ($i+1) -or $reply.PSObject.Properties['error'] -or $reply.result.isError) {
                throw "Drawing check $($Calls[$i].name) failed: $($reply | ConvertTo-Json -Depth 6 -Compress)"
            }
            $reply.result.structuredContent
        }
    } finally {
        if (-not $client.HasExited) { $client.Kill(); $client.WaitForExit() }
        $client.Dispose()
    }
}

function Test-LaunchedDrawing([string]$Version, [string]$Previous, [string]$Phase) {
    # The shipped baseline accepts a relative endpoint file in the launcher's
    # working directory even when the absolute workspace path contains accents.
    $endpointName = "$Phase.endpoint"
    $endpointFile = Join-Path $workspace $endpointName
    $launchArgs = @('--load', $drawing, '--settings-file', (Join-Path $workspace 'settings.json'),
                    '--live-endpoint-file', $endpointName, '--exit-after-ms', '12000')
    $payload = @{arguments=$launchArgs; workingDirectory=$workspace} | ConvertTo-Json -Compress
    $encoded = [Convert]::ToBase64String([Text.Encoding]::UTF8.GetBytes($payload))
    $launcher = Join-Path $install 'launcher/ark-launch.ps1'
    & $windowsPowerShell -NoProfile -ExecutionPolicy Bypass -File $launcher -InstallRoot $install -ArgumentsBase64 $encoded -NoDialogs
    if ($LASTEXITCODE -ne 0) { throw "Installed launcher failed during $Phase." }
    $state = Get-ArkState $install
    if ($state.current -cne $Version -or $state.previous -cne $Previous -or $state.pending -or $state.activating) {
        throw "Unexpected launcher state after $Phase."
    }
    $watch = [Diagnostics.Stopwatch]::StartNew()
    $endpoint = ''
    while (-not $endpoint -and $watch.Elapsed.TotalSeconds -lt 45) {
        if ([IO.File]::Exists($endpointFile)) { $endpoint = [IO.File]::ReadAllText($endpointFile).Trim() }
        if (-not $endpoint) { Start-Sleep -Milliseconds 100 }
    }
    if (-not $endpoint) { throw "Studio did not publish its live endpoint during $Phase." }
    $runtime = Join-Path $install "versions/$Version"
    $executable = [IO.Path]::GetFullPath((Join-Path $runtime 'ark-studio.exe'))
    $running = @(Get-Process -Name 'ark-studio' -ErrorAction SilentlyContinue | Where-Object { $_.Path -ieq $executable })
    if ($running.Count -ne 1) { throw "Expected one Studio process from the selected $Version package." }
    $studio = $running[0]
    try {
        # Windows PowerShell needs to retain this handle before the process
        # exits to read the exit code of a child started by another launcher.
        [void]$studio.Handle
        $journal = Invoke-DrawingTools $runtime @(@{name='history_info'; arguments=@{limit=1}}) $endpoint
        if ($journal.head_id -cne $savedHead) { throw "Studio opened a different journal revision during $Phase." }
        if (-not $studio.WaitForExit(30000)) { throw "Studio timed out after $Phase." }
        if ($studio.ExitCode -ne 0) { throw "Studio exited with code $($studio.ExitCode) after $Phase." }
        if ((Get-FileHash -LiteralPath $drawing).Hash -cne $drawingHash) { throw "The saved drawing changed during $Phase." }
    } finally {
        $studio.Dispose()
    }
}

# Use the packaged Studio and the saved synthetic drawing to prove the runner's
# actual renderer. The --shot diagnostic stays inside the disposable profile.
function Get-RehearsalRenderer([string]$Runtime) {
    $config = Join-Path $workspace 'graphics.json'
    $shot = Join-Path $workspace 'graphics.png'
    [IO.File]::WriteAllText($config,'{"fit":1,"driver":1}',[Text.UTF8Encoding]::new($false))
    $argv = @('--load',$drawing,'--settings-file',(Join-Path $workspace 'graphics.settings.json'),
              '--profile-viewport',$config,'--shot',$shot,'--size','800','600')
    $command = ($argv | ForEach-Object { ConvertTo-ArkWindowsArgument $_ }) -join ' '
    $studio = Start-Process -FilePath (Join-Path $Runtime 'ark-studio.exe') -ArgumentList $command -WorkingDirectory $workspace -WindowStyle Hidden -PassThru
    try {
        if (!$studio.WaitForExit(90000)) { $studio.Kill(); $studio.WaitForExit(); throw 'Studio graphics probe timed out.' }
        if ($studio.ExitCode -ne 0) { throw "Studio graphics probe exited with code $($studio.ExitCode)." }
        $profile = Read-ArkJson ($shot+'.profile.json') 1MB
        if (!$profile.passed -or !$profile.source_unchanged -or !$profile.gpu -or !(Test-Path -LiteralPath $shot -PathType Leaf)) {
            throw 'The packaged Studio did not complete its OpenGL frame readback.'
        }
        if ((Get-FileHash -LiteralPath $drawing).Hash -cne $drawingHash) { throw 'Graphics probe changed the saved drawing.' }
        return $profile.gpu
    } finally { $studio.Dispose() }
}

$baseline = Read-PackagePair $BaselineManifest
if (-not $StableChannel) { $candidate = Read-PackagePair $CandidateManifest }
$windowsPowerShell = Join-Path $env:SystemRoot 'System32/WindowsPowerShell/v1.0/powershell.exe'
$temporary = Assert-ArkChildPath ([IO.Path]::GetTempPath()) (Join-Path ([IO.Path]::GetTempPath()) ('ark-' + [guid]::NewGuid().ToString('N')))
$workspace = Join-Path $temporary 'drawing workspace'
$install = Join-Path $temporary 'app root'
$drawing = Join-Path $workspace 'saved box.ark'
$savedEnvironment = @{}
try {
    [IO.Directory]::CreateDirectory($workspace) | Out-Null
    foreach ($name in @('LOCALAPPDATA','APPDATA','ARK_MEMORY_DIRECTORY','ARK_MEMORY_ASSETS','ARK_OCCT_WORKER','ARK_NATIVE_RESULT_CACHE','PATH')) {
        $savedEnvironment[$name] = [Environment]::GetEnvironmentVariable($name, 'Process')
    }
    $env:LOCALAPPDATA = Join-Path $temporary 'local'
    $env:APPDATA = Join-Path $temporary 'roaming'
    $env:ARK_MEMORY_DIRECTORY = Join-Path $temporary 'project memory'
    $env:ARK_MEMORY_ASSETS = $null
    $env:ARK_OCCT_WORKER = $null
    $env:ARK_NATIVE_RESULT_CACHE = '0'
    $env:PATH = "$env:SystemRoot\System32;$env:SystemRoot"
    [IO.Directory]::CreateDirectory($env:LOCALAPPDATA) | Out-Null
    [IO.Directory]::CreateDirectory($env:APPDATA) | Out-Null

    $unpacked = Join-Path $temporary 'public portable'
    Expand-ArkPackage $baseline.archive $unpacked
    $oldVersion = Get-ArkRuntimeVersion $unpacked
    if ($oldVersion -cne $baseline.manifest.version) { throw 'Baseline runtime and manifest versions differ.' }
    & (Join-Path $unpacked 'Install-ARK.ps1') -InstallRoot $install | Out-Null
    Import-Module (Join-Path $install 'launcher/Ark.Update.psm1') -Force -DisableNameChecking
    $oldRuntime = Assert-ArkInstalledRuntime $install $oldVersion
    $calls = @(
        @{name='doc_apply'; arguments=@{expected_revision=0; commands=@(@{op='feature.add'; type='native_solid'; name='Rehearsal box'; p=@{op='box'; width='12'; depth='7'; height='5'}})}},
        @{name='doc_save'; arguments=@{path=$drawing}},
        @{name='history_info'; arguments=@{limit=1}}
    )
    $created = @(Invoke-DrawingTools $oldRuntime $calls)
    $savedHead = $created[2].head_id
    if (-not $savedHead -or $savedHead -ceq $created[2].baseline_id) { throw 'Expected a saved authored journal revision.' }
    $drawingHash = (Get-FileHash -LiteralPath $drawing).Hash

    if ($StableChannel) {
        $offer = Get-ArkAvailableUpdate $oldVersion
        if ($offer.status -cne 'available') { throw "Stable channel returned '$($offer.status)' for $oldVersion." }
        $manifest = $offer.manifest
        $newVersion = Save-ArkUpdate $manifest $oldRuntime $install
    } else {
        $manifest = $candidate.manifest
        $lock = Enter-ArkUpdateLock $install
        try { $newVersion = Install-ArkStagedPackage $candidate.archive $manifest $install } finally { $lock.Dispose() }
    }
    $state = Get-ArkState $install
    if ($newVersion -cne $manifest.version -or $state.current -cne $oldVersion -or $state.pending -cne $newVersion) {
        throw 'Staging did not retain the running version and select the candidate for the next launch.'
    }
    Test-LaunchedDrawing $newVersion $oldVersion 'activation'
    $newRuntime = Join-Path $install "versions/$newVersion"
    & $windowsPowerShell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $newRuntime 'updates/ark-update.ps1') -Action Rollback -RuntimeDirectory $newRuntime -InstallRoot $install | Out-Null
    if ($LASTEXITCODE -ne 0) { throw 'Packaged rollback failed.' }
    Test-LaunchedDrawing $oldVersion $newVersion 'rollback'
    $receipt = [ordered]@{
        transport=$PSCmdlet.ParameterSetName; baseline=$oldVersion; baseline_sha256=$baseline.manifest.package.sha256
        candidate=$newVersion; candidate_sha256=$manifest.package.sha256; restored=(Get-ArkState $install).current
        journal_head=$savedHead; drawing_sha256=$drawingHash.ToLowerInvariant()
    }
    if ($ProbeGraphics) { $receipt['renderer'] = Get-RehearsalRenderer $newRuntime }
    [pscustomobject]$receipt
} finally {
    foreach ($name in $savedEnvironment.Keys) { [Environment]::SetEnvironmentVariable($name, $savedEnvironment[$name], 'Process') }
    # Only Studio processes from this disposable installation can hold its files.
    $versionsPrefix = [IO.Path]::GetFullPath((Join-Path $install 'versions')).TrimEnd('\') + '\'
    Get-Process -Name 'ark-studio' -ErrorAction SilentlyContinue | Where-Object {
        $_.Path -and $_.Path.StartsWith($versionsPrefix, [StringComparison]::OrdinalIgnoreCase)
    } | ForEach-Object {
        if (-not $_.WaitForExit(20000)) { $_.Kill(); $_.WaitForExit() }
    }
    if (Test-Path -LiteralPath $temporary) { Remove-Item -LiteralPath (Assert-ArkChildPath ([IO.Path]::GetTempPath()) $temporary) -Recurse -Force }
}
