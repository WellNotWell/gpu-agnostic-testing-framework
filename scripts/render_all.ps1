<#
.SYNOPSIS
    Renders all headless scenes on every available GPU and compares outputs with FLIP.

.DESCRIPTION
    For each adapter index (0, 1, ...):
      - runs GrazingSpec, PathTracer, Supernova with  --adapter N --output results\<name>_gpuN.<ext>
    Then for every pair of adapters runs flip_tool --test gpuA --reference gpuB and prints the verdict.

.PARAMETER BinDir
    Path to the directory containing the renderer and flip_tool executables.
    Defaults to cmake-build-release\bin relative to the script's parent directory.

.PARAMETER AdapterCount
    How many adapters to render on (0-based: 0..AdapterCount-1).
    Defaults to 2.  Pass -AdapterCount 1 to render on GPU 0 only (no FLIP comparison).

.PARAMETER Width
    Render width in pixels.  Default: 1920.

.PARAMETER Height
    Render height in pixels.  Default: 1080.

.PARAMETER FlipVersion
    Which FLIP algorithm to use for comparisons: 1 (flip_tool.exe) or 2 (flip_tool_2.exe).
    Default: 2.

.EXAMPLE
    .\scripts\render_all.ps1
    .\scripts\render_all.ps1 -FlipVersion 1
    .\scripts\render_all.ps1 -AdapterCount 2 -Width 2560 -Height 1440
    .\scripts\render_all.ps1 -BinDir "D:\my\custom\bin"
#>
[CmdletBinding()]
param(
    [string] $BinDir        = "",
    [int]    $AdapterCount  = 2,
    [int]    $Width         = 1920,
    [int]    $Height        = 1080,
    [ValidateSet(1,2)]
    [int]    $FlipVersion   = 2
)

Set-StrictMode -Version Latest
$ErrorActionPreference = "Stop"

# ---------------------------------------------------------------------------
# Resolve paths
# ---------------------------------------------------------------------------
$ProjectRoot = Split-Path -Parent $PSScriptRoot
$ResultsDir  = Join-Path $ProjectRoot "results"

if ($BinDir -eq "") {
    $BinDir = Join-Path $ProjectRoot "cmake-build-release\bin"
}

if (-not (Test-Path $BinDir)) {
    Write-Error "Binary directory not found: $BinDir`nBuild the project first (cmake --build cmake-build-release)."
    exit 1
}

if (-not (Test-Path $ResultsDir)) {
    New-Item -ItemType Directory -Path $ResultsDir | Out-Null
}

# ---------------------------------------------------------------------------
# Scene definitions:  name, executable, output extension
# ---------------------------------------------------------------------------
$Scenes = @(
    [pscustomobject]@{ Name = "hellotriangle"; Exe = "HelloTriangle.exe"; Ext = "png" }
    [pscustomobject]@{ Name = "grazingspec";   Exe = "GrazingSpec.exe";   Ext = "png" }
    [pscustomobject]@{ Name = "pathtracer";    Exe = "PathTracer.exe";    Ext = "png" }
    [pscustomobject]@{ Name = "supernova";     Exe = "Supernova.exe";     Ext = "exr" }
)

# Select FLIP executable based on -FlipVersion
if ($FlipVersion -eq 1) {
    $FlipExe  = Join-Path $BinDir "flip_tool.exe"
    $FlipName = "flip_tool   (v1)"
} else {
    $FlipExe  = Join-Path $BinDir "flip_tool_2.exe"
    $FlipName = "flip_tool_2 (v2)"
}

