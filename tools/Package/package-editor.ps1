<#
  Editörü başka bir bilgisayara götürülebilecek tek bir klasör olarak paketler.

  Paket, repo'nun düzenini aynen kurar; editör motorun kökünü exe'nin yerinden bulduğu için (editor/src/EditorPaths.cpp,
  engine/src/Core/FileSystem/FileSystem.cpp) klasör nereye taşınırsa taşınsın çalışır:

    Catalyst Editor.cmd                    editörü başlatır
    OKUBENI.txt                            gereksinimler
    bin/<konfigürasyon>/editor/            CatalystEditor.exe, Catalyst.dll, shader derleyicisi, C++ çalışma zamanı
    bin/<konfigürasyon>/Catalyst/          Catalyst.lib (script'ler buna bağlanır)
    bin/<konfigürasyon>/HeaderTool/        script'lerin alanlarını okuyan araç
    editor/resources/, engine/assets/      editörün ve motorun yazı tipleri, ikonları, shader'ları
    engine/include/, build/                script'lerin derlendiği başlıklar ve ayarlar
    templates/                             yeni proje şablonları
    Projeler/KristalVadisi/                (-Sample ile) örnek oyun

  Kullanım:
    tools\Package\package-editor.ps1                       Release, bin\Package\Catalyst-Release
    tools\Package\package-editor.ps1 -Sample -Zip          örnek oyunla birlikte, yanına .zip
    tools\Package\package-editor.ps1 -Configuration Dist -Output D:\Catalyst
#>
param(
    [ValidateSet("Release", "Dist")]
    [string]$Configuration = "Release",
    [string]$Output,
    [switch]$Sample,
    [switch]$Zip
)

$ErrorActionPreference = "Stop"
$root = (Resolve-Path (Join-Path $PSScriptRoot "..\..")).Path
if (-not $Output) { $Output = Join-Path $root "bin\Package\Catalyst-$Configuration" }
$Output = [System.IO.Path]::GetFullPath($Output)
$bin = Join-Path $root "bin\$Configuration"

# Derlenmiş dosyalar var mı
$required = @(
    "editor\CatalystEditor.exe", "editor\Catalyst.dll", "editor\dxcompiler.dll", "editor\dxil.dll",
    "Catalyst\Catalyst.lib", "HeaderTool\CatalystHeaderTool.exe"
)
foreach ($file in $required) {
    if (-not (Test-Path (Join-Path $bin $file))) {
        throw "bin\$Configuration\$file yok. Önce çözümü $Configuration yapılandırmasında derleyin."
    }
}

if (Test-Path $Output) {
    # Yalnızca bu betiğin önceki çıktısı silinir.
    if (-not (Test-Path (Join-Path $Output "OKUBENI.txt"))) {
        throw "$Output zaten var ve bir Catalyst paketi değil; başka bir -Output verin."
    }
    Remove-Item -Recurse -Force $Output
}
New-Item -ItemType Directory -Force $Output | Out-Null

function Copy-Folder([string]$from, [string]$to, [string[]]$excludeFiles = @(), [string[]]$excludeDirs = @()) {
    $arguments = @($from, $to, "/E", "/NFL", "/NDL", "/NJH", "/NJS", "/NP", "/R:1", "/W:1")
    if ($excludeFiles.Count) { $arguments += "/XF"; $arguments += $excludeFiles }
    if ($excludeDirs.Count) { $arguments += "/XD"; $arguments += $excludeDirs }
    & robocopy @arguments | Out-Null
    if ($LASTEXITCODE -ge 8) { throw "Kopyalanamadı: $from" }
}

# Programlar (PDB'ler hariç)
foreach ($folder in "editor", "HeaderTool") {
    Copy-Folder (Join-Path $bin $folder) (Join-Path $Output "bin\$Configuration\$folder") @("*.pdb", "*.ilk", "*.exp", "*.lib") @("Crashes")
}
New-Item -ItemType Directory -Force (Join-Path $Output "bin\$Configuration\Catalyst") | Out-Null
Copy-Item (Join-Path $bin "Catalyst\Catalyst.lib") (Join-Path $Output "bin\$Configuration\Catalyst")

# Kaynaklar, başlıklar, şablonlar
Copy-Folder (Join-Path $root "editor\resources") (Join-Path $Output "editor\resources")
Copy-Folder (Join-Path $root "engine\assets") (Join-Path $Output "engine\assets")
Copy-Folder (Join-Path $root "engine\include") (Join-Path $Output "engine\include")
Copy-Folder (Join-Path $root "templates") (Join-Path $Output "templates")
New-Item -ItemType Directory -Force (Join-Path $Output "build") | Out-Null
Copy-Item (Join-Path $root "build\Catalyst.GameModule.*") (Join-Path $Output "build")

# Visual C++ çalışma zamanı (uygulamanın yanına): script'siz projeler Visual Studio'suz bilgisayarda da açılır.
$crt = $null
$vswhere = Join-Path ${env:ProgramFiles(x86)} "Microsoft Visual Studio\Installer\vswhere.exe"
if (Test-Path $vswhere) {
    $vs = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
    if ($vs) {
        $crt = Get-ChildItem (Join-Path $vs "VC\Redist\MSVC") -Directory -ErrorAction SilentlyContinue |
            Sort-Object Name -Descending |
            ForEach-Object { Get-ChildItem (Join-Path $_.FullName "x64") -Directory -Filter "Microsoft.VC*.CRT" -ErrorAction SilentlyContinue } |
            Select-Object -First 1
    }
}
if ($crt) {
    foreach ($folder in "editor", "HeaderTool") {
        Copy-Item (Join-Path $crt.FullName "*.dll") (Join-Path $Output "bin\$Configuration\$folder")
    }
} else {
    Write-Warning "Visual C++ çalışma zamanı bulunamadı; pakette yok (hedef bilgisayarda VC++ 2015-2022 x64 kurulu olmalı)."
}

# Örnek oyun (Library olmadan: ilk açılışta yeniden üretilir)
if ($Sample) {
    Copy-Folder (Join-Path $root "samples\KristalVadisi") (Join-Path $Output "Projeler\KristalVadisi") @() @("Library")
}

# Başlatıcı ve açıklama
$launcher = "@echo off`r`nstart `"`" `"%~dp0bin\$Configuration\editor\CatalystEditor.exe`" %*`r`n"
[System.IO.File]::WriteAllText((Join-Path $Output "Catalyst Editor.cmd"), $launcher, [System.Text.Encoding]::ASCII)

$readme = @"
Catalyst Editor

Başlatmak için "Catalyst Editor.cmd" dosyasına çift tıklayın (ya da bin\$Configuration\editor\CatalystEditor.exe).
Klasörü olduğu gibi taşıyın; içinden dosya ya da klasör çıkarmayın. Klasörün yeri önemli değildir.

Gereksinimler:
- 64 bit Windows 10 ya da 11, OpenGL 4.6 ya da Vulkan destekleyen güncel bir ekran kartı sürücüsü.
- Script'i olan projeler (ör. Kristal Vadisi) için Visual Studio 2022 ya da Build Tools for Visual Studio 2022,
  "Desktop development with C++" (C++ ile masaüstü geliştirme) bileşeniyle. Script'ler ilk açılışta bilgisayarınızda
  derlenir; bu birkaç dakika sürebilir. Script'siz projeler için gerekmez.
"@
if ($Sample) {
    $readme += "`r`nÖrnek oyun: Hub'da Proje Aç ile Projeler\KristalVadisi\KristalVadisi.cproject dosyasını seçin, sonra Oyna.`r`n"
}
[System.IO.File]::WriteAllText((Join-Path $Output "OKUBENI.txt"), $readme.Replace("`r`n", "`n").Replace("`n", "`r`n"), (New-Object System.Text.UTF8Encoding $true))

$size = (Get-ChildItem $Output -Recurse -File | Measure-Object Length -Sum).Sum / 1MB
Write-Host ("Paket hazır: {0} ({1:N0} MB)" -f $Output, $size)

if ($Zip) {
    $zipPath = "$Output.zip"
    if (Test-Path $zipPath) { Remove-Item -Force $zipPath }
    Compress-Archive -Path (Join-Path $Output "*") -DestinationPath $zipPath -CompressionLevel Optimal
    Write-Host ("Zip: {0} ({1:N0} MB)" -f $zipPath, ((Get-Item $zipPath).Length / 1MB))
}
