$ErrorActionPreference = 'Stop'
$exePath = (Resolve-Path '.\build\bin\fata-g.exe').Path
$tmpRoot = Join-Path (Resolve-Path '.').Path 'tmp'
New-Item -ItemType Directory -Force $tmpRoot | Out-Null
$scratch = Join-Path $tmpRoot 'cli-tests'
New-Item -ItemType Directory -Force $scratch | Out-Null
$syntax = Join-Path $scratch 'syntax.bench'
$semantic = Join-Path $scratch 'semantic.bench'
$textOut = Join-Path $scratch 'should-not-exist.txt'
$jsonOut = Join-Path $scratch 'should-not-exist.json'
Set-Content -Encoding ascii $syntax 'not a valid bench statement'
Set-Content -Encoding ascii $semantic "INPUT(a)`nOUTPUT(missing)`n"

function Invoke-FaTa([string[]]$arguments) {
    for ($attempt = 0; $attempt -lt 5; $attempt++) {
        try {
            & $exePath @arguments 2>$null | Out-Null
            return $LASTEXITCODE
        } catch {
            if ($attempt -eq 4) { throw }
        }
    }
}

$helpCode = Invoke-FaTa @('--help')
if ($helpCode -ne 0) { throw "--help returned $helpCode" }
$syntaxCode = Invoke-FaTa @('--input',$syntax,'--text',$textOut,'--json',$jsonOut)
if ($syntaxCode -ne 2) { throw "syntax error should return 2, got $syntaxCode" }
if ((Test-Path $textOut) -or (Test-Path $jsonOut)) { throw 'parse failure created a partial report' }
$semanticCode = Invoke-FaTa @('--input',$semantic)
if ($semanticCode -ne 3) { throw "semantic error should return 3, got $semanticCode" }
$ioCode = Invoke-FaTa @('--input',(Join-Path $scratch 'missing.bench'))
if ($ioCode -ne 1) { throw "I/O error should return 1, got $ioCode" }
$reportTxt = Join-Path $scratch 'c17.txt'; $reportJson = Join-Path $scratch 'c17.json'
$runCode = Invoke-FaTa @('--input','benchmarks/iscas85/c17.bench','--collapse','none','--random-patterns','0',
    '--backtrack-limit','5000','--x-fill','zero','--text',$reportTxt,'--json',$reportJson)
if ($runCode -ne 0) { throw "c17 analysis returned $runCode" }
$report = Get-Content $reportJson -Raw | ConvertFrom-Json
if ($report.faults.evaluated_total -ne 34 -or $report.atpg.detected -ne 34 -or
    $report.vectors.Count -ne 7) { throw 'c17 JSON metrics do not match expected results' }
foreach ($name in 'c432', 'c499', 'c880') {
    $reportTxt = Join-Path $scratch "$name.txt"
    $reportJson = Join-Path $scratch "$name.json"
    $runCode = Invoke-FaTa @('--input',"benchmarks/iscas85/$name.bench",'--text',$reportTxt,'--json',$reportJson)
    if ($runCode -ne 0) { throw "$name analysis returned $runCode" }
    $json = Get-Content $reportJson -Raw | ConvertFrom-Json
    $metrics = [pscustomobject]@{ total = $json.faults.evaluated_total; detected = $json.atpg.detected
        undetectable = $json.atpg.undetectable; aborted = $json.atpg.aborted
        TC = $json.coverage.TC; AE = $json.coverage.AE }
    $testable = $metrics.total - $metrics.undetectable
    $resolved = $metrics.detected + $metrics.undetectable
    if ($testable -le 0 -or $resolved + $metrics.aborted -ne $metrics.total -or
        100 * $metrics.detected -lt 99 * $testable -or 100 * $resolved -lt 99 * $metrics.total) {
        throw "$name failed the 99% TC/AE targets with CLI defaults"
    }
    Write-Output "$name TC $($metrics.TC) AE $($metrics.AE)"
}
Write-Output 'Main CLI checks passed including default TC and AE targets.'
