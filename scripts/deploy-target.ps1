# Parameterized target deployment helper (Windows PowerShell 5.1).
# Uses interactive SSH and legacy SCP (-O) for embedded targets without SFTP.
# Does not store passwords, modify Windows networking, or install persistent services.
param(
    [ValidateSet('Check', 'Deploy', 'Verify', 'Run', 'FetchLogs', 'Inspect')]
    [string]$Action = 'Check',
    [string]$TargetHost = '192.0.2.20',
    [string]$TargetUser = 'root',
    [string]$SourceIP = '192.0.2.10',
    [string]$InterfaceAlias = 'Ethernet',
    [string]$RemoteDir = '/tmp/smartcard-reader-test',
    [string]$BinaryName = 'smartcard-reader-arm',
    [string]$ExtraArgs = '',
    [string]$LogFile = '',
    [string]$BuildDir = '',
    [string]$LocalLogDir = ''
)

$ErrorActionPreference = 'Stop'

$repoRoot = Split-Path -Path $PSScriptRoot -Parent
if ([string]::IsNullOrWhiteSpace($BuildDir)) {
    $BuildDir = Join-Path $repoRoot 'build-arm'
}
if ([string]::IsNullOrWhiteSpace($LocalLogDir)) {
    $LocalLogDir = Join-Path $repoRoot 'logs'
}

if ($BinaryName -notmatch '^[A-Za-z0-9][A-Za-z0-9._-]*$') {
    throw "Invalid BinaryName '$BinaryName'."
}
if ($RemoteDir -notmatch '^/[A-Za-z0-9._/-]+$') {
    throw "Invalid RemoteDir '$RemoteDir'."
}
if ($LogFile -and ($LogFile -notmatch '^/[A-Za-z0-9._/-]+$')) {
    throw "Invalid LogFile '$LogFile'."
}
if ($TargetUser -notmatch '^[A-Za-z0-9._-]+$') {
    throw "Invalid TargetUser '$TargetUser'."
}
if ($TargetHost -notmatch '^[A-Za-z0-9._:-]+$') {
    throw "Invalid TargetHost '$TargetHost'."
}

function Quote-PosixArg([string]$Value) {
    return "'" + ($Value -replace "'", "'\''") + "'"
}

$BinaryPath = Join-Path $BuildDir $BinaryName
$ShaPath = "$BinaryPath.sha256"
$RemoteTarget = "$TargetUser@$TargetHost"
$RemoteDirQ = Quote-PosixArg $RemoteDir
$BinaryNameQ = Quote-PosixArg $BinaryName

function Test-TargetConnectivity {
    $adapter = Get-NetAdapter -Name $InterfaceAlias
    Write-Host "Interface: $($adapter.Name) | $($adapter.Status) | $($adapter.LinkSpeed)"
    if ($adapter.Status -ne 'Up') {
        throw "Adapter '$InterfaceAlias' is not Up."
    }
    $matching = @(Get-NetIPAddress -InterfaceAlias $InterfaceAlias -AddressFamily IPv4 -ErrorAction SilentlyContinue |
        Where-Object { $_.IPAddress -eq $SourceIP -and $_.AddressState -eq 'Preferred' })
    if ($matching.Count -eq 0) {
        throw "Expected IPv4 '$SourceIP' (Preferred) not found on '$InterfaceAlias'."
    }
    $prevProgress = $ProgressPreference
    $ProgressPreference = 'SilentlyContinue'
    try {
        $tcp = Test-NetConnection -ComputerName $TargetHost -Port 22 -InformationLevel Detailed
    } finally {
        $ProgressPreference = $prevProgress
    }
    if (-not $tcp.TcpTestSucceeded -or $tcp.InterfaceAlias -ne $InterfaceAlias) {
        throw "TCP port 22 on $TargetHost is not reachable via '$InterfaceAlias'."
    }
    Write-Host "PASS: TCP 22 reachable at ${TargetHost}:22 via $InterfaceAlias ($SourceIP)." -ForegroundColor Green
}

