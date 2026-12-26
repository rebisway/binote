# Binote - www.rebisway.com - contact@rebisway.com
# Copyright (C) 2026 Thomas Gourgnier
# SPDX-License-Identifier: AGPL-3.0-or-later
#
# Builds the Windows release: dist\Binote-<version>-win64.zip and, when Inno Setup 6 is installed,
# dist\Binote-<version>-setup.exe. The version comes from binote-app\src\common\version.h.
#
#   powershell -ExecutionPolicy Bypass -File installer\make-release.ps1 [-SkipBuild] [-NoSetup]
#
#   -SkipBuild  packages bin\Release as it is
#   -NoSetup    writes the zip only

param([switch]$SkipBuild, [switch]$NoSetup)

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$bin = Join-Path $root 'bin\Release'
$dist = Join-Path $root 'dist'

$header = Get-Content (Join-Path $root 'binote-app\src\common\version.h') -Raw
if ($header -notmatch '#define\s+BINOTE_VERSION\s+"([^"]+)"') { throw 'BINOTE_VERSION not found in version.h' }
$version = $Matches[1]
$iss = Join-Path $PSScriptRoot 'binote.iss'
if ((Get-Content $iss -Raw) -notmatch ('#define\s+AppVersion\s+"' + [regex]::Escape($version) + '"')) {
	throw "AppVersion of installer\binote.iss differs from version.h ($version)"
}
Write-Host "Binote $version"

if (-not $SkipBuild) {
	$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
	if (-not (Test-Path $vswhere)) { throw 'Visual Studio not found (vswhere.exe)' }
	$msbuild = & $vswhere -latest -prerelease -products * -requires Microsoft.Component.MSBuild -find 'MSBuild\**\Bin\MSBuild.exe' | Select-Object -First 1
	if (-not $msbuild) { throw 'MSBuild not found' }
	& $msbuild (Join-Path $root 'binote.sln') /t:Rebuild /p:Configuration=Release /p:Platform=x64 /m /nologo /v:minimal
	if ($LASTEXITCODE -ne 0) { throw "Build failed ($LASTEXITCODE)" }
}

# Same content as the [Files] section of binote.iss
$folders = 'dict', 'fonts', 'icons', 'lang', 'lexicon', 'typography', 'scripts', 'grammar-engine'
$files = (Join-Path $bin 'binote.exe'), (Join-Path $root 'LICENSE'), (Join-Path $root 'README.md')
foreach ($path in @($files) + @($folders | ForEach-Object { Join-Path $bin $_ })) {
	if (-not (Test-Path $path)) { throw "Missing: $path" }
}

New-Item -ItemType Directory -Force $dist | Out-Null
$name = "Binote-$version"
$stage = Join-Path $dist 'stage'
if (Test-Path $stage) { Remove-Item -Recurse -Force $stage }
$target = Join-Path $stage $name
New-Item -ItemType Directory -Force $target | Out-Null
Copy-Item $files $target
foreach ($folder in $folders) { Copy-Item -Recurse (Join-Path $bin $folder) $target }
Get-ChildItem $target -Recurse -Directory -Filter '__pycache__' | Remove-Item -Recurse -Force

# tar.exe of Windows writes "/" in the paths of the zip (Compress-Archive of PowerShell 5.1 does not)
$zip = Join-Path $dist "$name-win64.zip"
if (Test-Path $zip) { Remove-Item -Force $zip }
& "$env:SystemRoot\System32\tar.exe" -a -c -f $zip -C $stage $name
if ($LASTEXITCODE -ne 0) { throw "Zip failed ($LASTEXITCODE)" }
Remove-Item -Recurse -Force $stage
Write-Host "Written: $zip"

if (-not $NoSetup) {
	$iscc = @(${env:ProgramFiles(x86)}, $env:ProgramFiles, "$env:LOCALAPPDATA\Programs") |
		ForEach-Object { Join-Path $_ 'Inno Setup 6\ISCC.exe' } | Where-Object { Test-Path $_ } | Select-Object -First 1
	if ($iscc) {
		& $iscc /Q $iss
		if ($LASTEXITCODE -ne 0) { throw "Inno Setup failed ($LASTEXITCODE)" }
		Write-Host "Written: $(Join-Path $dist "$name-setup.exe")"
	} else {
		Write-Warning 'Inno Setup 6 not found: no installer'
	}
}
