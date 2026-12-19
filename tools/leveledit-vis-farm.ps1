# Local VIS farm for the Renegade Level Editor.
#
# Splits a level's uniform-sampled VIS into N slices and runs one editor process per slice on
# this PC (the editor's original farm jobs, "-j=<job file>"). Each process writes its own .vis
# file; load them all at once with Vis > Import Vis in the editor: the first file replaces the
# current VIS data and the others are OR-merged into it.
#
# Before farming: open the level, discard old VIS if you want a clean result, and save it. The
# jobs and the editor you import into must use the same saved level (same VIS ids).
#
# Each process loads the whole level, so memory use is N times one editor. Processes run at
# BelowNormal priority so the PC stays usable.
param(
	[Parameter(Mandatory = $true)][string]$Level,		# full path of the .lvl file
	[Parameter(Mandatory = $true)][string]$Package,		# mod package folder name (beside the exe)
	[string]$Exe = "$PSScriptRoot\..\build\vs2022\bin\Release\LevelEdit.exe",
	[string]$Data = '',											# game Data folder (always.dat); default: registry
	[int]$Jobs = [Math]::Max(1, [Math]::Floor(([Environment]::ProcessorCount - 1) / 2)),
	[int]$ThreadsPerJob = 2,
	[float]$Granularity = 16,
	[float]$SampleHeight = 10,
	[switch]$ResetVis,								# jobs start from empty VIS (the importing editor must reset too)
	[string]$OutDir = ''
)

$Exe = (Resolve-Path $Exe).Path
$Level = (Resolve-Path $Level).Path
if (-not $OutDir) { $OutDir = Join-Path (Split-Path $Level) ("visfarm-" + (Get-Date -Format 'yyyyMMdd-HHmmss')) }
New-Item -ItemType Directory -Force $OutDir | Out-Null
if ($Exe -match ' ' -or $OutDir -match ' ') {
	# The editor takes everything after -j= as the job file name, so it cannot be quoted.
	throw "The exe and output paths must not contain spaces."
}

$procs = @()
for ($i = 0; $i -lt $Jobs; $i++) {
	$job = Join-Path $OutDir "slice-$i.job"
	@(
		'[Job Description]'
		"Total=$Jobs"
		"Index=$i"
		"Granularity=$Granularity"
		"SampleHeight=$SampleHeight"
		"ResetVis=$([int][bool]$ResetVis)"
		"LVL=$Level"
		"Output=" + (Join-Path $OutDir "slice-$i.vis")
	) | Set-Content -Path $job -Encoding ASCII

	$args = @('-package', $Package, '-threads', $ThreadsPerJob)
	if ($Data) { $args = @('-data', "`"$Data`"") + $args }
	$args += "-j=$job"		# must be last
	$p = Start-Process -FilePath $Exe -ArgumentList $args -WorkingDirectory (Split-Path $Exe) -WindowStyle Minimized -PassThru
	try { $p.PriorityClass = 'BelowNormal' } catch {}
	$procs += $p
	"started slice $i of $Jobs (pid $($p.Id))"
}

$t0 = Get-Date
while ($procs | Where-Object { -not $_.HasExited }) { Start-Sleep 5 }
"all slices finished in {0:N1} minutes" -f ((Get-Date) - $t0).TotalMinutes
Get-ChildItem $OutDir -Filter *.vis | Select-Object Name, Length
foreach ($p in $procs) { if ($p.ExitCode -ne 0) { "slice pid $($p.Id) exited with code $($p.ExitCode)" } }
"Import all slice-*.vis files together with Vis > Import Vis in the editor."
