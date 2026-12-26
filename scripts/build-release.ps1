param(
    [switch]$SkipTests
)

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
Set-Location $root

# Ensure the Blood compiler and LLVM tools are reachable when the environment is fresh.
$env:Path = "$env:LOCALAPPDATA\Programs\Blood\bin;$env:LOCALAPPDATA\Programs\LLVM\LLVM\bin;$env:Path"
if (-not $env:lib) { $env:lib = [string](Get-ItemProperty 'HKCU:\Environment').lib }
if (-not $env:include) { $env:include = [string](Get-ItemProperty 'HKCU:\Environment').include }

$version = '1.0.0' # keep in sync with package.blood and app/model.blood APP_VERSION
$packageName = "BloodSystemInspector-$version-win64"
$distDir = Join-Path $root 'dist'
$stageDir = Join-Path $distDir $packageName
$zipPath = Join-Path $distDir "$packageName.zip"
$exePath = Join-Path $root 'inspector-ui.exe'

if (-not $SkipTests) {
    Write-Host '== blood check =='
    & blood check
    if ($LASTEXITCODE -ne 0) { throw 'blood check failed' }

    Write-Host '== blood test =='
    & blood test
    if ($LASTEXITCODE -ne 0) { throw 'blood test failed' }

    Write-Host '== blood lint =='
    & blood lint app alerts detect diagnostics logging monitor platform reports settings
    if ($LASTEXITCODE -ne 0) { throw 'blood lint failed' }
}

Write-Host '== release build =='
& blood build inspector.app.main --release --opt 3 --lto thin -o $exePath
if ($LASTEXITCODE -ne 0) { throw 'blood build failed' }

# Blood emits a console-subsystem PE; switch it to Windows GUI so Explorer launches never open a console.
$bytes = [IO.File]::ReadAllBytes($exePath)
$pe = [BitConverter]::ToInt32($bytes, 0x3C)
if ($bytes[$pe] -ne 0x50 -or $bytes[$pe + 1] -ne 0x45) { throw 'Built file is not a valid PE' }
$opt = $pe + 24
$magic = [BitConverter]::ToUInt16($bytes, $opt)
$subOffset = switch ($magic) {
    0x20B { $opt + 0x44 } # PE32+
    0x10B { $opt + 0x40 } # PE32
    default { throw ('Unknown PE optional header magic: 0x{0:X}' -f $magic) }
}
if ([BitConverter]::ToUInt16($bytes, $subOffset) -ne 2) {
    [BitConverter]::GetBytes([uint16]2).CopyTo($bytes, $subOffset)
    [IO.File]::WriteAllBytes($exePath, $bytes)
    Write-Host 'Patched PE subsystem to Windows GUI (2).'
} else {
    Write-Host 'PE subsystem already Windows GUI (2).'
}

if (Test-Path $stageDir) { Remove-Item $stageDir -Recurse -Force }
New-Item -ItemType Directory -Force -Path $stageDir | Out-Null
Copy-Item $exePath (Join-Path $stageDir 'BloodSystemInspector.exe') -Force
Copy-Item (Join-Path $root 'README.md') $stageDir -Force
Copy-Item (Join-Path $root 'LICENSE') $stageDir -Force
Copy-Item (Join-Path $root 'THIRD-PARTY-NOTICES.txt') $stageDir -Force
if (Test-Path (Join-Path $root 'docs')) {
    Copy-Item (Join-Path $root 'docs') (Join-Path $stageDir 'docs') -Recurse -Force
}

$vcruntime = Join-Path $env:SystemRoot 'System32\vcruntime140.dll'
if (Test-Path $vcruntime) {
    Copy-Item $vcruntime (Join-Path $stageDir 'vcruntime140.dll') -Force
} else {
    Write-Warning 'vcruntime140.dll was not found in System32; the target PC will need the Visual C++ 2015-2022 x64 runtime installed.'
}

if (Test-Path $zipPath) { Remove-Item $zipPath -Force }
Compress-Archive -Path (Join-Path $stageDir '*') -DestinationPath $zipPath -CompressionLevel Optimal
$hash = (Get-FileHash $zipPath -Algorithm SHA256).Hash
"$hash  $packageName.zip" | Set-Content (Join-Path $distDir 'SHA256SUMS.txt') -Encoding ascii

$sizeMb = [math]::Round((Get-Item $zipPath).Length / 1MB, 2)
Write-Host "Built $zipPath ($sizeMb MB)"
Write-Host "SHA256 $hash"
