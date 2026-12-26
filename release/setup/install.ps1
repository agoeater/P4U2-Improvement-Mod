# P4U2 Improvement Mod を入れる。install.bat から呼ばれる。
# ゲームのフォルダに d3d9.dll を 1 つ置くだけで、ゲームのファイルは書き換えない。
param([string]$Game, [string]$Lang)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'common.ps1')
try {
    $src = Join-Path (Split-Path -Parent $PSScriptRoot) 'd3d9.dll'
    if (!(Test-Path -LiteralPath $src)) { Write-Host $T.nodll; exit 1 }
    $dir = Get-Game $Game
    if (!$dir) { Write-Host $T.cancel; exit 1 }
    if (Test-Running $dir) { Write-Host $T.running; exit 1 }
    $dst = Join-Path $dir 'd3d9.dll'
    $chain = Join-Path $dir 'd3d9_chain.dll'
    if ((Test-Path -LiteralPath $dst) -and !(Test-Ours $dst)) {
        Write-Host $T.foreign
        if (Test-Path -LiteralPath $chain) { Write-Host $T.chainbusy; exit 1 }
        if (!(Confirm-Yes $T.chainask)) { Write-Host $T.cancel; exit 1 }
        Rename-Item -LiteralPath $dst -NewName 'd3d9_chain.dll'
    }
    Copy-Item -LiteralPath $src -Destination $dst -Force
    Unblock-File -LiteralPath $dst
    Write-Host "$($T.done): $dir"
    Write-Host $T.next
    exit 0
} catch {
    Write-Host "$($T.fail): $($_.Exception.Message)"
    exit 1
}
