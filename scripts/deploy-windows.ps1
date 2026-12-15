# Windows deployment script
# Usage: .\deploy-windows.ps1 -TargetName "xTrust" -DisplayName "xTrust" -BuildDir "build" -Architecture "amd64" -Nightly "false"

param(
    [string]$TargetName = "xTrust",
    [string]$DisplayName = "xTrust",
    [string]$BuildDir = "build",
    [string]$Architecture = "amd64",
    [string]$Nightly = "false"
)

$ErrorActionPreference = "Stop"
Import-Module -Name Microsoft.PowerShell.Utility

# Create output directory
New-Item -ItemType Directory -Path "$DisplayName" -Force | Out-Null
Push-Location "$DisplayName"

try {
    # Copy main executable and WebView2 loader
    Copy-Item -Path "../$BuildDir/Release/$TargetName.exe" -Destination . -Force
    $WebView2Dll = "../$BuildDir/Release/WebView2Loader.dll"
    if (-not (Test-Path $WebView2Dll)) {
        throw "WebView2Loader.dll not found at $WebView2Dll"
    }
    Copy-Item -Path $WebView2Dll -Destination . -Force

    # Run windeployqt without software OpenGL, D3D compiler, full translations, or VC redist
    & windeployqt.exe --release --no-translations --no-opengl-sw --no-system-d3d-compiler --no-compiler-runtime "$TargetName.exe"
    if ($LASTEXITCODE -ne 0) {
        throw "windeployqt.exe failed with exit code $LASTEXITCODE"
    }

    # Bundle minimal Qt translations (zh_CN & en only)
    $QtTranslationsDir = $null
    $QmakeCmd = Get-Command qmake.exe -ErrorAction SilentlyContinue
    if ($QmakeCmd) {
        $QueriedTranslations = (& $QmakeCmd.Source -query QT_INSTALL_TRANSLATIONS 2>$null | Select-Object -First 1)
        if ($LASTEXITCODE -eq 0 -and $QueriedTranslations -and (Test-Path $QueriedTranslations)) {
            $QtTranslationsDir = $QueriedTranslations.Trim()
        }
    }
    if (-not $QtTranslationsDir) {
        $WindeployqtCmd = Get-Command windeployqt.exe -ErrorAction Stop
        $QtPrefix = Split-Path (Split-Path $WindeployqtCmd.Source -Parent) -Parent
        $CandidateTranslations = Join-Path $QtPrefix "translations"
        if (Test-Path $CandidateTranslations) {
            $QtTranslationsDir = $CandidateTranslations
        }
    }
    if ($QtTranslationsDir) {
        New-Item -ItemType Directory -Path "translations" -Force | Out-Null
        foreach ($qm in @("qtbase_zh_CN.qm", "qtbase_en.qm")) {
            $qmPath = Join-Path $QtTranslationsDir $qm
            if (Test-Path $qmPath) {
                Copy-Item -Path $qmPath -Destination "translations" -Force
            }
        }
    }

    # Remove unused Qt plugins and optional DLLs
    $UnusedRelativePaths = @(
        "imageformats\qsvg.dll",
        "imageformats\qpdf.dll",
        "imageformats\qtiff.dll",
        "imageformats\qwebp.dll",
        "iconengines\qsvgicon.dll",
        "Qt6Svg.dll",
        "Qt6Pdf.dll"
    )
    foreach ($relPath in $UnusedRelativePaths) {
        if (Test-Path $relPath) {
            Remove-Item -Path $relPath -Force -ErrorAction SilentlyContinue
        }
    }

    # Download and extract xtrust-core
    $CoreReleasePath = if ($Nightly -eq "true") { "download/nightly" } else { "latest/download" }
    $CoreUrl = "https://github.com/Jaaayden/xtrust-core/releases/$CoreReleasePath/xtrust-core-windows-$Architecture.zip"
    $CoreZipPath = "xtrust-core-windows-$Architecture.zip"
    Invoke-WebRequest -Uri $CoreUrl -OutFile $CoreZipPath
    Expand-Archive -Path $CoreZipPath -DestinationPath . -Force
    Remove-Item -Path $CoreZipPath

    # Copy additional files
    Copy-Item -Path "../libs/wintun/bin/$Architecture/wintun.dll" -Destination . -Force
    Copy-Item -Path "../resource/qt.conf" -Destination . -Force

    # Remove vc_redist executable if present
    if ($Architecture -eq "amd64") {
        Remove-Item -Path vc_redist.x64.exe -ErrorAction SilentlyContinue
    } else {
        Remove-Item -Path vc_redist.arm64.exe -ErrorAction SilentlyContinue
    }

    $TotalBytes = (Get-ChildItem -Recurse -File | Measure-Object -Property Length -Sum).Sum
    Write-Host ("Final Windows deploy directory size: {0:N2} MB" -f ($TotalBytes / 1MB))
} finally {
    Pop-Location
}
