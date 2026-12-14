# Windows deployment script
# Usage: .\deploy-windows.ps1 -TargetName "xTrust" -DisplayName "xTrust" -BuildDir "build" -Architecture "amd64" -Nightly "false"

param(
    [string]$TargetName = "xTrust",
    [string]$DisplayName = "xTrust",
    [string]$BuildDir = "build",
    [string]$Architecture = "amd64",
    [string]$Nightly = "false"
)

Import-Module -Name Microsoft.PowerShell.Utility

# Create output directory
New-Item -ItemType Directory -Path "$DisplayName" -Force
Push-Location "$DisplayName"

# Copy executable
Copy-Item -Path "../$BuildDir/Release/$TargetName.exe" -Destination .

# Run windeployqt
& windeployqt.exe "$TargetName.exe"

# Download and extract xtrust-core
$CoreReleasePath = if ($Nightly -eq "true") { "download/nightly" } else { "latest/download" }
$CoreUrl = "https://github.com/Jaaayden/xtrust-core/releases/$CoreReleasePath/xtrust-core-windows-$Architecture.zip"
$CoreZipPath = "xtrust-core-windows-$Architecture.zip"
Invoke-WebRequest -Uri $CoreUrl -OutFile $CoreZipPath
Expand-Archive -Path $CoreZipPath -DestinationPath . -Force
Remove-Item -Path $CoreZipPath

# Copy additional files
Copy-Item -Path "../libs/wintun/bin/$Architecture/wintun.dll" -Destination .
Copy-Item -Path "../resource/qt.conf" -Destination .

# Remove vc_redist executable
if ($Architecture -eq "amd64") {
    Remove-Item -Path vc_redist.x64.exe -ErrorAction SilentlyContinue
} else {
    Remove-Item -Path vc_redist.arm64.exe -ErrorAction SilentlyContinue
}

Pop-Location
