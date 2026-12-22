[CmdletBinding()]
param(
    [string]$EngineRoot = 'D:/EpicGameLauncher/UE_5.8',
    [ValidateRange(1, 65535)][int]$Port = 17777,
    [ValidateRange(1, 900)][int]$TimeoutSeconds = 120
)

$ErrorActionPreference = 'Stop'
$projectRoot = Split-Path -Parent $PSScriptRoot
$project = Join-Path $projectRoot 'AgeOfBattlesStas.uproject'
$editor = Join-Path $EngineRoot 'Engine/Binaries/Win64/UnrealEditor-Cmd.exe'
$map = '/Game/Battle/Maps/RegimentField'
$mapFile = Join-Path $projectRoot 'Content/Battle/Maps/RegimentField.umap'
foreach ($file in @($project, $editor, $mapFile)) {
    if (!(Test-Path -LiteralPath $file -PathType Leaf)) {
        throw "Required file not found: $file"
    }
}

$runId = [guid]::NewGuid().ToString('N')
$logDir = Join-Path $projectRoot "Saved/Logs/LanTrial-$runId"
$cacheDir = Join-Path $projectRoot 'Saved/LanTrialDDC'
$null = New-Item -ItemType Directory -Path $logDir
$runs = [System.Collections.Generic.List[object]]::new()

function Start-TrialProcess {
    param([string]$Name, [string]$Url, [string[]]$ExtraArguments = @())

    $log = Join-Path $logDir "$Name.log"
    $arguments = @(
        ('"' + $project + '"'), $Url, '-game', '-nullrhi', '-nosound',
        '-unattended', '-noLiveCoding', '-DisablePlugins=UdpMessaging,TcpMessaging',
        '-ddc=InstalledNoZenLocalFallback', ('-LocalDataCachePath="' + $cacheDir + '"'),
        ('-abslog="' + $log + '"')
    ) + $ExtraArguments
    $process = Start-Process -FilePath $editor -ArgumentList $arguments -PassThru -WindowStyle Hidden
    $run = [pscustomobject]@{ Name = $Name; Process = $process; Log = $log }
    $runs.Add($run)
    return $run
}

function Stop-TrialProcess {
    param($Run)

    if ($Run.Process.HasExited) { return }
    if ($Run.Process.CloseMainWindow() -and $Run.Process.WaitForExit(3000)) { return }
    try {
        $Run.Process.Kill()
    } catch [System.InvalidOperationException] {
        if (!$Run.Process.HasExited) { throw }
    }
    if (!$Run.Process.WaitForExit(10000)) {
        throw "Could not stop $($Run.Name) process $($Run.Process.Id). Log: $($Run.Log)"
    }
}

function Read-TrialLog {
    param($Run)

    if (Test-Path -LiteralPath $Run.Log -PathType Leaf) {
        return [string](Get-Content -Raw -LiteralPath $Run.Log)
    }
    return ''
}

function Wait-TrialCheckpoint {
    param($Run, [string]$Pattern, [int]$AfterOffset = 0)

    $timer = [System.Diagnostics.Stopwatch]::StartNew()
    $regex = [regex]::new($Pattern)
    do {
        $raw = Read-TrialLog $Run
        if ($raw.Length -ge $AfterOffset) {
            $checkpoint = $regex.Match($raw, $AfterOffset)
            if ($checkpoint.Success) {
                Write-Host "$($Run.Name) observed $($checkpoint.Value)"
                return
            }
        }
        if ($Run.Process.HasExited) {
            throw "$($Run.Name) exited with code $($Run.Process.ExitCode) before '$Pattern'. Log: $($Run.Log)"
        }
        Start-Sleep -Milliseconds 250
    } while ($timer.Elapsed.TotalSeconds -lt $TimeoutSeconds)
    throw "$($Run.Name) timed out waiting for '$Pattern'. Log: $($Run.Log)"
}

Write-Host "LAN trial logs: $logDir"
try {
    $hostRun = Start-TrialProcess -Name Host -Url "${map}?listen" -ExtraArguments @("-port=$Port", '-multihome=127.0.0.1')
    Wait-TrialCheckpoint $hostRun 'LAN trial role=Host\b'

    $guestRun = Start-TrialProcess -Name Guest -Url "127.0.0.1:$Port"
    Wait-TrialCheckpoint $guestRun 'LAN trial role=Guest\b'
    Wait-TrialCheckpoint $hostRun 'LAN trial connected=2\b'
    Wait-TrialCheckpoint $guestRun 'LAN trial connected=2\b'
    if ($hostRun.Process.HasExited -or $guestRun.Process.HasExited) {
        throw "A room participant exited before the room check completed. Logs: $logDir"
    }

    $thirdRun = Start-TrialProcess -Name Third -Url "127.0.0.1:$Port"
    Wait-TrialCheckpoint $hostRun 'LAN trial rejected: Room full\b'
    Wait-TrialCheckpoint $thirdRun 'LAN trial failure=[^\r\n]*Room full\b'
    if ((Read-TrialLog $thirdRun) -cmatch 'LAN trial role=Guest\b') {
        throw "A third player entered the room. Log: $($thirdRun.Log)"
    }
    Stop-TrialProcess $thirdRun

    $beforeDisconnect = (Read-TrialLog $hostRun).Length
    Stop-TrialProcess $guestRun
    Wait-TrialCheckpoint $hostRun 'LAN trial connected=1\b' -AfterOffset $beforeDisconnect

    $beforeRejoin = (Read-TrialLog $hostRun).Length
    $rejoinRun = Start-TrialProcess -Name Rejoin -Url "127.0.0.1:$Port"
    Wait-TrialCheckpoint $rejoinRun 'LAN trial role=Guest\b'
    Wait-TrialCheckpoint $hostRun 'LAN trial connected=2\b' -AfterOffset $beforeRejoin
    Wait-TrialCheckpoint $rejoinRun 'LAN trial connected=2\b'
    Stop-TrialProcess $rejoinRun
    Stop-TrialProcess $hostRun

    $soloRun = Start-TrialProcess -Name Standalone -Url $map -ExtraArguments @('-RegimentMissionSmoke')
    if (!$soloRun.Process.WaitForExit($TimeoutSeconds * 1000)) {
        throw "Standalone mission timed out. Log: $($soloRun.Log)"
    }
    $soloLog = Read-TrialLog $soloRun
    if ($soloRun.Process.ExitCode -ne 0 -or
        $soloLog -cnotmatch 'RegimentMission advanced: tick=\d+ aligned=1 action=1' -or
        $soloLog -cmatch 'LAN trial role=(?:Host|Guest)\b') {
        throw "Standalone mission did not advance in local mode. Exit: $($soloRun.Process.ExitCode). Log: $($soloRun.Log)"
    }
    Write-Host "Verified loopback roles, capacity rejection, disconnect and rejoin, and standalone mission progress. Logs: $logDir"
} finally {
    for ($index = $runs.Count - 1; $index -ge 0; $index--) {
        try {
            Stop-TrialProcess $runs[$index]
        } catch {
            Write-Warning $_
        }
    }
}
