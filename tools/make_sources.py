"""Says where the source of everything in the package is."""
import re
import subprocess
import sys

deps = dict(re.findall(r"^(\w+)=(\S+)$", open("tools/deps.sh").read(), re.M))
injector = subprocess.check_output(["git", "-C", "third_party/OunceTube-Injector", "rev-parse", "HEAD"], text=True).strip()
print(f"""OunceTube {sys.argv[1]}, GPL-3.0-only: https://github.com/nyathea/ouncetube
  The source of this version is under the tag v{sys.argv[1]}, with all that it takes to
  build and link it again.
OunceTube Injector, GPL-3.0-only: https://github.com/nyathea/OunceTube-Injector/tree/{injector}
  From TizenTube by Reis Can and contributors: https://github.com/reisxd/TizenTube
FFmpeg (its AAC decoder), LGPL-2.1-or-later: {deps['FFMPEG_URL']}/tree/{deps['FFMPEG_COMMIT']}
Cobalt, BSD: https://github.com/youtube/cobalt, unchanged code from
  {deps['COBALT_URL']}
libultrahand (in the overlay), GPL-2.0-or-later, with libtesla by WerWolv: {deps['ULTRAHAND_URL']}/tree/{deps['ULTRAHAND_COMMIT']}
libkaihen, ISC: third_party/libkaihen in OunceTube's source, from https://github.com/ouncebrew/kaihen
stb_image, MIT: third_party/stb in OunceTube's source, from https://github.com/nothings/stb
Opus, BSD: third_party/opus in OunceTube's source.
curl 7.69.1, curl license, and zlib, from devkitPro: https://github.com/devkitPro/pacman-packages
libounce, ISC, and OunceVK, MIT: https://github.com/ouncebrew""")
