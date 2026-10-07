# WiX v3 安装包生成器使用文档

`generate_wix_v3.py` 从 `build.json` 读取软件信息、安装文件及安装选项，生成可由 WiX Toolset v3 编译的 `.wxs` 文件。

## 1. 环境要求

- Windows
- Python 3
- WiX Toolset v3，并确保 `candle.exe` 和 `light.exe` 可从命令行运行
- 编译界面时需要 WiX v3 的 `WixUIExtension`

检查环境：

```powershell
py -3 --version
candle.exe -?
light.exe -?
```

## 2. 基本用法

在 `build.json` 所在目录运行：

```powershell
py -3 generate_wix_v3.py build.json -o dist/wix/app.wxs
```

生成器会输出可直接执行的完整编译命令，例如：

```powershell
candle.exe -nologo `
  -out "D:\project\dist\wix\app.wixobj" `
  "D:\project\dist\wix\app.wxs"

light.exe -nologo -ext WixUIExtension -cultures:zh-cn `
  -out "D:\project\dist\wix\app.msi" `
  "D:\project\dist\wix\app.wixobj"
```

生成结果：

- `app.wxs`：WiX v3 源代码
- `app.wixobj`：Candle 编译产生的中间文件
- `app.msi`：最终 Windows 安装包
- `app.license.rtf`：使用 `$文本文件` 许可证语法时自动生成

## 3. 完整配置示例

```json
{
    "software name": "Axiom",
    "software version": "1.1.1",
    "software file": {
        "rootpath": "dist",
        "addfile": [
            "bin/*",
            "data/**/*.json"
        ]
    },
    "setting": {
        "language": "zh-CN",
        "add path": {
            "chioce": true,
            "path": "bin"
        },
        "add folder": false,
        "normal install path": null,
        "lisense": {
            "setting": true,
            "lisense": "$README.md"
        },
        "password": {
            "seting": false,
            "password": ""
        },
        "AgreeLowerInstall": false,
        "dependents": [],
        "GUID": {
            "ProductCode": null,
            "GradeCode": "",
            "ProductCodeDigitalVersion": 0
        }
    },
    "software digital version": 0
}
```

JSON 中以 `//0`、`//1` 等命名的属性只是说明文字，生成器不会使用它们。

## 4. 顶层字段

### `software name`

软件名称，同时用作 MSI 产品名称及默认安装目录名称。不能为空。

```json
"software name": "Axiom"
```

### `software version`

面向用户的展示版本，必须采用三段数字格式。每段都可以从 `0` 开始。

```json
"software version": "0.1.0"
```

该字段会写入 `SOFTWARE_DISPLAY_VERSION`，并出现在 MSI 的说明信息中。真正用于 Windows Installer 比较新旧版本的是 `software digital version`。

### `software digital version`

用于 MSI 升级比较的非负整数。`null` 或字段缺失时按 `0` 处理。

```json
"software digital version": 12
```

生成器会将整数转换为 MSI 支持的三段版本：

| 数字版本 | MSI ProductVersion |
|---:|---:|
| `0` | `0.0.0` |
| `1` | `0.0.1` |
| `65535` | `0.0.65535` |
| `65536` | `0.1.0` |

数字顺序在转换后保持不变，因此较高数字版本能够通过 `MajorUpgrade` 检测并卸载较低版本。

数字版本发生变化时，生成器会生成新的 `ProductCode`，保持 `GradeCode` 不变，并更新 `ProductCodeDigitalVersion`。这是 MSI 重大升级正常工作所必需的。

### `software file`

需要打包的文件规则。支持对象形式（推荐）和旧数组形式。

```json
"software file": {
    "rootpath": "dist",
    "addfile": [
        "bin/*",
        "data/**/*.json",
        "README.md"
    ]
}
```

#### `rootpath`

搜索根目录，相对于 `build.json` 所在目录；也可以写绝对路径。留空或 `""` 时表示 `build.json` 所在目录本身。

```json
"rootpath": "dist/bin"
```

`rootpath` 同时决定安装包内的目录结构：匹配到的文件会以**相对于 `rootpath`** 的路径放进安装目录。

