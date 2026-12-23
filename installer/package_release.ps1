param(
    [string]$Version = "1.3.0"
)
$ErrorActionPreference = 'Stop'

$root = "C:\Users\Kazekageai\Documents\GruppasLauncher"
$buildDir = "$root\build_v3"
$updDir = "$root\updater"
$instDir = "$root\installer"
$stageDir = "$instDir\dist_stage"
$dlDir = "$env:USERPROFILE\Downloads"

$env:PATH = "C:\Qt\6.11.2\mingw_64\bin;C:\Qt\Tools\mingw1310_64\bin;$env:PATH"

if (!(Test-Path "$buildDir\appGruppasLauncher.exe")) { throw "Missing $buildDir\appGruppasLauncher.exe" }
if (!(Test-Path "$updDir\updater.exe")) { throw "Missing $updDir\updater.exe" }

if (Test-Path $stageDir) { Remove-Item $stageDir -Recurse -Force }
New-Item -ItemType Directory -Force -Path $stageDir | Out-Null

Copy-Item "$buildDir\appGruppasLauncher.exe" "$stageDir\appGruppasLauncher.exe" -Force
Copy-Item "$updDir\updater.exe" "$stageDir\updater.exe" -Force
Copy-Item "$updDir\updater.exe" "$buildDir\updater.exe" -Force

# Deploy clean Qt runtime directly into dist_stage
& "C:\Qt\6.11.2\mingw_64\bin\windeployqt.exe" --force --qmldir $root --compiler-runtime "$stageDir\appGruppasLauncher.exe" | Out-Null
if ($LASTEXITCODE -ne 0) { throw "windeployqt failed with $LASTEXITCODE" }

# Generate launcher-manifest.json from staged runtime files
$filesList = New-Object System.Collections.Generic.List[object]
$allFiles = Get-ChildItem $stageDir -Recurse -File | Sort-Object FullName
foreach ($f in $allFiles) {
    $rel = $f.FullName.Substring($stageDir.Length + 1).Replace('\', '/')
    if ($rel -ieq "Uninstall.exe" -or $rel -ieq ".launcher_meta.json" -or $rel -ieq "launcher-manifest.json") { continue }
    $sha = (Get-FileHash $f.FullName -Algorithm SHA256).Hash.ToLowerInvariant()
    $filesList.Add([ordered]@{
        path = $rel
        size = $f.Length
        sha256 = $sha
    })
}

$zipName = "GruppasLauncher_v$Version.zip"
$payloadZip = "$instDir\payload.zip"
$dlZip = "$dlDir\$zipName"
if (Test-Path $payloadZip) { Remove-Item $payloadZip -Force }

Add-Type -AssemblyName System.IO.Compression.FileSystem
[System.IO.Compression.ZipFile]::CreateFromDirectory($stageDir, $payloadZip, [System.IO.Compression.CompressionLevel]::Optimal, $false)
Copy-Item $payloadZip $dlZip -Force

$zipInfo = Get-Item $dlZip
$zipSha = (Get-FileHash $dlZip -Algorithm SHA256).Hash.ToLowerInvariant()

$manifestObj = [ordered]@{
    schemaVersion = 1
    version = $Version
    zipName = $zipName
    zipSize = $zipInfo.Length
    zipSha256 = $zipSha
    files = $filesList
}
$manifestJson = $manifestObj | ConvertTo-Json -Depth 6
[System.IO.File]::WriteAllText("$dlDir\launcher-manifest.json", $manifestJson, [System.Text.UTF8Encoding]::new($false))
[System.IO.File]::WriteAllText("$buildDir\launcher-manifest.json", $manifestJson, [System.Text.UTF8Encoding]::new($false))

# Build Setup / Uninstall executable embedding payload.zip
Set-Location $instDir
& windres installer.rc -O coff -o installer_res.o
if ($LASTEXITCODE -ne 0) { throw "windres installer failed" }
$outSetup = "$dlDir\GruppasLauncherSetup-$Version.exe"
& g++ -std=c++17 -O2 -municode -mwindows installer_main.cpp installer_res.o -o $outSetup -static -static-libgcc -static-libstdc++ -lgdiplus -ldwmapi -lole32 -lshell32 -lshlwapi -lz -luuid
if ($LASTEXITCODE -ne 0) { throw "g++ installer failed" }

Write-Host "PACKAGE_OK Setup=$outSetup ($(Get-Item $outSetup | Select-Object -ExpandProperty Length)) Zip=$dlZip ($($zipInfo.Length)) Files=$($filesList.Count)"
