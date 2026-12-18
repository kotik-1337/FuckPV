# generate_atlas.ps1 — воспроизводимый генератор растровых атласов шрифта IBM Plex Sans
# для макетов 06_ui_design_night_crt (Windows PowerShell 5.1, System.Drawing/GDI+).
#
# Вход: официальный TTF IBM Plex Sans Regular (OFL 1.1), скачанный ВНЕ репозитория.
# Выход: ui_font.r8 / ui_font_small.r8 (256x256, R8, 1 бит/пиксель -> 0/255),
#        metrics.json (глифы, advance, baseline, line_height, хеши).
# После этого запускается finalize_atlas.py: .r8 -> PNG (grayscale 8 bit) + metrics.js.
# В репозиторий TTF НЕ коммитится; коммитятся только производные растровые атласы.
param(
    [Parameter(Mandatory = $true)][string]$TtfPath,
    [string]$OutDir = $PSScriptRoot
)
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Drawing

function New-Text([string]$s) { return $s }
$utf8 = New-Object System.Text.UTF8Encoding($false)

# --- Набор символов (только реально присутствующие в cmap IBM Plex Sans Regular) ---
$cps = New-Object System.Collections.Generic.List[int]
for ($c = 0x20; $c -le 0x7E; $c++) { $cps.Add($c) }            # ASCII
for ($c = 0x0410; $c -le 0x044F; $c++) { $cps.Add($c) }        # А..я
$cps.Add(0x0401); $cps.Add(0x0451)                             # Ё ё
# знаки из ui_assets.md, присутствующие в TTF (U+2605/U+2606/U+2715 и геометрия отсутствуют в cmap шрифта)
$special = @(
    0x00AB, 0x00BB, # « »
    0x2014, 0x2013, # — –
    0x00B7, 0x2022, # · •
    0x00B0, 0x00B1, 0x00D7, 0x00F7, 0x2212, # ° ± × ÷ −
    0x2248, 0x2265, 0x2264, 0x2260, # ≈ ≥ ≤ ≠
    0x2116, 0x2713, # № ✓
    0x2192, 0x2190, 0x2191, 0x2193, 0x2194, # → ← ↑ ↓ ↔
    0x2026, 0x00B5, 0x00B2, 0x00B3, # … µ ² ³
    0x2039, 0x203A, 0x00A7, 0x00A9  # ‹ › § ©
)
foreach ($c in $special) { if (-not $cps.Contains($c)) { $cps.Add($c) } }
$cps.Sort()
if ($cps.Count -gt 256) { throw "charset $($cps.Count) > 256 cells" }

$pfc = New-Object System.Drawing.Text.PrivateFontCollection
$pfc.AddFontFile($TtfPath)
$fam = $pfc.Families[0]
$famName = $fam.Name
$em = $fam.GetEmHeight([System.Drawing.FontStyle]::Regular)
$cellAscent = $fam.GetCellAscent([System.Drawing.FontStyle]::Regular)
$cellDescent = $fam.GetCellDescent([System.Drawing.FontStyle]::Regular)
$lineSpacing = $fam.GetLineSpacing([System.Drawing.FontStyle]::Regular)

$ttfHash = (Get-FileHash -LiteralPath $TtfPath -Algorithm SHA256).Hash.ToLowerInvariant()
$fmt = [System.Drawing.StringFormat]::GenericTypographic

$fontsDef = @(
    @{ name = 'ui_font';       size = 16; line_height = 22 },
    @{ name = 'ui_font_small'; size = 12; line_height = 18 }
)

$fontBlocks = New-Object System.Collections.Generic.List[string]
$allMeta = @{}

