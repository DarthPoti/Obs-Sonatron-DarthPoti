# Sonatron by DarthPoti - abre OBS (portable) de verdad en Windows con dos
# tarjetas Sonatron y un reproductor SMTC de prueba, saca capturas de
# pantalla y copia el registro. Para la nube (GitHub Actions).
# Copyright (C) 2026 DarthPoti
# SPDX-License-Identifier: GPL-3.0-or-later
param([string]$Obs, [string]$Pkg, [string]$Repro, [string]$Out)
$ErrorActionPreference = 'Continue'
New-Item -ItemType Directory -Force $Out | Out-Null
$Out = (Resolve-Path $Out).Path
$obsDir = (Resolve-Path $Obs).Path
# plugin en la carpeta nueva de OBS 33
$dest = 'C:\ProgramData\obs-studio\plugins'
New-Item -ItemType Directory -Force $dest | Out-Null
Copy-Item -Recurse -Force "$Pkg\sonatron" $dest
New-Item -ItemType File -Force "$obsDir\portable_mode.txt" | Out-Null
$cfg = "$obsDir\config\obs-studio"
New-Item -ItemType Directory -Force "$cfg\basic\scenes", "$cfg\basic\profiles\Sono", "$cfg\plugin_config\sonatron" | Out-Null
'{"guia_version":"1.0.0-beta.1"}' | Set-Content -Encoding utf8 "$cfg\plugin_config\sonatron\estado.json"
$ini = "[General]`r`nFirstRun=true`r`nLastVersion=553648129`r`nLanguage=es-ES`r`nEnableAutoUpdates=false`r`n[Basic]`r`nProfile=Sono`r`nProfileDir=Sono`r`nSceneCollection=Sono`r`nSceneCollectionFile=Sono`r`n"
$ini | Set-Content -Encoding ascii "$cfg\global.ini"
$ini | Set-Content -Encoding ascii "$cfg\user.ini"
"[General]`r`nName=Sono`r`n[Video]`r`nBaseCX=1920`r`nBaseCY=1080`r`nOutputCX=1280`r`nOutputCY=720`r`n" | Set-Content -Encoding ascii "$cfg\basic\profiles\Sono\basic.ini"
$item = '{"name":"N","visible":true,"locked":false,"rot":0.0,"pos":{"x":X,"y":Y},"scale":{"x":1.0,"y":1.0},"align":5,"bounds_type":0,"bounds_align":0,"bounds":{"x":0.0,"y":0.0},"crop_left":0,"crop_top":0,"crop_right":0,"crop_bottom":0,"id":I}'
$items = @(
  $item.Replace('"N"', '"Sonatron 0"').Replace('X', '60').Replace('Y', '60').Replace('I', '1'),
  $item.Replace('"N"', '"Sonatron 1"').Replace('X', '1000').Replace('Y', '60').Replace('I', '2'),
  $item.Replace('"N"', '"Sonatron 2"').Replace('X', '60').Replace('Y', '600').Replace('I', '3')
) -join ','
$json = @"
{"current_scene":"Juego","current_program_scene":"Juego","name":"Sono","scene_order":[{"name":"Juego"}],
 "sources":[{"id":"scene","versioned_id":"scene","name":"Juego","settings":{"items":[$items],"id_counter":3}},
  {"id":"sonatron_fuente","versioned_id":"sonatron_fuente","name":"Sonatron 0","settings":{"diseno":1}},
  {"id":"sonatron_fuente","versioned_id":"sonatron_fuente","name":"Sonatron 1","settings":{"diseno":2,"vis":4,"vis_color":1}},
  {"id":"sonatron_fuente","versioned_id":"sonatron_fuente","name":"Sonatron 2","settings":{"diseno":5,"vis":2,"movimiento":2}}]}
"@
$json | Set-Content -Encoding utf8 "$cfg\basic\scenes\Sono.json"

$r = Start-Process $Repro -ArgumentList '20','120' -PassThru -NoNewWindow -RedirectStandardOutput "$Out\reproductor.txt"
Start-Sleep -Seconds 2
$exe = Get-ChildItem $obsDir -Recurse -Filter obs64.exe | Select-Object -First 1
$o = Start-Process $exe.FullName -WorkingDirectory $exe.DirectoryName -ArgumentList '--portable','--multi','--disable-updater','--disable-shutdown-check' -PassThru
Add-Type -AssemblyName System.Windows.Forms, System.Drawing
function Foto($nombre) {
  $b = [System.Windows.Forms.Screen]::PrimaryScreen.Bounds
  $bmp = New-Object System.Drawing.Bitmap $b.Width, $b.Height
  $g = [System.Drawing.Graphics]::FromImage($bmp)
  $g.CopyFromScreen($b.Location, [System.Drawing.Point]::Empty, $b.Size)
  $bmp.Save("$Out\$nombre.png")
  $g.Dispose(); $bmp.Dispose()
}
Start-Sleep -Seconds 25
Foto 'obs-1'
Start-Sleep -Seconds 1
Foto 'obs-2'
# cierre normal (como pulsar la X), y si no, a la fuerza
$o.CloseMainWindow() | Out-Null
if (!$o.WaitForExit(20000)) { Write-Host 'OBS no se cerro solo: se fuerza'; Stop-Process -Id $o.Id -Force }
Stop-Process -Id $r.Id -ErrorAction SilentlyContinue
$log = Get-ChildItem "$cfg\logs" -Filter *.txt | Sort-Object LastWriteTime | Select-Object -Last 1
if ($log) {
  Copy-Item $log.FullName "$Out\obs.log"
  Get-Content $log.FullName | Select-String 'Sonatron|sonatron|memory leaks|Direct3D|adapter' | ForEach-Object { $_.Line }
} else { Write-Host 'sin registro de OBS' }
