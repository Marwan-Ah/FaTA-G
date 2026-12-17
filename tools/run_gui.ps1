param(
    [int]$Port = 8765,
    [switch]$NoBrowser
)

$ErrorActionPreference = 'Stop'
$projectRoot = Split-Path -Parent $PSScriptRoot
Set-Location $projectRoot

$pythonLauncher = Get-Command py -ErrorAction SilentlyContinue
if ($pythonLauncher) {
    $arguments = @('-3', '.\gui\server.py', '--port', "$Port")
    if ($NoBrowser) { $arguments += '--no-browser' }
    & py @arguments
    exit $LASTEXITCODE
}

$python = Get-Command python -ErrorAction SilentlyContinue
if (-not $python) {
    throw 'Python 3.10 or newer is required. Install Python and add the Python launcher or python.exe to PATH.'
}
$arguments = @('.\gui\server.py', '--port', "$Port")
if ($NoBrowser) { $arguments += '--no-browser' }
& python @arguments
exit $LASTEXITCODE
