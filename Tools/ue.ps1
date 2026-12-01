# PlanetSim Unreal helper.
#
#   powershell -ExecutionPolicy Bypass -File Tools\ue.ps1 build         # compile PlanetSimEditor
#   powershell -ExecutionPolicy Bypass -File Tools\ue.ps1 test          # build, then run automation tests
#   powershell -ExecutionPolicy Bypass -File Tools\ue.ps1 editor        # open the project in the editor
#   powershell -ExecutionPolicy Bypass -File Tools\ue.ps1 projectfiles  # generate the Visual Studio solution
#   powershell -ExecutionPolicy Bypass -File Tools\ue.ps1 content       # build, then regenerate Content/ assets (Tools/Content/make_assets.py)
#
# The engine is found from $env:PLANETSIM_UE_ROOT, then the Epic Launcher's
# install list, then common install folders on every drive.
param(
    [Parameter(Position = 0)]
    [ValidateSet('build', 'test', 'editor', 'projectfiles', 'content')]
    [string]$Command = 'build',
    [ValidateSet('Development', 'DebugGame')]
    [string]$Config = 'Development',
    [string]$TestFilter = 'PlanetSim',
    [string]$EngineRoot = $env:PLANETSIM_UE_ROOT
)

$ErrorActionPreference = 'Stop'
$EngineVersion = '5.8'
$root = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$uproject = Join-Path $root 'PlanetSim.uproject'

function Test-EngineRoot([string]$Path) {
    return $Path -and (Test-Path (Join-Path $Path 'Engine\Binaries\Win64\UnrealEditor.exe'))
}

function Find-EngineRoot {
    if (Test-EngineRoot $EngineRoot) { return $EngineRoot }

    $launcherList = Join-Path $env:ProgramData 'Epic\UnrealEngineLauncher\LauncherInstalled.dat'
    if (Test-Path $launcherList) {
        $installs = (Get-Content $launcherList -Raw | ConvertFrom-Json).InstallationList
        foreach ($install in $installs) {
            if ($install.AppName -eq "UE_$EngineVersion" -and (Test-EngineRoot $install.InstallLocation)) {
                return $install.InstallLocation
            }
        }
    }

    foreach ($drive in Get-PSDrive -PSProvider FileSystem) {
        foreach ($folder in @("Program Files\Epic Games\UE_$EngineVersion", "Epic Games\UE_$EngineVersion", "UE\UE_$EngineVersion", "UE_$EngineVersion")) {
            $candidate = Join-Path $drive.Root $folder
            if (Test-EngineRoot $candidate) { return $candidate }
        }
    }
    throw "Unreal Engine $EngineVersion not found. Set PLANETSIM_UE_ROOT to the folder that contains 'Engine'."
}

function Invoke-Build {
    $buildBat = Join-Path $engine 'Engine\Build\BatchFiles\Build.bat'
    & $buildBat PlanetSimEditor Win64 $Config "-Project=$uproject" -WaitMutex -NoHotReloadFromIDE
    if ($LASTEXITCODE -ne 0) { throw "Build failed (exit code $LASTEXITCODE)." }
}

$engine = Find-EngineRoot
Write-Host "Unreal Engine: $engine"

switch ($Command) {
    'build' {
        Invoke-Build
    }
    'projectfiles' {
        $buildBat = Join-Path $engine 'Engine\Build\BatchFiles\Build.bat'
        & $buildBat -ProjectFiles "-Project=$uproject" -Game -Progress
        exit $LASTEXITCODE
    }
    'content' {
        Invoke-Build
        $editorCmd = Join-Path $engine 'Engine\Binaries\Win64\UnrealEditor-Cmd.exe'
        $script = Join-Path $root 'Tools\Content\make_assets.py'
        $logFile = Join-Path $root 'Saved\Logs\MakeAssets.log'
        $arguments = @("`"$uproject`"", '-run=pythonscript', "-script=`"$script`"", '-unattended', '-nopause', '-nosplash', '-NullRHI', '-NoSound', "-abslog=`"$logFile`"")
        Write-Host 'Generating assets...'
        $process = Start-Process -FilePath $editorCmd -ArgumentList $arguments -NoNewWindow -Wait -PassThru
        $log = Get-Content $logFile
        $log | Select-String -Pattern 'PlanetSimAssets|Error' | ForEach-Object { Write-Host $_.Line }
        if (-not ($log | Select-String -Pattern 'PlanetSimAssets: done')) { throw "Asset generation failed (editor exit code $($process.ExitCode))." }
        exit 0
    }
    'editor' {
        Start-Process -FilePath (Join-Path $engine 'Engine\Binaries\Win64\UnrealEditor.exe') -ArgumentList "`"$uproject`""
    }
    'test' {
        Invoke-Build
        $logDir = Join-Path $root 'Saved\Logs'
        New-Item -ItemType Directory -Force -Path $logDir | Out-Null
        $logFile = Join-Path $logDir 'AutomationTests.log'
        if (Test-Path $logFile) { Remove-Item $logFile }

        $editorCmd = Join-Path $engine 'Engine\Binaries\Win64\UnrealEditor-Cmd.exe'
        $arguments = @(
            "`"$uproject`"",
            "-ExecCmds=`"Automation RunTests $TestFilter;Quit`"",
            '-TestExit="Automation Test Queue Empty"',
            '-unattended', '-nopause', '-nosplash', '-NullRHI', '-NoSound',
            "-abslog=`"$logFile`""
        )
        Write-Host "Running automation tests matching '$TestFilter'..."
        $process = Start-Process -FilePath $editorCmd -ArgumentList $arguments -NoNewWindow -Wait -PassThru

        if (-not (Test-Path $logFile)) { throw "No log written to $logFile (editor exit code $($process.ExitCode))." }
        $log = Get-Content $logFile
        $results = $log | Select-String -Pattern 'Test Completed\. Result=\{(\w+)\} Name=\{([^}]*)\} Path=\{([^}]*)\}'
        $passed = 0
        $failed = 0
        foreach ($match in $results) {
            $result = $match.Matches[0].Groups[1].Value
            $path = $match.Matches[0].Groups[3].Value
            if ($result -eq 'Success') {
                $passed++
            } else {
                $failed++
                Write-Host "[$result] $path" -ForegroundColor Red
            }
        }
        $log | Select-String -Pattern 'Error: ' | Select-Object -First 40 | ForEach-Object { Write-Host $_.Line -ForegroundColor Red }

        Write-Host ""
        Write-Host "$($passed + $failed) automation tests: $passed passed, $failed failed. Log: $logFile"
        if ($results.Count -eq 0) {
            Write-Host 'No test results found in the log.' -ForegroundColor Red
            exit 1
        }
        if ($failed -gt 0) { exit 1 }
        exit 0
    }
}
