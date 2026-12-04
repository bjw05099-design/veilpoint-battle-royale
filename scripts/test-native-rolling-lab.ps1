[CmdletBinding()]
param(
    [Parameter(Mandatory=$true)][string]$ArchiveDirectory,
    [Parameter(Mandatory=$true)][string]$EvidenceDirectory
)

Set-StrictMode -Version Latest
$ErrorActionPreference='Stop'
. (Join-Path $PSScriptRoot 'invoke-native-diagnostic-process.ps1')
$windows=Join-Path ([IO.Path]::GetFullPath($ArchiveDirectory)) 'Windows'
$game=Join-Path $windows 'Veilpoint/Binaries/Win64/Veilpoint.exe'
$captures=Join-Path $windows 'Veilpoint/Saved/Automation/RollingLabSmoke'
$evidence=[IO.Path]::GetFullPath($EvidenceDirectory)
if (!(Test-Path -LiteralPath $game -PathType Leaf)) { throw 'Missing the packaged Unreal executable.' }
foreach ($rate in @(30,60,120)) {
    $run=Join-Path $evidence "${rate}Hz"
    if ((Test-Path -LiteralPath $run) -or (Test-Path -LiteralPath $captures)) {
        throw 'Use a fresh evidence path for the rolling lab.'
    }
    New-Item -ItemType Directory -Path $run | Out-Null
    $log=Join-Path $run 'rolling-runtime.log'
    $args=@('/Game/Maps/RollingLab','-VPRollingSmoke','-UseFixedTimeStep',"-FPS=$rate",'-stdout',
        '-FullStdOutLogOutput','-windowed','-ResX=1280','-ResY=720','-unattended','-nosound',('-abslog="'+$log+'"'))
    if ($rate -eq 60) { $args+=@('-RenderOffscreen','-VPRollingCapture') }
    else { $args+='-NullRHI' }
    try {
        $exitCode=Invoke-NativeDiagnosticProcess -FilePath $game -WorkingDirectory (Split-Path -Parent $game) `
            -TimeoutMilliseconds 105000 -Arguments ($args -join ' ') `
            -StdoutPath (Join-Path $run 'stdout.txt') -StderrPath (Join-Path $run 'stderr.txt')
        if ($exitCode -ne 0) { throw "Rolling lab exited with code $exitCode." }
    } finally {
        if (Test-Path -LiteralPath $captures -PathType Container) {
            Move-Item -LiteralPath $captures -Destination $run
        }
    }
    $report=Get-Content -LiteralPath (Join-Path $run 'RollingLabSmoke/visual-smoke.json') -Raw | ConvertFrom-Json
    if ($report.map -notmatch 'RollingLab$' -or $report.schema -ne 'veilpoint-native-rolling-lab-v1' -or $report.passed -ne $true -or
        [Math]::Abs($report.averageGameTickHz - $rate) -gt .15) {
        throw "Rolling contact and braking failed at ${rate} Hz. See $run."
    }
    if ((Get-Content -LiteralPath $log -Raw) -match 'Ensure condition failed|Fatal error:|Unhandled Exception:') {
        throw "Unreal reported an engine error at ${rate} Hz."
    }
    if ($rate -eq 60) {
        $view=$report.'rolling-workshop'
        $img=Join-Path $run 'RollingLabSmoke/rolling-workshop.png'
        if ($view.width -ne 1280 -or $view.height -ne 720 -or $view.lowerCentreLuma8bit -lt 3 -or
            !(Test-Path -LiteralPath $img -PathType Leaf) -or (Get-Item -LiteralPath $img).Length -lt 16000) {
            throw 'Missing the rolling workshop render.'
        }
    }
    Write-Host ("[VEILPOINT] {0} Hz: dry coast/brake {1:F1}/{2:F1} cm, smooth brake {3:F1} cm, grade rise {4:F1} cm" -f
        $rate,$report.trials[0].travelAfterBrakeCm,$report.trials[1].travelAfterBrakeCm,
        $report.trials[2].travelAfterBrakeCm,$report.trials[3].riseCm)
}