# ---------------------------------------------------------------------------
# Helper: run a process and BLOCK until it exits (works for both console and
# GUI subsystem exes).  Paths with spaces are quoted automatically.
# ---------------------------------------------------------------------------
function Invoke-Renderer {
    param([string]$Exe, [string[]]$ArgList)
    # Build a properly-quoted argument string so paths that contain spaces
    # survive the Start-Process command-line construction.
    $argStr = ($ArgList | ForEach-Object {
        if ($_ -match '\s') { "`"$_`"" } else { $_ }
    }) -join ' '
    $proc = Start-Process -FilePath $Exe -ArgumentList $argStr -NoNewWindow -PassThru -Wait
    if ($proc.ExitCode -ne 0) {
        throw "$Exe exited with code $($proc.ExitCode)"
    }
}

# ---------------------------------------------------------------------------
# 1. List adapters (informational)
# ---------------------------------------------------------------------------
Write-Host ""
Write-Host "=== Available GPU adapters ===" -ForegroundColor Cyan
& (Join-Path $BinDir "GrazingSpec.exe") --list-adapters
Write-Host ""

# ---------------------------------------------------------------------------
# 2. Render every scene on every adapter
# ---------------------------------------------------------------------------
Write-Host "=== Rendering $($Scenes.Count) scene(s) on $AdapterCount adapter(s) ===" -ForegroundColor Cyan
Write-Host "    Resolution : ${Width}x${Height}"
Write-Host "    Output dir : $ResultsDir"
Write-Host ""

foreach ($scene in $Scenes) {
    $exePath = Join-Path $BinDir $scene.Exe
    if (-not (Test-Path $exePath)) {
        Write-Warning "Executable not found, skipping: $exePath"
        continue
    }

    for ($gpu = 0; $gpu -lt $AdapterCount; $gpu++) {
        $outFile = Join-Path $ResultsDir "$($scene.Name)_gpu${gpu}.$($scene.Ext)"
        $label   = "$($scene.Name)  GPU $gpu"

        Write-Host "  Rendering  $label ..." -NoNewline
        try {
            Invoke-Renderer -Exe $exePath -ArgList @(
                "--adapter", "$gpu",
                "--output",  $outFile,
                "--width",   "$Width",
                "--height",  "$Height"
            )
            Write-Host "  OK  ->  $(Split-Path -Leaf $outFile)" -ForegroundColor Green
        } catch {
            Write-Host "  FAILED: $_" -ForegroundColor Red
        }
    }
    Write-Host ""
}

# ---------------------------------------------------------------------------
# 3. FLIP comparisons — compare every adapter pair (0 vs 1, 0 vs 2, ...)
# ---------------------------------------------------------------------------
if ($AdapterCount -lt 2) {
    Write-Host "(Only one adapter rendered - skipping FLIP comparisons.)" -ForegroundColor Yellow
    exit 0
}

if (-not (Test-Path $FlipExe)) {
    Write-Warning "$FlipName not found at $FlipExe - skipping FLIP comparisons."
    exit 0
}

Write-Host "=== FLIP comparisons via $FlipName (reference = GPU 0) ===" -ForegroundColor Cyan
Write-Host ""

$allMatch = $true

foreach ($scene in $Scenes) {
    $refFile = Join-Path $ResultsDir "$($scene.Name)_gpu0.$($scene.Ext)"

    if (-not (Test-Path $refFile)) {
        Write-Warning "Reference image missing, skipping FLIP for $($scene.Name): $refFile"
        continue
    }

    for ($gpu = 1; $gpu -lt $AdapterCount; $gpu++) {
        $testFile = Join-Path $ResultsDir "$($scene.Name)_gpu${gpu}.$($scene.Ext)"
        $diffFile = Join-Path $ResultsDir "$($scene.Name)_diff_0v${gpu}.png"

        if (-not (Test-Path $testFile)) {
            Write-Warning "Test image missing, skipping: $testFile"
            continue
        }

        $label = "$($scene.Name)  GPU 0 vs GPU $gpu"
        Write-Host "  FLIP v$FlipVersion  $label"

        # Capture flip_tool output so we can colorize individual lines.
        $flipOutput = & $FlipExe --reference $refFile --test $testFile --output-diff $diffFile --print-raw 2>&1
        $flipExit   = $LASTEXITCODE
        $flipColor  = if ($flipExit -eq 0) { 'Green' } else { 'Yellow' }

        foreach ($line in $flipOutput) {
            $lineStr = "$line"
            if   ($lineStr -match '^Result:\s*MATCH')       { Write-Host "  $lineStr" -ForegroundColor Green  }
            elseif ($lineStr -match '^Result:\s*DIFFERENT') { Write-Host "  $lineStr" -ForegroundColor Yellow }
            elseif ($lineStr -match '^Diff image saved to:') { Write-Host "  $lineStr" }
            else { Write-Host "  $lineStr" -ForegroundColor $flipColor }
        }

        if ($flipExit -eq 0) {
            Write-Host "  diff saved: $(Split-Path -Leaf $diffFile)" -ForegroundColor Green
        } else {
            Write-Host "  diff saved: $(Split-Path -Leaf $diffFile)" -ForegroundColor Yellow
            $allMatch = $false
        }
        Write-Host ""
    }
}

Write-Host ""
if ($allMatch) {
    Write-Host "All scenes MATCH across GPUs." -ForegroundColor Green
} else {
    Write-Host "Some scenes produced DIFFERENT results across GPUs." -ForegroundColor Yellow
}
