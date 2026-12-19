# SilverTester 资源管理器右键菜单（安装 / 卸载）
# 用法：
#   powershell -ExecutionPolicy Bypass -File tools\资源管理器右键菜单.ps1
#   powershell -ExecutionPolicy Bypass -File tools\资源管理器右键菜单.ps1 -卸载
param(
    [switch]$卸载
)

$ErrorActionPreference = 'Stop'

# 仓库根 = 脚本所在目录的上一级
$仓库根 = Split-Path -Parent $PSScriptRoot
$exe = Join-Path $仓库根 'SilverTester.exe'
if (-not (Test-Path -LiteralPath $exe)) {
    Write-Error "未找到 SilverTester.exe：$exe（请先构建）"
    exit 1
}

$菜单项 = 'SilverTester'
$显示名 = '在 SilverTester 中测试'
$目录键 = "HKCU:\Software\Classes\Directory\shell\$菜单项"
$背景键 = "HKCU:\Software\Classes\Directory\Background\shell\$菜单项"
$命令目录 = "cmd.exe /c cd /d `"%1`" && `"$exe`" --here"
$命令背景 = "cmd.exe /c cd /d `"%V`" && `"$exe`" --here"

# 卸载：删除两个右键菜单键
if ($卸载) {
    foreach ($键 in @($目录键, $背景键)) {
        if (Test-Path -LiteralPath $键) {
            Remove-Item -LiteralPath $键 -Recurse -Force
        }
    }
    Write-Host "已移除右键菜单：$显示名"
    exit 0
}

# 安装：写入 HKCU，无需管理员权限
foreach ($项 in @(
    @{ 键 = $目录键; 命令 = $命令目录 },
    @{ 键 = $背景键; 命令 = $命令背景 }
)) {
    New-Item -Path $项.键 -Force | Out-Null
    Set-ItemProperty -Path $项.键 -Name '(default)' -Value $显示名
    New-ItemProperty -Path $项.键 -Name 'Icon' -Value $exe -PropertyType String -Force | Out-Null
    $命令键 = Join-Path $项.键 'command'
    New-Item -Path $命令键 -Force | Out-Null
    Set-ItemProperty -Path $命令键 -Name '(default)' -Value $项.命令
}

Write-Host "已安装右键菜单：$显示名"
Write-Host "在任意目录上右键（或目录空白处右键）即可在当前目录运行 SilverTester。"
