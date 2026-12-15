[CmdletBinding()]
param(
    [string]$Native = 'D:/CodexBuild/aob-presence-20261215/native',
    [string]$Output = 'D:/CodexBuild/aob-presence-20261215/crises/observer'
)

$ErrorActionPreference = 'Stop'
$root = (Resolve-Path "$PSScriptRoot/../../../..").Path
$runtime = "$root/Unreal/AgeOfBattlesStas/Plugins/RegimentBattle/Source/RegimentBattleRuntime/Private"
[void](New-Item -ItemType Directory -Force -Path $Output)
$outputPath = (Resolve-Path $Output).Path
$nativePath = (Resolve-Path $Native).Path

$env:TEMP = $env:TMP = $outputPath
$env:VSLANG = '1033'
Remove-Item Env:CL,Env:_CL_,Env:LINK,Env:_LINK_ -ErrorAction SilentlyContinue
$tools = cmd.exe /d /c "$nativePath/vcenv.cmd"
if ($LASTEXITCODE -ne 0) { throw 'MSVC environment initialization failed.' }
foreach ($line in $tools) {
    if ($line -match '^([^=]+)=(.*)$' -and $Matches[1] -notin @('TEMP', 'TMP')) {
        [Environment]::SetEnvironmentVariable($Matches[1], $Matches[2], 'Process')
    }
}

Push-Location $outputPath
try {
    $exe = "$outputPath/RegimentBattleCrisisTests.exe"
    $arguments = @(
        '/nologo', '/EHsc', '/std:c++20', '/utf-8', '/W4', '/O2', '/MD',
        "/I$runtime", "/I$root/BattleCore/include", "/I$root/BattleCore/third_party",
        "$PSScriptRoot/ObserverTests.cpp", "$runtime/RegimentBattleCrisis.cpp",
        "/Fe$exe", "$nativePath/msvc/battle_core.lib"
    )
    & cl.exe @arguments 2>&1 | Tee-Object "$outputPath/build.log"
    if ($LASTEXITCODE -ne 0) { throw "MSVC compilation failed with exit code $LASTEXITCODE." }
    & $exe --no-colors 2>&1 | Tee-Object "$outputPath/tests.log"
    if ($LASTEXITCODE -ne 0) { throw "Observer tests failed with exit code $LASTEXITCODE." }
} finally {
    Pop-Location
}
