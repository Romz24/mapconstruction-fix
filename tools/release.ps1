# Собирает version.dll, упаковывает её с файлами редактора и выпускает релиз на GitHub.
# Запускается из .github/workflows/release.yml после пуша в master.
#
#   tools\release.ps1             - пробный запуск: архив и описание в build\release, без публикации
#   tools\release.ps1 -Publish    - то же и релиз с новым тегом на текущем коммите
#
# Релиза нет, если после последнего тега не менялись src\ и build.bat.
# Версия: +1 к последнему числу; [minor] или [major] в сообщении любого нового коммита поднимает старшие.
param(
    [ValidateSet('auto', 'patch', 'minor', 'major')][string]$Bump = 'auto',
    [switch]$Publish
)
$ErrorActionPreference = 'Stop'
[Console]::OutputEncoding = New-Object Text.UTF8Encoding $false
Set-Location (Split-Path $PSScriptRoot)

$repo = 'Romz24/mapconstruction-fix'
# Файлов редактора в репозитории нет, они берутся из архива этого релиза. Не удаляйте его.
$baseTag = 'v1.2.0'
$baseZip = "mapconstruction-fix-$baseTag.zip"
$baseHash = '2acb4fcb6b472e8b6152f20fbb66e091cb516ca04950539a535a16ab094a6e95'

function Assert-Exit([string]$what) {
    if ($LASTEXITCODE -ne 0) { throw "$what failed (exit code $LASTEXITCODE)" }
}

# --- версия ---
$last = git describe --tags --abbrev=0 --match 'v[0-9]*'
Assert-Exit 'git describe'
if ($last -notmatch '^v(\d+)\.(\d+)\.(\d+)$') { throw "Unexpected tag: $last" }
$major = [int]$Matches[1]; $minor = [int]$Matches[2]; $patch = [int]$Matches[3]

git diff --quiet $last HEAD -- src build.bat
if ($LASTEXITCODE -eq 0) {
    Write-Host "src and build.bat are the same as in $last - nothing to release."
    exit 0
}
if ($LASTEXITCODE -ne 1) { throw 'git diff failed' }

if ($Bump -eq 'auto') {
    $messages = (git log "$last..HEAD" --format=%B) -join "`n"
    Assert-Exit 'git log'
    if ($messages.Contains('[major]')) { $Bump = 'major' }
    elseif ($messages.Contains('[minor]')) { $Bump = 'minor' }
    else { $Bump = 'patch' }
}
switch ($Bump) {
    'major' { $major++; $minor = 0; $patch = 0 }
    'minor' { $minor++; $patch = 0 }
    'patch' { $patch++ }
}
$version = "v$major.$minor.$patch"
Write-Host "$last -> $version ($Bump)"

# --- сборка ---
cmd /c .\build.bat
Assert-Exit 'build.bat'

# --- архив ---
$out = 'build\release'
if (Test-Path $out) { Remove-Item $out -Recurse -Force }
New-Item -ItemType Directory $out | Out-Null
gh release download $baseTag -R $repo -p $baseZip -D $out
Assert-Exit 'gh release download'
if ((Get-FileHash "$out\$baseZip" -Algorithm SHA256).Hash -ne $baseHash) { throw "$baseZip has a wrong SHA256" }
Expand-Archive "$out\$baseZip" "$out\files"
Copy-Item build\version.dll "$out\files\editor\version.dll" -Force
$zip = "$out\mapconstruction-fix-$version.zip"
Compress-Archive "$out\files\editor" $zip

# --- описание: заголовки новых коммитов, без тех, что не трогали DLL ---
$changes = (git log "$last..HEAD" --reverse --no-merges '--format=- %s' -- src build.bat) -join "`n"
Assert-Exit 'git log'
$notes = @"
``version.dll`` для **SA-MP Map Construction**: исправляет редактор в памяти при запуске, оригинальный ``editor.exe`` не меняется.

### Новое
$changes

Подробности - в [README](https://github.com/$repo/blob/$version/README.md), все изменения - в [сравнении с $last](https://github.com/$repo/compare/$last...$version).

### Установка
Распакуйте архив в папку GTA San Andreas, чтобы получилось ``GTA San Andreas\editor\editor.exe``, и запускайте ``editor\editor.exe``. Если редактор уже стоит из прошлой версии, достаточно заменить ``version.dll``.

В архиве оригинальные файлы редактора (``editor.exe``, ``GTAINTERFACE.dll``, ``newton.dll``, ``background.txd``) и ``version.dll``. Чтобы вернуть стандартное поведение, удалите ``version.dll``.

Поддерживаемая сборка: ``editor.exe``, 1 310 720 байт, MD5 ``bdde354101733b90ff2c3499dab2ddbc``.

Тема на форуме: https://pawn.wiki/index.php?showtopic=595
"@
[IO.File]::WriteAllText("$PWD\$out\notes.md", $notes)

if (-not $Publish) {
    Write-Host "Dry run: $zip, $out\notes.md"
    exit 0
}
$sha = git rev-parse HEAD
Assert-Exit 'git rev-parse'
gh release create $version $zip -R $repo --target $sha --title $version --notes-file "$out\notes.md" --latest
Assert-Exit 'gh release create'
