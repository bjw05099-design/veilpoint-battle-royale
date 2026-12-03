[CmdletBinding()]
param([Parameter(Mandatory=$true)][string]$WindowsDirectory,
      [Parameter(Mandatory=$true)][string]$EvidenceDirectory)

Set-StrictMode -Version Latest
$ErrorActionPreference='Stop'
. (Join-Path $PSScriptRoot 'invoke-native-diagnostic-process.ps1')
$windows=[IO.Path]::GetFullPath($WindowsDirectory)
$evidence=[IO.Path]::GetFullPath($EvidenceDirectory)
$game=Join-Path $windows 'Veilpoint/Binaries/Win64/Veilpoint.exe'
$captures=Join-Path $windows 'Veilpoint/Saved/Automation/WaterLabSmoke'
if (!(Test-Path -LiteralPath $game -PathType Leaf)) { throw 'Staged Win64 executable missing.' }

foreach ($rate in @(30,60,120)) {
    $run=Join-Path $evidence "${rate}Hz"
    if ((Test-Path -LiteralPath $captures) -or (Test-Path -LiteralPath $run)) {
        throw "Fresh evidence directories are required for the ${rate} Hz run."
    }
    New-Item -ItemType Directory -Path $run -Force | Out-Null
    $log=Join-Path $run 'water-lab-runtime.log'
    $arguments=@('/Game/Maps/WaterLab','-VPWaterSmoke','-UseFixedTimeStep',"-FPS=$rate",'-stdout',
        '-FullStdOutLogOutput','-unattended','-nosound','-windowed','-ResX=1280','-ResY=720',('-abslog="'+$log+'"'))
    if ($rate -eq 60) { $arguments+=@('-RenderOffscreen','-VPWaterCapture') }
    else { $arguments+='-NullRHI' }
    try {
        $exitCode=Invoke-NativeDiagnosticProcess -FilePath $game -WorkingDirectory (Split-Path -Parent $game) `
            -TimeoutMilliseconds 105000 -Arguments ($arguments -join ' ') `
            -StdoutPath (Join-Path $run 'stdout.txt') -StderrPath (Join-Path $run 'stderr.txt')
        if ($exitCode -ne 0) { throw "Win64 Water Lab exited with code $exitCode at ${rate} Hz." }
    } finally {
        if (Test-Path -LiteralPath $captures -PathType Container) {
            Move-Item -LiteralPath $captures -Destination $run
        }
    }
    $results=Join-Path $run 'WaterLabSmoke'
    $report=Get-Content -LiteralPath (Join-Path $results 'visual-smoke.json') -Raw | ConvertFrom-Json
    if ($report.schema -ne 'veilpoint-water-lab-v1' -or $report.map -notmatch 'WaterLab$' -or $report.passed -ne $true -or
        [Math]::Abs($report.averageGameTickHz - $rate) -gt .15 -or $report.tanks.Count -ne 3 -or
        [Math]::Abs($report.tanks[0].draftCm - 6.) -gt .75 -or [Math]::Abs($report.tanks[1].draftCm - 15.) -gt .75 -or
        [Math]::Abs($report.driftCmPerSecond - 38.) -gt 3. -or $report.bumperContact -ne $true -or
        $report.currentMotion.Count -lt 75) {
        throw "Water Lab physics checks failed at ${rate} Hz. Inspect $results."
    }
    if ((Get-Content -LiteralPath $log -Raw) -match 'Ensure condition failed|Fatal error:|Unhandled Exception:') {
        throw "The Unreal runtime reported an engine failure at ${rate} Hz."
    }
    if ($rate -eq 60) {
        foreach ($name in @('light-float','current-drift','current-bumper')) {
            $frame=$report.$name
            $png=Join-Path $results ($name+'.png')
            if ($frame.map -notmatch 'WaterLab$' -or $frame.width -ne 1280 -or $frame.height -ne 720 -or
                $frame.lowerCentreLuma8bit -lt 3 -or !(Test-Path -LiteralPath $png -PathType Leaf) -or
                (Get-Item -LiteralPath $png).Length -lt 16000) { throw "Missing rendered Water Lab evidence: $name" }
        }
    }
    Write-Host ("[VEILPOINT] {0} Hz: draft {1:F2}/{2:F2} cm, drift {3:F2} cm/s, bumper travel {4:F2} cm" -f
        $rate,$report.tanks[0].draftCm,$report.tanks[1].draftCm,$report.driftCmPerSecond,$report.bumperTravelCm)
}
