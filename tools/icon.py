#!/usr/bin/env python3
"""python3 tools/icon.py ICON.BMP default.tbn    the picture other dashboards show. needs pillow

test/preview.c and test/preview_pharos.c write icon.bmp, out of the same drawing the programs use"""
import sys

from PIL import Image

picture = Image.open(sys.argv[1]).convert('RGB')
picture.save(sys.argv[2], 'PNG', optimize=True)
print(sys.argv[2], picture.size)
