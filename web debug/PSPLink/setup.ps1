param([string]$ArchiveDirectory)
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.IO.Compression.FileSystem
$manifest = Get-Content -LiteralPath (Join-Path $PSScriptRoot 'tools.json') -Raw | ConvertFrom-Json
$data = Join-Path (Split-Path -Parent $PSScriptRoot) '.local'

foreach ($asset in $manifest.assets) {
    $destination = Join-Path $PSScriptRoot ('bin/' + $asset.platform)
    $files = $asset.files.PSObject.Properties
    $missing = @($files | Where-Object {
        $target = Join-Path $destination ([IO.Path]::GetFileName($_.Name))
        !(Test-Path -LiteralPath $target -PathType Leaf) -or
            (Get-FileHash -LiteralPath $target -Algorithm SHA256).Hash -ne $_.Value
    })
    if (!$missing.Count) { continue }
    $scratch = $null
    try {
        if ($ArchiveDirectory) {
            $archive = Join-Path $ArchiveDirectory $asset.name
        } else {
            $scratch = Join-Path $data ('psplink-' + [Guid]::NewGuid().ToString('N') + '.zip')
            $archive = $scratch
            New-Item -ItemType Directory -Path $data -Force | Out-Null
            $url = 'https://github.com/pspdev/psplinkusb/releases/download/' + $manifest.version + '/' + $asset.name
            Write-Host "Downloading PSPLink $($asset.name)"
            [Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12
            Invoke-WebRequest -UseBasicParsing -Uri $url -OutFile $archive
        }
        if ((Get-FileHash -LiteralPath $archive -Algorithm SHA256).Hash -ne $asset.sha256) {
            throw "Unexpected PSPLink archive hash for $($asset.name)."
        }
        New-Item -ItemType Directory -Path $destination -Force | Out-Null
        $zip = [IO.Compression.ZipFile]::OpenRead($archive)
        try {
            foreach ($file in $missing) {
                $entry = $zip.GetEntry($file.Name)
                if (!$entry) { throw "Missing PSPLink file $($file.Name)." }
                $target = Join-Path $destination ([IO.Path]::GetFileName($file.Name))
                [IO.Compression.ZipFileExtensions]::ExtractToFile($entry, $target, $true)
                if ((Get-FileHash -LiteralPath $target -Algorithm SHA256).Hash -ne $file.Value) {
                    throw "Unexpected hash for $($file.Name)."
                }
            }
        } finally {
            $zip.Dispose()
        }
    } finally {
        if ($scratch -and (Test-Path -LiteralPath $scratch)) { Remove-Item -LiteralPath $scratch -Force }
    }
}
