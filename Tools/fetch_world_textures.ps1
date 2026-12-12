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
  # City buildings
  "stonewall" = @("castle_wall_slates", "medieval_blocks_02", "stone_wall", "castle_brick_02_red")
  "plaster"   = @("plastered_wall", "white_plaster_02", "painted_plaster_wall", "plastered_stone_wall")
  "roof"      = @("roof_tiles_14", "clay_roof_tiles", "roof_09", "red_slate_roof_tiles_01")
  "wood"      = @("wood_planks", "brown_planks_03", "old_planks_02", "weathered_planks")
  "cobble"    = @("cobblestone_floor_01", "cobblestone_05", "cobblestone_floor_08", "cobblestone_pavement")
  "sandstone" = @("sandstone_blocks_08", "sandstone_brick_wall_01", "sandstone_blocks_04", "sandstone_cracks")
  # City roofs and timber frames, elf village stone and tree bark
  "slate"     = @("roof_slates_02", "roof_slates_03", "slate_floor_02", "slate_floor")
  "timber"    = @("dark_wood", "dark_planks", "wood_table_001", "old_wood_floor")
  "marble"    = @("marble_01", "white_marble_03", "marble_tiles", "beige_wall_001")
  "bark"      = @("bark_brown_02", "bark_brown_01", "bark_willow_02", "pine_bark")
}
# Keyword fallback: if none of the named slugs exist, take the first texture whose name matches.
$keywords = @{ "grass" = "forest|ground"; "rock" = "rock|cliff"; "snow" = "snow"; "ash" = "burn|ash|dry"; "stonewall" = "castle|stone_wall|blocks"; "plaster" = "plaster"; "roof" = "roof"; "wood" = "plank"; "cobble" = "cobble"; "sandstone" = "sandstone"; "slate" = "slate"; "timber" = "dark_wood|wood"; "marble" = "marble"; "bark" = "bark" }
try { $allTex = Invoke-RestMethod -Headers @{ "User-Agent" = "snowman-prototype-asset-fetch" } -Uri "https://api.polyhaven.com/assets?t=textures" } catch { $allTex = $null }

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
  if (-not $done -and $allTex) {
    $match = $allTex.PSObject.Properties.Name | Where-Object { $_ -match $keywords[$slot] } | Select-Object -First 1
    if ($match) {
      try {
        $files = Invoke-RestMethod -Headers $headers -Uri "https://api.polyhaven.com/files/$match"
        Invoke-WebRequest -Headers $headers -Uri $files.Diffuse."2k".jpg.url -OutFile (Join-Path $out "$($slot)_diff.jpg")
        Write-Host "OK   $slot <- $match (keyword match)"
        $credits += "$($slot)_diff.jpg: $match  https://polyhaven.com/a/$match"
        $done = $true
      } catch { Write-Host "skip $slot <- $match : $($_.Exception.Message)" }
    }
  }
  if (-not $done) { Write-Host "FAIL $slot : no candidate downloaded" }
}
$credits | Set-Content -Path (Join-Path $out "CREDITS.txt")
Get-ChildItem $out | Format-Table Name, Length
