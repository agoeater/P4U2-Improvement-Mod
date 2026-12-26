# P4U2 Improvement Mod を外す。uninstall.bat から呼ばれる。
# 使う人の設定や記録は、はっきり「はい」と答えたときだけ消す。
param([string]$Game, [string]$Lang)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'common.ps1')
try {
    $dir = Get-Game $Game
    if (!$dir) { Write-Host $T.cancel; exit 1 }
    if (Test-Running $dir) { Write-Host $T.running; exit 1 }
    $dll = Join-Path $dir 'd3d9.dll'
    $chain = Join-Path $dir 'd3d9_chain.dll'
    $has = Test-Path -LiteralPath $dll
    if ($has -and !(Test-Ours $dll)) { Write-Host $T.notours; exit 1 }
    if ($has) {
        Remove-Item -LiteralPath $dll -Force
        if (Test-Path -LiteralPath $chain) { Rename-Item -LiteralPath $chain -NewName 'd3d9.dll'; Write-Host $T.chainback }
        Write-Host $T.removed
    } else {
        Write-Host $T.none
    }
    # また作れるもの
    foreach ($f in 'p4u2im.log', 'p4u2im_preview.dat', 'p4u2im_preview.dat.tmp', 'p4u2im_old.dll', 'p4u2im_update.tmp') {
        $p = Join-Path $dir $f
        if (Test-Path -LiteralPath $p) { Remove-Item -LiteralPath $p -Force }
    }
    $mine = @('p4u2im.ini', 'p4u2im_colors.ini', 'p4u2im_rank.csv', 'p4u2im_rec', 'p4u2im_replay', 'p4u2im_palettes', 'p4u2im_music' | ForEach-Object { Join-Path $dir $_ } | Where-Object { Test-Path -LiteralPath $_ })
    if ($mine.Count) {
        Write-Host ''
        Write-Host $T.data
        $mine | ForEach-Object { Write-Host "  $_" }
        if (Confirm-Yes $T.dataask) { $mine | ForEach-Object { Remove-Item -LiteralPath $_ -Recurse -Force }; Write-Host $T.datadone }
    }
    exit 0
} catch {
    Write-Host "$($T.fail): $($_.Exception.Message)"
    exit 1
}
