param(
    [string]$Compiler = "",
    [switch]$Package
)

$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $MyInvocation.MyCommand.Path
$imgui = Join-Path $root "third_party\imgui"

function Resolve-MinGW32Compiler {
    param([string]$Requested)

    $candidates = @()
    if ($Requested) { $candidates += $Requested }
    if ($env:MINGW32_GXX) { $candidates += $env:MINGW32_GXX }
    $candidates += @(
        "D:\mingw32\bin\g++.exe",
        "C:\mingw32\bin\g++.exe",
        "C:\msys64\mingw32\bin\g++.exe"
    )

    foreach ($cmdName in @("i686-w64-mingw32-g++.exe", "i686-w64-mingw32-g++", "g++.exe", "g++")) {
        $found = Get-Command $cmdName -ErrorAction SilentlyContinue
        if ($found) { $candidates += $found.Source }
    }

    foreach ($cand in ($candidates | Select-Object -Unique)) {
        if (-not $cand -or -not (Test-Path $cand)) { continue }
        $machine = (& $cand -dumpmachine 2>$null)
        if ($machine -and ($machine -match "^(i[3-6]86|mingw32)")) {
            return $cand
        }
    }

    throw "32-bit MinGW-w64 g++ (i686-w64-mingw32) not found. Pass -Compiler <path> or set `$env:MINGW32_GXX."
}

$gxx = Resolve-MinGW32Compiler -Requested $Compiler
Write-Host "[*] Using 32-bit compiler: $gxx ($(& $gxx -dumpmachine))"

$commonFlags = @(
    "-std=c++20", "-O2", "-Wall", "-Wextra",
    "-finput-charset=UTF-8", "-fexec-charset=UTF-8",
    "-static", "-static-libgcc", "-static-libstdc++"
)

$dllSources = @(
    (Join-Path $imgui "imgui.cpp"),
    (Join-Path $imgui "imgui_draw.cpp"),
    (Join-Path $imgui "imgui_tables.cpp"),
    (Join-Path $imgui "imgui_widgets.cpp"),
    (Join-Path $imgui "imgui_impl_win32.cpp"),
    (Join-Path $imgui "imgui_impl_dx9.cpp"),
    (Join-Path $root "src\core\hooks.cpp"),
    (Join-Path $root "src\features\spread.cpp"),
    (Join-Path $root "src\features\prediction.cpp"),
    (Join-Path $root "src\features\hitbox_autowall.cpp"),
    (Join-Path $root "src\features\antiaim.cpp"),
    (Join-Path $root "src\features\speed.cpp"),
    (Join-Path $root "src\features\aimbot.cpp"),
    (Join-Path $root "src\features\movement.cpp"),
    (Join-Path $root "src\features\esp.cpp"),
    (Join-Path $root "src\features\fx.cpp"),
    (Join-Path $root "src\features\radar.cpp"),
    (Join-Path $root "src\ui\menu.cpp"),
    (Join-Path $root "src\main.cpp")
)

$relDir = Join-Path $root "release"
$stageDir = Join-Path $relDir "L4D2-Suite-v2.4-win32"
if ($Package) {
    if (Test-Path $stageDir) { Remove-Item -Recurse -Force $stageDir }
    New-Item -ItemType Directory -Force -Path $stageDir | Out-Null
    $outDll = Join-Path $stageDir "l4d2_suite.dll"
    $outExe = Join-Path $stageDir "l4d2_injector.exe"
} else {
    $outDll = Join-Path $root "l4d2_suite.dll"
    $outExe = Join-Path $root "l4d2_injector.exe"
}

Write-Host "[*] Building l4d2_suite.dll ..."
& $gxx @commonFlags -shared -I$imgui -I$root @dllSources -o $outDll -ld3d9 -lgdi32 -limm32 -ldwmapi -lwinmm
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

Write-Host "[*] Building l4d2_injector.exe ..."
& $gxx @commonFlags -municode (Join-Path $root "src\injector.cpp") -o $outExe
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

Write-Host "[+] Build succeeded:"
Get-Item $outDll, $outExe | Select-Object Name, Length, LastWriteTime

if ($Package) {
    $zipPath = Join-Path $relDir "L4D2-Suite-v2.4-win32.zip"
    if (Test-Path $zipPath) { Remove-Item -Force $zipPath }

    Copy-Item (Join-Path $root "README.md"), (Join-Path $root "LICENSE") -Destination $stageDir
    Compress-Archive -Path (Join-Path $stageDir "*") -DestinationPath $zipPath

    # Also refresh root binaries if not locked by a running game process
    try { Copy-Item $outDll (Join-Path $root "l4d2_suite.dll") -Force -ErrorAction Stop } catch { Write-Host "[!] Skipped overwriting root l4d2_suite.dll (file is currently loaded by left4dead2.exe)" }
    try { Copy-Item $outExe (Join-Path $root "l4d2_injector.exe") -Force -ErrorAction Stop } catch {}

    Remove-Item -Recurse -Force $stageDir

    Write-Host "[+] Release archive created:"
    Get-Item $zipPath | Select-Object Name, Length, LastWriteTime
}
