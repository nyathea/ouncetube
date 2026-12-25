#!/bin/sh
# Builds build/tizentube/tizentube.js from a checkout of OunceTube Injector, our
# TizenTube, which stays as it is: the submodule. npm takes its packages from its
# cache where it can.
cd "$(dirname "$0")/.." || exit 1
SOURCE=third_party/OunceTube-Injector; O=build/tizentube
[ -e $SOURCE/mods ] || { echo "Run: git submodule update --init" >&2; exit 1; }
mkdir -p $O && rm -rf $O/mods $O/dist && cp -R "$SOURCE/mods" $O/ && cp "$SOURCE/package.json" "$SOURCE/LICENSE" $O/ || exit 1
# Some of the packages are for one system only.
KEY="$(uname -sm) $(cksum < $O/mods/package-lock.json)"
[ -d $O/node_modules ] && [ "$(cat $O/lock)" = "$KEY" ] || {
  (cd $O/mods && npm ci --prefer-offline --ignore-scripts --no-audit --no-fund) || exit 1
  rm -rf $O/node_modules; mv $O/mods/node_modules $O/ && echo "$KEY" > $O/lock
}
(cd $O/mods && ../node_modules/.bin/rollup --silent -c rollup.config.js) || exit 1
python3 - "$O" <<'PY'
import json, sys
o = sys.argv[1]
version = json.load(open(o + "/package.json"))["version"]
script = open(o + "/dist/userScript.js", encoding="utf-8").read()
open(o + "/tizentube.js", "w", encoding="utf-8").write(f"""// OunceTube Injector, https://github.com/nyathea/OunceTube-Injector, from
// TizenTube {version}, https://github.com/reisxd/TizenTube, GPL-3.0-only (see licenses/).
// Built by tools/build-tizentube.sh.
(function() {{
  if (location.hostname !== 'www.youtube.com' || location.pathname.indexOf('/tv') !== 0) return;
  // It needs a body, and has to come before the page's scripts.
  var started = false;
  // It writes several lines a second, which would all go to the SD card.
  function nothing() {{}}
  var quiet = {{log: nothing, info: nothing, debug: nothing, warn: nothing, error: function() {{ console.error.apply(console, arguments); }}}};
  var begin = Date.now();
  function start() {{
    if (started || !document.body) return;
    started = true;
    begin = Date.now();
    observer.disconnect();
    // It adds its styles to the first one the page's policy allows.
    var allowed = document.querySelector('script[nonce]');
    if (allowed) {{
      var style = document.createElement('style');
      style.setAttribute('nonce', allowed.nonce || allowed.getAttribute('nonce'));
      document.head.appendChild(style);
    }}
    try {{ run(quiet); console.info('TizenTube {version}: started in ' + (Date.now() - begin) + ' ms, page ' + document.readyState); }}
    catch (e) {{ console.error('TizenTube {version}: ' + e + ' ' + (e && e.stack)); }}
  }}
  var observer = new MutationObserver(start);
  observer.observe(document, {{childList: true, subtree: true}});
  document.addEventListener('DOMContentLoaded', start);
  start();
function run(console) {{
{script}
}}
}})();
""")
PY
ls -la $O/tizentube.js
