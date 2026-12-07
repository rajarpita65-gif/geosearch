$ErrorActionPreference = "Stop"
$dir = Split-Path -Parent $MyInvocation.MyCommand.Path
Set-Location $dir

$py = "python"

Write-Host "Pass 1: building GeoSearch_Report.docx..."
& $py build_report.py
if ($LASTEXITCODE -ne 0) { throw "Pass 1 build_report.py failed" }

$tmpDir = Join-Path $env:TEMP "geosearch_report"
$headsPath = Join-Path $tmpDir "heads.json"
$tocOutPath = Join-Path $tmpDir "toc_pages.json"
$docxPath = Join-Path $dir "GeoSearch_Report.docx"
$workDocx = Join-Path $tmpDir "GeoSearch_Report_work.docx"
$pdfPath = Join-Path $dir "GeoSearch_Report.pdf"

Copy-Item -Force $docxPath $workDocx

$word = New-Object -ComObject Word.Application
$word.Visible = $false
$word.DisplayAlerts = 0
try {
    $doc = $word.Documents.Open($workDocx, $false, $true)
    $doc.Repaginate()
    $total1 = $doc.ComputeStatistics(2)
    Write-Host "Pass 1 pages:" $total1

    $paraPages = @()
    foreach ($p in $doc.Paragraphs) {
        $t = $p.Range.Text.Trim()
        if ($t -and ($t -match '^(CHAPTER \d|[1-5]\.\d |References|Appendix: Draft Paper)')) {
            $pg = $p.Range.Information(3)
            $paraPages += [PSCustomObject]@{ Page = $pg; Text = $t }
        }
    }
    $bodyStart = ($paraPages | Where-Object { $_.Text -eq "CHAPTER 1" } | Select-Object -First 1).Page
    if (-not $bodyStart) { $bodyStart = 1 }

    $heads = Get-Content $headsPath -Raw | ConvertFrom-Json
    $tocMap = @{}
    foreach ($h in $heads) {
        $lvl = $h[0]
        $text = $h[1]
        $key = $h[2]
        $found = $null
        foreach ($row in $paraPages) {
            if ($row.Page -lt $bodyStart) { continue }
            if ($lvl -eq 1 -and $key.StartsWith("CHAPTER")) {
                $ok = ($row.Text -eq $key)
            } elseif ($lvl -eq 1) {
                $ok = ($row.Text.StartsWith($key) -and -not $row.Text.Contains("`t"))
            } else {
                $ok = ($row.Text -eq $text)
            }
            if ($ok) { $found = ($row.Page - $bodyStart + 1); break }
        }
        $tocMap[$key] = if ($found) { [string]$found } else { "0" }
    }
    $utf8NoBom = New-Object System.Text.UTF8Encoding $false
    [System.IO.File]::WriteAllText($tocOutPath, ($tocMap | ConvertTo-Json), $utf8NoBom)
    $doc.Close($false)

    Write-Host "Pass 2: updating TOC and exporting PDF..."
    & $py build_report.py pass2
    if ($LASTEXITCODE -ne 0) { throw "Pass 2 build_report.py failed" }

    Copy-Item -Force $docxPath $workDocx
    $doc2 = $word.Documents.Open($workDocx, $false, $true)
    $doc2.Repaginate()
    $finalPages = $doc2.ComputeStatistics(2)
    $doc2.ExportAsFixedFormat($pdfPath, 17)
    $doc2.Close($false)
    Write-Host "Final PDF pages:" $finalPages
} finally {
    $word.Quit([ref]$false)
    [System.Runtime.Interopservices.Marshal]::ReleaseComObject($word) | Out-Null
}
