#!/usr/bin/env python3
"""从 UTF-8 源文件或文字生成 u8g2 中文子集字库。"""

import argparse
import re
import subprocess
import sys
import tempfile
import unicodedata
from pathlib import Path

ROOT = Path(__file__).resolve().parent
BIN = ROOT / "bin"
FONT = BIN / "bdf" / "unifont.bdf"
PREVIEW_FONT = BIN / "bdf" / "7x13.bdf"
DEFAULT_NAME = "u8g2_font_xifont_local"
# Unicode Unified_Ideograph 属性也包含这 12 个兼容区字符。
UNIFIED_COMPAT = "﨎﨏﨑﨓﨔﨟﨡﨣﨤﨧﨨﨩"


def collect_han(text):
    return list(dict.fromkeys(
        char for char in text
        if unicodedata.name(char, "").startswith("CJK UNIFIED IDEOGRAPH-")
        or char in UNIFIED_COMPAT
    ))


def read_input(args):
    if args.input is None:
        return args.text
    try:
        return args.input.read_text(encoding="utf-8-sig")
    except UnicodeDecodeError as error:
        raise ValueError(
            f"源文件「{args.input}」无法按 UTF-8 解码，请转存为 UTF-8 后重试。"
        ) from error


def check_glyphs(han, include_ascii):
    with FONT.open("rb") as bdf:
        available = {int(line.split()[1]) for line in bdf if line.startswith(b"ENCODING ")}
    missing = [f"{char} (U+{ord(char):04X})" for char in han if ord(char) not in available]
    if include_ascii:
        missing.extend(f"U+{code:04X}" for code in range(32, 129) if code not in available)
    if missing:
        raise ValueError(f"字体 {FONT.name} 缺少字形：{'、'.join(missing)}。")
    supplementary = [f"{char} (U+{ord(char):X})" for char in han if ord(char) > 0xFFFF]
    if supplementary:
        raise ValueError(f"u8g2 字库仅支持 16 位码点，无法生成：{'、'.join(supplementary)}。")


def generate(han, include_ascii, name, out_dir):
    check_glyphs(han, include_ascii)
    map_path = out_dir / f"{name}.map"
    header_path = out_dir / f"{name}.h"
    ref_dir = ROOT / "ref"
    if any(ref_dir in path.resolve().parents for path in (map_path, header_path)):
        raise ValueError("请将输出目录设在 ref/ 之外，参考文件只读。")
    out_dir.mkdir(parents=True, exist_ok=True)
    codepoints = [f"${ord(char):04X}" for char in han]
    map_parts = (["32-128"] if include_ascii else []) + codepoints

    # bdfconv 还会在工作目录生成 bdf.tga，和中间 C 文件一起清理。
    with tempfile.TemporaryDirectory(prefix=".bdfconv-", dir=out_dir) as temp:
        work = Path(temp)
        work_map = work / map_path.name
        work_map.write_text(",\n".join(map_parts) + "\n", encoding="ascii")
        source = work / "font.c"
        command = [
            str(BIN / "bdfconv"), "-v", str(FONT), "-b", "0", "-f", "1",
            "-M", work_map.name, "-d", str(PREVIEW_FONT), "-n", name, "-o", source.name,
        ]
        try:
            result = subprocess.run(
                command, cwd=work, capture_output=True, encoding="utf-8", errors="replace"
            )
        except OSError as error:
            raise ValueError(f"无法启动本地 bdfconv：{error}") from error
        if result.returncode or not source.is_file():
            detail = (result.stderr.strip() or result.stdout.strip()).splitlines()[-4:]
            raise ValueError(f"bdfconv 生成失败（退出码 {result.returncode}）。\n" + "\n".join(detail))

        generated = source.read_text(encoding="utf-8").rstrip()
        array = re.search(rf"^const uint8_t {name}\[(\d+)\]", generated, re.MULTILINE)
        if not array:
            raise ValueError("bdfconv 输出中找不到预期的字库数组。")
        count = re.search(r"Glyphs:\s+(\d+)/", generated)
        if not count or int(count[1]) != len(han) + (97 if include_ascii else 0):
            raise ValueError("bdfconv 输出的字形数量与请求不符。")

        guard = f"{name.upper()}_H"
        header = (
            f"#ifndef {guard}\n#define {guard}\n\n"
            f"#include <U8g2lib.h>\n\n{generated}\n\n#endif  // {guard}\n"
        )
        work_header = work / header_path.name
        work_header.write_text(header, encoding="utf-8")
        work_map.replace(map_path)
        work_header.replace(header_path)

    return int(array[1]), header_path, map_path


def main():
    parser = argparse.ArgumentParser(
        description="从 UTF-8 源文件或文字生成 u8g2 OLED 中文子集字库。"
    )
    inputs = parser.add_mutually_exclusive_group(required=True)
    inputs.add_argument("--input", type=Path, help="UTF-8 源文件路径")
    inputs.add_argument("--text", help="直接输入需要收集汉字的文字")
    parser.add_argument("--no-ascii", action="store_true", help="关闭默认的 ASCII 范围 32–128")
    parser.add_argument("--font-name", default=DEFAULT_NAME, help="生成的数组名和文件主名")
    parser.add_argument("--out-dir", type=Path, default=Path("out"), help="输出目录，默认为 out")
    args = parser.parse_args()

    try:
        if not re.fullmatch(r"[A-Za-z][A-Za-z0-9_]*", args.font_name):
            raise ValueError("字库名须以英文字母开头，且仅包含英文字母、数字和下划线。")
        han = collect_han(read_input(args))
        include_ascii = not args.no_ascii
        if not han and not include_ascii:
            raise ValueError("未收集到汉字，且已关闭 ASCII，没有可生成的字形。")
        size, header, map_path = generate(han, include_ascii, args.font_name, args.out_dir.resolve())
    except (OSError, ValueError) as error:
        print(f"错误：{error}", file=sys.stderr)
        return 1

    print(f"汉字预览：{''.join(han) or '（无）'}")
    print(f"汉字字数：{len(han)}")
    print(f"ASCII：{'包含（32–128）' if include_ascii else '关闭'}")
    print(f"数组字节数：{size}")
    print(f"字库头文件：{header}")
    print(f"字形映射：{map_path}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
