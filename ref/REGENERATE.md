# 重新生成字库（v7）
cd /path/to/bdfconv   # 需自行准备 u8g2 的 bdfconv 与 unifont.bdf
./bdfconv -v bdf/unifont.bdf -b 0 -f 1 -M font/forge_cn.map -d bdf/7x13.bdf -n u8g2_font_xifont_local -o font/u8g2_font_xifont_local.c
然后把 .c 里的数组放进 sketch 旁的 u8g2_font_xifont_local.h（保留 #ifndef 头尾）。
v7：32-128 + 28 汉字（见 chars.txt），2312 B。
