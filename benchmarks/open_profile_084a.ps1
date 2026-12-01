# 084A: interleaved (ABAB) document-open benchmark and identity comparison.
# Each directory holds an ark-open-profile-084a.exe build next to its own
# ark-occt-worker.exe and DLLs. Every run uses an isolated LOCALAPPDATA and a
# fresh native result cache: "cold" opens with an empty local cache, "warm"
# reopens in a new process with the cache that the cold run filled, and the
# warm process also reopens once in-process (round 1).
#   -Mode bench     timing runs, appended as JSON lines to -Output
#   -Mode identity  one cold open per build with full identity digests
#   -Mode summary   medians/spread per build, fixture, scenario and phase
param(
 [ValidateSet('bench','identity','summary')][string]$Mode='bench',
 [string]$Baseline,
 [string]$Candidate,
 [string]$FixtureDirectory,
 [string[]]$Fixtures=@('small','medium','large'),
 [int]$Repeats=5,
 [Parameter(Mandatory)][string]$Output,
 [string]$Scratch=(Join-Path ([IO.Path]::GetTempPath()) 'ark-open-084a'),
 # Optional machine-wide lock directory shared with other benchmarks.
 [string]$Lock
)
$ErrorActionPreference='Stop'
function Enter-Lock{
 if(-not $Lock){return}
 for(;;){
  try{New-Item -ItemType Directory -Path $Lock -ErrorAction Stop | Out-Null;return}catch{}
  $item=Get-Item -LiteralPath $Lock -ErrorAction SilentlyContinue
  if($item -and ((Get-Date)-$item.CreationTime).TotalMinutes -gt 20){Remove-Item -LiteralPath $Lock -Recurse -Force -ErrorAction SilentlyContinue;continue}
  Start-Sleep -Seconds 15
 }
}
function Exit-Lock{if($Lock){Remove-Item -LiteralPath $Lock -Recurse -Force -ErrorAction SilentlyContinue}}
function Invoke-Open([string]$build,[string]$fixture,[string]$cache,[string[]]$extra){
 $env:LOCALAPPDATA=Join-Path $Scratch ('localappdata-'+(Split-Path $build -Leaf));New-Item -ItemType Directory -Force $env:LOCALAPPDATA | Out-Null
 $env:ARK_NATIVE_CACHE_DIRECTORY=$cache
 $exe=Join-Path $build 'ark-open-profile-084a.exe';$file=Join-Path $FixtureDirectory ($fixture+'.ark')
 $text=& $exe open $file @extra 2>$null
 if($LASTEXITCODE -ne 0){return [pscustomobject]@{failed=$true;exit=$LASTEXITCODE}}
 return ($text | ConvertFrom-Json)
}
$builds=@{baseline=$Baseline;candidate=$Candidate}
if($Mode -eq 'bench'){
 New-Item -ItemType Directory -Force $Scratch | Out-Null
 for($r=1;$r -le $Repeats;$r++){
  Enter-Lock
  try{
   foreach($variant in 'baseline','candidate'){
    foreach($fixture in $Fixtures){
     $cache=Join-Path $Scratch ("cache-$variant-$fixture-$r-"+[guid]::NewGuid().ToString('N'))
     foreach($scenario in 'cold','warm'){
      $extra=@('--no-identity');if($scenario -eq 'warm'){$extra+='--reopen'}
      $result=Invoke-Open $builds[$variant] $fixture $cache $extra
      $row=[ordered]@{variant=$variant;repeat=$r;fixture=$fixture;scenario=$scenario;utc=(Get-Date).ToUniversalTime().ToString('o');result=$result}
      ($row | ConvertTo-Json -Depth 32 -Compress) | Add-Content -LiteralPath $Output -Encoding UTF8
     }
     Remove-Item -LiteralPath $cache -Recurse -Force -ErrorAction SilentlyContinue
    }
   }
  }finally{Exit-Lock}
 }
}elseif($Mode -eq 'identity'){
 New-Item -ItemType Directory -Force $Scratch | Out-Null
 $rows=@()
 foreach($fixture in $Fixtures){
  foreach($variant in 'baseline','candidate'){
   $cache=Join-Path $Scratch ("identity-$variant-$fixture-"+[guid]::NewGuid().ToString('N'))
   $cold=Invoke-Open $builds[$variant] $fixture $cache @()
   $warm=Invoke-Open $builds[$variant] $fixture $cache @('--reopen')
   Remove-Item -LiteralPath $cache -Recurse -Force -ErrorAction SilentlyContinue
   $rows+=[pscustomobject]@{fixture=$fixture;variant=$variant;cold=$cold;warm=$warm}
  }
 }
 $rows | ConvertTo-Json -Depth 40 -Compress | Set-Content -LiteralPath $Output -Encoding UTF8
 foreach($fixture in $Fixtures){
  $pair=$rows | Where-Object fixture -eq $fixture
  $a=$pair | Where-Object variant -eq 'baseline';$b=$pair | Where-Object variant -eq 'candidate'
  foreach($scenario in 'cold','warm'){
   $x=$a.$scenario;$y=$b.$scenario
   $fields=@('fixture_sha256','display_meshes_sha256','fixture_unchanged')
   $same=@($fields | Where-Object { ($x.$_ | ConvertTo-Json -Compress) -ne ($y.$_ | ConvertTo-Json -Compress) })
   $ix=$x.identity | ConvertTo-Json -Depth 32 -Compress;$iy=$y.identity | ConvertTo-Json -Depth 32 -Compress
   $counters=@('native_document_restores','native_document_rejections','native_result_cache_hits','native_result_cache_misses') | Where-Object { $x.native_counters.$_ -ne $y.native_counters.$_ }
   'identity {0,-7} {1,-5} identity_equal={2} other_fields_differ=[{3}] counters_differ=[{4}] bodies={5}' -f $fixture,$scenario,($ix -eq $iy),($same -join ','),($counters -join ','),$x.identity.bodies.Count
  }
 }
}else{
 $rows=Get-Content -LiteralPath $Output -Encoding UTF8 | Where-Object { $_.Trim() } | ForEach-Object { $_ | ConvertFrom-Json }
 function Stat([double[]]$v){if(-not $v.Count){return $null};$s=$v | Sort-Object;$n=$s.Count;$m=if($n%2){$s[($n-1)/2]}else{($s[$n/2-1]+$s[$n/2])/2};[pscustomobject]@{n=$n;median=$m;min=$s[0];max=$s[$n-1]}}
 $failed=@($rows | Where-Object { $_.result.failed })
 'runs={0} failed={1}' -f $rows.Count,$failed.Count
 $keys=@('doc_load_ms','open_to_display_ready_ms','recompute_ms')
 foreach($fixture in ($rows.fixture | Select-Object -Unique)){
  foreach($scenario in 'cold','warm','reopen'){
   foreach($variant in 'baseline','candidate'){
    $set=@($rows | Where-Object { $_.fixture -eq $fixture -and $_.variant -eq $variant -and -not $_.result.failed -and $_.scenario -eq ($(if($scenario -eq 'reopen'){'warm'}else{$scenario})) })
    $round=if($scenario -eq 'reopen'){1}else{0}
    $opens=@($set | ForEach-Object { $_.result.opens[$round] } | Where-Object { $_ })
    if(-not $opens.Count){continue}
    $line='{0,-7} {1,-6} {2,-9}' -f $fixture,$scenario,$variant
    foreach($k in $keys){$st=Stat ([double[]]@($opens | ForEach-Object { if($k -eq 'open_to_display_ready_ms'){$_.open_to_display_ready_ms}else{$_.$k} }));if($st){$line+=(' {0}={1:N0} [{2:N0}-{3:N0}]' -f $k,$st.median,$st.min,$st.max)}}
    $peak=Stat ([double[]]@($set | ForEach-Object { $_.result.memory.host_peak_working_set_bytes/1MB }));$wpeak=Stat ([double[]]@($set | ForEach-Object { $_.result.memory.worker_max_peak_working_set_bytes/1MB }))
    $line+=(' host_peak_MiB={0:N0} worker_peak_MiB={1:N0} n={2}' -f $peak.median,$wpeak.median,$opens.Count)
    $line
    $names=$opens[0].phases | ForEach-Object { $_.phase }
    foreach($name in $names){$st=Stat ([double[]]@($opens | ForEach-Object { ($_.phases | Where-Object phase -eq $name).ms } | Where-Object { $_ -ne $null }));if($st -and $st.median -ge 1){'    {0,-48} {1,9:N1} ms [{2:N1}-{3:N1}]' -f $name,$st.median,$st.min,$st.max}}
   }
  }
 }
}
