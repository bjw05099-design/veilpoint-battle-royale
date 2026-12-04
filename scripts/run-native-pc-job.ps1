[CmdletBinding()]
param(
 [Parameter(Mandatory=$true)][string]$EngineRoot,
 [ValidateSet('preflight','compile','open-world-package','author-package')][string]$Operation='preflight'
)
Set-StrictMode -Version Latest
$ErrorActionPreference='Stop'
. (Join-Path $PSScriptRoot 'build-pc-native-file-hash.ps1')
. (Join-Path $PSScriptRoot 'build-pc-native-prerequisites.ps1')
if ($env:OS -ne 'Windows_NT') { throw 'Native builds require the connected Windows PC.' }
$repo=(Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$engine=[IO.Path]::GetFullPath($EngineRoot)
$project=Join-Path $repo 'Unreal/Veilpoint/Veilpoint.uproject'
$build=Join-Path $engine 'Engine/Build/BatchFiles/Build.bat'
$logs=Join-Path $repo 'dist/native-build-logs'
$reportDir=Join-Path $repo 'dist/game-dev'
New-Item -ItemType Directory -Force $logs,$reportDir | Out-Null
$report=[ordered]@{schema='veilpoint-native-pc-job-v1';operation=$Operation;sourceSha=(git -C $repo rev-parse HEAD);status='FAILED';nativeRuntimeVerified=$false;offscreenRenderVerified=$false;windowRenderVerified=$false;humanInputVerified=$false;gpuPerformanceVerified=$false}
try {
    Assert-BuildPcNativePrerequisites -EngineRoot $engine -Project $project
    if ($Operation -eq 'preflight' -and ![string]::IsNullOrWhiteSpace($env:VEILPOINT_TOOL_ROOT)) {
        $retainedRoot=Join-Path ([IO.Path]::GetFullPath($env:VEILPOINT_TOOL_ROOT)) 'native-packages'
        if (Test-Path -LiteralPath (Join-Path $retainedRoot 'latest-verified.json') -PathType Leaf) {
            & (Join-Path $PSScriptRoot 'install-latest-native-launcher.ps1') -PackageRoot $retainedRoot
            $report.latestLauncherVerified=$true
        }
    }
    if ($Operation -eq 'compile') {
        $before=$ErrorActionPreference
        $ErrorActionPreference='Continue'
        try {
            & $build 'VeilpointEditor' 'Win64' 'Development' "-Project=$project" '-WaitMutex' '-NoHotReload' '-MaxParallelActions=2' 2>&1 | Tee-Object -FilePath (Join-Path $logs 'editor-compile.log')
            $code=$LASTEXITCODE
        } finally { $ErrorActionPreference=$before }
        if ($code -ne 0) { throw "Unreal C++ compile failed: $code" }
        $module=Join-Path $repo 'Unreal/Veilpoint/Binaries/Win64/UnrealEditor-Veilpoint.dll'
        if (!(Test-Path -LiteralPath $module -PathType Leaf) -or (Get-Item -LiteralPath $module).Length -lt 4096) { throw 'Build returned success without the native Veilpoint Editor module.' }
        $report.moduleSha256=Get-NativeBuildSha256 $module
        $report.status='EDITOR_COMPILED_NOT_RUNTIME_TESTED'
    } elseif ($Operation -eq 'open-world-package') {
        $archive=Join-Path $repo 'dist/open-world-win64'
        & (Join-Path $PSScriptRoot 'build-native-win64.ps1') -EngineRoot $engine -OpenWorld -Configuration Shipping -ArchiveDirectory $archive
        $package=Get-Content -LiteralPath (Join-Path $archive 'veilpoint-win64-manifest.json') -Raw | ConvertFrom-Json
        $report.map=$package.map
        $report.installedBytes=$package.installedBytes
        $report.installedSizePassed=$package.installedSizePassed
        $report.status=$package.status
    } elseif ($Operation -eq 'author-package') {
        $report.buildScope='CH01_REGRESSION'
        & (Join-Path $PSScriptRoot 'prepare-native-ch01-win64.ps1') -EngineRoot $engine -PackageNative
        $report.status='PACKAGED_NOT_RUNTIME_TESTED'
        $infoPath=Join-Path $repo 'dist/native-win64/Windows/BUILD_INFO.json'
        $buildInfo=Get-Content -LiteralPath $infoPath -Raw | ConvertFrom-Json
        if ($buildInfo.schema -ne 'veilpoint-packaged-build-v1' -or $buildInfo.sourceSha -cne $report.sourceSha -or
            $buildInfo.map -ne '/Game/Maps/CH01_Aden' -or $buildInfo.engine -ne '5.8') {
            throw 'Packaged BUILD_INFO.json does not match the requested Aden build.'
        }
        Copy-Item -LiteralPath $infoPath -Destination $logs
        $report.packagedBuildInfoVerified=$true
        $failures=[ordered]@{}
        try {
            & (Join-Path $PSScriptRoot 'test-native-aden-smoke.ps1') -ArchiveDirectory (Join-Path $repo 'dist/native-win64') -EvidenceDirectory $logs
            $report.adenGameplaySmokePassed=$true
            $report.nativeRuntimeVerified=$true
            $report.adenAtlasVerified=$true
            # Preserve a verified Aden gameplay candidate before running the
            # separate Coast window/offscreen regressions.
            if (![string]::IsNullOrWhiteSpace($env:VEILPOINT_TOOL_ROOT)) {
                $retainedRoot=Join-Path ([IO.Path]::GetFullPath($env:VEILPOINT_TOOL_ROOT)) 'native-packages'
                $name=$report.sourceSha.Substring(0,12)+'-'+[DateTime]::UtcNow.ToString('yyyyMMdd-HHmmss')
                $retained=Join-Path $retainedRoot $name
                if (Test-Path -LiteralPath $retained) { throw 'Retained package target already exists.' }
                New-Item -ItemType Directory -Path $retained -Force | Out-Null
                Copy-Item -LiteralPath (Join-Path $repo 'dist/native-win64/Windows') -Destination (Join-Path $retained 'Windows') -Recurse
                Copy-Item -LiteralPath (Join-Path $repo 'dist/native-win64/veilpoint-win64-manifest.json') -Destination $retained
                $report.retainedPackagePath=Join-Path $retained 'Windows'
                $candidateTemp=Join-Path $retainedRoot ('aden-'+[Guid]::NewGuid().ToString('N')+'.json')
                [ordered]@{sourceSha=$report.sourceSha;path=$report.retainedPackagePath;adenGameplaySmokePassed=$true;adenAtlasVerified=$true;humanInputVerified=$false} |
                    ConvertTo-Json | Set-Content -LiteralPath $candidateTemp -Encoding UTF8
                Move-Item -LiteralPath $candidateTemp -Destination (Join-Path $retainedRoot 'latest-aden-candidate.json') -Force
            }
        } catch {
            $failures['Aden']=$_.Exception.Message
        }
        try {
            & (Join-Path $PSScriptRoot 'test-native-visual-smoke.ps1') -ArchiveDirectory (Join-Path $repo 'dist/native-win64') -EvidenceDirectory $logs
            $report.offscreenRenderVerified=$true
        } catch {
            $failures['Offscreen']=$_.Exception.Message
        }
        try {
            & (Join-Path $PSScriptRoot 'test-native-visual-smoke.ps1') -ArchiveDirectory (Join-Path $repo 'dist/native-win64') -EvidenceDirectory $logs -Windowed
            $report.windowRenderVerified=$true
        } catch {
            $failures['Window']=$_.Exception.Message
        }
        try {
            $labProof=Join-Path $repo 'Unreal/Veilpoint/Saved/Veilpoint/traversal-lab-receipt.json'
            Copy-Item -LiteralPath $labProof -Destination $logs
            & (Join-Path $PSScriptRoot 'test-native-traversal-lab.ps1') -ArchiveDirectory (Join-Path $repo 'dist/native-win64') -EvidenceDirectory $logs
            $report.traversalLabVerified=$true
            if ($report.Contains('retainedPackagePath')) {
                $automation=Join-Path $report.retainedPackagePath 'Veilpoint/Saved/Automation'
                Copy-Item -LiteralPath (Join-Path $logs 'TraversalLabSmoke') -Destination $automation -Recurse
            }
        } catch {
            $failures['TraversalLab']=$_.Exception.Message
        }
        try {
            & (Join-Path $PSScriptRoot 'test-native-br-lobby.ps1') -ArchiveDirectory (Join-Path $repo 'dist/native-win64') -EvidenceDirectory $logs
            $report.brLocalNetworkVerified=$true
            $report.brDepartureVerified=$true
            $report.brLobbyRejoinVerified=$true
        } catch {
            $failures['BattleRoyale']=$_.Exception.Message
        }
        if ($failures.Count -gt 0) {
            $report.validationFailures=$failures
            $report.status=if (!$report.nativeRuntimeVerified) {
                'PACKAGED_ADEN_SMOKE_FAILED'
            } elseif ($failures.Contains('Aden') -or $failures.Contains('Offscreen')) {
                'PACKAGED_ADEN_PASSED_COAST_OR_RETENTION_FAILED'
            } elseif ($failures.Contains('Window')) {
                'PACKAGED_WINDOW_SMOKE_FAILED'
            } elseif ($failures.Contains('TraversalLab')) {
                'PACKAGED_TRAVERSAL_LAB_SMOKE_FAILED'
            } else {
                'PACKAGED_BR_NETWORK_SMOKE_FAILED'
            }
            $errors=$failures.GetEnumerator() | ForEach-Object { "$($_.Key): $($_.Value)" }
            throw ($errors -join [Environment]::NewLine)
        }
        try {
            $report.status='PACKAGED_WINDOW_SMOKE_PASSED'
            $report.humanInputVerified=$false
            $report.gpuPerformanceVerified=$false
            if ($report.Contains('retainedPackagePath')) {
                Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'launch-latest-native.ps1') -Destination $retainedRoot -Force
                Copy-Item -LiteralPath (Join-Path $repo 'tools/game-dev/PLAY_LATEST_VEILPOINT.cmd') -Destination $retainedRoot -Force
                $pointerTemp=Join-Path $retainedRoot ('latest-'+[Guid]::NewGuid().ToString('N')+'.json')
                [ordered]@{sourceSha=$report.sourceSha;path=$report.retainedPackagePath;offscreenRenderVerified=$true;windowRenderVerified=$true;humanInputVerified=$false} |
                    ConvertTo-Json | Set-Content -LiteralPath $pointerTemp -Encoding UTF8
                Move-Item -LiteralPath $pointerTemp -Destination (Join-Path $retainedRoot 'latest-verified.json') -Force
            }
        } catch {
            $report.status='PACKAGED_RETENTION_FAILED'
            throw
        }
    } else { $report.status='PREFLIGHT_ONLY_NO_BUILD' }
} finally {
    $report | ConvertTo-Json -Depth 8 | Set-Content -LiteralPath (Join-Path $reportDir 'native-job.json') -Encoding UTF8
}
