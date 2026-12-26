# 配布用の zip を作る: powershell -ExecutionPolicy Bypass -File tools\package.ps1
#   dist\P4U2-Improvement-Mod-v<版>.zip          使う人に渡すもの
#   dist\P4U2-Improvement-Mod-v<版>-source.zip   ソース
# 先に build.bat を実行しておく（テストが全部通ったものだけを入れる）。
# 入れるファイルは下に書いたものだけ。ログ・記録・設定・ゲームから作った絵は入れない。
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$ver = [regex]::Match([IO.File]::ReadAllText("$root\src\core\version.hpp"), 'P4IM_VERSION "([^"]+)"').Groups[1].Value
$name = "P4U2-Improvement-Mod-v$ver"
$dist = "$root\dist"
$dll = "$root\build-x64\Release\d3d9.dll"
if (!(Test-Path $dll)) { throw 'build.bat を先に実行してください' }
if ((Get-Item $dll).VersionInfo.FileVersion -ne $ver) { throw "d3d9.dll の版が $ver ではありません。build.bat を実行し直してください" }
$newer = Get-ChildItem "$root\src" -Recurse -File -Include *.cpp, *.hpp, *.rc, *.def | Where-Object { $_.LastWriteTime -gt (Get-Item $dll).LastWriteTime }
if ($newer) { throw "d3d9.dll より新しいソースがあります。build.bat を実行し直してください: $($newer.Name -join ', ')" }
& "$root\build-x64\Release\test_core.exe" | Out-Null
if ($LASTEXITCODE) { throw 'テストが通っていません' }

# 中の場所 -> 元のファイル
$user = [ordered]@{ 'd3d9.dll' = $dll }
foreach ($f in 'install.bat', 'uninstall.bat', 'setup/common.ps1', 'setup/install.ps1', 'setup/uninstall.ps1') { $user[$f] = "$root\release\$f" }
foreach ($l in 'ja', 'en', 'zh', 'ko', 'pt', 'es') { $user["README_$l.txt"] = "$root\release\README_$l.txt" }
$src = [ordered]@{}
foreach ($f in 'CMakeLists.txt', 'README.md', 'README.ja.md', 'DETAILS.ja.md', 'SECURITY.md', 'SECURITY.ja.md', 'LICENSE', 'LICENSE.ja.md', '.gitignore', '.gitattributes', 'DESIGN.md', 'build.bat', 'test.bat', 'probe.bat') { $src[$f] = "$root\$f" }
foreach ($d in 'src', 'tests', 'tools', 'release') {
    Get-ChildItem "$root\$d" -Recurse -File | Where-Object { $_.Extension -in '.cpp', '.hpp', '.def', '.rc', '.py', '.ini', '.ps1', '.bat', '.txt' -and $_.FullName -notmatch '__pycache__' } |
        ForEach-Object { $src[$_.FullName.Substring($root.Length + 1).Replace('\', '/')] = $_.FullName }
}

# 作った人のパソコンの情報が入っていないか（フォルダの場所、ユーザー名、パソコンの名前）
$bad = @($env:USERPROFILE, $env:USERPROFILE.Replace('\', '/'), "Users\$env:USERNAME", "Users/$env:USERNAME", $env:COMPUTERNAME, '.pdb')
foreach ($set in $user, $src) {
    foreach ($e in $set.GetEnumerator()) {
        $b = [IO.File]::ReadAllBytes($e.Value)
        foreach ($t in [Text.Encoding]::UTF8.GetString($b), [Text.Encoding]::Unicode.GetString($b)) {
            foreach ($w in $bad) {
                if ($e.Key -eq 'tools/package.ps1' -and $w -eq '.pdb') { continue }
                if ($t.IndexOf($w, [StringComparison]::OrdinalIgnoreCase) -ge 0) { throw "$($e.Key) に $w が入っています" }
            }
        }
    }
}

Add-Type -AssemblyName System.IO.Compression, System.IO.Compression.FileSystem
New-Item -ItemType Directory -Force $dist | Out-Null
foreach ($z in @(@("$dist\$name.zip", $user), @("$dist\$name-source.zip", $src))) {
    if (Test-Path $z[0]) { Remove-Item $z[0] }
    $zip = [IO.Compression.ZipFile]::Open($z[0], 'Create')
    try { foreach ($e in $z[1].GetEnumerator()) { [void][IO.Compression.ZipFileExtensions]::CreateEntryFromFile($zip, $e.Value, "$name/$($e.Key)") } } finally { $zip.Dispose() }
    '{0}  {1} ファイル  {2:N0} バイト' -f $z[0], $z[1].Count, (Get-Item $z[0]).Length
}
