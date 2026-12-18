# Shared cache format version for SDK build drivers.
function Initialize-AxiomBuildCache([string]$Root, [string]$Directory) {
    $versionPath = Join-Path $PSScriptRoot 'build-cache-version.txt'
    $current = 0
    $text = ([string](Get-Content -LiteralPath $versionPath -Raw)).Trim()
    if ($text -notmatch '^\d{1,9}$' -or -not [int]::TryParse($text, [ref]$current) -or $current -le 0) {
        throw "Invalid build cache version in $versionPath"
    }
    $rootPath = [IO.Path]::GetFullPath($Root).TrimEnd('\','/')
    $target = [IO.Path]::GetFullPath($Directory).TrimEnd('\','/')
    $comparison = if ($IsWindows) { [StringComparison]::OrdinalIgnoreCase } else { [StringComparison]::Ordinal }
    if (-not $target.StartsWith($rootPath + [IO.Path]::DirectorySeparatorChar, $comparison)) {
        throw "Unsafe build cache directory: $target"
    }
    for ($path = $target; $path -ne $rootPath; $path = Split-Path $path -Parent) {
        $item = Get-Item -LiteralPath $path -Force -ErrorAction SilentlyContinue
        if ($item -and (-not $item.PSIsContainer -or
                       ($item.Attributes -band [IO.FileAttributes]::ReparsePoint))) {
            throw "Build cache must be a real directory: $path"
        }
    }
    $marker = Join-Path $target '.axiom-build-version'
    $stored = 0
    $item = Get-Item -LiteralPath $marker -Force -ErrorAction SilentlyContinue
    if ($item) {
        if ($item.PSIsContainer -or ($item.Attributes -band [IO.FileAttributes]::ReparsePoint)) {
            throw "Invalid build cache version marker: $marker"
        }
        $text = ([string](Get-Content -LiteralPath $marker -Raw)).Trim()
        if ($text -match '^\d{1,9}$') { [void][int]::TryParse($text, [ref]$stored) }
    }
    if ($stored -gt $current) {
        throw "Build cache version $stored is newer than supported version ${current}: $target"
    }
    if ($stored -eq $current) { return }
    if (Test-Path -LiteralPath $target) {
        Write-Host "Rebuilding cache format $stored -> $current : $target"
        Remove-Item -LiteralPath $target -Recurse -Force
    }
    [void][IO.Directory]::CreateDirectory($target)
    [IO.File]::WriteAllText($marker, "$current`n")
}
