#!/bin/sh
# Builds build/tizentube/tizentube.js from a TizenTube checkout, which stays as
# it is. npm takes its packages from its cache where it can.
cd "$(dirname "$0")/.." || exit 1
SOURCE=${TIZENTUBE:-deps/TizenTube}; O=build/tizentube
mkdir -p $O && rm -rf $O/mods $O/dist && cp -R "$SOURCE/mods" $O/ && cp "$SOURCE/package.json" "$SOURCE/LICENSE" $O/ && cp src/tizentube/qrImage.js $O/mods/ui/ && cp src/tizentube/deArrow.js $O/mods/features/ || exit 1
# Some of the packages are for one system only.
KEY="$(uname -sm) $(cksum < $O/mods/package-lock.json)"
[ -d $O/node_modules ] && [ "$(cat $O/lock)" = "$KEY" ] || {
  (cd $O/mods && npm ci --prefer-offline --ignore-scripts --no-audit --no-fund) || exit 1
  rm -rf $O/node_modules; mv $O/mods/node_modules $O/ && echo "$KEY" > $O/lock
}
python3 - "$O/mods" <<'PY' || exit 1
import sys
def change(name, old, new):
    path = sys.argv[1] + "/" + name
    text = open(path, encoding="utf-8").read()
    if text.count(old) != 1: sys.exit(f"{name}: expected once: {old}")
    open(path, "w", encoding="utf-8").write(text.replace(old, new))
def cut(name, start, end):
    path = sys.argv[1] + "/" + name
    text = open(path, encoding="utf-8").read()
    if text.count(start) != 1 or text.count(end) != 1: sys.exit(f"{name}: expected once: {start} and {end}")
    open(path, "w", encoding="utf-8").write(text[:text.index(start)] + text[text.index(end):])
# On the first start YouTube has not stored what this reads, and the error
# would stop all that comes after it.
change("ui/disableWhosWatching.js", "\ndisableWhosWatching(configRead('enableWhoIsWatchingMenu'));",
       "\ntry { disableWhosWatching(configRead('enableWhoIsWatchingMenu')); } catch (e) { console.info('TizenTube: no startup screens stored yet'); }")
# The rest calls it by this name.
change("config.js", "videoPreferredCodec: 'any'", "preferredVideoCodec: 'any'")
# Its DeArrow left out every video by mistake, so nobody has seen it work, but the
# setting is stored as on. Ours (src/tizentube/deArrow.js) has a new one, which is off.
cut("features/adblock.js", "    if (!item.tileRenderer && item.lockupViewModel) continue;\n    if (!item?.lockupViewModel?.contentType !==", "  }\n}\n\n\nfunction hqify(items) {")
change("userScript.js", 'import "./features/sponsorblock.js";', 'import "./features/sponsorblock.js";\nimport "./features/deArrow.js";')
change("config.js", "enableDeArrow: true", "deArrow: false")
# Ours asks for the first videos of each row before the page draws them.
change("features/adblock.js", "function deArrowify(items) {\n", "function deArrowify(items) {\n  expect(items);\n")
change("features/adblock.js", "import Chapters from '../ui/chapters.js';", "import Chapters from '../ui/chapters.js';\nimport { expect } from './deArrow.js';")
change("ui/settings.js", "value: 'enableDeArrow'\n", "value: 'deArrow'\n")
# YouTube draws a row without videos as one that is still loading, so a row the
# filters emptied has to go. The copy is there as rows go while it runs.
change("features/adblock.js", "  for (const shelve of shelves) {\n    if (shelve.shelfRenderer) {",
       "  for (const shelve of shelves.slice()) {\n    if (shelve.shelfRenderer) {")
change("features/adblock.js", "!item.tileRenderer?.onSelectCommand?.reelWatchEndpoint);\n      }\n",
       "!item.tileRenderer?.onSelectCommand?.reelWatchEndpoint);\n      }\n"
       "      if (hadVideos && !shelve.shelfRenderer.content.horizontalListRenderer.items.length) shelves.splice(shelves.indexOf(shelve), 1);\n")
