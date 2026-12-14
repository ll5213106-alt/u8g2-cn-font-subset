# 验收记录

## 运行与复现

在项目根目录运行。依赖为 Python 3 和项目自带的 `bin/bdfconv` 及两份 BDF 字体。

```bash
python3 gen_cn_font.py --help
python3 gen_cn_font.py \
  --text "$(python3 -c "from pathlib import Path; print(Path('ref/chars.txt').read_text(encoding='utf-8').split('32-128,', 1)[0])")" \
  --out-dir out/from_chars
python3 gen_cn_font.py \
  --input ref/oled_mp3_player_v7.ino \
  --out-dir out/from_ino
```

两次生成均保留 `.h` 和 `.map`。终端的字节数来自 `bdfconv` 生成的数组声明。

## 对照结果

| 输入 | 汉字数 | ASCII 范围 | 数组字节数 | 与 v7 比较 |
| --- | ---: | --- | ---: | --- |
| `ref/chars.txt` 去掉末尾说明后作为文字输入 | 28 | 32–128 | 2312 | 字符集合、数组定义与 v7 完全一致 |
| `ref/oled_mp3_player_v7.ino` 全文 | 220 | 32–128 | 9790 | 多 192 个汉字、多 7478 字节 |

- 文字模式产物在 [out/from_chars](out/from_chars/)，源码模式产物在 [out/from_ino](out/from_ino/)。
- 源码模式包含 v7 的全部 28 个汉字，并从全文收集了「简」「易」「验」「证」等注释用字。注释词汇也进入字库，因此数组更大。
- 参考头文件的注释记为「26 汉字」。直接用 `ref/forge_cn.map` 重生成时，`bdfconv` 报告 97 个 ASCII 字形、28 个汉字和 2312 字节。
- 补充检查通过：关闭 ASCII、重复汉字去重、纯 ASCII 输入、跨目录调用、非 UTF-8 文件报错、缺字报错、转换器返回失败时的中文提示及 `ref/` 文件校验。

## 未完成项

- 课程板 OLED 未在硬件上实测。
