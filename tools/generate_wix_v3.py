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
from xml.sax.saxutils import escape, quoteattr


WIX_NS = "http://schemas.microsoft.com/wix/2006/wi"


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
    if not re.fullmatch(r"\d+(\.\d+){0,3}", str(data["software version"]).strip()):
        raise ValueError("software version 必须是数字版本，例如 1.2.3")
    if not isinstance(data["software file"], list) or not data["software file"]:
        raise ValueError("software file 必须是非空数组")
    return data


def collect_files(base: Path, patterns: list[str], config_path: Path, output: Path) -> list[Path]:
    found: dict[str, Path] = {}
    for pattern in patterns:
        if not isinstance(pattern, str) or not pattern.strip():
            continue
        absolute_pattern = str((base / pattern).resolve())
        matches = glob.glob(absolute_pattern, recursive=True)
        if not matches:
            print(f"警告: 未匹配文件: {pattern}", file=sys.stderr)
        for item in matches:
            path = Path(item).resolve()
            if path.is_file() and path not in (config_path.resolve(), output.resolve()):
                try:
                    relative = path.relative_to(base.resolve())
                except ValueError as exc:
                    raise ValueError(f"software file 不能包含模板目录之外的文件: {path}") from exc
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
        text = source.read_text(encoding="utf-8-sig")
        target = output.with_suffix(".license.rtf")
        target.write_text("{\\rtf1\\ansi\\deff0\n" + rtf_escape(text) + "\n}", encoding="ascii")
        return target
    source = (base / value).resolve()
    if not source.is_file():
        raise ValueError(f"许可证文件不存在: {source}")
    if source.suffix.lower() != ".rtf":
        raise ValueError("WiX v3 的许可证文件必须是 .rtf；使用 $文件名 可自动将文本转换为 RTF")
    return source


def make_xml(config: dict, base: Path, files: list[Path], license_path: Path | None) -> str:
    name = str(config["software name"]).strip()
    version = str(config["software version"]).strip()
    settings = config.get("setting", {})
    add_path = bool(settings.get("add path", False))
    add_desktop = bool(settings.get("add folder", False))
    configured_dir = str(settings.get("normal install path") or "").strip()
    namespace = uuid.uuid5(uuid.NAMESPACE_URL, f"wix-v3:{name}")
    upgrade_code = guid(namespace, "upgrade-code")
    manufacturer = str(config.get("manufacturer") or name)

    dirs = sorted({p.parent.as_posix() for p in files if p.parent.as_posix() != "."})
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
        f'  <Product Id="*" Name={quoteattr(name)} Language="1033" Version={quoteattr(version)} Manufacturer={quoteattr(manufacturer)} UpgradeCode={quoteattr(upgrade_code)}>',
        '    <Package InstallerVersion="200" Compressed="yes" InstallScope="perMachine" />',
        '    <MajorUpgrade DowngradeErrorMessage="A newer version of [ProductName] is already installed." />',
        '    <MediaTemplate EmbedCab="yes" />',
        '    <Property Id="WIXUI_INSTALLDIR" Value="INSTALLFOLDER" />',
    ]
    if configured_dir:
        lines.append(f'    <Property Id="INSTALLFOLDER" Value={quoteattr(str((base / configured_dir).resolve()) if not Path(configured_dir).is_absolute() else configured_dir)} />')
    if add_path:
        lines.append('    <Property Id="ADD_TO_PATH" Value="1" Secure="yes" />')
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
            source = str((base / path).resolve())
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
            '      <Condition>ADD_TO_PATH</Condition>',
            '      <CreateFolder />',
            '      <Environment Id="InstallPathEnvironment" Name="PATH" Value="[INSTALLFOLDER]" Permanent="no" Part="last" Action="set" System="yes" />',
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
    if add_path or add_desktop:
        lines.extend([
            '    <UI>',
            '      <Dialog Id="InstallOptionsDlg" Width="370" Height="270" Title="[ProductName] Setup">',
            '        <Control Id="Title" Type="Text" X="15" Y="6" Width="340" Height="15" Transparent="yes" NoPrefix="yes" Text="Installation options" />',
            '        <Control Id="Description" Type="Text" X="25" Y="35" Width="320" Height="20" Text="Choose the optional tasks to perform:" />',
        ])
        y = 70
        if add_path:
            lines.append(f'        <Control Id="AddPathCheckBox" Type="CheckBox" X="35" Y="{y}" Width="300" Height="18" Property="ADD_TO_PATH" CheckBoxValue="1" Text="Add the installation directory to the system PATH" />')
            y += 25
        if add_desktop:
            lines.append(f'        <Control Id="DesktopCheckBox" Type="CheckBox" X="35" Y="{y}" Width="300" Height="18" Property="ADD_DESKTOP_SHORTCUT" CheckBoxValue="1" Text="Create a desktop shortcut" />')
        lines.extend([
            '        <Control Id="Back" Type="PushButton" X="180" Y="243" Width="56" Height="17" Text="&amp;Back"><Publish Event="NewDialog" Value="InstallDirDlg">1</Publish></Control>',
            '        <Control Id="Next" Type="PushButton" X="236" Y="243" Width="56" Height="17" Default="yes" Text="&amp;Next"><Publish Event="NewDialog" Value="VerifyReadyDlg">1</Publish></Control>',
            '        <Control Id="Cancel" Type="PushButton" X="304" Y="243" Width="56" Height="17" Cancel="yes" Text="Cancel"><Publish Event="SpawnDialog" Value="CancelDlg">1</Publish></Control>',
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
        base = config_path.parent
        files = collect_files(base, config["software file"], config_path, output)
        license_path = prepare_license(config, base, output)
        output.parent.mkdir(parents=True, exist_ok=True)
        output.write_text(make_xml(config, base, files, license_path), encoding="utf-8")
    except (ValueError, OSError) as exc:
        print(f"错误: {exc}", file=sys.stderr)
        return 1
    print(f"已生成: {output}（{len(files)} 个文件）")
    print(f"编译: candle.exe {output.name} && light.exe -ext WixUIExtension {output.with_suffix('.wixobj').name}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
