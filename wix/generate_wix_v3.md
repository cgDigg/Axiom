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
- `app.download.js`：配置了 `CA.ChooseInstall` 且含 `download` 时生成，编译时必须与 `.wxs` 放在同一目录

### 命令行参数

| 参数 | 说明 |
|---|---|
| `config` | 模板路径，默认 `build.json` |
| `-o` / `--output` | 输出 `.wxs` 路径，默认 `installer.wxs` |
| `-u` / `--update` | 生成新版本：自动递增版本号并轮换 `ProductCode`，升级码保持不变 |
| `--upgrade-code GUID` | 显式指定升级码（`GUID.GradeCode`），仅在接管已有产品线时使用 |

第一次发布和之后的升级发布：

```powershell
# 第一次发布
py -3 generate_wix_v3.py build.json -o dist/wix/app.wxs

# 之后每次发布新版本
py -3 generate_wix_v3.py build.json -o dist/wix/app.wxs --update
```

`--update` 会直接改写 `build.json`：

```text
版本已提升: 1.0.0 → 1.0.1，数字版本 0 → 1（MSI 0.0.0 → 0.0.1）
ProductCode 已轮换: 71A355EC-... → 9EB05351-...
升级码保持不变: 244E65DD-...
```

即一次性完成三件事：`software version` 末段 +1、`software digital version` +1、`ProductCode` 换成新的 GUID，而 `GradeCode`（升级码）保持原值。这正是 MSI 重大升级需要的组合，生成的安装包可以直接覆盖升级已装的旧版本。

**为什么 `--update` 不改升级码**：`GradeCode` 就是 WiX 的 `UpgradeCode`，它必须**整条产品线始终一致**。改了它，Windows Installer 会把新包当成另一个产品，结果是并存安装（控制面板里出现两个条目），而不是升级。需要换升级码只有一种情况：要接管旧包用的是另一个 `UpgradeCode`，此时显式指定即可：

```powershell
py -3 generate_wix_v3.py --upgrade-code 244E65DD-08AA-42E4-8FCF-0DDDA17EAEAE
```

`--update` 只递增版本号，不会清理旧的 `.msi`。每次发布建议输出到带版本号的目录或文件名，方便回滚。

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
    "CA": {
        "ChooseInstall": [
            {
                "text": "命令行工具",
                "install": ["bin/cli.exe"]
            },
            {
                "text": "在线运行库",
                "install": ["bin/lib.dll"],
                "download": [
                    { "url": "https://example.com/runtime.dll", "to": "bin/runtime.dll" }
                ]
            }
        ]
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

相对 `rootpath` 的文件规则数组，可以使用具体名称或通配符。以 `^` 开头的规则改为相对 `build.json` 所在目录查找。

```json
"software file": {
    "rootpath": "dist",
    "addfile": [
        "bin/*",
        "^assets/logo.png",
        "^README.md"
    ]
}
```

说明：

- `*` 匹配当前目录中的项目。
- `**` 配合 `recursive` 语义递归匹配子目录。
- 只会打包文件，不会把空目录加入 MSI。
- 普通规则的匹配结果必须位于 `rootpath` 之内；`^` 规则的匹配结果必须位于 `build.json` 所在目录之内。
- 匹配不到任何文件时生成失败。
- 单个规则没有匹配项时显示警告；只要其他规则仍匹配到文件，生成可以继续。
- `rootpath` 指向 `build.json` 目录之外时显示警告，仍会继续生成。

#### `^` 规则：回到 build.json 目录

`^` 用于引用 `rootpath` 之外、但又在 `build.json` 目录里的文件。它的查找起点和安装位置都改用 `build.json` 相对路径：

| rootpath | 规则 | 文件来源 | 安装后的位置 |
|---|---|---|---|
| `dist` | `bin/*` | `build.json目录\dist\bin\*` | `[INSTALLFOLDER]\bin\` |
| `dist` | `^README.md` | `build.json目录\README.md` | `[INSTALLFOLDER]\README.md` |
| `dist` | `^assets/*.png` | `build.json目录\assets\*.png` | `[INSTALLFOLDER]\assets\` |

典型场景：程序在 `dist/bin`（`rootpath` 设为 `dist` 让文件直接落在安装根下），而 `README.md`、图标等文件在 `build.json` 旁边的目录里——不想为了它们把 `rootpath` 退回上层、破坏主布局时，用 `^` 单独引用。

注意：`CA.ChooseInstall[].install` 的规则匹配的是文件在安装包里的路径。普通文件用 `rootpath` 相对路径匹配；`^` 引入的文件要用 `build.json` 相对路径匹配（如上例中的 `assets/*.png`）。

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

## 6. `CA` 可选安装组件

`CA.ChooseInstall` 定义一组"用户可勾选"的可选组件。勾选后才安装；未勾选时这些文件不会进入安装目录。

```json
"CA": {
    "ChooseInstall": [
        {
            "text": "命令行工具",
            "install": ["bin/cli.exe", "docs/**/*.md"]
        },
        {
            "text": "在线运行库",
            "install": ["bin/lib.dll"],
            "download": [
                { "url": "https://example.com/runtime.dll", "to": "bin/runtime.dll" }
            ]
        }
    ]
}
```

### `text`

选项名称，同时显示在"安装选项"页和"补充下载"页的复选框上。不能为空。

### `install`

相对 `rootpath` 的文件规则数组，与 `software file.addfile` 语法相同（`*`、`**`、`?`）。

```json
"install": ["bin/cli.exe", "docs/**/*.md"]
```

- 规则**只能匹配 `software file` 已经添加的文件**；某条规则一个文件都没匹配到时直接报错停止生成。
- 匹配基准是文件在安装包里的路径：普通文件按 `rootpath` 相对路径匹配，`^` 引入的文件按 `build.json` 相对路径匹配。
- 被匹配到的文件会从主功能 `ProductFeature` 移到该选项自己的 `Feature`，因此默认不勾选 = 不安装。
- 同一文件被多个选项匹配时，勾选任意一个都会安装它。

### `download`

勾选后在安装时从网络下载的文件。

```json
"download": [
    { "url": "https://example.com/runtime.dll", "to": "bin/runtime.dll" }
]
```

- `url`：必须是 `http://` 或 `https://` 地址。
- `to`：保存到 `[INSTALLFOLDER]` 下的相对路径，会按此写入磁盘；`to` 也可以写成 `path`、`file` 或 `name`。
- 只写一个 URL 字符串时，文件落到安装目录根部，文件名取 URL 的最后一段。
- 下载的文件不属于 MSI 文件清单，卸载时由自定义操作删除。

