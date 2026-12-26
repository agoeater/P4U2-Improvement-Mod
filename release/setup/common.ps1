# P4U2 Improvement Mod: install.ps1 / uninstall.ps1 が使う共通の部分（言葉と、ゲームのフォルダ探し）
$all = @{
    ja = @{
        running = 'ゲームが動いています。終了してから、もう一度実行してください。'
        notfound = 'P4U2 のフォルダが見つかりません。P4U2.exe のあるフォルダの場所を貼り付けて Enter を押してください（やめるときは何も書かずに Enter）'
        cancel = '中止しました。何も変えていません。'
        nodll = 'd3d9.dll がありません。zip を全部展開してから実行してください。'
        foreign = 'ゲームのフォルダに、別の mod の d3d9.dll（DXVK や ReShade など）があります。'
        chainask = 'それを d3d9_chain.dll という名前に変えて、一緒に使いますか？ [y/N]'
        chainbusy = 'd3d9_chain.dll がもうあるので、続けられません。どちらを使うか決めて、いらないほうを別の場所に移してください。'
        done = '入れました'
        next = 'ゲームを起動すると、左上に情報パネルが出ます。言語は Windows に合わせて選ばれ、トレーニング中に TAB → 一番下の「言語 / Language」で変えられます。'
        notours = 'ゲームのフォルダの d3d9.dll は、この mod のものではないので消しません。'
        none = 'この mod は入っていません。'
        removed = '外しました。ゲームは元どおりに動きます。'
        chainback = 'd3d9_chain.dll を d3d9.dll に戻しました。'
        data = '設定・自作カラー・パレット・録画・リプレイ・戦績の記録（p4u2im で始まるファイルとフォルダ）は残してあります。'
        dataask = 'これらも全部消しますか？ 元には戻せません。 [y/N]'
        datadone = '全部消しました。'
        fail = 'できませんでした'
    }
    en = @{
        running = 'The game is running. Close it and run this again.'
        notfound = 'Could not find the P4U2 folder. Paste the path of the folder that contains P4U2.exe and press Enter (press Enter alone to cancel)'
        cancel = 'Cancelled. Nothing was changed.'
        nodll = 'd3d9.dll is missing. Extract the whole zip first, then run this.'
        foreign = 'The game folder already has a d3d9.dll from another mod (DXVK, ReShade...).'
        chainask = 'Rename it to d3d9_chain.dll and use both? [y/N]'
        chainbusy = 'd3d9_chain.dll already exists, so this cannot continue. Decide which one to use and move the other one away.'
        done = 'Installed'
        next = 'Start the game: an info panel appears at the top left. The language follows Windows. To change it, press TAB in Training Mode and use "Language" at the bottom.'
        notours = 'The d3d9.dll in the game folder is not from this mod, so it was not removed.'
        none = 'This mod is not installed.'
        removed = 'Removed. The game is back to normal.'
        chainback = 'Renamed d3d9_chain.dll back to d3d9.dll.'
        data = 'Settings, custom colors, palettes, recordings, replays and match records were kept (files and folders starting with p4u2im).'
        dataask = 'Delete all of them too? This cannot be undone. [y/N]'
        datadone = 'Everything was deleted.'
        fail = 'Failed'
    }
    zh = @{
        running = '游戏正在运行。请关闭后重新执行。'
        notfound = '找不到 P4U2 的文件夹。请粘贴 P4U2.exe 所在文件夹的路径并按 Enter（直接按 Enter 则取消）'
        cancel = '已取消。没有做任何更改。'
        nodll = '找不到 d3d9.dll。请先解压整个 zip 再执行。'
        foreign = '游戏文件夹中已有其他 mod 的 d3d9.dll（DXVK、ReShade 等）。'
        chainask = '是否将其改名为 d3d9_chain.dll 并一起使用？ [y/N]'
        chainbusy = '已存在 d3d9_chain.dll，无法继续。请决定使用哪一个，并将另一个移到别处。'
        done = '已安装'
        next = '启动游戏后，左上角会显示信息面板。语言跟随 Windows，可在练习模式中按 TAB，在最下方的“语言 / Language”更改。'
        notours = '游戏文件夹中的 d3d9.dll 不是本 mod 的文件，因此没有删除。'
        none = '尚未安装本 mod。'
        removed = '已卸载。游戏恢复原状。'
        chainback = '已将 d3d9_chain.dll 改回 d3d9.dll。'
        data = '设置、自制颜色、调色板、录像、对战记录等（以 p4u2im 开头的文件和文件夹）已保留。'
        dataask = '是否也全部删除？此操作无法撤销。 [y/N]'
        datadone = '已全部删除。'
        fail = '操作失败'
    }
    ko = @{
        running = '게임이 실행 중입니다. 종료한 뒤 다시 실행해 주세요.'
        notfound = 'P4U2 폴더를 찾을 수 없습니다. P4U2.exe가 있는 폴더 경로를 붙여 넣고 Enter를 눌러 주세요(그냥 Enter를 누르면 취소)'
        cancel = '취소했습니다. 아무것도 바꾸지 않았습니다.'
        nodll = 'd3d9.dll이 없습니다. zip을 모두 압축 해제한 뒤 실행해 주세요.'
        foreign = '게임 폴더에 다른 mod의 d3d9.dll(DXVK, ReShade 등)이 있습니다.'
        chainask = '그 파일을 d3d9_chain.dll로 바꾸고 함께 쓰시겠습니까? [y/N]'
        chainbusy = 'd3d9_chain.dll이 이미 있어 계속할 수 없습니다. 어느 쪽을 쓸지 정하고 나머지는 다른 곳으로 옮겨 주세요.'
        done = '설치했습니다'
        next = '게임을 실행하면 왼쪽 위에 정보 패널이 나옵니다. 언어는 Windows에 맞춰지며, 트레이닝에서 TAB을 누르고 맨 아래 "언어 / Language"에서 바꿀 수 있습니다.'
        notours = '게임 폴더의 d3d9.dll은 이 mod의 파일이 아니므로 지우지 않았습니다.'
        none = '이 mod는 설치되어 있지 않습니다.'
        removed = '제거했습니다. 게임은 원래대로 작동합니다.'
        chainback = 'd3d9_chain.dll을 d3d9.dll로 되돌렸습니다.'
        data = '설정, 커스텀 컬러, 팔레트, 녹화, 리플레이, 전적 기록(p4u2im으로 시작하는 파일과 폴더)은 남겨 두었습니다.'
        dataask = '이것도 모두 지우시겠습니까? 되돌릴 수 없습니다. [y/N]'
        datadone = '모두 지웠습니다.'
        fail = '실패했습니다'
    }
    pt = @{
        running = 'O jogo está aberto. Feche-o e execute de novo.'
        notfound = 'Pasta do P4U2 não encontrada. Cole o caminho da pasta que contém o P4U2.exe e pressione Enter (só Enter cancela)'
        cancel = 'Cancelado. Nada foi alterado.'
        nodll = 'd3d9.dll não encontrada. Extraia o zip inteiro antes de executar.'
        foreign = 'A pasta do jogo já tem uma d3d9.dll de outro mod (DXVK, ReShade...).'
        chainask = 'Renomear para d3d9_chain.dll e usar as duas? [s/N]'
        chainbusy = 'd3d9_chain.dll já existe, então não dá para continuar. Escolha qual usar e mova a outra para outro lugar.'
        done = 'Instalado'
        next = 'Inicie o jogo: um painel aparece no canto superior esquerdo. O idioma segue o Windows. Para mudar, pressione TAB no Modo Treino e use "Idioma / Language" no fim da lista.'
        notours = 'A d3d9.dll na pasta do jogo não é deste mod, então não foi removida.'
        none = 'Este mod não está instalado.'
        removed = 'Removido. O jogo voltou ao normal.'
        chainback = 'd3d9_chain.dll voltou a se chamar d3d9.dll.'
        data = 'Configurações, cores, paletas, gravações, replays e histórico (arquivos e pastas que começam com p4u2im) foram mantidos.'
        dataask = 'Apagar tudo isso também? Não dá para desfazer. [s/N]'
        datadone = 'Tudo foi apagado.'
        fail = 'Falhou'
    }
    es = @{
        running = 'El juego está abierto. Ciérralo y ejecuta esto otra vez.'
        notfound = 'No se encontró la carpeta de P4U2. Pega la ruta de la carpeta que contiene P4U2.exe y pulsa Enter (solo Enter para cancelar)'
        cancel = 'Cancelado. No se cambió nada.'
        nodll = 'Falta d3d9.dll. Extrae todo el zip antes de ejecutar esto.'
        foreign = 'La carpeta del juego ya tiene una d3d9.dll de otro mod (DXVK, ReShade...).'
        chainask = '¿Cambiarle el nombre a d3d9_chain.dll y usar las dos? [s/N]'
        chainbusy = 'd3d9_chain.dll ya existe, así que no se puede continuar. Decide cuál usar y mueve la otra a otro sitio.'
        done = 'Instalado'
        next = 'Inicia el juego: aparece un panel arriba a la izquierda. El idioma sigue al de Windows. Para cambiarlo, pulsa TAB en Entrenamiento y usa "Idioma / Language" al final de la lista.'
        notours = 'La d3d9.dll de la carpeta del juego no es de este mod, así que no se quitó.'
        none = 'Este mod no está instalado.'
        removed = 'Quitado. El juego vuelve a la normalidad.'
        chainback = 'd3d9_chain.dll vuelve a llamarse d3d9.dll.'
        data = 'Se conservaron los ajustes, colores, paletas, grabaciones, repeticiones e historial (archivos y carpetas que empiezan por p4u2im).'
        dataask = '¿Borrarlos también? No se puede deshacer. [s/N]'
        datadone = 'Todo borrado.'
        fail = 'No se pudo'
    }
}
$code = $Lang
if (!$code) { $code = (Get-UICulture).TwoLetterISOLanguageName }
if (!$all.ContainsKey($code)) { $code = 'en' }
$T = $all[$code]
try { [Console]::OutputEncoding = [Text.Encoding]::UTF8 } catch { }

