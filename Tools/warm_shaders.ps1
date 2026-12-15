# Runs the game until the clouds are drawn (their shaders have compiled), then closes it.
#
#   powershell -ExecutionPolicy Bypass -File Tools\warm_shaders.ps1
#
# Useful after editing Shaders\Private\Cloud*.us? or running `ue.ps1 content`: shots taken before
# they have compiled show no clouds. Prints compile errors if there are any. (The old volumetric
# clouds, ps.NewClouds 0, took 10-20 minutes; ours take a few.)
param([int]$TimeoutMinutes = 55)

$root = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$editor = $null
foreach ($candidate in @($env:PLANETSIM_UE_ROOT, 'G:\UE\UE_5.8', 'C:\Program Files\Epic Games\UE_5.8')) {
    if ($candidate -and (Test-Path (Join-Path $candidate 'Engine\Binaries\Win64\UnrealEditor.exe'))) {
        $editor = Join-Path $candidate 'Engine\Binaries\Win64\UnrealEditor.exe'
        break
    }
}
if (-not $editor) { throw 'Unreal Editor not found; set PLANETSIM_UE_ROOT.' }

$log = Join-Path $root 'Saved\Logs\PlanetSim.log'
$started = Get-Date
$process = Start-Process -FilePath $editor -PassThru -ArgumentList @("`"$root\PlanetSim.uproject`"", '/Engine/Maps/Entry?mode=flight?craft=Orbiter2',
    '-game', '-windowed', '-ResX=960', '-ResY=540', '-unattended', '-PsCommands="PsQuality 1"')
$pattern = 'Clouds near the camera: ready 1|Clouds: shaders ready|M_VolumetricClouds:|Failed to compile'
$found = $false
while (-not $process.HasExited -and ((Get-Date) - $started).TotalMinutes -lt $TimeoutMinutes) {
    Start-Sleep -Seconds 15
    # Only lines of this run: the log is replaced when the game starts.
    if ((Test-Path $log) -and (Get-Item $log).LastWriteTime -gt $started -and (Select-String -Path $log -Pattern $pattern -Quiet)) { $found = $true; break }
}
if ($found) { Start-Sleep -Seconds 15 }
Select-String -Path $log -Pattern $pattern | Select-Object -Last 8 | ForEach-Object { $_.Line }
"{0} after {1:N0} min" -f $(if ($found) { 'Finished' } elseif ($process.HasExited) { 'The game closed early' } else { 'Timed out' }), ((Get-Date) - $started).TotalMinutes
if (-not $process.HasExited) { $process.Kill() }
if (-not $found) { exit 1 }
