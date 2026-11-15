# 1. 获取 PATH 并拆分
$pathArray = $Env:Path -split ';'

# 2. 定义查找函数：高效查找可执行文件
function Find-ExecutableInPath {
    param([string]$FileName)
    
    foreach ($dir in $pathArray) {
        # 检查目录是否存在且为有效路径
        if ((Test-Path $dir -PathType Container)) {
            $fullPath = Join-Path $dir $FileName
            if (Test-Path $fullPath -PathType Leaf) {
                return $fullPath
            }
        }
    }
    return $null
}

# 3. 查找关键工具
$pythonExe = Find-ExecutableInPath "python.exe"
$candleExe = Find-ExecutableInPath "candle.exe"
$lightExe = Find-ExecutableInPath "light.exe"

# 4. 验证是否找到所有必要工具
if (-not $pythonExe) { throw "Python not found in PATH!" }
if (-not $candleExe) { throw "WiX Candle not found in PATH!" }
if (-not $lightExe) { throw "WiX Light not found in PATH!" }

Write-Host "Found Tools:"
Write-Host "  Python : $pythonExe"
Write-Host "  Candle : $candleExe"
Write-Host "  Light  : $lightExe"

# 5. 确定工作目录 (假设脚本位于项目根目录)
# 使用 $PSScriptRoot 确保路径相对于脚本位置，而不是当前目录
$projectRoot = $PSScriptRoot 
# 如果脚本不在根目录，可能需要调整，例如: $projectRoot = Split-Path $PSScriptRoot -Parent
$srcDir = Join-Path $projectRoot "lang\src"
$outDir = Join-Path $projectRoot "dist\wix"

# 创建输出目录
if (-not (Test-Path $outDir)) { New-Item -ItemType Directory -Force -Path $outDir | Out-Null }

# 6. 执行 Python 脚本生成 .wxs
Write-Host "Step 1: Generating WXS file..."
try {
    & $pythonExe (Join-Path $projectRoot "generate_wix_v3.py") "build.json" "-o" (Join-Path $outDir "Axiom.wxs")
    if ($LASTEXITCODE -ne 0) { throw "Python script failed with exit code $LASTEXITCODE" }
} catch {
    Write-Error "Failed to generate WXS: $_"
    exit 1
}

# 7. 执行 Candle 编译 .wxs -> .wixobj
$wxsFile = Join-Path $outDir "Axiom.wxs"
$wixObjFile = Join-Path $srcDir "installer.wixobj"

Write-Host "Step 2: Compiling WXS to WIXOBJ..."
try {
    # 注意：ArgumentList 应该是一个扁平的数组，每个元素是一个独立的参数
    $candleArgs = @(
        "-nologo",
        "-out", $wixObjFile,
        $wxsFile
    )
    
    & $candleExe $candleArgs
    if ($LASTEXITCODE -ne 0) { throw "Candle failed with exit code $LASTEXITCODE" }
} catch {
    Write-Error "Failed to compile WIXOBJ: $_"
    exit 1
}

# 8. 执行 Light 链接 .wixobj -> .msi
$msiFile = Join-Path $srcDir "Axiom.msi"

Write-Host "Step 3: Linking WIXOBJ to MSI..."
try {
    $lightArgs = @(
        "-nologo",
        "-out", $msiFile,
        $wixObjFile
    )
    
    & $lightExe $lightArgs
    if ($LASTEXITCODE -ne 0) { throw "Light failed with exit code $LASTEXITCODE" }
} catch {
    Write-Error "Failed to create MSI: $_"
    exit 1
}

Write-Host "Build Complete! MSI created at: $msiFile"