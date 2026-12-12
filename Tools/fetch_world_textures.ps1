# Downloads free CC0 ground textures from Poly Haven (polyhaven.com, CC0, no sign-in)
# into Content/WorldTextures/, where the world terrain loads them at runtime.
# Run from the project folder:  powershell -ExecutionPolicy Bypass -File Tools\fetch_world_textures.ps1
$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $PSScriptRoot
$out = Join-Path $root "Content\WorldTextures"
New-Item -ItemType Directory -Force -Path $out | Out-Null
$headers = @{ "User-Agent" = "snowman-prototype-asset-fetch" }

# Each slot: candidate Poly Haven texture slugs in order of preference.
$slots = [ordered]@{
  "grass" = @("forrest_ground_01", "forest_ground_04", "brown_mud_leaves_01", "forest_leaves_02")
  "rock"  = @("aerial_rocks_02", "rocky_terrain_02", "rock_face", "cliff_side")
  "snow"  = @("snow_02", "snow_field_aerial", "snow_03")
  "ash"   = @("burned_ground_01", "aerial_ground_rock", "dry_ground_rocks", "rocky_terrain_02")
}

$credits = @("World ground textures - all from Poly Haven (https://polyhaven.com), license CC0 1.0.", "")
foreach ($slot in $slots.Keys) {
  $done = $false
  foreach ($slug in $slots[$slot]) {
    try {
      $files = Invoke-RestMethod -Headers $headers -Uri "https://api.polyhaven.com/files/$slug"
      $url = $files.Diffuse."2k".jpg.url
      if (-not $url) { continue }
      $dest = Join-Path $out "$($slot)_diff.jpg"
      Invoke-WebRequest -Headers $headers -Uri $url -OutFile $dest
      Write-Host "OK   $slot <- $slug ($url)"
      $credits += "$($slot)_diff.jpg: $slug  https://polyhaven.com/a/$slug"
      $done = $true
      break
    } catch {
      Write-Host "skip $slot <- $slug : $($_.Exception.Message)"
    }
  }
  if (-not $done) { Write-Host "FAIL $slot : no candidate downloaded" }
}
$credits | Set-Content -Path (Join-Path $out "CREDITS.txt")
Get-ChildItem $out | Format-Table Name, Length
