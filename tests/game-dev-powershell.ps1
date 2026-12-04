# GitHub-hosted Windows checks. Fake engine fixtures NEVER claim a native build.
Set-StrictMode -Version Latest
$ErrorActionPreference='Stop'
$repo=(Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$names=@('setup-game-dev.ps1','connect-build-pc.ps1','start-build-pc.ps1','run-native-pc-job.ps1','build-pc-helpers.ps1','build-pc-native-prerequisites.ps1','build-pc-native-file-hash.ps1','prepare-native-ch01-win64.ps1','build-native-win64.ps1')
foreach ($name in $names) {
    $tokens=$null; $errors=$null
    [void][System.Management.Automation.Language.Parser]::ParseFile((Join-Path $repo "scripts/$name"),[ref]$tokens,[ref]$errors)
    if ($errors.Count -gt 0) { throw "PowerShell parse failure in $name`: $errors" }
}
& (Join-Path $PSScriptRoot 'build-pc-connection.ps1')
$before=$env:VEILPOINT_TOOL_ROOT
& (Join-Path $repo 'scripts/setup-game-dev.ps1')
if ($env:VEILPOINT_TOOL_ROOT -cne $before) { throw 'Plan-only setup changed the tool environment.' }
$temporary=Join-Path ([IO.Path]::GetTempPath()) ('veilpoint-tools-test-'+[Guid]::NewGuid().ToString('N'))
try {
    . (Join-Path $repo 'scripts/build-pc-native-file-hash.ps1')
    New-Item -ItemType Directory -Force $temporary | Out-Null
    $sample=Join-Path $temporary 'native [file].txt'
    [IO.File]::WriteAllBytes($sample,[byte[]](97,98,99))
    if ((Get-NativeBuildSha256 $sample) -cne 'ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad') {
        throw 'Native receipt hashing failed for a literal path containing spaces and brackets.'
    }
    . (Join-Path $repo 'scripts/build-pc-native-prerequisites.ps1')
    $readSdk=(Get-Item Function:Get-BuildPcNetFxSdkInstallations).ScriptBlock
    try {
        # Stub registry reads only; validate actual fixture header/library files.
        function Get-BuildPcNetFxSdkInstallations { $script:netFxCandidates }
        $sdk=Join-Path $temporary 'Framework SDK 4.8'
        New-Item -ItemType Directory -Force (Join-Path $sdk 'Include/um'),(Join-Path $sdk 'Lib/um/x64') | Out-Null
        foreach ($scenario in @('missing','runtime-only','headers-only','obsolete-sdk')) {
            $script:netFxCandidates=@()
            if ($scenario -ne 'missing') {
                $sdkVersion=if ($scenario -eq 'obsolete-sdk') { '4.5.2' } else { '4.8' }
                $script:netFxCandidates=@([pscustomobject]@{Version=$sdkVersion;InstallationFolder=$sdk})
            }
            if ($scenario -in @('headers-only','obsolete-sdk')) { [IO.File]::WriteAllText((Join-Path $sdk 'Include/um/mscoree.h'),'fixture header') }
            if ($scenario -eq 'obsolete-sdk') { [IO.File]::WriteAllText((Join-Path $sdk 'Lib/um/x64/mscoree.lib'),'fixture library') }
            $rejected=$false
            try { Assert-BuildPcNetFxSdk }
            catch { $rejected=$_.Exception.Message -like '*.NET Framework SDK 4.6+*Individual components*' }
            if (!$rejected) { throw "NetFxSDK preflight accepted $scenario without a usable SDK." }
        }
        $script:netFxCandidates=@([pscustomobject]@{Version='4.8';InstallationFolder=$sdk})
        Assert-BuildPcNetFxSdk
        # Windows registers tools and C++ kits under different value names.
        # A valid SDK must pass when InstallationFolder points at tools only.
        $tools=Join-Path $temporary 'Managed SDK Tools'
        New-Item -ItemType Directory -Force $tools | Out-Null
        $registration=[pscustomobject]@{Values=@{InstallationFolder=$tools;KitsInstallationFolder=$sdk}}
        $registration | Add-Member -MemberType ScriptMethod -Name GetValue -Value {
            param($Name,$Default)
            if ($this.Values.ContainsKey($Name)) { return $this.Values[$Name] }
            return $Default
        }
        $script:netFxCandidates=@(Read-BuildPcNetFxSdkRegistration -Version '4.8' -Key $registration)
        Assert-BuildPcNetFxSdk
        # Conversely, a tools registration cannot replace the native kits key,
        # even if its directory happens to contain matching fixture files.
        $registration.Values.Remove('KitsInstallationFolder')
        $registration.Values.InstallationFolder=$sdk
        $script:netFxCandidates=@(Read-BuildPcNetFxSdkRegistration -Version '4.8' -Key $registration)
        $rejected=$false
        try { Assert-BuildPcNetFxSdk }
        catch { $rejected=$_.Exception.Message -like '*.NET Framework SDK 4.6+*' }
        if (!$rejected) { throw 'Managed tools registration must not substitute for native NetFx kits.' }
        Write-Host 'NetFx registry roots PASS: native KitsInstallationFolder selected independently of managed InstallationFolder.'
        Write-Host 'NetFxSDK guards PASS: absent SDK, runtime only, incomplete SDK and obsolete SDK rejected; complete SDK in a path with spaces accepted.'
    } finally {
        Set-Item Function:Get-BuildPcNetFxSdkInstallations -Value $readSdk
        Remove-Variable netFxCandidates -Scope Script -ErrorAction SilentlyContinue
    }
    $fixture=Join-Path $temporary 'project'
    $engine=Join-Path $temporary 'engine'
    foreach ($directory in @('scripts','Unreal/Veilpoint/Config')) { New-Item -ItemType Directory -Force (Join-Path $fixture $directory) | Out-Null }
    foreach ($directory in @('Engine/Build/BatchFiles','Engine/Binaries/Win64')) { New-Item -ItemType Directory -Force (Join-Path $engine $directory) | Out-Null }
    foreach ($name in @('run-native-pc-job.ps1','build-native-win64.ps1','build-pc-native-prerequisites.ps1','build-pc-native-file-hash.ps1')) {
        Copy-Item -LiteralPath (Join-Path $repo "scripts/$name") -Destination (Join-Path $fixture "scripts/$name")
    }
    # The fake engine must use its own SDK fixture, not the hosted machine's SDK.
    $sdkFixture=Join-Path $fixture 'scripts/netfx-fixture.json'
    [IO.File]::WriteAllText($sdkFixture,'[]')
    Add-Content -LiteralPath (Join-Path $fixture 'scripts/build-pc-native-prerequisites.ps1') -Value @'

function Get-BuildPcNetFxSdkInstallations {
    $entries=Get-Content -LiteralPath (Join-Path $PSScriptRoot 'netfx-fixture.json') -Raw | ConvertFrom-Json
    foreach ($entry in $entries) { $entry }
}
'@
    [IO.File]::WriteAllText((Join-Path $fixture 'Unreal/Veilpoint/Veilpoint.uproject'),'{"EngineAssociation":"5.8"}')
    [IO.File]::WriteAllText((Join-Path $fixture 'Unreal/Veilpoint/Config/DefaultEngine.ini'),"GameDefaultMap=/Engine/Maps/Entry`n")
    [IO.File]::WriteAllText((Join-Path $engine 'Engine/Build/Build.version'),'{"MajorVersion":5,"MinorVersion":7}')
    $rejected=$false
    try { & (Join-Path $fixture 'scripts/run-native-pc-job.ps1') -EngineRoot $engine -Operation preflight }
    catch { $rejected=$_.Exception.Message -like '*requires Unreal 5.8*' }
    if (!$rejected) { throw 'A mismatched engine version was not rejected.' }
    [IO.File]::WriteAllText((Join-Path $engine 'Engine/Build/Build.version'),'{"MajorVersion":5,"MinorVersion":8}')
    [IO.File]::WriteAllText((Join-Path $engine 'Engine/Build/BatchFiles/Build.bat'),"@echo off`r`nexit /b 0`r`n")
    $uat=Join-Path $engine 'Engine/Build/BatchFiles/RunUAT.bat'
    [IO.File]::WriteAllText($uat,"@echo off`r`nexit /b 99`r`n")
    [IO.File]::WriteAllText((Join-Path $engine 'Engine/Binaries/Win64/UnrealEditor-Cmd.exe'),'NOT AN ENGINE; never executed')
    & git -C $fixture init --quiet
    if ($LASTEXITCODE -ne 0) { throw 'Fixture git init failed.' }
    & git -C $fixture add .
    if ($LASTEXITCODE -ne 0) { throw 'Fixture staging failed.' }
    & git -C $fixture -c user.name=Fixture -c user.email=fixture@example.invalid -c commit.gpgsign=false commit --quiet -m fixture
    if ($LASTEXITCODE -ne 0) { throw 'Fixture commit failed.' }
    $rejected=$false
    try { & (Join-Path $fixture 'scripts/run-native-pc-job.ps1') -EngineRoot $engine -Operation compile }
    catch {
        $rejected=$_.Exception.Message -like '*.NET Framework SDK 4.6+*Individual components*'
        if (!$rejected) { throw "Unexpected missing-SDK fixture failure: $($_.Exception.Message)" }
    }
    if (!$rejected -or (Test-Path -LiteralPath (Join-Path $fixture 'dist/native-build-logs/editor-compile.log'))) { throw 'A missing SDK must fail before invoking even the fake compiler.' }
    [pscustomobject]@{Version='4.8';InstallationFolder=$sdk} | ConvertTo-Json | Set-Content -LiteralPath $sdkFixture -Encoding UTF8
    $job=Join-Path $fixture 'scripts/run-native-pc-job.ps1'
    $config=Join-Path $fixture 'Unreal/Veilpoint/Config/DefaultEngine.ini'
    foreach ($map in @('/Engine/Maps/Entry','/Game/Maps/CH01_Aden')) {
        [IO.File]::WriteAllText($config,"GameDefaultMap=$map`n")
        $rejected=$false
        try { & $job -EngineRoot $engine -Operation open-world-package }
        catch { $rejected=$_.Exception.Message -like '*requires GameDefaultMap=/Game/Maps/AdenIsland*' }
        if (!$rejected) { throw "The open-world job accepted $map." }
    }
    [IO.File]::WriteAllText($config,"GameDefaultMap=/Game/Maps/AdenIsland`n")
    $rejected=$false
    try { & $job -EngineRoot $engine -Operation open-world-package }
    catch { $rejected=$_.Exception.Message -like '*Configured game map is missing*' }
    if (!$rejected) { throw 'The open-world job accepted a startup map without a saved level.' }
    New-Item -ItemType Directory -Force (Join-Path $fixture 'Unreal/Veilpoint/Content/Maps') | Out-Null
    [IO.File]::WriteAllText((Join-Path $fixture 'Unreal/Veilpoint/Content/Maps/AdenIsland.umap'),'fixture only')
    & (Join-Path $fixture 'scripts/build-native-win64.ps1') -EngineRoot $engine -Configuration Shipping -OpenWorld -PreflightOnly
    & $job -EngineRoot $engine -Operation preflight
    $rejected=$false
    try { & (Join-Path $fixture 'scripts/run-native-pc-job.ps1') -EngineRoot $engine -Operation compile }
    catch {
        $rejected=$_.Exception.Message -like '*without the native Veilpoint Editor module*'
        if (!$rejected) { throw "Unexpected fake-engine compile failure: $($_.Exception.Message)" }
    }
    if (!$rejected) { throw 'Exit zero without an Editor DLL must not claim compile success.' }
    $report=Get-Content (Join-Path $fixture 'dist/game-dev/native-job.json') -Raw | ConvertFrom-Json
    if ($report.status -ne 'FAILED' -or $report.nativeRuntimeVerified -ne $false) { throw 'Failure receipt was misleading.' }
    Write-Host 'Windows setup syntax, plan-only mode, engine mismatch and false build-success guards PASS. No Unreal binary was compiled.'
} finally {
    if (Test-Path -LiteralPath $temporary) { Remove-Item -LiteralPath $temporary -Recurse -Force }
}
