#!/usr/bin/env python3
"""Generate a WiX Toolset v3 .wxs source file from build.json."""

from __future__ import annotations

import argparse
import glob
import hashlib
import json
import re
import sys
import uuid
from pathlib import Path
from xml.sax.saxutils import quoteattr


WIX_NS = "http://schemas.microsoft.com/wix/2006/wi"

# culture name -> (WiX culture, Windows LCID, MSI database code page)
LANGUAGES = {
    "en-us": ("en-us", "1033", "1252"),
    "zh-cn": ("zh-cn", "2052", "936"),
    "zh-tw": ("zh-tw", "1028", "950"),
    "ja-jp": ("ja-jp", "1041", "932"),
    "ko-kr": ("ko-kr", "1042", "949"),
    "de-de": ("de-de", "1031", "1252"),
    "fr-fr": ("fr-fr", "1036", "1252"),
    "es-es": ("es-es", "3082", "1252"),
    "ru-ru": ("ru-ru", "1049", "1251"),
}

UI_TEXT = {
    "zh-cn": {
        "title": "安装选项",
        "description": "请选择安装时要执行的可选操作：",
        "desktop": "创建桌面快捷方式",
        "back": "&上一步",
        "next": "&下一步",
        "cancel": "取消",
        "admin": "安装 [ProductName] 需要管理员权限。",
    },
    "en-us": {
        "title": "Installation options",
        "description": "Choose the optional tasks to perform:",
        "desktop": "Create a desktop shortcut",
        "back": "&Back",
        "next": "&Next",
        "cancel": "Cancel",
        "admin": "Administrator privileges are required to install [ProductName].",
    },
}


def wix_id(prefix: str, value: str) -> str:
    cleaned = re.sub(r"[^A-Za-z0-9_.]", "_", value)
    if not cleaned or not re.match(r"[A-Za-z_]", cleaned):
        cleaned = "_" + cleaned
    digest = hashlib.sha1(value.encode("utf-8")).hexdigest()[:10]
    return f"{prefix}_{cleaned[:45]}_{digest}"


def guid(namespace: uuid.UUID, value: str) -> str:
    return str(uuid.uuid5(namespace, value)).upper()


def load_config(path: Path) -> dict:
    try:
        with path.open("r", encoding="utf-8-sig") as stream:
            data = json.load(stream)
    except (OSError, json.JSONDecodeError) as exc:
        raise ValueError(f"无法读取 {path}: {exc}") from exc
    if not isinstance(data, dict):
        raise ValueError("build.json 顶层必须是对象")
    for key in ("software name", "software version", "software file"):
        if key not in data:
            raise ValueError(f"build.json 缺少字段: {key}")
    if not str(data["software name"]).strip():
        raise ValueError("software name 不能为空")
    version = str(data["software version"]).strip()
    if not re.fullmatch(r"\d+\.\d+\.\d+", version):
        raise ValueError("software version 必须是三段数字版本，例如 0.1.0 或 1.2.3")
    major, minor, build = map(int, version.split("."))
    if major > 255 or minor > 65535 or build > 65535:
        raise ValueError("MSI 版本范围为 major 0-255、minor/build 0-65535")
    normalize_file_spec(data)
    get_add_path(data.get("setting", {}))
    get_digital_version(data)
    return data


def get_digital_version(config: dict) -> int:
    value = config.get("software digital version", 0)
    if value is None:
        return 0
    if isinstance(value, bool) or not isinstance(value, int):
        raise ValueError("software digital version 必须是大于等于 0 的整数或 null")
    # MSI: major <= 255, minor/build <= 65535. Encode one monotonic integer
    # into those three fields while retaining ordering for MajorUpgrade.
    maximum = 256 * 65536 * 65536 - 1
    if value < 0 or value > maximum:
        raise ValueError(f"software digital version 必须在 0 到 {maximum} 之间")
    return value


def msi_version_from_digital(value: int) -> str:
    major, remainder = divmod(value, 65536 * 65536)
    minor, build = divmod(remainder, 65536)
    return f"{major}.{minor}.{build}"


