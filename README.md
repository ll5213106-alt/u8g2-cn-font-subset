# u8g2 OLED 中文子集字库生成器

从 UTF-8 源文件或直接输入的文字中收集 CJK 统一表意文字，调用本地 `bdfconv` 生成可用于 U8g2 的 `.h` 字库。汉字按首次出现的顺序去重。文件模式扫描全文，注释也参与收集。终端会列出汉字预览、字数、ASCII 范围、数组字节数及输出路径。

## 安装与运行

需要 Python 3 和项目自带的 `bin/bdfconv`、`bin/bdf/unifont.bdf`、`bin/bdf/7x13.bdf`。无需安装 Python 第三方依赖。随附的 `bin/bdfconv` 是 Linux x86-64 可执行文件。若执行权限未保留，可以在本地运行 `chmod +x bin/bdfconv`。

在项目目录中运行：

```bash
python3 gen_cn_font.py --text '肖邦、贝多芬、李斯特' --out-dir out/from_text
python3 gen_cn_font.py --input ref/oled_mp3_player_v7.ino --out-dir out/from_ino
python3 gen_cn_font.py --text '播放' --no-ascii --font-name u8g2_font_play --out-dir out/play
```

默认输出到 `out/`，文件主名和数组名默认为 `u8g2_font_xifont_local`。成功生成时会替换输出目录内同名的 `.h` 和 `.map` 文件。默认取含端点的 32–128 范围，共 97 个码点，与 v7 一致。传入 `--no-ascii` 后只保留收集到的汉字。源文件须以 UTF-8 保存，允许 BOM。Unifont 缺字时，程序会列出缺字及码点并以非零状态退出。u8g2 字库可编码 U+FFFF 以内的码点。

将生成的头文件放到 Arduino 草图目录，在草图中使用对应数组名：

```cpp
#include <U8g2lib.h>
#include "u8g2_font_xifont_local.h"

// 在绘制文字前调用，u8g2 为草图中的显示对象。
u8g2.setFont(u8g2_font_xifont_local);
u8g2.drawUTF8(0, 16, "肖邦");
```

## 与 v7 对照

按 [ACCEPTANCE.md](ACCEPTANCE.md) 中的命令从 `ref/chars.txt` 提取 28 个汉字并生成字库。数组大小为 **2312 字节**，与参考头文件声明一致，数组定义也完全一致。参考头文件开头注释写了「26 汉字」，本地 `bdfconv` 日志确认实际为 28 个汉字和 97 个 ASCII 字形。

扫描完整的 `ref/oled_mp3_player_v7.ino` 得到 **220 个汉字、9790 字节**。相比 v7 的手选字表，全文扫描多收集 192 个汉字，其中包括「简」「易」「验」「证」等注释用字。

课程板 OLED 未在硬件上实测。
