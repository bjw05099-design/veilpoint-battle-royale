[CmdletBinding()]
param([Parameter(Mandatory=$true)][string]$WindowsDirectory,
      [Parameter(Mandatory=$true)][string]$EvidenceDirectory)

Set-StrictMode -Version Latest
$ErrorActionPreference='Stop'
. (Join-Path $PSScriptRoot 'invoke-native-diagnostic-process.ps1')
$windows=[IO.Path]::GetFullPath($WindowsDirectory)
$evidence=[IO.Path]::GetFullPath($EvidenceDirectory)
$game=Join-Path $windows 'Veilpoint/Binaries/Win64/Veilpoint.exe'
if (!(Test-Path -LiteralPath $game -PathType Leaf)) { throw 'Staged Win64 executable missing.' }

foreach ($rate in @(30,60,120)) {
    $run=Join-Path $evidence "${rate}Hz"
    if (Test-Path -LiteralPath $run) { throw "Fresh evidence directory needed for ${rate} Hz." }
    New-Item -ItemType Directory -Path $run -Force | Out-Null
    $log=Join-Path $run 'fracture-lab-runtime.log'
    $arguments=@('/Game/Maps/FractureLab','-VPFractureSmoke','-UseFixedTimeStep',"-FPS=$rate",'-stdout',
        '-FullStdOutLogOutput','-unattended','-nosound','-windowed','-ResX=1280','-ResY=720',
        ('-UserDir="'+$run+'"'),('-abslog="'+$log+'"'))
    if ($rate -eq 60) { $arguments+=@('-RenderOffscreen','-VPFractureCapture') }
    else { $arguments+='-NullRHI' }
    $code=Invoke-NativeDiagnosticProcess -FilePath $game -WorkingDirectory (Split-Path -Parent $game) `
        -TimeoutMilliseconds 105000 -Arguments ($arguments -join ' ') `
        -StdoutPath (Join-Path $run 'stdout.txt') -StderrPath (Join-Path $run 'stderr.txt')
    if ($code -ne 0) { throw "Win64 Fracture Lab exited with code $code at ${rate} Hz." }
    $results=Join-Path $run 'Saved/Automation/VisualSmoke'
    $report=Get-Content -LiteralPath (Join-Path $results 'visual-smoke.json') -Raw | ConvertFrom-Json
    if ($report.schema -ne 'veilpoint-fracture-lab-v1' -or $report.map -notmatch 'FractureLab$' -or
        $report.passed -ne $true -or [Math]::Abs($report.averageGameTickHz - $rate) -gt .15 -or
        $report.fragmentCount -ne 12 -or $report.convexHullCount -ne 12 -or
        [Math]::Abs($report.fragmentMassKg - 13.7088) -gt .05) {
        throw "Fracture Lab physics checks failed at ${rate} Hz. Inspect $results."
    }
    if ((Get-Content -LiteralPath $log -Raw) -match 'Ensure condition failed|Fatal error:|Unhandled Exception:') {
        throw "The Unreal runtime reported an engine failure at ${rate} Hz."
    }
    if ($rate -eq 60) {
        foreach ($name in @('intact-pane','moving-fragments','settled-fragments')) {
            $frame=$report.$name
            $png=Join-Path $results ($name+'.png')
            if ($frame.map -notmatch 'FractureLab$' -or $frame.width -ne 1280 -or $frame.height -ne 720 -or
                $frame.lowerCentreLuma8bit -lt 3 -or !(Test-Path -LiteralPath $png -PathType Leaf) -or
                (Get-Item -LiteralPath $png).Length -lt 12000) { throw "Missing rendered fracture evidence: $name" }
        }
    }
    Write-Host ("[VEILPOINT] {0} Hz: low/high {1:F2}/{2:F2} N s, fragment mass {3:F3} kg, final speed {4:F2} cm/s" -f
        $rate,$report.lowImpulseNs,$report.highImpulseNs,$report.fragmentMassKg,$report.finalFragmentSpeedCmPerSecond)
}