change("features/adblock.js", "?.horizontalListRenderer?.items) continue;\n      deArrowify(",
       "?.horizontalListRenderer?.items) continue;\n"
       "      const hadVideos = shelve.shelfRenderer.content.horizontalListRenderer.items.length > 0;\n      deArrowify(")
# Some rows have a style without effects, and the error would leave the rest of
# the rows as they are.
change("features/adblock.js", "shelve.shelfRenderer.tvhtml5Style = { effects: {} };",
       "shelve.shelfRenderer.tvhtml5Style = { effects: {} };\n"
       "      if (!shelve.shelfRenderer.tvhtml5Style.effects) shelve.shelfRenderer.tvhtml5Style.effects = {};")
# Rows of a grid, such as those under the player, and those of the newer tiles
# (lockups), such as in search, always have large thumbnails. Shrinking only
# took away their space, so they overlapped or lost their last lines.
change("features/adblock.js", "if (configRead('enableShrinkingThumbnails')) ",
       "if (configRead('enableShrinkingThumbnails') && shelve.shelfRenderer.tvhtml5ShelfRendererType !== 'TVHTML5_SHELF_RENDERER_TYPE_GRID'\n"
       "        && !shelve.shelfRenderer.content?.horizontalListRenderer?.items?.some(item => item.lockupViewModel)) ")
# The HQ thumbnails were no larger than YouTube's, had black bars that show in
# search, and are missing for many old videos. All videos for which YouTube
# sends a small hq720.jpg have it in 1280x720 too.
change("features/adblock.js", """      const queryArgs = item.tileRenderer ? item.tileRenderer.header.tileHeaderRenderer.thumbnail.thumbnails[0].url.split('?')[1] : item.lockupViewModel.contentImage.thumbnailViewModel.image.sources[0].url.split('?')[1];
""", """      const current = item.tileRenderer ? item.tileRenderer.header.tileHeaderRenderer.thumbnail.thumbnails[0].url : item.lockupViewModel.contentImage.thumbnailViewModel.image.sources[0].url;
      if (!current.includes('/hq720')) continue;
""")
for start in ("item.tileRenderer ? item.tileRenderer.header.tileHeaderRenderer.thumbnail.thumbnails", ": item.lockupViewModel.contentImage.thumbnailViewModel.image.sources"):
    change("features/adblock.js", start + """ = [
        {
          url: `https://i.ytimg.com/vi/${videoID}/sddefault.jpg${queryArgs ? `?${queryArgs}` : ''}`,
          width: 640,
          height: 480
""", start + """ = [
        {
          url: `https://i.ytimg.com/vi/${videoID}/hq720.jpg`,
          width: 1280,
          height: 720
""")
# The settings drew all of these QR codes before they opened for the first
# time. Now each is drawn when its page opens.
change("ui/settings.js", """                if (!qrcodes[option.name]) {
                    const qr = qrcode.qrcode(6, 'H');
                    qr.addData(option.link);
                    qr.make();

                    const qrDataImgTag = qr.createImgTag(8, 8);
                    const qrDataUrl = qrDataImgTag.match(/src="([^"]+)"/)[1];
                    qrcodes[option.name] = qrDataUrl;
                }
""", "")
change("ui/settings.js", """                        content: overlayPanelItemListRenderer([
                            overlayMessageRenderer(t('settings.options.socialMedia.qrCodeScanMessage', { name: option.name })),
                            QrCodeRenderer(qrcodes[option.name])
                        ])
""", "                        hasQrCode: true\n")
change("ui/settings.js", "            option.content,\n", "            option.hasQrCode ? qrCodePage(option.title, option.subtitle) : option.content,\n")
change("ui/settings.js", "const qrcodes = {};\n", """const qrcodes = {};

function qrCodePage(name, link) {
    if (!qrcodes[name]) qrcodes[name] = qrImage(link);
    return overlayPanelItemListRenderer([
        overlayMessageRenderer(t('settings.options.socialMedia.qrCodeScanMessage', { name })),
        QrCodeRenderer(qrcodes[name])
    ]);
}
""")
# Cobalt does not show the GIF images they were.
for name, path in (("ui/settings.js", "./qrImage.js"), ("resolveCommand.js", "./ui/qrImage.js")):
    change(name, "import qrcode from 'qrcode-npm';", f"import qrImage from '{path}';")
