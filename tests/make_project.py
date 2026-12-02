#!/usr/bin/env python3
"""Creates a minimal theme project used by the smoke test (needs Pillow)."""
import os, sys
from PIL import Image
root = sys.argv[1]
for d in ["sce_sys", "sound", "texture/background", "texture/function_icon", "texture/content_icon"]:
    os.makedirs(os.path.join(root, d), exist_ok=True)
def img(p, w, h, c): Image.new("RGBA", (w, h), c).save(os.path.join(root, p))
img("sce_sys/icon0.png", 512, 512, (30, 155, 255, 255))
img("sce_sys/pic1.png", 1920, 1080, (10, 20, 60, 255))
img("texture/background/homescreen.png", 1920, 1080, (10, 20, 60, 255))
img("texture/background/functionscreen.png", 1920, 1080, (20, 10, 60, 255))
open(os.path.join(root, "theme.xml"), "w").write("""<?xml version="1.0" encoding="utf-8"?>
<theme>
    <format-version>4.0</format-version>
    <themecolor>0</themecolor>
    <label>smoke</label>
    <fontcolor>#FFFFFFFF</fontcolor>
    <fontshadowcolor>#FF000000</fontshadowcolor>
    <focuscolor>#FF1E9BFF</focuscolor>
    <homescreen-dimmer>#00FFFFFF</homescreen-dimmer>
    <functionscreen-dimmer>#00FFFFFF</functionscreen-dimmer>
    <titlename-dimmer>#00FFFFFF</titlename-dimmer>
    <homebgm-enable>False</homebgm-enable>
</theme>
""")
