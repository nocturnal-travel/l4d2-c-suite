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
    (Join-Path $root "src\features\assist.cpp"),
    (Join-Path $root "src\features\fastuse.cpp"),
    (Join-Path $root "src\features\speed.cpp"),
    (Join-Path $root "src\features\aimbot.cpp"),
    (Join-Path $root "src\features\movement.cpp"),
    (Join-Path $root "src\features\esp.cpp"),
    (Join-Path $root "src\features\fx.cpp"),
    (Join-Path $root "src\features\radar.cpp"),
    (Join-Path $root "src\ui\menu.cpp"),
    (Join-Path $root "src\main.cpp")
)

function Move-BuildArtifact {
    param([string]$Source, [string]$Destination)

    if ([IO.File]::Exists($Destination)) {
        [IO.File]::Replace($Source, $Destination, [NullString]::Value)
    } else {
        [IO.File]::Move($Source, $Destination)
    }
}

function Publish-RootBinary {
    param([string]$Source, [string]$Destination)

    $pending = "$Source.publish"
    try {
        # Windows can rename a loaded image, so check that it permits writes first.
        if ([IO.File]::Exists($Destination)) {
            $output = [IO.File]::Open($Destination, [IO.FileMode]::Open, [IO.FileAccess]::Write,
                                      ([IO.FileShare]::ReadWrite -bor [IO.FileShare]::Delete))
            $output.Dispose()
        }
        [IO.File]::Copy($Source, $pending)
        Move-BuildArtifact -Source $pending -Destination $Destination
        return $true
    } catch {
        Write-Warning "Could not update $Destination. $($_.Exception.Message)"
        return $false
    } finally {
        Remove-Item -LiteralPath $pending -ErrorAction SilentlyContinue
    }
}

$relDir = Join-Path $root "release"
$stageDir = Join-Path $relDir ("build-" + [guid]::NewGuid().ToString("N"))
New-Item -ItemType Directory -Path $stageDir -Force | Out-Null
$outDll = Join-Path $stageDir "l4d2_suite.dll"
$outExe = Join-Path $stageDir "l4d2_injector.exe"
$keepStage = $false

try {
    Write-Host "[*] Building l4d2_suite.dll ..."
    & $gxx @commonFlags -shared -I$imgui -I$root @dllSources -o $outDll -ld3d9 -lgdi32 -limm32 -ldwmapi -lwinmm
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

    Write-Host "[*] Building l4d2_injector.exe ..."
    & $gxx @commonFlags -municode (Join-Path $root "src\injector.cpp") -o $outExe
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

    $builtFiles = Get-Item -LiteralPath $outDll, $outExe
    $keepStage = $true
    Write-Host "[+] Build succeeded:"
    $builtFiles | Select-Object Name, Length, LastWriteTime

    if ($Package) {
        $zipName = "L4D2-Suite-v2.4-win32.zip"
        $zipPath = Join-Path $relDir $zipName
        $pendingZip = Join-Path $stageDir $zipName
        $packageFiles = @($outDll, $outExe, (Join-Path $root "README.md"), (Join-Path $root "LICENSE"))
        Compress-Archive -LiteralPath $packageFiles -DestinationPath $pendingZip
        Move-BuildArtifact -Source $pendingZip -Destination $zipPath

        Write-Host "[+] Release archive created:"
        Get-Item -LiteralPath $zipPath | Select-Object Name, Length, LastWriteTime
    }

    $rootDll = Join-Path $root "l4d2_suite.dll"
    $rootExe = Join-Path $root "l4d2_injector.exe"
    if ((Publish-RootBinary -Source $outDll -Destination $rootDll) -and
        (Publish-RootBinary -Source $outExe -Destination $rootExe)) {
        $keepStage = $false
    }
} finally {
    if ($keepStage) {
        Write-Warning "New binaries are available in $stageDir"
    } else {
        Get-ChildItem -LiteralPath $stageDir -File | ForEach-Object {
            Remove-Item -LiteralPath $_.FullName
        }
        Remove-Item -LiteralPath $stageDir
    }
}
