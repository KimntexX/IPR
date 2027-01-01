param(
    [Parameter(Mandatory=$true)][string]$Catalog,
    [Parameter(Mandatory=$true)][string]$OutputDirectory,
    [switch]$OpenBrowser,
    [ValidateSet('annotation','review','corpus')][string]$Mode='annotation',
    [string]$Checkpoint,
    [string]$ModelSha256,
    [string]$ReviewDirectory
)
$ErrorActionPreference = 'Stop'
$repoRoot = Split-Path -Parent $PSScriptRoot
$benchRoot = Join-Path $repoRoot 'build-patch_detection'
$python = Join-Path $benchRoot 'venv/Scripts/python.exe'
$server = Join-Path $PSScriptRoot 'segmentation_annotation.py'
if ($Mode -eq 'review') { $server = Join-Path $PSScriptRoot 'segmentation_review.py' }
if ($Mode -eq 'corpus') { $server = Join-Path $PSScriptRoot 'segmentation_training_corpus.py' }
$catalogPath = (Resolve-Path -LiteralPath $Catalog).Path
$benchOutput = [IO.Path]::GetFullPath($OutputDirectory).TrimEnd('\')
$latest = Join-Path $benchRoot ($Mode + '-latest.json')
$versionInputs = @($server, (Join-Path $PSScriptRoot 'local_bench_http.py'), (Join-Path $PSScriptRoot 'click_segmentation.py'))
if ($Mode -eq 'corpus') { $versionInputs += Join-Path $PSScriptRoot 'segmentation_annotation.py' }
$versionText = ($versionInputs | ForEach-Object { (Get-FileHash -LiteralPath $_ -Algorithm SHA256).Hash }) -join ':'
$serverHasher = [Security.Cryptography.SHA256]::Create()
try { $serverVersion = [BitConverter]::ToString($serverHasher.ComputeHash([Text.Encoding]::UTF8.GetBytes($versionText))).Replace('-', '') }
finally { $serverHasher.Dispose() }
$checkpointPath = ''
$reviewPath = ''
if ($Mode -eq 'corpus') { $reviewPath = (Resolve-Path -LiteralPath $ReviewDirectory).Path }
if ($Mode -eq 'review') {
    $checkpointPath = (Resolve-Path -LiteralPath $Checkpoint).Path
    if ($ModelSha256 -notmatch '^[a-fA-F0-9]{64}$') { throw 'A SHA-256 model fingerprint is required' }
}
if (Test-Path -LiteralPath $latest) {
    $previous = Get-Content -LiteralPath $latest -Raw -Encoding UTF8 | ConvertFrom-Json
    $sameModel = $Mode -eq 'annotation' -or ($Mode -eq 'review' -and $previous.model_sha256 -eq $ModelSha256 -and $previous.checkpoint -eq $checkpointPath) -or ($Mode -eq 'corpus' -and $previous.reviews -eq $reviewPath)
    if ($previous.catalog -eq $catalogPath -and $previous.output -eq $benchOutput -and $sameModel -and $previous.server_sha256 -eq $serverVersion) {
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
$ready = Join-Path $benchRoot ($Mode + '-ready-' + [Guid]::NewGuid().ToString('N') + '.json')
$arguments = @('-u', $server, $catalogPath, $benchOutput, '--ready-file', $ready)
if ($Mode -eq 'review') { $arguments += @('--checkpoint', $checkpointPath, '--model-sha256', $ModelSha256) }
if ($Mode -eq 'corpus') { $arguments += @('--reviews', $reviewPath) }
if ($arguments | Where-Object { $_.Contains('"') }) { throw 'A path contains an unsupported quote' }
$errorLog = $ready + '.error.log'
$arguments += @('--log-file', $errorLog)
$quoted = ($arguments | ForEach-Object { '"' + $_ + '"' }) -join ' '
$savedEnvironment = @{}
$reviewEnvironment = @{OMP_NUM_THREADS='8';MKL_NUM_THREADS='8';OPENBLAS_NUM_THREADS='8';HF_HUB_OFFLINE='1';HF_HUB_DISABLE_TELEMETRY='1'}
try {
    if ($Mode -eq 'review') {
        foreach ($key in $reviewEnvironment.Keys) {
            $savedEnvironment[$key] = [Environment]::GetEnvironmentVariable($key, 'Process')
            [Environment]::SetEnvironmentVariable($key, $reviewEnvironment[$key], 'Process')
        }
    }
    $process = Start-Process -FilePath $python -ArgumentList $quoted -WindowStyle Hidden -PassThru
} finally {
    foreach ($key in $savedEnvironment.Keys) { [Environment]::SetEnvironmentVariable($key, $savedEnvironment[$key], 'Process') }
}
$deadline = [DateTime]::UtcNow.AddSeconds(15)
while (-not (Test-Path -LiteralPath $ready)) {
    $process.Refresh()
    if ($process.HasExited) { throw ('The segmentation server failed to start. ' + (Get-Content -LiteralPath $errorLog -Raw -ErrorAction SilentlyContinue)) }
    if ([DateTime]::UtcNow -ge $deadline) {
        $process.Kill()
        $process.WaitForExit(3000) | Out-Null
        throw 'The segmentation server did not become ready within 15 seconds'
    }
    Start-Sleep -Milliseconds 100
}
$state = Get-Content -LiteralPath $ready -Raw -Encoding UTF8 | ConvertFrom-Json
$summary = @{url=$state.url;pid=$state.pid;catalog=$catalogPath;output=$benchOutput;mode=$Mode;checkpoint=$checkpointPath;model_sha256=$ModelSha256;reviews=$reviewPath;server_sha256=$serverVersion}
$summary | ConvertTo-Json | Set-Content -LiteralPath $latest -Encoding UTF8
if ($OpenBrowser) { Start-Process $state.url }
Write-Output $state.url