def normalize_file_spec(config: dict) -> tuple[str, list[str]]:
    """Return (rootpath, patterns) for software file.

    New form: {"rootpath": "dist/bin", "addfile": ["*", "**/*.dll"]}
    Legacy form: ["dist/bin/*", "README.md"] -> rootpath "", addfile = the list.
    """
    value = config.get("software file")
    if isinstance(value, dict):
        rootpath = str(value.get("rootpath") or "").strip()
        patterns = value.get("addfile")
        if patterns is None:
            patterns = []
        if not isinstance(patterns, list):
            raise ValueError("software file.addfile 必须是数组")
        cleaned = [item.strip() for item in patterns if isinstance(item, str) and item.strip()]
        if not cleaned:
            raise ValueError("software file.addfile 必须是非空数组")
        return rootpath, cleaned
    if isinstance(value, list):
        cleaned = [item.strip() for item in value if isinstance(item, str) and item.strip()]
        if not cleaned:
            raise ValueError("software file 必须是非空数组")
        return "", cleaned
    raise ValueError("software file 必须是数组或包含 rootpath / addfile 的对象")


def resolve_root(base: Path, rootpath: str) -> Path:
    """Resolve the search root directory for software file."""
    if not rootpath:
        return base.resolve()
    candidate = Path(rootpath)
    root = candidate.resolve() if candidate.is_absolute() else (base / candidate).resolve()
    if not root.is_dir():
        raise ValueError(f"software file.rootpath 不是有效目录: {root}")
    if root != base.resolve() and base.resolve() not in root.parents:
        print(f"警告: software file.rootpath 位于 build.json 目录之外: {root}", file=sys.stderr)
    return root


def get_add_path(settings: dict) -> tuple[bool, str]:
    """Return (enabled, path) for setting."add path".

    New form: {"chioce": true, "path": "bin"} -> add [INSTALLFOLDER]\\bin to PATH.
    Legacy form: true -> add [INSTALLFOLDER] itself.
    """
    value = settings.get("add path", False)
    if value is None:
        return False, ""
    if isinstance(value, bool):
        return value, ""
    if isinstance(value, str):
        return True, value.strip()
    if isinstance(value, dict):
        enabled = value.get("chioce", value.get("choice", False))
        if isinstance(enabled, str):
            enabled = enabled.strip().lower() in ("1", "true", "yes", "on")
        elif not isinstance(enabled, bool):
            raise ValueError("setting.add path.chioce 必须是布尔值")
        raw = value.get("path", "")
        if raw is None:
            raw = ""
        if not isinstance(raw, str):
            raise ValueError("setting.add path.path 必须是字符串")
        return bool(enabled), raw.strip()
    raise ValueError("setting.add path 必须是布尔值或包含 chioce / path 的对象")


def build_path_value(raw: str) -> str:
    """Build the MSI formatted value written into the PATH environment entry."""
    if not raw:
        return "[INSTALLFOLDER]"
    candidate = raw.replace("/", "\\")
    if "[" in candidate:
        # Already a formatted MSI value such as [INSTALLFOLDER]\bin.
        return candidate
    if re.match(r"^[A-Za-z]:\\", candidate) or candidate.startswith("\\\\"):
        return candidate
    return "[INSTALLFOLDER]\\" + candidate.strip("\\")


def get_language(config: dict) -> tuple[str, str, str]:
    value = config.get("setting", {}).get("language", "en-US")
    if not isinstance(value, str) or not value.strip():
        raise ValueError("setting.language 必须是非空字符串，例如 zh-CN")
    key = value.strip().replace("_", "-").lower()
    try:
        return LANGUAGES[key]
    except KeyError as exc:
        supported = ", ".join(culture for culture, _, _ in LANGUAGES.values())
        raise ValueError(f"不支持的安装包语言 {value!r}；支持: {supported}") from exc


def normalize_guid(value: object, field: str) -> str | None:
    if value is None or not str(value).strip():
        return None
    try:
        return str(uuid.UUID(str(value).strip().strip("{}"))).upper()
    except ValueError as exc:
        raise ValueError(f"{field} 不是有效的 GUID: {value}") from exc


