# Builds planetgen with MSVC: powershell -ExecutionPolicy Bypass -File build.ps1 -Root <project> -Out <folder>
param([string]$Root, [string]$Out)
$ErrorActionPreference = 'Stop'
New-Item -ItemType Directory -Force -Path $Out | Out-Null
$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
$vsPath = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
$lines = @('/nologo', '/std:c++20', '/EHsc', '/W4', '/WX', '/permissive-', '/utf-8', '/O2', '/Ob3', '/arch:AVX2', '/fp:fast', '/MD', '/DNDEBUG', '/D_CRT_SECURE_NO_WARNINGS', '/Feplanetgen.exe')
$lines += '/I"' + (Join-Path $Root 'Source\AstroCore\Public') + '"'
$lines += '/I"' + (Join-Path $Root 'Source\TerrainCore\Public') + '"'
foreach ($file in @((Join-Path $PSScriptRoot 'planetgen.cpp'), (Join-Path $Root 'Source\TerrainCore\Private\Terrain\Noise.cpp'), (Join-Path $Root 'Source\TerrainCore\Private\Terrain\CubeSphere.cpp'), (Join-Path $Root 'Source\TerrainCore\Private\Terrain\MappedFile.cpp'))) {
    $lines += '"' + $file + '"'
}
Set-Content -Path (Join-Path $Out 'build.rsp') -Value $lines -Encoding ASCII
$bat = "@echo off`r`nset `"PATH=$(Split-Path $vswhere);%PATH%`"`r`ncall `"$vsPath\VC\Auxiliary\Build\vcvars64.bat`" >nul || exit /b 1`r`ncd /d `"$Out`" || exit /b 1`r`ncl @build.rsp"
Set-Content -Path (Join-Path $Out 'build.bat') -Value $bat -Encoding ASCII
& cmd.exe /c (Join-Path $Out 'build.bat')
exit $LASTEXITCODE
