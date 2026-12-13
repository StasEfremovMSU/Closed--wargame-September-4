$ErrorActionPreference = 'Stop'
$originals = Join-Path $PSScriptRoot 'raw'
New-Item -ItemType Directory -Force $originals | Out-Null
$assetNames = @(
    'all_orc_commander_audio_files_0.zip',
    'monster_sfx_pack.zip',
    'yelling sounds.zip',
    'silent_beast_growl_1.mp3',
    'silent_beast_growl_3.mp3',
    'war_horns.mp3',
    'magical_1_0.ogg',
    'magical_3.ogg',
    'magical_5.ogg',
    'magical_7_0.ogg',
    'sand-spell.flac',
    'Black Powder.wav',
    'horde_war_drums_by_william_hector.wav'
)
$base = 'https://opengameart.org/sites/default/files/'
foreach ($name in $assetNames) {
    & curl.exe -fsSL --retry 2 --max-time 240 ($base + [uri]::EscapeDataString($name)) -o (Join-Path $originals $name)
    if ($LASTEXITCODE -ne 0) { throw "Download failed for $name" }
}
$riverExcerpt = Join-Path $originals 'river_excerpt.wav'
& curl.exe -fsSL --retry 2 --max-time 240 --range 0-3500000 ($base + 'park_ambience_river.wav') -o $riverExcerpt
if ($LASTEXITCODE -ne 0 -or (Get-Item -LiteralPath $riverExcerpt).Length -lt 2500000) {
    throw 'The river recording excerpt needs at least 2,500,000 bytes.'
}