def ensure_product_guids(config: dict, path: Path) -> tuple[str, str, bool]:
    """Read GUIDs, create missing values, and persist them as requested by the template."""
    settings = config.setdefault("setting", {})
    guid_config = settings.setdefault("GUID", {})
    product_code = normalize_guid(guid_config.get("ProductCode"), "GUID.ProductCode")
    # The template calls this GradeCode; in WiX it is the UpgradeCode.
    upgrade_code = normalize_guid(
        guid_config.get("GradeCode", guid_config.get("UpgradeCode")), "GUID.GradeCode"
    )
    changed = False
    digital_version = get_digital_version(config)
    recorded_version = guid_config.get("ProductCodeDigitalVersion")
    if product_code is None:
        product_code = str(uuid.uuid4()).upper()
        guid_config["ProductCode"] = product_code
        changed = True
    elif recorded_version is not None and recorded_version != digital_version:
        # A major upgrade requires a new ProductCode. UpgradeCode remains stable.
        product_code = str(uuid.uuid4()).upper()
        guid_config["ProductCode"] = product_code
        changed = True
    if upgrade_code is None:
        upgrade_code = str(uuid.uuid4()).upper()
        guid_config["GradeCode"] = upgrade_code
        changed = True
    if recorded_version != digital_version:
        guid_config["ProductCodeDigitalVersion"] = digital_version
        changed = True
    if changed:
        path.write_text(json.dumps(config, ensure_ascii=False, indent=4) + "\n", encoding="utf-8")
    return product_code, upgrade_code, changed


def validate_dependencies(config: dict, files: list[Path]) -> None:
    """Treat dependency names as payload files that must be present in software file matches."""
    dependencies = config.get("setting", {}).get("dependents", [])
    if not isinstance(dependencies, list):
        raise ValueError("setting.dependents 必须是数组")
    payload_names = {path.name.casefold() for path in files}
    missing = [str(item) for item in dependencies if str(item).strip().casefold() not in payload_names]
    if missing:
        raise ValueError(
            "以下依赖未包含在 software file 匹配结果中: " + ", ".join(missing)
        )


def collect_files(root: Path, patterns: list[str], config_path: Path, output: Path) -> list[Path]:
    """Collect files under root; returned paths are relative to root (= install layout)."""
    excluded = {config_path.resolve(), output.resolve()}
    found: dict[str, Path] = {}
    for pattern in patterns:
        if not isinstance(pattern, str) or not pattern.strip():
            continue
        candidate = Path(pattern)
        absolute_pattern = str(candidate.resolve()) if candidate.is_absolute() else str((root / pattern).resolve())
        matches = glob.glob(absolute_pattern, recursive=True)
        if not matches:
            print(f"警告: 未匹配文件: {pattern}", file=sys.stderr)
        for item in matches:
            path = Path(item).resolve()
            if not path.is_file() or path in excluded:
                continue
            try:
                relative = path.relative_to(root)
            except ValueError:
                raise ValueError(f"software file 不能包含 rootpath 之外的文件: {path}") from None
            found[relative.as_posix().lower()] = relative
    files = [found[key] for key in sorted(found)]
    if not files:
        raise ValueError("software file 没有匹配到任何文件")
    return files


def rtf_escape(text: str) -> str:
    chunks = []
    for char in text:
        code = ord(char)
        if char in "\\{}":
            chunks.append("\\" + char)
        elif char == "\n":
            chunks.append("\\par\n")
        elif char != "\r" and code < 128:
            chunks.append(char)
        elif code <= 0xFFFF:
            chunks.append(f"\\u{code if code < 32768 else code - 65536}?")
        else:
            code -= 0x10000
            for surrogate in (0xD800 + (code >> 10), 0xDC00 + (code & 0x3FF)):
                chunks.append(f"\\u{surrogate - 65536}?")
    return "".join(chunks)


def prepare_license(config: dict, base: Path, output: Path) -> Path | None:
    license_config = config.get("setting", {}).get("lisense", {})
    if not license_config.get("setting", False):
        return None
    value = str(license_config.get("lisense", ""))
    if not value:
        return None
    if value.startswith("$"):
        source = (base / value[1:]).resolve()
        if not source.is_file():
            raise ValueError(f"许可证源文件不存在: {source}")
        text = source.read_text(encoding="utf-8-sig")
        target = output.with_suffix(".license.rtf")
        target.parent.mkdir(parents=True, exist_ok=True)
        target.write_text("{\\rtf1\\ansi\\deff0\n" + rtf_escape(text) + "\n}", encoding="ascii")
        return target
    source = (base / value).resolve()
    if not source.is_file():
        raise ValueError(f"许可证文件不存在: {source}")
    if source.suffix.lower() != ".rtf":
        raise ValueError("WiX v3 的许可证文件必须是 .rtf；使用 $文件名 可自动将文本转换为 RTF")
    return source


