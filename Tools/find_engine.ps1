# Finds Unreal Engine 5.8 on this PC, for ue.ps1, shots.ps1 and warm_shaders.ps1 (dot-source it).
#
# Looks in $Preferred (usually $env:PLANETSIM_UE_ROOT), then the Epic Launcher's install list, then
# common install folders on every drive. So a new PC needs no setup when the engine came from the
# launcher, wherever it went.

function Test-UnrealRoot([string]$Path) {
    return $Path -and (Test-Path (Join-Path $Path 'Engine\Binaries\Win64\UnrealEditor.exe'))
}

function Find-UnrealRoot([string]$Preferred, [string]$Version = '5.8') {
    if (Test-UnrealRoot $Preferred) { return $Preferred }

    $launcherList = Join-Path $env:ProgramData 'Epic\UnrealEngineLauncher\LauncherInstalled.dat'
    if (Test-Path $launcherList) {
        $installs = (Get-Content $launcherList -Raw | ConvertFrom-Json).InstallationList
        foreach ($install in $installs) {
            if ($install.AppName -eq "UE_$Version" -and (Test-UnrealRoot $install.InstallLocation)) {
                return $install.InstallLocation
            }
        }
    }

    foreach ($drive in Get-PSDrive -PSProvider FileSystem) {
        foreach ($folder in @("Program Files\Epic Games\UE_$Version", "Epic Games\UE_$Version", "UE\UE_$Version", "UE_$Version")) {
            $candidate = Join-Path $drive.Root $folder
            if (Test-UnrealRoot $candidate) { return $candidate }
        }
    }
    throw "Unreal Engine $Version not found. Set PLANETSIM_UE_ROOT to the folder that contains 'Engine'."
}
