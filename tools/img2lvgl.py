# Convert an image to an LVGL 9 RGB565 C array, composited over black.
# usage: python tools/img2lvgl.py <input> <output.c> <symbol> <width> <height>
# e.g.   python tools/img2lvgl.py assets/splash.png src/Images/splash_image.c splash_image 466 466
# Needs Pillow (pip install pillow). Images not already WxH are scaled to fill and center-cropped.
import sys
from PIL import Image
src, out, name, W, H = sys.argv[1], sys.argv[2], sys.argv[3], int(sys.argv[4]), int(sys.argv[5])
im = Image.open(src).convert('RGBA')
if im.size != (W, H):
    s = max(W / im.width, H / im.height)
    im = im.resize((round(im.width * s), round(im.height * s)), Image.LANCZOS)
    l, t = (im.width - W) // 2, (im.height - H) // 2
    im = im.crop((l, t, l + W, t + H))
bg = Image.new('RGBA', (W, H), (0, 0, 0, 255))
im = Image.alpha_composite(bg, im).convert('RGB')
data = bytearray()
raw = im.tobytes()
for i in range(0, len(raw), 3):
    r, g, b = raw[i], raw[i + 1], raw[i + 2]
    v = ((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3)
    data += bytes((v & 0xFF, v >> 8))          # little-endian RGB565
lines = []
for i in range(0, len(data), 24):
    lines.append('  ' + ', '.join(f'0x{x:02x}' for x in data[i:i+24]) + ',')
with open(out, 'w', newline='\n') as f:
    f.write(f'''// Generated from {src.replace(chr(92), '/').split('/')[-1]} by img2lvgl.py: {W}x{H} RGB565 (little-endian), alpha composited over black.
// Regenerate instead of editing by hand.

#ifdef __has_include
    #if __has_include("lvgl.h")
        #ifndef LV_LVGL_H_INCLUDE_SIMPLE
            #define LV_LVGL_H_INCLUDE_SIMPLE
        #endif
    #endif
#endif

#ifdef LV_LVGL_H_INCLUDE_SIMPLE
    #include "lvgl.h"
#else
    #include "lvgl/lvgl.h"
#endif

static const uint8_t {name}_map[] = {{
''' + '\n'.join(lines) + f'''
}};

const lv_image_dsc_t {name} = {{
  .header = {{
    .magic = LV_IMAGE_HEADER_MAGIC,
    .cf = LV_COLOR_FORMAT_RGB565,
    .flags = 0,
    .w = {W},
    .h = {H},
    .stride = {W * 2},
  }},
  .data_size = sizeof({name}_map),
  .data = {name}_map,
}};
''')
print(f'{out}: {len(data)} bytes of pixel data')