foreach ($def in $fontsDef) {
    $size = [int]$def.size
    $font = New-Object System.Drawing.Font($fam, [single]$size, [System.Drawing.FontStyle]::Regular, [System.Drawing.GraphicsUnit]::Pixel)
    $ascPx = [double]$cellAscent * $size / [double]$em
    $desPx = [double]$cellDescent * $size / [double]$em
    $leadPx = [Math]::Max(0.0, [double]$def.line_height - [Math]::Ceiling($ascPx + $desPx))
    $baselineY = 12.0
    $atlas = New-Object byte[] 65536
    $glyphItems = New-Object System.Collections.Generic.List[string]
    $advItems = New-Object System.Collections.Generic.List[string]
    $idx = 0
    foreach ($cp in $cps) {
        $s = [string][char]$cp
        $bmp = New-Object System.Drawing.Bitmap(16, 16, [System.Drawing.Imaging.PixelFormat]::Format24bppRgb)
        $g = [System.Drawing.Graphics]::FromImage($bmp)
        $g.Clear([System.Drawing.Color]::Black)
        $g.PageUnit = [System.Drawing.GraphicsUnit]::Pixel
        $g.TextRenderingHint = [System.Drawing.Text.TextRenderingHint]::SingleBitPerPixelGridFit
        $adv = $g.MeasureString($s, $font, 1000, $fmt).Width
        $advance = [int][Math]::Round($adv, [MidpointRounding]::AwayFromZero)
        if ($cp -eq 0x20 -and $advance -lt 2) { $advance = [int][Math]::Round($size * 0.25, [MidpointRounding]::AwayFromZero) }
        if ($advance -lt 1) { $advance = 1 }
        if ($advance -gt 16) { $advance = 16 }
        $g.DrawString($s, $font, [System.Drawing.Brushes]::White, [single]0, [single]($baselineY - $ascPx), $fmt)
        $col = $idx % 16
        $row = [int][Math]::Floor($idx / 16)
        $x0 = $col * 16
        $y0 = $row * 16
        for ($y = 0; $y -lt 16; $y++) {
            for ($x = 0; $x -lt 16; $x++) {
                $p = $bmp.GetPixel($x, $y)
                if ($p.R -gt 64) { $atlas[($y0 + $y) * 256 + ($x0 + $x)] = 255 }
            }
        }
        $g.Dispose(); $bmp.Dispose()
        $glyphItems.Add(('"{0}":{{"cell":{1},"col":{2},"row":{3},"advance":{4}}}' -f $cp, $idx, $col, $row, $advance))
        $advItems.Add(('"{0}":{1}' -f $cp, $advance))
        $idx++
    }
    $font.Dispose()
    $name = $def.name
    $r8Path = Join-Path $OutDir ($name + '.r8')
    [System.IO.File]::WriteAllBytes($r8Path, $atlas)
    $sha = [System.Security.Cryptography.SHA256]::Create()
    $hash = (($sha.ComputeHash($atlas) | ForEach-Object { $_.ToString('x2') }) -join '')
    $sha.Dispose()
    $ic = [System.Globalization.CultureInfo]::InvariantCulture
    $ascS = ([Math]::Round($ascPx, 2)).ToString('0.##', $ic)
    $desS = ([Math]::Round($desPx, 2)).ToString('0.##', $ic)
    $leadS = ([Math]::Round($leadPx, 2)).ToString('0.##', $ic)
    $baseS = ([double]$baselineY).ToString('0', $ic)
    $allMeta[$name] = @{
        size_px = $size; line_height = $def.line_height;
        ascent_px = $ascS; descent_px = $desS;
        leading_px = $leadS; baseline_y = $baseS;
        r8_sha256 = $hash
    }
    $fontBlocks.Add(('"{0}":{{"size_px":{1},"line_height":{2},"ascent_px":{3},"descent_px":{4},"leading_px":{5},"baseline_y":{6},"cell":16,"cols":16,"rows":16,"atlas_w":256,"atlas_h":256,"glyph_count":{7},"r8":"{0}.r8","png":"{0}.png","r8_sha256":"{8}","glyphs":{{{9}}},"advance":{{{10}}}}}' -f `
            $name, $size, $def.line_height, $ascS, $desS, $leadS, $baseS, $idx, $hash, ($glyphItems -join ','), ($advItems -join ',')))
}

$cpsJson = ($cps | ForEach-Object { '"{0}"' -f $_ }) -join ','
$metrics = ('{{"format_version":"mt-ui-font-atlas-1","generator":"atlas/generate_atlas.ps1 (System.Drawing/GDI+), IBM Plex Sans Regular","family":"{0}","style":"Regular","source_ttf":"IBMPlexSans-Regular.ttf","source_ttf_sha256":"{1}","license":"SIL OFL 1.1","cell":16,"grid_cols":16,"grid_rows":16,"atlas_w":256,"atlas_h":256,"baseline_y":12,"glyph_count":{2},"charset":[{3}],"fonts":{{{4}}}}}' -f `
    $famName, $ttfHash, $cps.Count, $cpsJson, ($fontBlocks -join ','))
[System.IO.File]::WriteAllText((Join-Path $OutDir 'metrics.json'), $metrics, $utf8)
$pfc.Dispose()
Write-Output ("atlas: generated {0} glyphs x 2 fonts (16px, 12px) r8 sha ui_font={1} ui_font_small={2}" -f $cps.Count, $allMeta['ui_font'].r8_sha256, $allMeta['ui_font_small'].r8_sha256)

$py = Get-Command python -ErrorAction SilentlyContinue
if ($null -ne $py) {
    & $py.Source (Join-Path $PSScriptRoot 'finalize_atlas.py') $OutDir
} else {
    Write-Output "python not found: run 'python finalize_atlas.py <OutDir>' manually to create PNG and metrics.js"
}