change("resolveCommand.js", """            const qr = qrcode.qrcode(6, 'H');
            qr.addData(shareUrl);
            qr.make();

            const qrDataImgTag = qr.createImgTag(8, 8);
            const qrDataUrl = qrDataImgTag.match(/src="([^"]+)"/)[1];
""", "            const qrDataUrl = qrImage(shareUrl);\n")
# The sidebar's settings took all that does not open a page for Search, also
# Shorts: hiding one hid both, and Shorts could not be moved.
change("ui/ytUI.js", "function buttonItem(", """export function guideItemId(item) {
    const endpoint = item.guideEntryRenderer?.navigationEndpoint;
    return endpoint?.browseEndpoint?.browseId || (endpoint?.searchEndpoint && 'search') || (endpoint?.reelWatchEndpoint && 'shorts')
        || item.guideEntryRenderer?.icon?.iconType;
}

function buttonItem(""")
change("ui/sidebarModification.js", "import { buttonItem, ", "import { guideItemId, buttonItem, ")
change("ui/sidebarModification.js", """parameters.item.guideEntryRenderer.navigationEndpoint?.browseEndpoint?.browseId
            || (parameters.item.guideEntryRenderer.navigationEndpoint?.searchEndpoint && 'search');""", "guideItemId(parameters.item);")
change("ui/sidebarModification.js", "item.guideEntryRenderer.navigationEndpoint?.browseEndpoint ? item.guideEntryRenderer.navigationEndpoint.browseEndpoint.browseId : 'search';", "guideItemId(item);")
change("ui/customGuideAction.js", "import { GuideEntryRenderer }", "import { guideItemId, GuideEntryRenderer }")
change("ui/customGuideAction.js", """item.guideEntryRenderer?.navigationEndpoint?.browseEndpoint?.browseId
                || (item.guideEntryRenderer?.navigationEndpoint?.searchEndpoint && 'search');""", "guideItemId(item);")
change("ui/customGuideAction.js", """                const browseId = item.guideEntryRenderer?.navigationEndpoint?.browseEndpoint?.browseId;
                if (browseId) {
                    order.push(browseId);
                } else if (item.guideEntryRenderer?.navigationEndpoint?.searchEndpoint) {
                    order.push('search');
                }
""", """                const id = guideItemId(item);
                if (id) order.push(id);
""")
change("ui/customGuideAction.js", """copiedItems.findIndex(item => {
                    const itemBrowseId = item.guideEntryRenderer?.navigationEndpoint?.browseEndpoint?.browseId;
                    return itemBrowseId === browseId || (browseId === 'search' && item.guideEntryRenderer?.navigationEndpoint?.searchEndpoint);
                });""", "copiedItems.findIndex(item => guideItemId(item) === browseId);")
change("ui/customGuideAction.js", """disabledSidebarContents.includes(item.navigationEndpoint?.browseEndpoint ?
                        item.navigationEndpoint.browseEndpoint.browseId :
                        'search'))""", "disabledSidebarContents.includes(guideItemId(section.items[j])))")
PY
(cd $O/mods && ../node_modules/.bin/rollup --silent -c rollup.config.js) || exit 1
python3 - "$O" <<'PY'
import json, sys
o = sys.argv[1]
version = json.load(open(o + "/package.json"))["version"]
script = open(o + "/dist/userScript.js", encoding="utf-8").read()
open(o + "/tizentube.js", "w", encoding="utf-8").write(f"""// TizenTube {version}, https://github.com/reisxd/TizenTube, GPL-3.0-only (see licenses/).
// Built by tools/build-tizentube.sh, which also changes parts of it. Delete this file to run without it.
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