def make_xml(config: dict, base: Path, root: Path, files: list[Path], license_path: Path | None) -> str:
    name = str(config["software name"]).strip()
    display_version = str(config["software version"]).strip()
    digital_version = get_digital_version(config)
    version = msi_version_from_digital(digital_version)
    settings = config.get("setting", {})
    add_path, path_raw = get_add_path(settings)
    path_value = build_path_value(path_raw)
    add_desktop = bool(settings.get("add folder", False))
    configured_dir = str(settings.get("normal install path") or "").strip()
    guid_config = settings.get("GUID", {})
    product_code = normalize_guid(guid_config.get("ProductCode"), "GUID.ProductCode")
    upgrade_code = normalize_guid(guid_config.get("GradeCode"), "GUID.GradeCode")
    if product_code is None or upgrade_code is None:
        raise ValueError("ProductCode/GradeCode 尚未初始化")
    namespace = uuid.UUID(upgrade_code)
    allow_downgrade = bool(settings.get("AgreeLowerInstall", False))
    password_config = settings.get("password", {})
    require_admin = bool(password_config.get("seting", password_config.get("setting", False)))
    manufacturer = str(config.get("manufacturer") or name)
    culture, language_id, codepage = get_language(config)
    ui_text = UI_TEXT.get(culture, UI_TEXT["en-us"])

    # Include every ancestor, not only each file's immediate parent. Without this,
    # a pattern such as dist/bin/* creates dist/bin but never attaches dist to root.
    directory_paths: set[str] = set()
    for file_path in files:
        parent = file_path.parent
        while parent.as_posix() != ".":
            directory_paths.add(parent.as_posix())
            parent = parent.parent
    dirs = sorted(directory_paths)
    dir_ids = {d: wix_id("DIR", d) for d in dirs}
    children: dict[str, list[str]] = {}
    for directory in dirs:
        parent = Path(directory).parent.as_posix()
        children.setdefault(parent, []).append(directory)

    component_ids: list[str] = []
    file_ids: dict[Path, str] = {}
    by_dir: dict[str, list[Path]] = {}
    for path in files:
        by_dir.setdefault(path.parent.as_posix(), []).append(path)

    lines = [
        '<?xml version="1.0" encoding="UTF-8"?>',
        f'<Wix xmlns={quoteattr(WIX_NS)}>',
        f'  <Product Id={quoteattr(product_code)} Name={quoteattr(name)} Language={quoteattr(language_id)} Codepage={quoteattr(codepage)} Version={quoteattr(version)} Manufacturer={quoteattr(manufacturer)} UpgradeCode={quoteattr(upgrade_code)}>',
        '    <Package InstallerVersion="200" Compressed="yes" InstallScope="perMachine" InstallPrivileges="elevated" />',
        ('    <MajorUpgrade AllowDowngrades="yes" />' if allow_downgrade else
         '    <MajorUpgrade DowngradeErrorMessage="A newer version of [ProductName] is already installed." />'),
        '    <MediaTemplate EmbedCab="yes" />',
        '    <Property Id="WIXUI_INSTALLDIR" Value="INSTALLFOLDER" />',
        f'    <Property Id="SOFTWARE_DISPLAY_VERSION" Value={quoteattr(display_version)} />',
        f'    <Property Id="ARPCOMMENTS" Value={quoteattr("Software version: " + display_version)} />',
    ]
    if require_admin:
        lines.append(f'    <Condition Message={quoteattr(ui_text["admin"])}>Privileged</Condition>')
        if str(password_config.get("password", "")).strip():
            print("警告: password.password 不会写入安装包；Windows Installer 将通过 UAC 请求凭据", file=sys.stderr)
    if configured_dir:
        lines.append(f'    <Property Id="INSTALLFOLDER" Value={quoteattr(str((base / configured_dir).resolve()) if not Path(configured_dir).is_absolute() else configured_dir)} />')
    if add_desktop:
        lines.append('    <Property Id="ADD_DESKTOP_SHORTCUT" Value="1" Secure="yes" />')
    lines.extend([
        '    <Directory Id="TARGETDIR" Name="SourceDir">',
        '      <Directory Id="ProgramFilesFolder">',
    ])
    if configured_dir:
        install_name = configured_dir.replace("/", "\\").rstrip("\\").split("\\")[-1] or name
    else:
        install_name = name
    lines.append(f'        <Directory Id="INSTALLFOLDER" Name={quoteattr(install_name)}>')

    def emit_directory(key: str, indent: str) -> None:
        for path in by_dir.get(key, []):
            comp_id = wix_id("CMP", path.as_posix())
            file_id = wix_id("FIL", path.as_posix())
            component_ids.append(comp_id)
            file_ids[path] = file_id
            source = str((root / path).resolve())
            lines.append(f'{indent}<Component Id={quoteattr(comp_id)} Guid={quoteattr(guid(namespace, path.as_posix()))}>')
            lines.append(f'{indent}  <File Id={quoteattr(file_id)} Source={quoteattr(source)} KeyPath="yes" />')
            lines.append(f'{indent}</Component>')
        for child in sorted(children.get(key, [])):
            dirname = Path(child).name
            lines.append(f'{indent}<Directory Id={quoteattr(dir_ids[child])} Name={quoteattr(dirname)}>')
            emit_directory(child, indent + "  ")
            lines.append(f'{indent}</Directory>')

    emit_directory(".", "          ")
    lines.append('        </Directory>')
    lines.append('      </Directory>')
    if add_desktop:
        lines.append('      <Directory Id="DesktopFolder" Name="Desktop" />')
    lines.append('    </Directory>')

    exe = next((p for p in files if p.suffix.lower() == ".exe"), None)
    extra_components: list[str] = []
    if add_path:
        cid = "PathEnvironmentComponent"
        extra_components.append(cid)
        lines.extend([
            f'    <DirectoryRef Id="INSTALLFOLDER"><Component Id="{cid}" Guid={quoteattr(guid(namespace, cid))}>',
            '      <CreateFolder />',
            f'      <Environment Id="InstallPathEnvironment" Name="PATH" Value={quoteattr(path_value)} Permanent="no" Part="last" Action="set" System="yes" />',
            '    </Component></DirectoryRef>',
        ])
    if add_desktop and exe:
        cid = "DesktopShortcutComponent"
        extra_components.append(cid)
        lines.extend([
            f'    <DirectoryRef Id="DesktopFolder"><Component Id="{cid}" Guid={quoteattr(guid(namespace, cid))}>',
            '      <Condition>ADD_DESKTOP_SHORTCUT</Condition>',
            f'      <Shortcut Id="DesktopShortcut" Name={quoteattr(name)} Target={quoteattr("[#" + file_ids[exe] + "]")} WorkingDirectory="INSTALLFOLDER" />',
            '      <RegistryValue Root="HKCU" Key={0} Name="installed" Type="integer" Value="1" KeyPath="yes" />'.format(quoteattr(f"Software\\{manufacturer}\\{name}")),
            '    </Component></DirectoryRef>',
        ])
    elif add_desktop:
        print("警告: 未找到 .exe，无法生成桌面快捷方式", file=sys.stderr)

    lines.append('    <Feature Id="ProductFeature" Title={0} Level="1">'.format(quoteattr(name)))
    for cid in component_ids + extra_components:
        lines.append(f'      <ComponentRef Id={quoteattr(cid)} />')
    lines.append('    </Feature>')
    if license_path:
        lines.append(f'    <WixVariable Id="WixUILicenseRtf" Value={quoteattr(str(license_path.resolve()))} />')
        lines.append('    <UIRef Id="WixUI_InstallDir" />')
    else:
        lines.append('    <UIRef Id="WixUI_InstallDir" />')
    if add_desktop:
        lines.extend([
            '    <UI>',
            f'      <Dialog Id="InstallOptionsDlg" Width="370" Height="270" Title={quoteattr("[ProductName] Setup")}>',
            f'        <Control Id="Title" Type="Text" X="15" Y="6" Width="340" Height="15" Transparent="yes" NoPrefix="yes" Text={quoteattr(ui_text["title"])} />',
            f'        <Control Id="Description" Type="Text" X="25" Y="35" Width="320" Height="20" Text={quoteattr(ui_text["description"])} />',
        ])
        y = 70
        if add_desktop:
            lines.append(f'        <Control Id="DesktopCheckBox" Type="CheckBox" X="35" Y="{y}" Width="300" Height="18" Property="ADD_DESKTOP_SHORTCUT" CheckBoxValue="1" Text={quoteattr(ui_text["desktop"])} />')
        lines.extend([
            f'        <Control Id="Back" Type="PushButton" X="180" Y="243" Width="56" Height="17" Text={quoteattr(ui_text["back"])}><Publish Event="NewDialog" Value="InstallDirDlg">1</Publish></Control>',
            f'        <Control Id="Next" Type="PushButton" X="236" Y="243" Width="56" Height="17" Default="yes" Text={quoteattr(ui_text["next"])}><Publish Event="NewDialog" Value="VerifyReadyDlg">1</Publish></Control>',
            f'        <Control Id="Cancel" Type="PushButton" X="304" Y="243" Width="56" Height="17" Cancel="yes" Text={quoteattr(ui_text["cancel"])}><Publish Event="SpawnDialog" Value="CancelDlg">1</Publish></Control>',
            '      </Dialog>',
            '      <Publish Dialog="InstallDirDlg" Control="Next" Event="NewDialog" Value="InstallOptionsDlg" Order="4">WIXUI_INSTALLDIR_VALID = 1</Publish>',
            '      <Publish Dialog="VerifyReadyDlg" Control="Back" Event="NewDialog" Value="InstallOptionsDlg" Order="4">1</Publish>',
            '    </UI>',
        ])
    lines.extend(['  </Product>', '</Wix>', ''])
    return "\n".join(lines)


