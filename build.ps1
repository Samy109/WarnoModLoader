# Builds the loader, example mods and tests into .\dist  (needs Visual Studio C++).
$ErrorActionPreference = 'Stop'
$root = $PSScriptRoot
$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
$vs = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (-not $vs) { throw 'Visual Studio with the C++ x64 tools was not found.' }
$vcvars = Join-Path $vs 'VC\Auxiliary\Build\vcvars64.bat'

$obj = Join-Path $root 'build'
$dist = Join-Path $root 'dist'
New-Item -ItemType Directory -Force $obj, "$dist\wml\mods", "$dist\tests" | Out-Null

function Invoke-Cl([string]$name, [string]$arguments) {
    $dir = Join-Path $obj $name
    New-Item -ItemType Directory -Force $dir | Out-Null
    cmd /c "`"$vcvars`" >nul 2>&1 && cd /d `"$dir`" && cl /nologo /std:c++17 /O2 /EHsc /W3 /MT /utf-8 $arguments"
    if ($LASTEXITCODE -ne 0) { throw "build failed: $name" }
}

$l = "$root\loader"
$thunk = "$obj\thunk.obj"
cmd /c "`"$vcvars`" >nul 2>&1 && ml64 /nologo /c /Fo`"$thunk`" `"$l\thunk.asm`""
if ($LASTEXITCODE -ne 0) { throw 'build failed: thunk.asm' }
$core = ('hook', 'image', 'observe', 'events', 'bindings', 'runtime' | ForEach-Object { "`"$l\$_.cpp`"" }) -join ' '
$core = "$core `"$thunk`""
Invoke-Cl 'loader' "/LD `"$l\loader.cpp`" $core /I`"$root\include`" /Fe:`"$dist\XINPUT9_1_0.dll`" /link /DEF:`"$l\xinput.def`""

Get-ChildItem "$root\mods" -Directory | ForEach-Object {
    Invoke-Cl $_.Name "/LD `"$($_.FullName)\mod.cpp`" /I`"$root\include`" /Fe:`"$dist\wml\mods\$($_.Name).dll`""
}

Invoke-Cl 'tests' "`"$root\tests\tests.cpp`" $core /I`"$root\include`" /Fe:`"$dist\tests\wml_tests.exe`""

Copy-Item "$root\wml.ini" "$dist\wml\wml.ini" -Force

# Start-up test: a stand-in program loads the proxy the same way the game does.
$hostDir = "$dist\tests\host"
New-Item -ItemType Directory -Force "$hostDir\wml\mods" | Out-Null
Invoke-Cl 'host' "/MD `"$root\tests\host.cpp`" /Fe:`"$hostDir\host.exe`" /link xinput9_1_0.lib"
# Test variant of the loader without the game-build check (never installed).
Invoke-Cl 'loader_test' "/LD /DWML_TEST_HOST `"$l\loader.cpp`" $core /I`"$root\include`" /Fe:`"$hostDir\XINPUT9_1_0.dll`" /link /DEF:`"$l\xinput.def`""
Copy-Item "$dist\wml\mods\hello.dll" "$hostDir\wml\mods" -Force
Copy-Item "$root\wml.ini" "$hostDir\wml" -Force
Remove-Item "$hostDir\wml\wml.log" -ErrorAction SilentlyContinue
& "$hostDir\host.exe"
if ($LASTEXITCODE -ne 0) { throw 'start-up test: stand-in program failed' }
$log = Get-Content "$hostDir\wml\wml.log" -Raw
if ($log -notmatch 'hello: loaded' -or $log -notmatch 'start-up complete') { throw "start-up test failed:`n$log" }
Write-Output 'Start-up test passed'
Write-Output "Build OK -> $dist"
