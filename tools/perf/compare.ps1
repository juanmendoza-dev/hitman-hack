# Compares two builds of AimAssist.dll with bench.exe, runs interleaved, median over the rounds.
# Each folder holds an AimAssist.dll and the bench.exe that build_bench.bat made for it (its AimAssist.h must match).
# Example: compare.ps1 C:\bench\old C:\bench\new -Frames 250
param([Parameter(Mandatory)][string]$Prev,[Parameter(Mandatory)][string]$Name,[int]$Npcs=300,[int]$Frames=250,[int]$Rounds=3)
$res=@{}
for ($i=0;$i -lt $Rounds;$i++) { foreach ($n in $Prev,$Name) {
  $sec=''; foreach ($line in (& "$n\bench.exe" "$n\AimAssist.dll" $Npcs $Frames)) {
    if ($line -match '^(.+): (\d+) lines, hash (\w+)') { $sec=$Matches[1]; $res["$n|$sec|hash"]=$Matches[2]+' '+$Matches[3]; if ($res.order -notcontains $sec) { $res.order+=@($sec) } }
    elseif ($line -match '^\s+(game thread|drawing)\s+median\s+([\d.]+).*p99\s+([\d.]+)') { $res["$n|$sec|$($Matches[1])"]+=@([double]$Matches[2]); $res["$n|$sec|$($Matches[1]) p99"]+=@([double]$Matches[3]) }
    elseif ($line -match 'analog read, (.+?)\s+([\d.]+) ns') { $k="analog $($Matches[1])"; $res["$n|$k"]+=@([double]$Matches[2]) }
    elseif ($line -match 'crash|wrong|not loaded') { $line } }
  if ($LASTEXITCODE) { "$n exit $LASTEXITCODE" } } }
$med={ param($a) ($a | Sort-Object)[[int][math]::Floor($a.Count/2)] }
foreach ($sec in $res.order) {
  $h = if ($res["$Prev|$sec|hash"] -eq $res["$Name|$sec|hash"]) {'same lines'} else {"LINES DIFFER $($res["$Prev|$sec|hash"]) / $($res["$Name|$sec|hash"])"}
  '{0,-36} game {1,7:n1} -> {2,7:n1}  (p99 {3,6:n0} -> {4,6:n0})   draw {5,6:n1} -> {6,6:n1}   {7}' -f $sec,(& $med $res["$Prev|$sec|game thread"]),(& $med $res["$Name|$sec|game thread"]),(& $med $res["$Prev|$sec|game thread p99"]),(& $med $res["$Name|$sec|game thread p99"]),(& $med $res["$Prev|$sec|drawing"]),(& $med $res["$Name|$sec|drawing"]),$h
}
foreach ($k in 'analog all off','analog aimbot ticked') { '{0,-36} {1:n1} -> {2:n1} ns' -f $k,(& $med $res["$Prev|$k"]),(& $med $res["$Name|$k"]) }
