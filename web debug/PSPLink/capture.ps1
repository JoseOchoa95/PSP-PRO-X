param(
    [ValidateRange(1024, 65527)][int]$BasePort = 11780,
    [switch]$ListenOnly,
    [int]$ParentProcessId = 0
)
$ErrorActionPreference = 'Stop'
$data = Join-Path (Split-Path -Parent $PSScriptRoot) '.local'
$logs = Join-Path $data 'logs'
$share = Join-Path $data 'empty-hostfs'
New-Item -ItemType Directory -Path $logs, $share -Force | Out-Null
$stamp = Get-Date -Format 'yyyyMMdd-HHmmss-fff'
$log = Join-Path $logs "PROX-USB-$stamp.txt"
$server = $null
$client = $null
$writer = $null

function Parent-Running {
    return $ParentProcessId -eq 0 -or $null -ne (Get-Process -Id $ParentProcessId -ErrorAction SilentlyContinue)
}

try {
    if (-not $ListenOnly) {
        & (Join-Path $PSScriptRoot 'setup.ps1')
        if (!(Parent-Running)) { return }
        $start = [Diagnostics.ProcessStartInfo]::new((Join-Path $PSScriptRoot 'bin/windows/usbhostfs_pc.exe'))
        $start.Arguments = "-b $BasePort"
        $start.WorkingDirectory = $share
        $start.CreateNoWindow = $true
        $start.UseShellExecute = $false
        $start.RedirectStandardInput = $true
        $start.RedirectStandardOutput = $true
        $start.RedirectStandardError = $true
        $server = [Diagnostics.Process]::Start($start)
        $hostOutput = $server.StandardOutput.ReadToEndAsync()
        $hostErrors = $server.StandardError.ReadToEndAsync()
    }
    for ($attempt = 0; $attempt -lt 60; ++$attempt) {
        if (!(Parent-Running)) { return }
        if ($server -and $server.HasExited) { throw 'USBHostFS exited. See the host log.' }
        $client = [Net.Sockets.TcpClient]::new()
        try {
            $client.Connect('127.0.0.1', $BasePort + 4)
            break
        } catch [Net.Sockets.SocketException] {
            $client.Dispose()
            $client = $null
            Start-Sleep -Milliseconds 200
        }
    }
    if (-not $client) { throw 'Cannot reach the local PSPLink trace port.' }
    $writer = [IO.StreamWriter]::new($log, $false, [Text.UTF8Encoding]::new($false))
    $writer.AutoFlush = $true
    $reader = [IO.StreamReader]::new($client.GetStream())
    Write-Host "Capturing PSPLink locally to $log"
    $read = $reader.ReadLineAsync()
    while (Parent-Running) {
        if (!$read.IsCompleted) {
            Start-Sleep -Milliseconds 100
            continue
        }
        $line = $read.GetAwaiter().GetResult()
        if ($null -eq $line) { break }
        $record = '{0:O} {1}' -f [DateTimeOffset]::Now, $line
        $writer.WriteLine($record)
        Write-Host $record
        $read = $reader.ReadLineAsync()
    }
} finally {
    if ($writer) { $writer.Dispose() }
    if ($client) { $client.Dispose() }
    if ($server) {
        if (-not $server.HasExited) { $server.Kill() }
        $server.WaitForExit()
        [IO.File]::WriteAllText((Join-Path $logs "USBHostFS-$stamp.txt"), $hostOutput.Result + $hostErrors.Result)
        $server.Dispose()
    }
}