def main() -> int:
    parser = argparse.ArgumentParser(description="从 build.json 生成 WiX Toolset v3 源代码")
    parser.add_argument("config", nargs="?", default="build.json", help="模板路径（默认 build.json）")
    parser.add_argument("-o", "--output", default="installer.wxs", help="输出 .wxs 路径")
    args = parser.parse_args()
    config_path = Path(args.config).resolve()
    output = Path(args.output).resolve()
    try:
        config = load_config(config_path)
        product_code, upgrade_code, guids_changed = ensure_product_guids(config, config_path)
        base = config_path.parent
        rootpath, patterns = normalize_file_spec(config)
        root = resolve_root(base, rootpath)
        files = collect_files(root, patterns, config_path, output)
        validate_dependencies(config, files)
        license_path = prepare_license(config, base, output)
        culture, language_id, codepage = get_language(config)
        add_path_enabled, path_raw = get_add_path(config.get("setting", {}))
        path_value = build_path_value(path_raw)
        output.parent.mkdir(parents=True, exist_ok=True)
        output.write_text(make_xml(config, base, root, files, license_path), encoding="utf-8")
    except (ValueError, OSError) as exc:
        print(f"错误: {exc}", file=sys.stderr)
        return 1
    print(f"已生成: {output}（{len(files)} 个文件）")
    print(f"搜索根目录: {root}（安装布局相对该目录）")
    if add_path_enabled:
        print(f"写入系统 PATH: {path_value}")
    if guids_changed:
        print(f"已回写 GUID: ProductCode={product_code}, GradeCode={upgrade_code}")
    wixobj = output.with_suffix(".wixobj")
    msi = output.with_suffix(".msi")
    print("\nWiX v3 编译与制作命令:")
    print(f'candle.exe -nologo -out "{wixobj}" "{output}"')
    print(f'light.exe -nologo -ext WixUIExtension -cultures:{culture} -out "{msi}" "{wixobj}"')
    print(f"安装包语言: {culture} (LCID {language_id}, code page {codepage})")
    print(f"软件版本: {config['software version']}，MSI 数字版本: {msi_version_from_digital(get_digital_version(config))}")
    print(f"\n最终安装包: {msi}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
