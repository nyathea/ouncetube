"""Packs a folder as switch/<its name>, to unpack onto the SD card."""
import os
import sys
import zipfile

folder, target = sys.argv[1:]
with zipfile.ZipFile(target, "w", zipfile.ZIP_DEFLATED, compresslevel=9) as z:
    for path, directories, files in os.walk(folder):
        directories.sort()
        for name in sorted(files):
            if name == ".DS_Store":
                continue
            full = os.path.join(path, name)
            z.write(full, os.path.join("switch", os.path.basename(folder), os.path.relpath(full, folder)))
print(target, os.path.getsize(target) >> 20, "MB")
