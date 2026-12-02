[CmdletBinding()]
param(
    [Parameter(Mandatory=$true)][string]$ArchiveDirectory,
    [Parameter(Mandatory=$true)][string]$EvidenceDirectory
)

Set-StrictMode -Version Latest
$ErrorActionPreference='Stop'
. (Join-Path $PSScriptRoot 'invoke-native-diagnostic-process.ps1')
$windows=Join-Path ([IO.Path]::GetFullPath($ArchiveDirectory)) 'Windows'
$evidence=[IO.Path]::GetFullPath($EvidenceDirectory)
$game=Join-Path $windows 'Veilpoint/Binaries/Win64/Veilpoint.exe'
$launcher=Join-Path $windows 'PLAY_HINGE_LAB.cmd'
$captures=Join-Path $windows 'Veilpoint/Saved/Automation/HingeLabSmoke'
if (!(Test-Path -LiteralPath $game -PathType Leaf) -or !(Test-Path -LiteralPath $launcher -PathType Leaf)) {
    throw 'Missing the packaged workshop executable or launcher.'
}

foreach ($rate in @(30,60,120)) {
    $run=Join-Path $evidence "${rate}Hz"
    if ((Test-Path -LiteralPath $captures) -or (Test-Path -LiteralPath $run)) {
        throw "Workshop evidence already exists for ${rate} Hz. Use a fresh archive and evidence directory."
    }
    New-Item -ItemType Directory -Path $run | Out-Null
    $log=Join-Path $run 'workshop-runtime.log'
    $arguments=@('/Game/Maps/HingeLab','-VPHingeSmoke','-UseFixedTimeStep',("-FPS=$rate"),'-stdout',
        '-FullStdOutLogOutput','-unattended','-nosound','-windowed','-ResX=1280','-ResY=720',('-abslog="'+$log+'"'))
    if ($rate -eq 60) { $arguments+=@('-RenderOffscreen','-VPHingeCapture') }
    else { $arguments+='-NullRHI' }
    try {
        $exitCode=Invoke-NativeDiagnosticProcess -FilePath $game -WorkingDirectory (Split-Path -Parent $game) `
            -TimeoutMilliseconds 105000 -Arguments ($arguments -join ' ') `
            -StdoutPath (Join-Path $run 'stdout.txt') -StderrPath (Join-Path $run 'stderr.txt')
        if ($exitCode -ne 0) { throw "Workshop executable exited with code $exitCode at ${rate} Hz." }
    } finally {
        if (Test-Path -LiteralPath $captures -PathType Container) {
            Move-Item -LiteralPath $captures -Destination $run
        }
    }
    $results=Join-Path $run 'HingeLabSmoke'
    $report=Get-Content -LiteralPath (Join-Path $results 'visual-smoke.json') -Raw | ConvertFrom-Json
    if ($report.schema -ne 'veilpoint-native-hinge-lab-v1' -or $report.map -notmatch 'HingeLab$' -or $report.passed -ne $true -or
        [Math]::Abs($report.averageGameTickHz - $rate) -gt .15 -or $report.bays.Count -ne 4 -or
        [Math]::Abs($report.bays[0].massKg - 24) -gt .01 -or [Math]::Abs($report.bays[1].massKg - 54) -gt .01 -or
        $report.characterCrossedOpenDoor -ne $true -or $report.characterCrossedBeforeCloserReturn -ne $true -or
        $report.bumperContact -ne $true -or
        $report.resetBlockedAgain -ne $true -or $report.occupiedResetRejected -ne $true -or $report.oppositeSideSwing -ne $true) {
        throw "Workshop physics evidence did not pass at ${rate} Hz. See $results."
    }
    if ((Get-Content -LiteralPath $log -Raw) -match 'Ensure condition failed|Fatal error:|Unhandled Exception:') {
        throw "The Unreal runtime reported an engine failure at ${rate} Hz."
    }
    if ($rate -eq 60) {
        foreach ($name in @('open-passage','workshop-overview')) {
            $frame=$report.$name
            $png=Join-Path $results ($name+'.png')
            if ($frame.map -notmatch 'HingeLab$' -or $frame.width -ne 1280 -or $frame.height -ne 720 -or
                $frame.lowerCentreLuma8bit -lt 3 -or !(Test-Path -LiteralPath $png -PathType Leaf) -or
                (Get-Item -LiteralPath $png).Length -lt 16000) { throw "Missing rendered workshop evidence: $name" }
        }
    }
    Write-Host ("[VEILPOINT] {0} Hz: 24/54 kg peaks {1:F1}/{2:F1} deg/s, closer rest {3:F2} deg, bumper {4:F1} deg" -f
        $rate,$report.bays[0].peakSpeedDegPerSec,$report.bays[1].peakSpeedDegPerSec,$report.closerRestDeg,$report.bays[3].peakAngleDeg)
}
