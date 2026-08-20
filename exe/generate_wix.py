"""Generate deterministic WiX Toolset v3 sources from exe/build.json."""
from __future__ import annotations

import argparse
import glob
import hashlib
import json
import re
import sys
import uuid
from dataclasses import dataclass
from pathlib import Path
from xml.etree import ElementTree as ET


WIX_NS = "http://schemas.microsoft.com/wix/2006/wi"
ET.register_namespace("", WIX_NS)


class ConfigError(ValueError):
    pass


@dataclass(frozen=True)
class InputFile:
    source: Path
    relative: Path


def wix(tag: str) -> str:
    return f"{{{WIX_NS}}}{tag}"


def stable_id(prefix: str, value: str, limit: int = 72) -> str:
    readable = re.sub(r"[^A-Za-z0-9_.]", "_", value)
    if not readable or not readable[0].isalpha(): readable = "X_" + readable
    digest = hashlib.sha1(value.encode("utf-8")).hexdigest()[:12]
    return f"{prefix}_{readable[:max(1, limit - len(prefix) - 14)]}_{digest}"


def stable_guid(kind: str, value: str) -> str:
    return str(uuid.uuid5(uuid.NAMESPACE_URL, f"mclang-wix/{kind}/{value}")).upper()


def load_config(path: Path) -> dict:
    try:
        data = json.loads(path.read_text(encoding="utf-8"))
    except (OSError, json.JSONDecodeError) as exc:
        raise ConfigError(f"无法读取配置 {path}: {exc}") from exc
    required = {"msi-name", "version", "file-path", "type", "setting"}
    missing = sorted(required - data.keys())
    if missing: raise ConfigError("缺少配置字段：" + ", ".join(missing))
    if not re.fullmatch(r"\d+\.\d+\.\d+", str(data["version"])):
        raise ConfigError("version 必须是 MSI 三段数字版本，例如 1.0.0")
    if not isinstance(data["type"].get("exe"), list): raise ConfigError("type.exe 必须是数组")
    return data


def static_glob_root(pattern: str, project_root: Path) -> Path:
    parts = Path(pattern).parts
    clean = []
    for part in parts:
        if any(char in part for char in "*?["): break
        clean.append(part)
    return (project_root.joinpath(*clean) if clean else project_root).resolve()


def collect_files(pattern: str, project_root: Path, generated: set[Path]) -> tuple[Path, list[InputFile]]:
    absolute_pattern = str((project_root / pattern).resolve())
    root = static_glob_root(pattern, project_root)
    candidates: set[Path] = set()
    for match in glob.glob(absolute_pattern, recursive=True):
        path = Path(match)
        if path.is_file(): candidates.add(path.resolve())
        elif path.is_dir(): candidates.update(item.resolve() for item in path.rglob("*") if item.is_file())
    candidates.difference_update(item.resolve() for item in generated)
    if not candidates: raise ConfigError(f"file-path 没有匹配到文件：{pattern}")
    files = []
    for source in sorted(candidates, key=lambda item: str(item).lower()):
        try: relative = source.relative_to(root)
        except ValueError as exc: raise ConfigError(f"文件位于打包根目录之外：{source}") from exc
        files.append(InputFile(source, relative))
    return root, files


def add_directory_tree(parent: ET.Element, files: list[InputFile], component_ids: list[str]) -> None:
    directories: dict[tuple[str, ...], ET.Element] = {(): parent}
    for item in files:
        parts = item.relative.parts
        current: tuple[str, ...] = ()
        for directory_name in parts[:-1]:
            next_path = current + (directory_name,)
            if next_path not in directories:
                directories[next_path] = ET.SubElement(
                    directories[current], wix("Directory"),
                    {"Id": stable_id("Dir", "/".join(next_path)), "Name": directory_name},
                )
            current = next_path
        relative_key = item.relative.as_posix()
        component_id = stable_id("Cmp", relative_key)
        component = ET.SubElement(
            directories[current], wix("Component"),
            {"Id": component_id, "Guid": stable_guid("component", relative_key), "Win64": "yes"},
        )
        ET.SubElement(component, wix("File"), {
            "Id": stable_id("Fil", relative_key), "Source": str(item.source),
            "Name": item.relative.name, "KeyPath": "yes",
        })
        component_ids.append(component_id)


def add_path_component(install_dir: ET.Element, product_name: str, component_ids: list[str]) -> None:
    component_id = "PathEnvironmentComponent"
    component = ET.SubElement(install_dir, wix("Component"), {
        "Id": component_id, "Guid": stable_guid("path", product_name),
        "Win64": "yes",
    })
    ET.SubElement(component, wix("Condition")).text = 'ADD_TO_PATH = "1"'
    ET.SubElement(component, wix("Environment"), {
        "Id": "InstallFolderPath", "Name": "PATH", "Value": "[INSTALLFOLDER]",
        "Action": "set", "Part": "last", "System": "yes",
    })
    ET.SubElement(component, wix("RegistryValue"), {
        "Root": "HKLM", "Key": f"Software\\{product_name}", "Name": "PathInstalled",
        "Type": "integer", "Value": "1", "KeyPath": "yes",
    })
    component_ids.append(component_id)


