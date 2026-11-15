param(
    [Parameter(Mandatory=$true)][string]$Catalog,
    [Parameter(Mandatory=$true)][string]$OutputDirectory,
    [switch]$OpenBrowser
)
$ErrorActionPreference = 'Stop'
$repoRoot = Split-Path -Parent $PSScriptRoot
$benchRoot = Join-Path $repoRoot 'build-patch_detection'
$python = Join-Path $benchRoot 'venv/Scripts/python.exe'
$server = Join-Path $PSScriptRoot 'segmentation_annotation.py'
$catalogPath = (Resolve-Path -LiteralPath $Catalog).Path
$annotationOutput = [IO.Path]::GetFullPath($OutputDirectory).TrimEnd('\')
$latest = Join-Path $benchRoot 'annotation-latest.json'
if (Test-Path -LiteralPath $latest) {
    $previous = Get-Content -LiteralPath $latest -Raw -Encoding UTF8 | ConvertFrom-Json
    if ($previous.catalog -eq $catalogPath -and $previous.output -eq $annotationOutput) {
        try {
            $uri = [Uri]$previous.url
            $token = $uri.Fragment.Substring(7)
            $null = Invoke-RestMethod -Uri ($uri.GetLeftPart([UriPartial]::Authority) + '/api/catalog') -Headers @{'X-IPR-Token'=$token} -TimeoutSec 2
            if ($OpenBrowser) { Start-Process $previous.url }
            Write-Output $previous.url
            return
        } catch { }
    }
}
$ready = Join-Path $benchRoot ('annotation-ready-' + [Guid]::NewGuid().ToString('N') + '.json')
$arguments = @('-u', $server, $catalogPath, $annotationOutput, '--ready-file', $ready)
if ($arguments | Where-Object { $_.Contains('"') }) { throw 'A path contains an unsupported quote' }
$quoted = ($arguments | ForEach-Object { '"' + $_ + '"' }) -join ' '
$process = Start-Process -FilePath $python -ArgumentList $quoted -WindowStyle Hidden -PassThru
$deadline = [DateTime]::UtcNow.AddSeconds(15)
while (-not (Test-Path -LiteralPath $ready)) {
    $process.Refresh()
    if ($process.HasExited) { throw 'The annotation server failed to start' }
    if ([DateTime]::UtcNow -ge $deadline) {
        $process.Kill()
        $process.WaitForExit(3000) | Out-Null
        throw 'The annotation server did not become ready within 15 seconds'
    }
    Start-Sleep -Milliseconds 100
}
$state = Get-Content -LiteralPath $ready -Raw -Encoding UTF8 | ConvertFrom-Json
$summary = @{url=$state.url;pid=$state.pid;catalog=$catalogPath;output=$annotationOutput}
$summary | ConvertTo-Json | Set-Content -LiteralPath $latest -Encoding UTF8
if ($OpenBrowser) { Start-Process $state.url }
Write-Output $state.url