| rootpath | addfile | 安装后的位置 |
|---|---|---|
| `""` | `["dist/bin/*"]` | `[INSTALLFOLDER]\dist\bin\` |
| `"dist"` | `["bin/*"]` | `[INSTALLFOLDER]\bin\` |
| `"dist/bin"` | `["*"]` | `[INSTALLFOLDER]\` |
| `"dist/bin"` | `["**/*"]` | `[INSTALLFOLDER]\`（含子目录） |

#### `addfile`

相对 `rootpath` 的文件规则数组，可以使用具体名称或通配符。

说明：

- `*` 匹配当前目录中的项目。
- `**` 配合 `recursive` 语义递归匹配子目录。
- 只会打包文件，不会把空目录加入 MSI。
- 匹配到的文件必须位于 `rootpath` 之内。
- 匹配不到任何文件时生成失败。
- 单个规则没有匹配项时显示警告；只要其他规则仍匹配到文件，生成可以继续。
- `rootpath` 指向 `build.json` 目录之外时显示警告，仍会继续生成。

#### 旧数组形式

下面的写法仍然可用，等价于 `rootpath` 为 `""`、`addfile` 为该数组：

```json
"software file": [
    "dist/bin/*",
    "README.md"
]
```

此时安装包内的目录结构保留 `build.json` 之下的完整相对路径。

## 5. `setting` 字段

### `language`

指定安装包语言。未填写时默认 `en-US`。

```json
"language": "zh-CN"
```

支持的语言及 MSI 设置：

| 配置值 | LCID | 数据库代码页 |
|---|---:|---:|
| `en-US` | 1033 | 1252 |
| `zh-CN` | 2052 | 936 |
| `zh-TW` | 1028 | 950 |
| `ja-JP` | 1041 | 932 |
| `ko-KR` | 1042 | 949 |
| `de-DE` | 1031 | 1252 |
| `fr-FR` | 1036 | 1252 |
| `es-ES` | 3082 | 1252 |
| `ru-RU` | 1049 | 1251 |

生成器会设置 `Product/@Language`、`Product/@Codepage`，并在 `light.exe` 命令中加入对应的 `-cultures` 参数。`zh-CN` 的自定义安装选项界面使用中文；其他未单独定制的界面文字使用 WiX 本地化资源或英文后备文字。

### `add path`

控制是否把安装目录下的某个目录写入系统 PATH。

```json
"add path": {
    "chioce": true,
    "path": "bin"
}
```

- `chioce`：是否启用。为 `false` 时不写入 PATH，生成器也不会生成 `Environment` 条目；为 `true` 时安装过程中直接写入，卸载时自动移除。**该字段名称沿用模板写法 `chioce`，同时兼容拼写成 `choice`。**
- `path`：叠加在 `[INSTALLFOLDER]` 之后的相对路径。留空表示 `[INSTALLFOLDER]` 本身。

| path | 写入 PATH 的值 |
|---|---|
| `""` | `[INSTALLFOLDER]` |
| `"bin"` | `[INSTALLFOLDER]\bin` |
| `"bin/x64"` 或 `"bin\\x64"` | `[INSTALLFOLDER]\bin\x64` |

`path` 也可以直接写 MSI 格式化值或绝对路径，此时原样使用：

```json
"path": "[INSTALLFOLDER]\\runtime"
```

```json
"path": "C:\\Tools\\Axiom\\bin"
```

PATH 由 MSI 的 `Environment` 表管理，安装时追加、卸载时移除，不需要手动修改注册表。

旧的布尔写法仍然可用：`"add path": true` 等价于 `{"chioce": true, "path": ""}`，即写入 `[INSTALLFOLDER]`；`"add path": false` 等价于 `{"chioce": false}`。

注意：相比旧版，启用后不再显示“添加到 PATH”复选框，而是无条件写入；需要用户可选时请改为 `chioce: false` 并在安装后自行处理。安装选项界面现在只保留桌面快捷方式复选框。

### `add folder`

该字段沿用模板原名称，实际含义是是否询问创建桌面快捷方式。

```json
"add folder": true
```

生成器使用匹配结果中的第一个 `.exe` 作为快捷方式目标。如果没有 `.exe`，会显示警告并跳过桌面快捷方式。

### `normal install path`

指定默认安装目录。`null` 或空字符串时使用：

```text
[ProgramFilesFolder]\软件名称
```

也可以使用绝对路径：

```json
"normal install path": "C:\\Tools\\Axiom"
```

相对路径会相对于 `build.json` 所在目录解析。通常建议使用 `null`，让用户在安装界面中选择目录。

### `lisense`

字段名称按现有模板保留为 `lisense`。

使用已有 RTF 文件：

```json
"lisense": {
    "setting": true,
    "lisense": "LICENSE.rtf"
}
```

读取普通 UTF-8 文本并自动转换为 RTF：

```json
"lisense": {
    "setting": true,
    "lisense": "$README.md"
}
```

`$` 后面的路径相对于 `build.json`。输出目录不存在时生成器会自动创建。

不显示许可证：

```json
"lisense": {
    "setting": false,
    "lisense": ""
}
```

### `password`

```json
"password": {
    "seting": true,
    "password": ""
}
```

`seting` 为 `true` 时，MSI 要求管理员权限，Windows 会通过 UAC 请求管理员凭据。

生成器不会将 `password` 值写入 `.wxs` 或 MSI。不要在 JSON 中保存明文密码；Windows Installer 也不能安全地预置 UAC 密码。

### `AgreeLowerInstall`

控制是否允许降级：

```json
"AgreeLowerInstall": false
```

- `false`：较低数字版本不能替换较高版本。
- `true`：允许较低数字版本替换较高版本。

无论该选项如何，安装较高数字版本时，都会检测并卸载具有相同 `GradeCode` 的较低版本。

### `dependents`

列出必须包含在安装文件中的依赖文件名：

```json
"dependents": [
    "runtime.dll",
    "config.json"
]
```

生成器按文件名检查这些依赖是否出现在 `software file` 的匹配结果中。缺少任何依赖时停止生成。该字段只负责打包前校验，不会下载或执行第三方依赖安装程序。

### `GUID`

```json
"GUID": {
    "ProductCode": null,
    "GradeCode": "",
    "ProductCodeDigitalVersion": 0
}
```

- `ProductCode`：当前 MSI 产品码。为空时自动生成并回写 JSON；数字版本变化时自动更新。
- `GradeCode`：模板中的字段名，实际作为 WiX `UpgradeCode`。同一软件的所有版本必须保持不变。
- `ProductCodeDigitalVersion`：生成器内部记录当前 `ProductCode` 对应的数字版本，不建议手动修改。

不要在发布不同软件时复用同一个 `GradeCode`，否则 Windows Installer 可能把它们视为同一产品的不同版本。

## 6. 升级示例

第一次发布：

```json
"software version": "1.0.0",
"software digital version": 0
```

下一次发布：

```json
"software version": "1.1.0",
"software digital version": 1
```

再次运行生成器时：

1. `GradeCode` 保持不变。
2. `ProductCode` 自动更新。
3. MSI ProductVersion 从 `0.0.0` 变为 `0.0.1`。
4. 安装新 MSI 时，WiX `MajorUpgrade` 检测并移除旧 MSI。

每次正式发布时都应递增 `software digital version`。只修改展示版本而不修改数字版本，不会被 Windows Installer 识别为新的重大升级。

## 7. 常见错误

### `LGHT0311`：字符不在代码页 1252 中

确认配置了正确语言并重新生成 `.wxs`：

```json
"language": "zh-CN"
```

生成的 `<Product>` 应包含：

```xml
Language="2052" Codepage="936"
```

不要继续编译修改前遗留的旧 `.wixobj`；应重新运行 `candle.exe`。

### `No such file or directory: *.license.rtf`

使用最新版生成器。它会在创建许可证 RTF 前自动创建输出目录。同时检查 `$` 后的许可证源文件是否存在。

### `software file 没有匹配到任何文件`

`addfile` 中的规则相对于 `rootpath`，请检查 `rootpath` 目录是否存在、`addfile` 的路径与通配符是否正确，以及程序是否已完成构建。

### `software file.rootpath 不是有效目录`

`rootpath` 解析后必须是一个已存在的目录。请确认它相对于 `build.json` 的路径是否正确。

### `software file 不能包含 rootpath 之外的文件`

`addfile` 里出现了 `..` 等跳出 `rootpath` 的规则，或使用了指向 `rootpath` 之外的绝对路径。

### 升级时没有卸载旧版本

检查以下内容：

- 新包的 `software digital version` 是否更高。
- 新旧包的 `GradeCode` 是否相同。
- 新旧包的 `ProductCode` 是否不同。
- 是否重新运行了生成器、`candle.exe` 和 `light.exe`。

## 8. 推荐发布流程

1. 构建程序文件。
2. 更新 `software version`。
3. 递增 `software digital version`。
4. 确认 `GradeCode` 未改变。
5. 运行 `generate_wix_v3.py`。
6. 执行生成器打印的 `candle.exe` 命令。
7. 执行生成器打印的 `light.exe` 命令。
8. 在干净的 Windows 环境中测试全新安装、升级、卸载及 PATH 清理。