function Get-ExpectedHash {
    if (-not (Test-Path -LiteralPath $ShaPath)) {
        throw "Missing checksum file: $ShaPath"
    }
    $parts = ((Get-Content -LiteralPath $ShaPath -TotalCount 1).Trim()) -split '\s+'
    if ($parts.Length -lt 2 -or ($parts[0] -notmatch '^[0-9a-fA-F]{64}$')) {
        throw "Invalid checksum file format in $ShaPath"
    }
    return $parts[0].ToLowerInvariant()
}

try {
    switch ($Action) {
        'Check' {
            Test-TargetConnectivity
            if (Test-Path -LiteralPath $BinaryPath) {
                $localHash = (Get-FileHash -LiteralPath $BinaryPath -Algorithm SHA256).Hash.ToLowerInvariant()
                $expectedHash = Get-ExpectedHash
                if ($localHash -ne $expectedHash) {
                    throw "Local SHA256 mismatch: actual=$localHash expected=$expectedHash"
                }
                Write-Host "PASS: Local $BinaryName SHA256 verified: $localHash" -ForegroundColor Green
            }
        }

        'Deploy' {
            Test-TargetConnectivity
            if (-not (Test-Path -LiteralPath $BinaryPath)) {
                throw "Binary not found: $BinaryPath"
            }
            $expectedHash = Get-ExpectedHash
            $stage = Join-Path $env:TEMP ("scmon-deploy-" + [guid]::NewGuid().ToString('N'))
            New-Item -ItemType Directory -Path $stage | Out-Null
            try {
                Copy-Item -LiteralPath $BinaryPath, $ShaPath -Destination $stage
                $stagedBin = Join-Path $stage $BinaryName
                $stagedSha = Join-Path $stage "$BinaryName.sha256"
                $actualHash = (Get-FileHash -LiteralPath $stagedBin -Algorithm SHA256).Hash.ToLowerInvariant()
                if ($actualHash -ne $expectedHash) {
                    throw "Staged SHA256 mismatch: actual=$actualHash expected=$expectedHash"
                }
                & ssh.exe -b $SourceIP -o ConnectTimeout=5 -o ServerAliveInterval=30 $RemoteTarget "mkdir -p -m 700 $RemoteDirQ"
                if ($LASTEXITCODE -ne 0) { throw "Remote mkdir failed (exit $LASTEXITCODE)." }

                & scp.exe -O -o BindAddress=$SourceIP -o ConnectTimeout=5 "$stagedBin" "$stagedSha" "${RemoteTarget}:${RemoteDir}/"
                if ($LASTEXITCODE -ne 0) { throw "SCP transfer failed (exit $LASTEXITCODE)." }

                # Avoid embedded double quotes so PowerShell 5.1 does not strip them before ssh.exe.
                $verifyCmd = "cd $RemoteDirQ && chmod u+x $BinaryNameQ && printf '%s  %s\n' '$expectedHash' $BinaryNameQ | sha256sum -c - >/dev/null && echo 'SHA256_MATCH=OK'"
                & ssh.exe -b $SourceIP -o ConnectTimeout=5 -o ServerAliveInterval=30 $RemoteTarget $verifyCmd
                if ($LASTEXITCODE -ne 0) { throw "Remote checksum verification failed (exit $LASTEXITCODE)." }
                Write-Host "PASS: Deployed $RemoteTarget`:$RemoteDir/$BinaryName" -ForegroundColor Green
            } finally {
                Remove-Item -LiteralPath $stage -Recurse -Force -ErrorAction SilentlyContinue
            }
        }

        'Verify' {
            Test-TargetConnectivity
            $remoteCmd = "cd $RemoteDirQ && uname -a && lsusb && /lib/ld-linux-armhf.so.3 --list ./$BinaryName && ./$BinaryName --version && sha256sum ./$BinaryName"
            & ssh.exe -b $SourceIP -o ConnectTimeout=5 -o ServerAliveInterval=30 $RemoteTarget $remoteCmd
            if ($LASTEXITCODE -ne 0) { throw "Remote verification failed (exit $LASTEXITCODE)." }
        }

        'Run' {
            Test-TargetConnectivity
            $ts = Get-Date -Format 'yyyyMMdd_HHmmss'
            $remoteLog = "$RemoteDir/run_$ts.log"
            $remoteLogQ = Quote-PosixArg $remoteLog
            $safeExtraArgs = ''
            if (-not [string]::IsNullOrWhiteSpace($ExtraArgs)) {
                $tokens = $ExtraArgs -split '\s+' | Where-Object { $_ -ne '' }
                foreach ($tok in $tokens) {
                    if ($tok -notmatch '^[A-Za-z0-9._:=/-]+$') {
                        throw "Unsafe token in -ExtraArgs: '$tok'"
                    }
                }
                $safeExtraArgs = ($tokens | ForEach-Object { Quote-PosixArg $_ }) -join ' '
            }
            $runCmd = "cd $RemoteDirQ && exec ./$BinaryName --log-file $remoteLogQ $safeExtraArgs"
            & ssh.exe -t -b $SourceIP -o ConnectTimeout=5 -o ServerAliveInterval=30 $RemoteTarget $runCmd
            $rc = $LASTEXITCODE
            Write-Host "Session exited (code $rc). Log: $remoteLog" -ForegroundColor Cyan
            exit $rc
        }

        'Inspect' {
            Test-TargetConnectivity
            $logClause = if ($LogFile) {
                "TARGET_LOG=$(Quote-PosixArg $LogFile)"
            } else {
                "TARGET_LOG=`$(ls -t $RemoteDirQ/run_*.log 2>/dev/null | head -n 1)"
            }
            $inspectCmd = "echo '=== running processes ===' && ((ps -ef 2>/dev/null || ps) | grep '[s]martcard-reader' | grep -v 'bash -c' || echo 'None running') && echo '=== files ===' && (ls -la $RemoteDirQ 2>/dev/null || echo 'Directory not found') && $logClause && case `$TARGET_LOG in ?*) if [ -f `$TARGET_LOG ]; then printf '=== log: %s ===\n' `$TARGET_LOG && cat `$TARGET_LOG; else echo 'Log file not found'; fi ;; *) echo 'No matching log file found' ;; esac"
            & ssh.exe -b $SourceIP -o ConnectTimeout=5 -o ServerAliveInterval=30 $RemoteTarget $inspectCmd
            if ($LASTEXITCODE -ne 0) { throw "Remote inspection failed (exit $LASTEXITCODE)." }
        }

        'FetchLogs' {
            Test-TargetConnectivity
            if (-not (Test-Path -LiteralPath $LocalLogDir)) {
                New-Item -ItemType Directory -Path $LocalLogDir -Force | Out-Null
            }
            $stage = Join-Path $env:TEMP ("scmon-logs-" + [guid]::NewGuid().ToString('N'))
            New-Item -ItemType Directory -Path $stage | Out-Null
            $stageClean = $stage.TrimEnd('\')
            try {
                & scp.exe -O -o BindAddress=$SourceIP -o ConnectTimeout=5 "${RemoteTarget}:${RemoteDir}/run_*.log" $stageClean
                if ($LASTEXITCODE -ne 0) { throw "Failed to fetch logs (exit $LASTEXITCODE)." }
                $files = @(Get-ChildItem -LiteralPath $stageClean -Filter '*.log' -File)
                if ($files.Count -eq 0) { throw "No .log files retrieved." }
                foreach ($f in $files) {
                    Copy-Item -LiteralPath $f.FullName -Destination $LocalLogDir -Force
                    Write-Host ("Retrieved: {0} ({1} bytes)" -f $f.Name, $f.Length) -ForegroundColor Green
                }
            } finally {
                Remove-Item -LiteralPath $stage -Recurse -Force -ErrorAction SilentlyContinue
            }
        }
    }
    exit 0
} catch {
    Write-Host ("STOP: " + $_.Exception.Message) -ForegroundColor Red
    exit 1
}
