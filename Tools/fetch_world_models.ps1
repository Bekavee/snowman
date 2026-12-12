# Downloads free CC0 nature models (trees, rocks, bushes, logs) from Poly Haven
# (polyhaven.com, CC0, no sign-in) as FBX with textures into ExternalAssets\PolyHaven\,
# and writes ExternalAssets\PolyHaven\manifest.txt for Tools\import_world_models.py.
# Run from anywhere:  powershell -ExecutionPolicy Bypass -File Tools\fetch_world_models.ps1
$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $PSScriptRoot
$out = Join-Path $root "ExternalAssets\PolyHaven"
New-Item -ItemType Directory -Force -Path $out | Out-Null
$headers = @{ "User-Agent" = "snowman-prototype-asset-fetch" }

$all = Invoke-RestMethod -Headers $headers -Uri "https://api.polyhaven.com/assets?t=models"
$want = [ordered]@{ "tree" = 8; "rock" = 8; "bush" = 5; "debris" = 4 }
$picked = @{ "tree" = 0; "rock" = 0; "bush" = 0; "debris" = 0 }
$manifest = @()
$credits = @("World models - all from Poly Haven (https://polyhaven.com), license CC0 1.0.", "")

function Kind($slug, $cats) {
  $s = $slug.ToLower()
  if ($s -match "tree|pine|fir|spruce|birch|oak") { return "tree" }
  if ($s -match "rock|boulder|stone|cliff") { return "rock" }
  if ($s -match "fern|bush|shrub|grass|plant|weed|moss|mushroom") { return "bush" }
  if ($s -match "stump|log|branch|root|trunk") { return "debris" }
  return $null
}

foreach ($prop in $all.PSObject.Properties) {
  $slug = $prop.Name
  $info = $prop.Value
  $cats = @($info.categories)
  if (-not ($cats -contains "nature" -or $cats -contains "rocks" -or $cats -contains "trees" -or $cats -contains "plants")) { continue }
  $kind = Kind $slug $cats
  if (-not $kind -or $picked[$kind] -ge $want[$kind]) { continue }
  try {
    $files = Invoke-RestMethod -Headers $headers -Uri "https://api.polyhaven.com/files/$slug"
    $fbx = $files.fbx."1k".fbx
    if (-not $fbx) { $fbx = $files.fbx."2k".fbx }
    if (-not $fbx) { Write-Host "skip $slug (no fbx)"; continue }
    $dir = Join-Path $out $slug
    New-Item -ItemType Directory -Force -Path $dir | Out-Null
    $fbxPath = Join-Path $dir "$slug.fbx"
    Invoke-WebRequest -Headers $headers -Uri $fbx.url -OutFile $fbxPath
    if ($fbx.include) {
      foreach ($inc in $fbx.include.PSObject.Properties) {
        $dest = Join-Path $dir $inc.Name
        New-Item -ItemType Directory -Force -Path (Split-Path -Parent $dest) | Out-Null
        Invoke-WebRequest -Headers $headers -Uri $inc.Value.url -OutFile $dest
      }
    }
    $picked[$kind]++
    $manifest += "$kind $slug"
    $credits += "$slug ($kind): https://polyhaven.com/a/$slug"
    Write-Host "OK   $kind $slug"
  } catch {
    Write-Host "skip $slug : $($_.Exception.Message)"
  }
}
$manifest | Set-Content -Path (Join-Path $out "manifest.txt")
$credits | Set-Content -Path (Join-Path $out "CREDITS.txt")
Write-Host "Picked:" ($picked.GetEnumerator() | ForEach-Object { "$($_.Key)=$($_.Value)" })
