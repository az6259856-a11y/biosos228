# mkconfig.ps1 — Windows counterpart of tools/mkconfig.py
param(
    [string]$BootTxt = "boot.txt",
    [string]$AsmOut  = "build\boot_config.asm",
    [string]$HOut    = "build\boot_config.h"
)

$width = 0; $height = 0
$textScale = 2
$startColor = [uint32]0x00000000
$cpushow = 1
$hints = 1

$colors = @{
    black      = [uint32]0x00000000
    blue       = [uint32]0x00101080
    darkgreen  = [uint32]0x00104010
    maroon     = [uint32]0x00601010
    purple     = [uint32]0x00401050
}

if (Test-Path $BootTxt) {
    foreach ($raw in (Get-Content $BootTxt)) {
        $line = ($raw -split '#', 2)[0].Trim()
        if (!$line -or !$line.Contains('=')) { continue }
        $parts = $line -split '=', 2
        $key = $parts[0].Trim().ToLowerInvariant()
        $val = $parts[1].Trim().ToLowerInvariant()

        switch ($key) {
            'resolution' {
                if ($val -eq 'auto') { $width = 0; $height = 0 }
                elseif ($val -match '^(\d{2,4})\s*x\s*(\d{2,4})$') {
                    $w = [int]$Matches[1]; $h = [int]$Matches[2]
                    if ($w -ge 640 -and $w -le 1920 -and $h -ge 480 -and $h -le 1200) {
                        $width = $w; $height = $h
                    }
                }
            }
            'text_scale' {
                if ($val -match '^\d+$') {
                    $n = [int]$val
                    if ($n -ge 1 -and $n -le 3) { $textScale = $n }
                }
            }
            'cpushow' {
                if ($val -in @('1','yes','true','on')) { $cpushow = 1 }
                elseif ($val -in @('0','no','false','off')) { $cpushow = 0 }
            }
            'hints' {
                if ($val -in @('1','yes','true','on')) { $hints = 1 }
                elseif ($val -in @('0','no','false','off')) { $hints = 0 }
            }
            'start_color' {
                if ($colors.ContainsKey($val)) { $startColor = $colors[$val] }
                else {
                    $s = $val -replace '^0x',''
                    if ($s -match '^[0-9a-f]{6}$') {
                        $startColor = [Convert]::ToUInt32($s, 16)
                    }
                }
            }
        }
    }
}

[IO.File]::WriteAllText($AsmOut,
    "; Generated from boot.txt by tools/mkconfig.ps1`n" +
    "CFG_WIDTH equ $width`nCFG_HEIGHT equ $height`n")
[IO.File]::WriteAllText($HOut,
    "// Generated from boot.txt by tools/mkconfig.ps1`n" +
    "#pragma once`n#include <stdint.h>`n" +
    "#define CFG_WIDTH ${width}u`n" +
    "#define CFG_HEIGHT ${height}u`n" +
    "#define CFG_TEXT_SCALE ${textScale}u`n" +
    "#define CFG_START_COLOR 0x$($startColor.ToString('X8'))u`n" +
    "#define CFG_CPUSHOW $cpushow`n" +
    "#define CFG_HINTS $hints`n")
