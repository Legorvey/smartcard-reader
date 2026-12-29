# Windows PowerShell 5.1 wrapper that runs scripts/build.sh inside WSL.
# Automatically uses a Linux-native temp workspace when building from /mnt/*.
param(
    [switch]$Arm,
    [string]$Sdk = '',
    [string]$WslDistro = 'Ubuntu'
)

$ErrorActionPreference = 'Stop'

$repoRoot = Split-Path -Path $PSScriptRoot -Parent
$wslRepo = (& wsl.exe -d $WslDistro -- wslpath -a $repoRoot).Trim()
if ($LASTEXITCODE -ne 0 -or [string]::IsNullOrWhiteSpace($wslRepo)) {
    throw "Failed to convert repository path '$repoRoot' to a WSL path using distro '$WslDistro'."
}

$buildScript = "$wslRepo/scripts/build.sh"
$argsList = @()
if ($Arm) {
    $argsList += '--arm'
}

if (-not [string]::IsNullOrWhiteSpace($Sdk)) {
    & wsl.exe -d $WslDistro -- env "SDK=$Sdk" bash $buildScript @argsList
} else {
    & wsl.exe -d $WslDistro -- bash $buildScript @argsList
}

exit $LASTEXITCODE