```json
"download": ["https://example.com/extra.zip"]
```

### 安装时的行为

"安装选项"页会为每个选项增加一个复选框，默认**不勾选**。

```json
"CA": { "ChooseInstall": [ { "text": "命令行工具", "install": ["bin/cli.exe"] } ] }
```

静默安装时用属性选择：

```powershell
msiexec /i app.msi /qn CHOOSE_1=1
```

第 n 个选项对应属性 `CHOOSE_n`（从 1 开始）。

### 重新运行安装包：补充下载（More Install）

产品已安装时再次运行 MSI，界面会多出一个入口：

```text
维护欢迎页 → 维护选项
                ├─ 补充下载 / 补充安装（More Install） → 勾选组件 → 更改
                └─ 修复或卸载 → WiX 原有的修复/卸载页
```

- "补充下载"页列出与安装时相同的选项，可重新勾选此前没装的组件，确认后写入。
- 已经安装过的组件不会被卸载，重复勾选是幂等的。
- 该页使用另一组属性 `MORECHOOSE_n`：MSI 的 `CheckBox` 表以属性为主键，同一个属性不能在两个对话框里各占一个复选框，所以安装时用 `CHOOSE_n`、补充下载时用 `MORECHOOSE_n`，组件的安装条件是"两者都没勾选才不安装"。
- 静默补充安装：

```powershell
msiexec /i app.msi /qn ADDLOCAL=ChooseFeature_1,ChooseFeature_2
```

### 下载的实现方式

- 生成器额外输出 `<名称>.download.js`，用 `Binary` + `JScriptCall` 编译成 MSI 自定义操作（类型 3141）。
- 安装：`InstallFiles` 之后按 `[INSTALLFOLDER]\to` 下载，目录不存在时自动创建。
- 卸载：`InstallInitialize` 之后删除这些文件。
- 下载失败只写入 MSI 日志，不会中断安装。查看日志：

```powershell
msiexec /i app.msi /L*v install.log
```

- 下载依赖系统自带的 WinHTTP 与 ADODB；需要代理时请使用系统代理设置。
- 编译前请把 `.download.js` 与 `.wxs` 放在一起，否则 `candle.exe` 会报找不到文件。