def add_options_ui(package: ET.Element, ask_path: bool) -> None:
    if not ask_path: return
    ET.SubElement(package, wix("Property"), {"Id": "ADD_TO_PATH", "Value": "1"})
    ui = ET.SubElement(package, wix("UI"), {"Id": "InstallerUI"})
    ET.SubElement(ui, wix("UIRef"), {"Id": "WixUI_InstallDir"})
    dialog = ET.SubElement(ui, wix("Dialog"), {
        "Id": "InstallOptionsDlg", "Width": "370", "Height": "270", "Title": "[ProductName] Setup",
    })
    ET.SubElement(dialog, wix("Control"), {
        "Id": "Title", "Type": "Text", "X": "15", "Y": "15", "Width": "340", "Height": "20",
        "Transparent": "yes", "NoPrefix": "yes", "Text": "Installation options",
    })
    ET.SubElement(dialog, wix("Control"), {
        "Id": "AddPath", "Type": "CheckBox", "X": "25", "Y": "65", "Width": "320", "Height": "18",
        "Property": "ADD_TO_PATH", "CheckBoxValue": "1", "Text": "Add [INSTALLFOLDER] to the system PATH",
    })
    back = ET.SubElement(dialog, wix("Control"), {
        "Id": "Back", "Type": "PushButton", "X": "180", "Y": "243", "Width": "56", "Height": "17", "Text": "Back",
    })
    ET.SubElement(back, wix("Publish"), {"Event": "NewDialog", "Value": "InstallDirDlg"}).text = "1"
    next_button = ET.SubElement(dialog, wix("Control"), {
        "Id": "Next", "Type": "PushButton", "X": "236", "Y": "243", "Width": "56", "Height": "17",
        "Default": "yes", "Text": "Next",
    })
    ET.SubElement(next_button, wix("Publish"), {"Event": "NewDialog", "Value": "VerifyReadyDlg"}).text = "1"
    cancel = ET.SubElement(dialog, wix("Control"), {
        "Id": "Cancel", "Type": "PushButton", "X": "304", "Y": "243", "Width": "56", "Height": "17",
        "Cancel": "yes", "Text": "Cancel",
    })
    ET.SubElement(cancel, wix("Publish"), {"Event": "SpawnDialog", "Value": "CancelDlg"}).text = "1"
    ET.SubElement(ui, wix("Publish"), {
        "Dialog": "InstallDirDlg", "Control": "Next", "Event": "NewDialog",
        "Value": "InstallOptionsDlg",
    }).text = "NOT Installed"


def generate(config: dict, config_path: Path, wxs_path: Path) -> list[str]:
    project_root = config_path.parent.parent.resolve()
    generated = {wxs_path}
    _, files = collect_files(str(config["file-path"]), project_root, generated)
    warnings = []
    available_exes = {item.source.stem.lower() for item in files if item.source.suffix.lower() == ".exe"}
    for expected in config["type"]["exe"]:
        if str(expected).lower() not in available_exes:
            warnings.append(f"配置的可执行文件未找到：{expected}.exe")

    name = str(config["msi-name"])
    root = ET.Element(wix("Wix"))
    product = ET.SubElement(root, wix("Product"), {
        "Id": "*", "Name": name, "Manufacturer": name,
        "Version": str(config["version"]), "Language": "1033",
        "UpgradeCode": stable_guid("upgrade", name.lower()),
    })
    ET.SubElement(product, wix("Package"), {
        "InstallerVersion": "500", "Compressed": "yes",
        "InstallScope": "perMachine", "Platform": "x64",
    })
    ET.SubElement(product, wix("MajorUpgrade"), {
        "DowngradeErrorMessage": "A newer version of [ProductName] is already installed.",
    })
    ET.SubElement(product, wix("MediaTemplate"), {"EmbedCab": "yes"})
    target = ET.SubElement(product, wix("Directory"), {"Id": "TARGETDIR", "Name": "SourceDir"})
    program_files = ET.SubElement(target, wix("Directory"), {"Id": "ProgramFiles64Folder"})
    install_dir = ET.SubElement(program_files, wix("Directory"), {"Id": "INSTALLFOLDER", "Name": name})
    component_ids: list[str] = []
    add_directory_tree(install_dir, files, component_ids)
    ask_path = bool(config["setting"].get("ask-add-path"))
    if ask_path: add_path_component(install_dir, name, component_ids)
    feature = ET.SubElement(product, wix("Feature"), {
        "Id": "MainFeature", "Title": name, "Level": "1", "Absent": "disallow",
    })
    for component_id in component_ids:
        ET.SubElement(feature, wix("ComponentRef"), {"Id": component_id})
    ET.SubElement(product, wix("Property"), {"Id": "WIXUI_INSTALLDIR", "Value": "INSTALLFOLDER"})
    if ask_path:
        add_options_ui(product, True)
    else:
        ET.SubElement(product, wix("UIRef"), {"Id": "WixUI_InstallDir"})
    ET.indent(root, space="  ")
    wxs_path.parent.mkdir(parents=True, exist_ok=True)
    ET.ElementTree(root).write(wxs_path, encoding="utf-8", xml_declaration=True)

    return warnings


def main() -> int:
    parser = argparse.ArgumentParser(description="Generate WiX Toolset v3 sources from build.json")
    parser.add_argument("config", nargs="?", type=Path, default=Path(__file__).with_name("build.json"))
    parser.add_argument("-o", "--output", type=Path, default=Path(__file__).with_name("installer") / "Product.wxs")
    args = parser.parse_args()
    config_path, wxs_path = args.config.resolve(), args.output.resolve()
    try:
        warnings = generate(load_config(config_path), config_path, wxs_path)
    except ConfigError as exc:
        print(f"错误: {exc}", file=sys.stderr)
        return 1
    for warning in warnings: print(f"警告: {warning}", file=sys.stderr)
    print(f"已生成 {wxs_path}")
    print(f'编译命令: candle.exe -nologo -arch x64 -ext WixUIExtension -out "{wxs_path.with_suffix(".wixobj")}" "{wxs_path}"')
    print(f'链接命令: light.exe -nologo -ext WixUIExtension -out "{wxs_path.with_name("lang.msi")}" "{wxs_path.with_suffix(".wixobj")}"')
    return 0


if __name__ == "__main__": raise SystemExit(main())
