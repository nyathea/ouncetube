"""Says where the source of everything in the package is."""
import re
import sys

deps = dict(re.findall(r"^(\w+)=(\S+)$", open("tools/deps.sh").read(), re.M))
print(f"""OunceTube {sys.argv[1]}, GPL-3.0-only: https://github.com/nyathea/ouncetube
  The source of this version is under the tag v{sys.argv[1]}, with all that it takes to
  build and link it again.
TizenTube, GPL-3.0-only: {deps['TIZENTUBE_URL']}/tree/{deps['TIZENTUBE_COMMIT']}
  Changed by tools/build-tizentube.sh in OunceTube's source.
FFmpeg (its AAC decoder), LGPL-2.1-or-later: {deps['FFMPEG_URL']}/tree/{deps['FFMPEG_COMMIT']}
Cobalt, BSD: https://github.com/youtube/cobalt, unchanged code from
  {deps['COBALT_URL']}
Opus, BSD: third_party/opus in OunceTube's source.
libounce, ISC, and OunceVK, MIT: https://github.com/ouncebrew""")
