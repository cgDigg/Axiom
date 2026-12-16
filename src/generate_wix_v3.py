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
from urllib.parse import unquote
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
        "maintenance_title": "维护选项",
        "maintenance_description": "请选择要执行的操作：",
        "more_install": "补充下载 / 补充安装(&M)",
        "more_install_note": "重新选择要安装的可选组件，并下载额外内容",
        "repair_remove": "修复或卸载(&R)",
        "more_title": "补充下载",
        "more_description": "勾选需要补充安装的组件：",
    },
    "en-us": {
        "title": "Installation options",
        "description": "Choose the optional tasks to perform:",
        "desktop": "Create a desktop shortcut",
        "back": "&Back",
        "next": "&Next",
        "cancel": "Cancel",
        "admin": "Administrator privileges are required to install [ProductName].",
        "maintenance_title": "Maintenance options",
        "maintenance_description": "Choose the operation you want to perform:",
        "more_install": "&More Install",
        "more_install_note": "Choose additional optional components to install and download",
        "repair_remove": "&Repair or remove",
        "more_title": "More Install",
        "more_description": "Select the components to install:",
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


# MSI: major <= 255, minor/build <= 65535. Encode one monotonic integer into
# those three fields while retaining ordering for MajorUpgrade.
MSI_DIGITAL_MAX = 256 * 65536 * 65536 - 1


def get_digital_version(config: dict) -> int:
    value = config.get("software digital version", 0)
    if value is None:
        return 0
    if isinstance(value, bool) or not isinstance(value, int):
        raise ValueError("software digital version 必须是大于等于 0 的整数或 null")
    if value < 0 or value > MSI_DIGITAL_MAX:
        raise ValueError(f"software digital version 必须在 0 到 {MSI_DIGITAL_MAX} 之间")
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


def is_comment_key(key: str) -> bool:
    stripped = key.strip()
    return stripped.startswith("//") or stripped.startswith("10-")


def normalize_downloads(value: object, index: int) -> list[tuple[str, str]]:
    """Normalize a download list into (url, install relative path) pairs."""
    if value is None:
        return []
    items = [value] if isinstance(value, dict) else value
    if not isinstance(items, list):
        raise ValueError(f"CA.ChooseInstall[{index}].download 必须是数组或对象")
    result: list[tuple[str, str]] = []
    for position, item in enumerate(items, 1):
        if isinstance(item, str):
            url = item.strip()
            target = ""
        elif isinstance(item, dict):
            url = str(item.get("url") or "").strip()
            target = str(
                item.get("to") or item.get("path") or item.get("file") or item.get("name") or ""
            ).strip()
        else:
            raise ValueError(f"CA.ChooseInstall[{index}].download[{position}] 必须是字符串或对象")
        if not url:
            raise ValueError(f"CA.ChooseInstall[{index}].download[{position}] 缺少 url")
        if not url.lower().startswith(("http://", "https://")):
            raise ValueError(
                f"CA.ChooseInstall[{index}].download[{position}].url 必须是 http/https 地址: {url}"
            )
        if not target:
            target = unquote(url.split("?")[0].rstrip("/").rsplit("/", 1)[-1])
        target = target.replace("/", "\\").strip("\\")
        if not target or Path(target).is_absolute() or ".." in Path(target).parts:
            raise ValueError(
                f"CA.ChooseInstall[{index}].download[{position}] 的保存路径非法: {target}"
            )
        result.append((url, target))
    return result


def get_choices(config: dict) -> list[dict]:
    """Parse CA.ChooseInstall: optional components the user can pick."""
    ca = config.get("CA")
    if ca is None:
        return []
    if not isinstance(ca, dict):
        raise ValueError("CA 必须是对象")
    raw = None
    for key, value in ca.items():
        if key.strip().lower().replace(" ", "") == "chooseinstall":
            raw = value
        elif not is_comment_key(key):
            print(f"警告: 未识别的 CA 配置段: {key}", file=sys.stderr)
    if raw is None:
        return []
    if not isinstance(raw, list):
        raise ValueError("CA.ChooseInstall 必须是数组")
    choices: list[dict] = []
    for index, item in enumerate(raw, 1):
        if not isinstance(item, dict):
            raise ValueError(f"CA.ChooseInstall[{index}] 必须是对象")
        text = str(item.get("text") or "").strip()
        if not text:
            raise ValueError(f"CA.ChooseInstall[{index}].text 不能为空")
        install = item.get("install")
        if install is None:
            install = []
        if not isinstance(install, list):
            raise ValueError(f"CA.ChooseInstall[{index}].install 必须是数组")
        patterns = [entry.strip() for entry in install if isinstance(entry, str) and entry.strip()]
        downloads = normalize_downloads(item.get("download"), index)
        if not patterns and not downloads:
            raise ValueError(
                f"CA.ChooseInstall[{index}]（{text}）的 install 与 download 不能同时为空"
            )
        choices.append({"index": index, "text": text, "install": patterns, "downloads": downloads})
    return choices


def match_pattern(relative_path: str, pattern: str) -> bool:
    """Match a posix relative path against a glob pattern (** spans directories)."""
    target = relative_path.replace("\\", "/").strip("/")
    text = pattern.replace("\\", "/").strip("/")
    parts: list[str] = []
    position = 0
    while position < len(text):
        char = text[position]
        if char == "*":
            if text[position:position + 3] == "**/":
                parts.append("(?:.*/)?")
                position += 3
                continue
            if text[position:position + 2] == "**":
                parts.append(".*")
                position += 2
                continue
            parts.append("[^/]*")
            position += 1
            continue
        if char == "?":
            parts.append("[^/]")
            position += 1
            continue
        parts.append(re.escape(char))
        position += 1
    return re.fullmatch("".join(parts), target, re.IGNORECASE) is not None


DOWNLOAD_BINARY_ID = "WixDownloadScriptBinary"

# Stored in its own .js file next to the .wxs and referenced through Binary +
# JScriptCall: an inline script lands in CustomAction.Target, which ICE03 caps at
# 255 characters.
DOWNLOAD_SCRIPT = """// Generated by generate_wix_v3.py - downloads and removes optional files.
function CreateFolderPath(fso, folder) {
  var pending = [];
  var current = folder;
  while (current && current.length > 0 && !fso.FolderExists(current)) {
    pending.push(current);
    var parent = fso.GetParentFolderName(current);
    if (!parent || parent == current) { break; }
    current = parent;
  }
  for (var i = pending.length - 1; i >= 0; i--) {
    if (!fso.FolderExists(pending[i])) { fso.CreateFolder(pending[i]); }
  }
}

function DownloadFiles() {
  var data = Session.Property("CustomActionData");
  if (!data || data.length == 0) { return 0; }
  var fso = new ActiveXObject("Scripting.FileSystemObject");
  var items = data.split(";");
  for (var i = 0; i < items.length; i++) {
    var pair = items[i].split("|");
    if (pair.length < 2) { continue; }
    var url = pair[0];
    var target = pair[1];
    try {
      var folder = fso.GetParentFolderName(target);
      if (folder && !fso.FolderExists(folder)) { CreateFolderPath(fso, folder); }
      var http = new ActiveXObject("WinHttp.WinHttpRequest.5.1");
      http.open("GET", url, false);
      http.setTimeouts(30000, 30000, 30000, 300000);
      http.send();
      if (http.Status == 200) {
        var stream = new ActiveXObject("ADODB.Stream");
        stream.Type = 1;
        stream.Open();
        stream.Write(http.ResponseBody);
        stream.SaveToFile(target, 2);
        stream.Close();
        Session.Log("Downloaded " + url + " -> " + target);
      } else {
        Session.Log("Download failed " + url + " status " + http.Status);
      }
    } catch (e) {
      Session.Log("Download error " + url + ": " + (e.description || e.message));
    }
  }
  return 0;
}

function CleanupFiles() {
  var data = Session.Property("CustomActionData");
  if (!data || data.length == 0) { return 0; }
  var fso = new ActiveXObject("Scripting.FileSystemObject");
  var items = data.split(";");
  for (var i = 0; i < items.length; i++) {
    var target = items[i];
    if (!target || target.length == 0) { continue; }
    try {
      if (fso.FileExists(target)) { fso.DeleteFile(target, true); }
    } catch (e) {
      Session.Log("Cleanup failed " + target + ": " + (e.description || e.message));
    }
  }
  return 0;
}
"""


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


def bump_display_version(version: str) -> str:
    """Raise the last numeric part of the display version, e.g. 1.2.9 -> 1.2.10."""
    major, minor, build = (int(part) for part in version.split("."))
    return f"{major}.{minor}.{build + 1}"


def apply_update(
    config: dict, path: Path, bump_version: bool, upgrade_code: str | None
) -> dict:
    """Prepare the config for a new release that can upgrade the previous one.

    A working MajorUpgrade needs exactly three things: a higher MSI ProductVersion,
    a different ProductCode, and an unchanged UpgradeCode. Updating the upgrade
    code itself would make Windows Installer treat the package as another product,
    so it is only ever set explicitly (``--upgrade-code``).
    """
    settings = config.setdefault("setting", {})
    guid_config = settings.setdefault("GUID", {})
    info = {
        "display_before": str(config["software version"]).strip(),
        "digital_before": get_digital_version(config),
        "product_before": normalize_guid(guid_config.get("ProductCode"), "GUID.ProductCode"),
        "upgrade_before": normalize_guid(
            guid_config.get("GradeCode", guid_config.get("UpgradeCode")), "GUID.GradeCode"
        ),
    }

    if bump_version:
        if info["product_before"] is None:
            print("警告: 当前没有已发布的 ProductCode，本次按首个版本处理", file=sys.stderr)
        if info["upgrade_before"] is None:
            print(
                "警告: 当前没有升级码。如果旧版本安装包用的是别的升级码，"
                "请用 --upgrade-code 指定旧包的升级码，否则无法升级",
                file=sys.stderr,
            )
        new_digital = info["digital_before"] + 1
        if new_digital > MSI_DIGITAL_MAX:
            raise ValueError(f"software digital version 已达上限 {MSI_DIGITAL_MAX}，无法继续递增")
        display_after = bump_display_version(info["display_before"])
        config["software version"] = display_after
        config["software digital version"] = new_digital
        guid_config["ProductCode"] = str(uuid.uuid4()).upper()
        guid_config["ProductCodeDigitalVersion"] = new_digital
        info["display_after"] = display_after
        info["digital_after"] = new_digital
        info["product_after"] = guid_config["ProductCode"]

    if upgrade_code:
        normalized = normalize_guid(upgrade_code, "--upgrade-code")
        if normalized is None:
            raise ValueError("--upgrade-code 不能为空")
        guid_config["GradeCode"] = normalized
        info["upgrade_after"] = normalized
    else:
        info["upgrade_after"] = info["upgrade_before"]

    path.write_text(json.dumps(config, ensure_ascii=False, indent=4) + "\n", encoding="utf-8")
    return info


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


def collect_files(
    root: Path, patterns: list[str], config_path: Path, output: Path, base: Path
) -> tuple[list[Path], dict[Path, Path]]:
    """Collect files; returned paths are relative to their anchor (= install layout).

    A pattern is resolved against ``root`` (the configured rootpath). Prefixing the
    pattern with ``^`` anchors it at ``base`` (the build.json directory) instead,
    which also places the file at its build.json-relative path in the installer.

    Use ``?^`` for a base-relative pattern that may match no files.

    Returns (sorted install-relative paths, mapping of each path to its source).
    """
    excluded = {config_path.resolve(), output.resolve()}
    found: dict[str, Path] = {}
    sources: dict[Path, Path] = {}
    for pattern in patterns:
        if not isinstance(pattern, str) or not pattern.strip():
            continue
        optional = pattern.startswith("?^")
        if optional:
            pattern = pattern[1:]
        anchor = root
        if pattern.startswith("^"):
            pattern = pattern[1:]
            anchor = base.resolve()
            if not pattern.strip():
                continue
        candidate = Path(pattern)
        absolute_pattern = str(candidate.resolve()) if candidate.is_absolute() else str((anchor / pattern).resolve())
        matches = glob.glob(absolute_pattern, recursive=True)
        if not matches and not optional:
            print(f"警告: 未匹配文件: {pattern}", file=sys.stderr)
        for item in matches:
            path = Path(item).resolve()
            if not path.is_file() or path in excluded:
                continue
            try:
                relative = path.relative_to(anchor)
            except ValueError:
                if anchor == root:
                    raise ValueError(f"software file 不能包含 rootpath 之外的文件: {path}") from None
                raise ValueError(f"software file 不能包含 build.json 所在目录之外的文件: {path}") from None
            found[relative.as_posix().lower()] = relative
            sources[relative] = path
    files = [found[key] for key in sorted(found)]
    if not files:
        raise ValueError("software file 没有匹配到任何文件")
    return files, sources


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


def make_xml(
    config: dict,
    base: Path,
    root: Path,
    files: list[Path],
    sources: dict[Path, Path],
    license_path: Path | None,
    script_path: Path | None,
) -> str:
    name = str(config["software name"]).strip()
    display_version = str(config["software version"]).strip()
    digital_version = get_digital_version(config)
    version = msi_version_from_digital(digital_version)
    settings = config.get("setting", {})
    add_path, path_raw = get_add_path(settings)
    path_value = build_path_value(path_raw)
    add_desktop = bool(settings.get("add folder", False))
    choices = get_choices(config)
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
    component_of: dict[Path, str] = {}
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
            component_of[path] = comp_id
            file_ids[path] = file_id
            source = str(sources.get(path, root / path).resolve())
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

    # Optional components: files claimed by a ChooseInstall entry move from the
    # main feature into that choice's own feature so they are only installed when
    # the user ticks the matching checkbox.
    claimed: set[Path] = set()
    choice_features: list[tuple[str, str, list[str]]] = []
    for choice in choices:
        feature_id = f"ChooseFeature_{choice['index']}"
        matched: list[Path] = []
        for pattern in choice["install"]:
            hits = [path for path in files if match_pattern(path.as_posix(), pattern)]
            if not hits:
                raise ValueError(
                    f"CA.ChooseInstall[{choice['index']}].install 未匹配到任何已添加文件: {pattern}"
                )
            for path in hits:
                if path not in matched:
                    matched.append(path)
        claimed.update(matched)
        choice_features.append((feature_id, choice["text"], [component_of[p] for p in matched]))

    lines.append('    <Feature Id="ProductFeature" Title={0} Level="1">'.format(quoteattr(name)))
    for path in files:
        if path not in claimed:
            lines.append(f'      <ComponentRef Id={quoteattr(component_of[path])} />')
    for cid in extra_components:
        lines.append(f'      <ComponentRef Id={quoteattr(cid)} />')
    lines.append('    </Feature>')

    sequences: list[tuple[str, str, str]] = []
    if any(choice["downloads"] for choice in choices) and script_path is not None:
        lines.append(f'    <Binary Id="{DOWNLOAD_BINARY_ID}" SourceFile={quoteattr(str(script_path.resolve()))} />')
    for choice in choices:
        index = choice["index"]
        feature_id, title, component_refs = choice_features[index - 1]
        property_id = f"CHOOSE_{index}"
        lines.append(f'    <Property Id={quoteattr(property_id)} Secure="yes" />')
        lines.append(f'    <Property Id={quoteattr(f"MORE{property_id}")} Secure="yes" />')
        lines.append(f'    <Feature Id={quoteattr(feature_id)} Title={quoteattr(title)} Level="1">')
        lines.append(f'      <Condition Level="0"><![CDATA[NOT {property_id} AND NOT MORE{property_id}]]></Condition>')
        for cid in component_refs:
            lines.append(f'      <ComponentRef Id={quoteattr(cid)} />')
        lines.append('    </Feature>')
        if not choice["downloads"]:
            continue
        payload = ";".join(f"{url}|[INSTALLFOLDER]\\{target}" for url, target in choice["downloads"])
        targets = ";".join(f"[INSTALLFOLDER]\\{target}" for _, target in choice["downloads"])
        setter = f"CA_Download_{index}_Set"
        action = f"CA_Download_{index}"
        cleanup_setter = f"CA_DownloadCleanup_{index}_Set"
        cleanup_action = f"CA_DownloadCleanup_{index}"
        lines.append(f'    <CustomAction Id={quoteattr(setter)} Property={quoteattr(action)} Value={quoteattr(payload)} Execute="immediate" />')
        lines.append(f'    <CustomAction Id={quoteattr(action)} BinaryKey="{DOWNLOAD_BINARY_ID}" JScriptCall="DownloadFiles" Execute="deferred" Impersonate="no" Return="ignore" />')
        lines.append(f'    <CustomAction Id={quoteattr(cleanup_setter)} Property={quoteattr(cleanup_action)} Value={quoteattr(targets)} Execute="immediate" />')
        lines.append(f'    <CustomAction Id={quoteattr(cleanup_action)} BinaryKey="{DOWNLOAD_BINARY_ID}" JScriptCall="CleanupFiles" Execute="deferred" Impersonate="no" Return="ignore" />')
        install_condition = f'({property_id} OR MORE{property_id}) AND (NOT REMOVE~="ALL")'
        sequences.append((setter, "InstallFiles", install_condition))
        sequences.append((action, setter, install_condition))
        sequences.append((cleanup_setter, "InstallInitialize", 'REMOVE~="ALL"'))
        sequences.append((cleanup_action, cleanup_setter, 'REMOVE~="ALL"'))
    if license_path:
        lines.append(f'    <WixVariable Id="WixUILicenseRtf" Value={quoteattr(str(license_path.resolve()))} />')
        lines.append('    <UIRef Id="WixUI_InstallDir" />')
    else:
        lines.append('    <UIRef Id="WixUI_InstallDir" />')
    # The MSI CheckBox table is keyed by property, so a property can only own one
    # CheckBox control per MSI. The maintenance dialog therefore uses its own
    # MORECHOOSE_n properties instead of reusing CHOOSE_n.
    option_controls: list[tuple[str, str, str]] = []
    maintenance_controls: list[tuple[str, str, str]] = []
    if add_desktop:
        option_controls.append(("DesktopCheckBox", "ADD_DESKTOP_SHORTCUT", ui_text["desktop"]))
    for choice in choices:
        index = choice["index"]
        option_controls.append((f"ChooseCheckBox_{index}", f"CHOOSE_{index}", choice["text"]))
        maintenance_controls.append(
            (f"MoreChooseCheckBox_{index}", f"MORECHOOSE_{index}", choice["text"])
        )

    def dialog_metrics(count: int) -> tuple[int, int]:
        content_bottom = 70 + 25 * (count - 1) + 18
        button_y = max(243, content_bottom + 20)
        return button_y, max(270, button_y + 27)

    def emit_checkboxes(indent: str, controls: list[tuple[str, str, str]]) -> None:
        y = 70
        for control_id, property_id, text in controls:
            lines.append(
                f'{indent}<Control Id={quoteattr(control_id)} Type="CheckBox" X="35" Y="{y}" '
                f'Width="300" Height="18" Property={quoteattr(property_id)} CheckBoxValue="1" '
                f'Text={quoteattr(text)} />'
            )
            y += 25

    if option_controls or choices:
        lines.append('    <UI>')
    if option_controls:
        button_y, height = dialog_metrics(len(option_controls))
        lines.extend([
            f'      <Dialog Id="InstallOptionsDlg" Width="370" Height="{height}" Title={quoteattr("[ProductName] Setup")}>',
            f'        <Control Id="Title" Type="Text" X="15" Y="6" Width="340" Height="15" Transparent="yes" NoPrefix="yes" Text={quoteattr(ui_text["title"])} />',
            f'        <Control Id="Description" Type="Text" X="25" Y="35" Width="320" Height="20" Text={quoteattr(ui_text["description"])} />',
        ])
        emit_checkboxes("        ", option_controls)
        lines.extend([
            f'        <Control Id="Back" Type="PushButton" X="180" Y="{button_y}" Width="56" Height="17" Text={quoteattr(ui_text["back"])}><Publish Event="NewDialog" Value="InstallDirDlg">1</Publish></Control>',
            f'        <Control Id="Next" Type="PushButton" X="236" Y="{button_y}" Width="56" Height="17" Default="yes" Text={quoteattr(ui_text["next"])}><Publish Event="NewDialog" Value="VerifyReadyDlg">1</Publish></Control>',
            f'        <Control Id="Cancel" Type="PushButton" X="304" Y="{button_y}" Width="56" Height="17" Cancel="yes" Text={quoteattr(ui_text["cancel"])}><Publish Event="SpawnDialog" Value="CancelDlg">1</Publish></Control>',
            '      </Dialog>',
            '      <Publish Dialog="InstallDirDlg" Control="Next" Event="NewDialog" Value="InstallOptionsDlg" Order="4">WIXUI_INSTALLDIR_VALID = 1</Publish>',
            '      <Publish Dialog="VerifyReadyDlg" Control="Back" Event="NewDialog" Value="InstallOptionsDlg" Order="4">NOT Installed</Publish>',
        ])
    if choices:
        # Maintenance mode: MaintenanceWelcomeDlg normally jumps straight to
        # MaintenanceTypeDlg; hijack it so an extra "More Install" entry shows up.
        button_y, height = dialog_metrics(len(choices))
        lines.extend([
            f'      <Dialog Id="MoreInstallDlg" Width="370" Height="270" Title={quoteattr("[ProductName] Setup")}>',
            f'        <Control Id="Title" Type="Text" X="15" Y="6" Width="340" Height="15" Transparent="yes" NoPrefix="yes" Text={quoteattr(ui_text["maintenance_title"])} />',
            f'        <Control Id="Description" Type="Text" X="25" Y="35" Width="320" Height="20" Text={quoteattr(ui_text["maintenance_description"])} />',
            f'        <Control Id="MoreInstallButton" Type="PushButton" X="35" Y="70" Width="300" Height="17" Text={quoteattr(ui_text["more_install"])}><Publish Event="NewDialog" Value="MoreInstallOptionsDlg">1</Publish></Control>',
            f'        <Control Id="MoreInstallNote" Type="Text" X="35" Y="92" Width="300" Height="20" Text={quoteattr(ui_text["more_install_note"])} />',
            f'        <Control Id="MaintainButton" Type="PushButton" X="35" Y="125" Width="300" Height="17" Text={quoteattr(ui_text["repair_remove"])}><Publish Event="NewDialog" Value="MaintenanceTypeDlg">1</Publish></Control>',
            f'        <Control Id="Back" Type="PushButton" X="180" Y="243" Width="56" Height="17" Text={quoteattr(ui_text["back"])}><Publish Event="NewDialog" Value="MaintenanceWelcomeDlg">1</Publish></Control>',
            f'        <Control Id="Cancel" Type="PushButton" X="304" Y="243" Width="56" Height="17" Cancel="yes" Text={quoteattr(ui_text["cancel"])}><Publish Event="SpawnDialog" Value="CancelDlg">1</Publish></Control>',
            '      </Dialog>',
            '      <Publish Dialog="MaintenanceWelcomeDlg" Control="Next" Event="NewDialog" Value="MoreInstallDlg" Order="2">1</Publish>',
            f'      <Dialog Id="MoreInstallOptionsDlg" Width="370" Height="{height}" Title={quoteattr("[ProductName] Setup")}>',
            f'        <Control Id="Title" Type="Text" X="15" Y="6" Width="340" Height="15" Transparent="yes" NoPrefix="yes" Text={quoteattr(ui_text["more_title"])} />',
            f'        <Control Id="Description" Type="Text" X="25" Y="35" Width="320" Height="20" Text={quoteattr(ui_text["more_description"])} />',
        ])
        emit_checkboxes("        ", maintenance_controls)
        order = 1
        next_publishes: list[str] = []
        for choice in choices:
            index = choice["index"]
            next_publishes.append(
                f'          <Publish Event="AddLocal" Value={quoteattr(f"ChooseFeature_{index}")} '
                f'Order="{order}">MORECHOOSE_{index}</Publish>'
            )
            order += 1
        next_publishes.append(
            f'          <Publish Event="[WixUI_InstallMode]" Value="Change" Order="{order}">1</Publish>'
        )
        order += 1
        next_publishes.append(f'          <Publish Event="NewDialog" Value="VerifyReadyDlg" Order="{order}">1</Publish>')
        lines.append(f'        <Control Id="Next" Type="PushButton" X="236" Y="{button_y}" Width="56" Height="17" Default="yes" Text={quoteattr(ui_text["next"])}>')
        lines.extend(next_publishes)
        lines.append('        </Control>')
        lines.extend([
            f'        <Control Id="Back" Type="PushButton" X="180" Y="{button_y}" Width="56" Height="17" Text={quoteattr(ui_text["back"])}><Publish Event="NewDialog" Value="MoreInstallDlg">1</Publish></Control>',
            f'        <Control Id="Cancel" Type="PushButton" X="304" Y="{button_y}" Width="56" Height="17" Cancel="yes" Text={quoteattr(ui_text["cancel"])}><Publish Event="SpawnDialog" Value="CancelDlg">1</Publish></Control>',
            '      </Dialog>',
            '      <Publish Dialog="VerifyReadyDlg" Control="Back" Event="NewDialog" Value="MoreInstallOptionsDlg" Order="5">Installed AND WixUI_InstallMode = "Change"</Publish>',
        ])
    if option_controls or choices:
        lines.append('    </UI>')
    if sequences:
        lines.append('    <InstallExecuteSequence>')
        for action, after, condition in sequences:
            lines.append(f'      <Custom Action={quoteattr(action)} After={quoteattr(after)}>{condition}</Custom>')
        lines.append('    </InstallExecuteSequence>')
    lines.extend(['  </Product>', '</Wix>', ''])
    return "\n".join(lines)


def main() -> int:
    parser = argparse.ArgumentParser(description="从 build.json 生成 WiX Toolset v3 源代码")
    parser.add_argument("config", nargs="?", default="build.json", help="模板路径（默认 build.json）")
    parser.add_argument("-o", "--output", default="installer.wxs", help="输出 .wxs 路径")
    parser.add_argument(
        "-u",
        "--update",
        action="store_true",
        help="生成新版本：递增 software version 与 software digital version，并轮换 ProductCode，"
        "升级码保持不变，使新安装包可以覆盖升级已装的旧版本",
    )
    parser.add_argument(
        "--upgrade-code",
        default=None,
        metavar="GUID",
        help="显式指定升级码（GUID.GradeCode / UpgradeCode）；仅在接管已有产品线时使用，"
        "同一产品线的所有版本必须一致",
    )
    args = parser.parse_args()
    config_path = Path(args.config).resolve()
    output = Path(args.output).resolve()
    try:
        config = load_config(config_path)
        update_info = None
        if args.update or args.upgrade_code:
            update_info = apply_update(config, config_path, args.update, args.upgrade_code)
        product_code, upgrade_code, guids_changed = ensure_product_guids(config, config_path)
        base = config_path.parent
        rootpath, patterns = normalize_file_spec(config)
        root = resolve_root(base, rootpath)
        files, sources = collect_files(root, patterns, config_path, output, base)
        validate_dependencies(config, files)
        license_path = prepare_license(config, base, output)
        culture, language_id, codepage = get_language(config)
        add_path_enabled, path_raw = get_add_path(config.get("setting", {}))
        path_value = build_path_value(path_raw)
        output.parent.mkdir(parents=True, exist_ok=True)
        script_path = None
        if any(choice["downloads"] for choice in get_choices(config)):
            script_path = output.with_name(output.stem + ".download.js")
            script_path.write_text(DOWNLOAD_SCRIPT, encoding="utf-8")
        output.write_text(
            make_xml(config, base, root, files, sources, license_path, script_path), encoding="utf-8"
        )
    except (ValueError, OSError) as exc:
        print(f"错误: {exc}", file=sys.stderr)
        return 1
    print(f"已生成: {output}（{len(files)} 个文件）")
    if update_info is not None:
        if args.update:
            before_display = update_info["display_before"]
            before_digital = update_info["digital_before"]
            after_display = update_info["display_after"]
            after_digital = update_info["digital_after"]
            print(
                f"版本已提升: {before_display} → {after_display}，"
                f"数字版本 {before_digital} → {after_digital}"
                f"（MSI {msi_version_from_digital(before_digital)} → "
                f"{msi_version_from_digital(after_digital)}）"
            )
            product_before = update_info["product_before"] or "（无）"
            print(f"ProductCode 已轮换: {product_before} → {update_info['product_after']}")
            if not args.upgrade_code:
                # upgrade_code is the value after ensure_product_guids() has run,
                # so a first build prints the newly generated code instead of None.
                print(f"升级码保持不变: {upgrade_code}")
        if args.upgrade_code:
            print(
                f"升级码已设置: {update_info['upgrade_before'] or '（无）'} → "
                f"{update_info['upgrade_after']}（同一产品线所有版本必须一致）"
            )
    print(f"搜索根目录: {root}（安装布局相对该目录）")
    if add_path_enabled:
        print(f"写入系统 PATH: {path_value}")
    choice_count = len(get_choices(config))
    if choice_count:
        print(f"可选组件: {choice_count} 项（安装界面可勾选，重新运行安装包时会出现“补充下载”入口）")
    if script_path is not None:
        print(f"下载脚本: {script_path}（编译时需与 .wxs 放在一起）")
        for choice in get_choices(config):
            if choice["downloads"]:
                print(f"  [{choice['index']}] {choice['text']}: " + ", ".join(url for url, _ in choice["downloads"]))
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
