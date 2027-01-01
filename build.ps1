# Builds the game. -Fresh starts over, -Tests builds the unit tests and runs them (no game is needed for that), -KeepGoing collects all errors.
# -Fill builds a second program in build\win64-fill that has a pattern in all local variables without a value: the matches of Tests/Lan/regression.ps1 must stay the same with it.
# -Preview gives the program the name of a preview, with settings and saves of its own.
param([switch]$Fresh, [switch]$Tests, [switch]$KeepGoing, [switch]$Fill, [switch]$Preview, [string[]]$Target = 'z_generals', [string]$Installed = 'F:\ZH-LAN-Build\vc\man\inst')
$ErrorActionPreference = 'Stop'
$root = $PSScriptRoot; $build = "$root\build\win64$($Fill ? '-fill' : '')"
if (-not $env:VCPKG_ROOT) { $env:VCPKG_ROOT = 'F:\ZH-LAN-Build\vc\vcpkg' }
$vcvars = Get-ChildItem 'C:\Program Files\Microsoft Visual Studio','C:\Program Files (x86)\Microsoft Visual Studio' -Recurse -Depth 5 -Filter vcvars64.bat -ErrorAction Ignore |
	Sort-Object FullName -Descending | Select-Object -First 1
if (-not $vcvars) { throw 'Kein Visual Studio mit C++ gefunden.' }
cmd /c "`"$($vcvars.FullName)`" >nul 2>&1 && set" | ForEach-Object { if ($_ -match '^([^=]+)=(.*)$') { Set-Item "env:$($Matches[1])" $Matches[2] } }
$tools = Get-ChildItem "$env:VCPKG_ROOT\..\dl\tools" -Recurse -Depth 4 -Include cmake.exe, ninja.exe -ErrorAction Ignore
# The copies of vcpkg come first, those of older Visual Studio versions are too old.
$cmake = ($tools | Where-Object Name -eq cmake.exe | Select-Object -First 1).FullName ?? (Get-Command cmake -ErrorAction Ignore).Source
$ninja = ($tools | Where-Object Name -eq ninja.exe | Select-Object -First 1).FullName ?? (Get-Command ninja -ErrorAction Ignore).Source
if ($Tests -and -not $PSBoundParameters.ContainsKey('Target')) { $Target = 'z_googletest', 'graphics_driver_test', 'physics_test' }
(Get-Process -Id $PID).PriorityClass = 'BelowNormal' # the computer stays usable
if ($Fresh -and (Test-Path $build)) { Remove-Item $build -Recurse -Force }
# Sources of the libraries that were loaded once are used again, also those of the main copy when this is a git worktree.
$deps = "$root\build\deps", "$(git -C $root rev-parse --path-format=absolute --git-common-dir)\..\build\deps" | Where-Object { Test-Path $_ } | Select-Object -First 1
$have = if ($deps) { Get-ChildItem $deps -Directory -Filter *-src -ErrorAction Ignore | ForEach-Object { "-DFETCHCONTENT_SOURCE_DIR_$(($_.Name -replace '-src$').ToUpper())=$($_.FullName)" } }
$isPreview = (Test-Path "$build\CMakeCache.txt") -and (Select-String -Quiet 'PRODUCT_PREVIEW:BOOL=ON' "$build\CMakeCache.txt")
$hasTests = (Test-Path "$build\CMakeCache.txt") -and (Select-String -Quiet 'RTS_BUILD_OPTION_TESTS:BOOL=ON' "$build\CMakeCache.txt")
if (-not (Test-Path "$build\build.ninja") -or ($Tests -and -not $hasTests) -or $isPreview -ne $Preview) {
	& $cmake -S $root -B $build -G Ninja "-DCMAKE_MAKE_PROGRAM=$ninja" -DCMAKE_BUILD_TYPE=RelWithDebInfo "-DCMAKE_TOOLCHAIN_FILE=$env:VCPKG_ROOT\scripts\buildsystems\vcpkg.cmake" `
		-DVCPKG_MANIFEST_MODE=OFF "-DVCPKG_INSTALLED_DIR=$Installed" -DVCPKG_TARGET_TRIPLET=x64-windows -DCMAKE_MSVC_DEBUG_INFORMATION_FORMAT=Embedded -DCMAKE_MSVC_RUNTIME_LIBRARY=MultiThreadedDLL `
		"-DRTS_FLAGS=/W3$($Fill ? ';-d1initAll:Mask255;-d1initAll:FillPattern1' : '')" -DSAGE_USE_DX8=ON -DSAGE_USE_GLM=ON -DSAGE_USE_MINIAUDIO=ON -DSAGE_USE_OPENAL=OFF -DSAGE_USE_SDL3=ON -DRTS_BUILD_OPTION_FFMPEG=ON $have "-DRTS_BUILD_OPTION_TESTS=$($Tests ? 'ON' : 'OFF')" "-DPRODUCT_PREVIEW=$($Preview ? 'ON' : 'OFF')"
	if ($LASTEXITCODE) { exit $LASTEXITCODE }
}
$jobs = [Math]::Max(2, [Environment]::ProcessorCount - 4)
if ($KeepGoing) { & $ninja -C $build -j $jobs -k 0 $Target } else { & $ninja -C $build -j $jobs $Target }
if ($LASTEXITCODE -or -not $Tests) { exit $LASTEXITCODE }
$env:PATH = "$build\Game;$build\_deps\sdl3-build;$build\_deps\sdl3_image-build;$env:PATH"
$bad = 0
foreach ($exe in Get-ChildItem "$build\Tests" -Recurse -Filter *test.exe) {
	"== $($exe.BaseName)"
	& $exe.FullName --gtest_brief=1
	if ($LASTEXITCODE) { $bad++ }
}
exit $bad
