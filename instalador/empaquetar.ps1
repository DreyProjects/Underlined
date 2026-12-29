# Crea en la carpeta "publicar" el instalador y el ZIP portable a partir de Underlined.exe.
$ErrorActionPreference = 'Stop'
$project = Split-Path $PSScriptRoot
$out = Join-Path $project 'publicar'
$exe = Join-Path $project 'Underlined.exe'
if (-not (Test-Path $exe)) { throw 'Falta Underlined.exe. Compila primero la app.' }
if (-not (Test-Path (Join-Path $project 'lector\python.exe'))) { throw 'Falta la carpeta lector. Créala con: python instalador\preparar_lector.py' }
$version = (Get-Item $exe).VersionInfo.ProductVersion.Trim()

$iscc = @("${env:ProgramFiles(x86)}\Inno Setup 6\ISCC.exe", "$env:ProgramFiles\Inno Setup 6\ISCC.exe",
          "$env:LOCALAPPDATA\Programs\Inno Setup 6\ISCC.exe") | Where-Object { Test-Path $_ } | Select-Object -First 1
if (-not $iscc) { throw 'Falta Inno Setup 6: https://jrsoftware.org/isdl.php' }
& $iscc /Qp (Join-Path $PSScriptRoot 'Underlined.iss')
if ($LASTEXITCODE -ne 0) { throw 'Inno Setup no pudo crear el instalador.' }

# El ZIP contiene una carpeta, para que al descomprimir no queden archivos sueltos.
$temp = Join-Path ([IO.Path]::GetTempPath()) ([Guid]::NewGuid())
$folder = Join-Path $temp "Underlined-$version"
New-Item -ItemType Directory $folder | Out-Null
try {
    Copy-Item $exe $folder
    Copy-Item (Join-Path $project 'lector') $folder -Recurse
    Copy-Item (Join-Path $PSScriptRoot 'LEEME.txt') $folder
    Copy-Item (Join-Path $project 'LICENSE') (Join-Path $folder 'LICENSE.txt')
    Compress-Archive $folder (Join-Path $out "Underlined-$version-portable.zip") -Force
} finally {
    Remove-Item $temp -Recurse -Force
}
Get-ChildItem $out | Format-Table Name, @{ n = 'MB'; e = { [math]::Round($_.Length / 1MB, 2) } }
