param([switch]$Test)

$ErrorActionPreference = 'Stop'

function Assert-BuildStep([string]$Step) {
    if ($LASTEXITCODE -ne 0) {
        throw "$Step failed ($LASTEXITCODE)"
    }
}

$zig = $env:ZIG
$localZig = Join-Path $PSScriptRoot '..\tools\ziglang\zig.exe'
if (!$zig -and (Test-Path $localZig)) {
    $zig = (Resolve-Path $localZig).Path
}
if (!$zig) {
    $zig = (Get-Command zig -ErrorAction SilentlyContinue).Source
}
if (!$zig) {
    throw 'Install Zig 0.14.1 or set ZIG to the path of zig.exe.'
}

Push-Location $PSScriptRoot
try {
    New-Item -ItemType Directory -Force build | Out-Null
    & $zig dlltool -m i386:x86-64 -d src/ViceHook.def -l build/ViceHook.lib
    Assert-BuildStep 'import library'
    & $zig c++ -std=c++17 -fno-sanitize=all -g0 -Os -fno-exceptions -fno-rtti -c src/QuickStart.cpp -o build/QuickStart.obj
    Assert-BuildStep 'compile'
    & $zig cc -shared -s build/QuickStart.obj build/ViceHook.lib -luser32 -o build/QuickStart.dll
    Assert-BuildStep 'link'
    Copy-Item build/QuickStart.dll build/QuickStart.asi -Force
    if ($Test) {
        New-Item -ItemType Directory -Force build/test | Out-Null
        & $zig cc -shared -Os test/host.c test/mock.def -o build/test/ViceHook.dll
        Assert-BuildStep 'test host'
        & $zig dlltool -m i386:x86-64 -d test/mock.def -l build/test/host.lib
        Assert-BuildStep 'test library'
        & $zig cc -Os test/test.c build/test/host.lib -o build/test/test.exe
        Assert-BuildStep 'test program'
        Copy-Item build/QuickStart.asi build/test -Force
        $previousTestMode = $env:FV_TEST_BAD
        Push-Location build/test
        try {
            foreach ($unsupportedBuild in '', '1') {
                $env:FV_TEST_BAD = $unsupportedBuild
                & ./test.exe
                Assert-BuildStep 'test'
            }
        } finally {
            $env:FV_TEST_BAD = $previousTestMode
            Pop-Location
        }
    }
} finally {
    Pop-Location
}
"Built build\QuickStart.asi"