## 7. 升级示例

第一次发布，`build.json` 里的版本字段：

```json
"software version": "1.0.0",
"software digital version": 0
```

按正常方式生成并编译，安装包为 `0.0.0`，此时 `GUID` 中会回写 `ProductCode` 和 `GradeCode`。

下一次发布时，只要加 `--update`：

```powershell
py -3 generate_wix_v3.py build.json -o dist/wix/app.wxs --update
```

生成器会把 `build.json` 改写成：

```json
"software version": "1.0.1",
"software digital version": 1,
"GUID": {
    "ProductCode": "9EB05351-F9DB-4C3D-AAAC-9646350B3BCB",
    "GradeCode": "244E65DD-08AA-42E4-8FCF-0DDDA17EAEAE",
    "ProductCodeDigitalVersion": 1
}
```

于是：

1. `GradeCode` 保持不变。
2. `ProductCode` 换成新 GUID。
3. MSI ProductVersion 从 `0.0.0` 变为 `0.0.1`。
4. 安装新 MSI 时，WiX `MajorUpgrade` 检测到同 `GradeCode` 的旧版本并先卸载它。

手工等效做法（不想用 `--update` 时）：同时修改 `software version` 与 `software digital version`，`ProductCode` 留旧值即可——数字版本变化时生成器会自动轮换 `ProductCode`。

每次正式发布时 `software digital version` 都必须递增。只修改展示版本而不修改数字版本，不会被 Windows Installer 识别为新的重大升级。版本号只能升不能降，除非把 `AgreeLowerInstall` 设为 `true`。

## 8. 常见错误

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

`addfile` 里出现了 `..` 等跳出 `rootpath` 的规则，或使用了指向 `rootpath` 之外的绝对路径。需要引用 `rootpath` 之外、`build.json` 目录之内的文件时，把规则改成 `^` 开头（见 `addfile` 一节）。

### `software file 不能包含 build.json 所在目录之外的文件`

`^` 开头的规则跳出了 `build.json` 所在目录。`^` 规则不能包含 `..`，也不接受指向该目录之外的绝对路径。

### `CA.ChooseInstall[n].install 未匹配到任何已添加文件`

选项里的规则只匹配 `software file` 收集到的文件。请检查规则是否相对 `rootpath`、对应文件是否被 `addfile` 收录。

### `CA.ChooseInstall[n] 的 install 与 download 不能同时为空`

一个选项至少要安装文件或下载文件，否则它在界面上没有任何效果。

### `LGHT0091: Duplicate symbol 'CheckBox:...'`

同一个属性在多个对话框里定义了复选框。生成器已为"补充下载"页使用独立的 `MORECHOOSE_n` 属性；若手工修改 `.wxs`，请注意 MSI 的 `CheckBox` 表以属性为主键。

### `LGHT0204: ICE77` 或找不到 `*.download.js`

下载用的自定义操作必须在 `InstallInitialize` 与 `InstallFinalize` 之间，且 `.download.js` 要与 `.wxs` 在同一目录。用最新版生成器重新生成即可。

### 升级时没有卸载旧版本

检查以下内容：

- 新包的 `software digital version` 是否更高（用 `--update` 时会自动 +1）。
- 新旧包的 `GradeCode` 是否相同。如果旧包是别的配置/别人打的，升级码很可能不同，用 `--upgrade-code` 指定旧包的值。
- 新旧包的 `ProductCode` 是否不同。
- 是否重新运行了生成器、`candle.exe` 和 `light.exe`。

如果控制面板里出现了两个条目，说明两个包的 `UpgradeCode` 不同：Windows Installer 把它们当成两个独立产品，只会并存安装，永远不会互相升级。

## 9. 推荐发布流程

1. 构建程序文件。
2. 生成新版本：
   - 首次发布：`py -3 generate_wix_v3.py build.json -o dist/wix/app.wxs`
   - 后续发布：`py -3 generate_wix_v3.py build.json -o dist/wix/app.wxs --update`
3. 确认输出里的版本提升行符合预期，且 `升级码保持不变`。
4. 执行生成器打印的 `candle.exe` 命令（`.download.js` 与 `.wxs` 同目录）。
5. 执行生成器打印的 `light.exe` 命令。
6. 在干净的 Windows 环境中测试全新安装、补充下载、升级、卸载及 PATH 清理。

