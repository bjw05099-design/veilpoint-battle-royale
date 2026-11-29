[CmdletBinding()]
param([Parameter(Mandatory=$true)][string]$ArchiveDirectory,
      [Parameter(Mandatory=$true)][string]$EvidenceDirectory)

Set-StrictMode -Version Latest
$ErrorActionPreference='Stop'
. (Join-Path $PSScriptRoot 'invoke-native-diagnostic-process.ps1')
$windows=Join-Path ([IO.Path]::GetFullPath($ArchiveDirectory)) 'Windows'
$evidence=[IO.Path]::GetFullPath($EvidenceDirectory)
$game=Join-Path $windows 'Veilpoint/Binaries/Win64/Veilpoint.exe'
$launcher=Join-Path $windows 'PLAY_TRAVERSAL_LAB.cmd'
$captures=Join-Path $windows 'Veilpoint/Saved/Automation/TraversalLabSmoke'
if (!(Test-Path -LiteralPath $game -PathType Leaf) -or !(Test-Path -LiteralPath $launcher -PathType Leaf)) {
    throw 'Missing packaged traversal lab executable or entry point.'
}
if (Test-Path -LiteralPath $captures) { throw 'Refusing stale packaged traversal lab evidence.' }
New-Item -ItemType Directory -Path $evidence -Force | Out-Null
$log=Join-Path $evidence 'traversal-lab-runtime.log'
$arguments=@('/Game/Maps/TraversalLab','-VPLabSmoke','-RenderOffscreen','-stdout','-FullStdOutLogOutput',
    '-unattended','-nosound','-windowed','-ResX=1280','-ResY=720',('-abslog="'+$log+'"'))
try {
    $exitCode=Invoke-NativeDiagnosticProcess -FilePath $game -WorkingDirectory (Split-Path -Parent $game) `
        -TimeoutMilliseconds 105000 -Arguments ($arguments -join ' ') `
        -StdoutPath (Join-Path $evidence 'traversal-lab-stdout.txt') -StderrPath (Join-Path $evidence 'traversal-lab-stderr.txt')
    if ($exitCode -ne 0) { throw "Packaged traversal lab exited with code $exitCode." }
} finally {
    if (Test-Path -LiteralPath $captures -PathType Container) {
        Copy-Item -LiteralPath $captures -Destination $evidence -Recurse
    }
}
$report=Get-Content -LiteralPath (Join-Path $captures 'visual-smoke.json') -Raw | ConvertFrom-Json
if ($report.schema -ne 'veilpoint-traversal-lab-v1' -or $report.passed -ne $true -or $report.movingProps -ne 4 -or
    [Math]::Abs($report.stairsRiseCm - 112) -gt 5 -or [Math]::Abs($report.rampRiseCm - 112) -gt 5 -or
    $report.jumpApexCm -lt 65 -or $report.jumpApexCm -gt 125 -or $report.landingDipCm -lt .40 -or $report.landingDipCm -gt 3.01 -or
    $null -eq $report.crouchEntryPopCm -or $report.crouchEntryPopCm -gt 4 -or
    $null -eq $report.crouchExitPopCm -or $report.crouchExitPopCm -gt 4 -or
    $report.firstPersonAnchorVerified -ne $true -or
    $report.baseTravelCm -lt 225 -or $report.riderDriftCm -gt 8 -or $report.resumedAfterBlockCm -lt 105 -or
    $report.peakCameraStepCm -lt 2 -or $report.peakCameraStepCm -gt 8.01 -or $report.metricPavingVerified -ne $true -or
    $report.practiceTrials -ne 3 -or $report.verifiedCourseStarts -ne 4 -or $report.practiceLightSmoothTravelCm -le 32 -or
    $report.practiceLightCoarseTravelCm -ge .55 * $report.practiceLightSmoothTravelCm -or
    $report.practiceLightPeakCmPerSec -le 2. * $report.practiceHeavyPeakCmPerSec -or
    $report.standingBlockedUnderRoof -ne $true -or $report.crouchedViewUnderRoofCm -ge 96) {
    throw 'Packaged traversal did not verify the terrain courses, movement base or carrier obstruction.'
}
foreach ($name in @('traversal-lab','lab-paving-detail')) {
    $frame=$report.$name
    $png=Join-Path $captures ($name+'.png')
    if ($frame.map -notmatch 'TraversalLab$' -or $frame.width -ne 1280 -or $frame.height -ne 720 -or
        $frame.lowerCentreLuma8bit -lt 3 -or !(Test-Path -LiteralPath $png -PathType Leaf) -or
        (Get-Item -LiteralPath $png).Length -lt 16000) { throw "Missing actual traversal lab viewport evidence: $name" }
}
if ((Get-Content -LiteralPath $log -Raw) -match 'Ensure condition failed|Fatal error:|Unhandled Exception:') {
    throw 'Packaged traversal lab reported an engine error.'
}
Write-Host '[VEILPOINT] Actual packaged stair, ramp, moving base, obstruction and lab render checks passed.'