function Test-Game([string]$dir) { $dir -and (Test-Path -LiteralPath (Join-Path $dir 'P4U2.exe') -PathType Leaf) }

# Steam の置き場（ドライブを分けている人もいるので、全部のライブラリを見る）
function Find-Game {
    $roots = @()
    foreach ($k in 'HKCU:\Software\Valve\Steam', 'HKLM:\SOFTWARE\WOW6432Node\Valve\Steam', 'HKLM:\SOFTWARE\Valve\Steam') {
        $p = Get-ItemProperty -Path $k -ErrorAction SilentlyContinue
        if ($p.SteamPath) { $roots += $p.SteamPath }
        if ($p.InstallPath) { $roots += $p.InstallPath }
    }
    $roots += "${env:ProgramFiles(x86)}\Steam"
    foreach ($r in @($roots | Select-Object -Unique)) {
        $vdf = Join-Path $r 'steamapps\libraryfolders.vdf'
        if (!(Test-Path -LiteralPath $vdf)) { continue }
        foreach ($m in [regex]::Matches([IO.File]::ReadAllText($vdf), '"path"\s+"([^"]+)"')) { $roots += $m.Groups[1].Value.Replace('\\', '\') }
    }
    foreach ($r in @($roots | Select-Object -Unique)) {
        $dir = Join-Path $r.Replace('/', '\') 'steamapps\common\P4U2'
        if (Test-Game $dir) { return $dir }
    }
}

function Get-Game([string]$given) {
    if ($given) { $given = $given.Trim().Trim('"').TrimEnd('\'); if ($given -like '*.exe') { $given = Split-Path -Parent $given } }
    if (Test-Game $given) { return $given }
    if (!$given) { $given = Find-Game; if ($given) { return $given } }
    while ($true) {
        $given = Read-Host $T.notfound
        if (!$given) { return $null }
        $given = $given.Trim().Trim('"').TrimEnd('\')
        if ($given -like '*.exe') { $given = Split-Path -Parent $given }
        if (Test-Game $given) { return $given }
    }
}

# そのフォルダのゲームが動いているか（場所が読めないときは、動いているものとして扱う）
function Test-Running([string]$dir) {
    $exe = Join-Path $dir 'P4U2.exe'
    [bool](Get-Process P4U2 -ErrorAction SilentlyContinue | Where-Object { !$_.Path -or $_.Path -eq $exe })
}

# この mod の d3d9.dll か（ファイルの情報か、版の情報が無い古いものは中の文字で見分ける）
function Test-Ours([string]$file) {
    if ((Get-Item -LiteralPath $file).VersionInfo.ProductName -eq 'P4U2 Improvement Mod') { return $true }
    if ((Get-Item -LiteralPath $file).Length -gt 8MB) { return $false }
    [Text.Encoding]::ASCII.GetString([IO.File]::ReadAllBytes($file)).Contains('P4U2 Improvement Mod')
}

function Confirm-Yes([string]$question) { (Read-Host $question) -match '^\s*[ysYS]' }
