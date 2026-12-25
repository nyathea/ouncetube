// Runs in each page. YouTube asks what the screen can show only when it loads
// a video. When the console leaves the dock, this changes a video above 1080p,
// or above the limit in the settings, to that at once, and takes the larger
// sizes out of the quality menu. Docked again, both come back.
(function() {
  if (location.hostname !== 'www.youtube.com' || location.pathname.indexOf('/tv') !== 0) return;
  var LINES = {highres: 4320, hd2880: 2880, hd2160: 2160, hd1440: 1440, hd1080: 1080, hd720: 720, large: 480, medium: 360, small: 240, tiny: 144};
  var lowered = null;     // {id, from, wish, to, chosen} of the video that this script changed.
  var after = null;       // {id, low, high} to allow once a change is done.
  var loaded = null;      // {id, limit}: the video, and what was allowed when it was loaded.
  var service = null, setting = 2160;

  // The limit of the settings, which can be another one in the dock.
  function askSetting() {
    if (!service) service = window.H5vccPlatformService.open('com.nyathea.ouncetube.Screen', function() {});
    var answer = String.fromCharCode.apply(null, new Uint8Array(service.send(new Uint8Array([0]).buffer))).split(' ');
    var changed = setting !== Number(answer[0]);
    setting = Number(answer[0]);
    return {changed: changed, varies: answer[1] === '1'};
  }
  function limit() {
    return Math.min(setting, Math.max(window.innerWidth, window.innerHeight) <= 1920 ? 1080 : 2160);
  }
  function large(quality) { return LINES[quality] > limit(); }
  function element() {
    var player = document.querySelector('.html5-video-player');
    return player && player.setPlaybackQualityRange && player.getVideoData ? player : null;
  }
  function videoId(player) { return (player.getVideoData() || {}).video_id; }
  function largestAllowed(player) {
    return player.getAvailableQualityLevels().filter(function(q) { return q !== 'auto' && !large(q); })[0];
  }

  // YouTube saves each range as the choice of the user, for all later videos.
  // This script's are not that.
  var SAVED = 'yt-player-quality';
  function unsaved(action) {
    var before = localStorage.getItem(SAVED);
    try {
      return action();
    } finally {
      if (before === null) localStorage.removeItem(SAVED);
      else if (localStorage.getItem(SAVED) !== before) localStorage.setItem(SAVED, before);
    }
  }
  function setRange(player, low, high) {
    unsaved(function() { player.setPlaybackQualityRange(low, high); });
  }

  // A range of one quality replaces what is loaded already; a wider one only
  // counts for what comes next, but lets YouTube go lower on a slow network.
  function change(player, from, to, low, high) {
    after = {id: videoId(player), low: low, high: high};
    console.info('Screen: video from ' + from + ' to ' + to);
    setRange(player, to, to);
  }

  function lower(player, id) {
    var quality = player.getPlaybackQuality(), to = largestAllowed(player);
    if (!to) return;
    if (lowered) {  // The limit is another one now.
      if (lowered.chosen ? !large(quality) : lowered.to === to) return;
      lowered.to = to;
    } else {
      var wish = player.getUserPlaybackQualityPreference();
      if (wish !== 'auto' && !large(wish)) return;
      lowered = {id: id, from: quality, wish: wish, to: to, chosen: false};
    }
    var best = large(lowered.from) ? to : lowered.from;
    if (quality !== best) change(player, quality, best, 'tiny', to);
    else setRange(player, 'tiny', to);  // It could have gone up later.
  }

  function restore(player) {
    var was = lowered, quality = player.getPlaybackQuality();
    lowered = null;
    if (was.chosen) return;
    if (quality !== was.from) change(player, quality, was.from, was.wish, was.wish);
    else setRange(player, was.wish, was.wish);
  }

  // It has no larger sizes, so it has to load again.
  function reload(player, id) {
    if (player.getPlayerState() !== 1) return;
    var before = loaded.limit;
    loaded = {id: id, limit: limit()};
    var data = player.getVideoData(), formats = ((player.getPlayerResponse() || {}).streamingData || {}).adaptiveFormats || [];
    if (data.isLive || !formats.some(function(f) {
      return LINES[f.quality] > before && MediaSource.isTypeSupported(f.mimeType + '; width=' + f.width + '; height=' + f.height + '; framerate=' + f.fps);
    })) return;
    var wish = player.getUserPlaybackQualityPreference();
    if (wish !== 'auto') after = {id: id, low: wish, high: wish};
    console.info('Screen: loading the video again for the larger screen');
    player.loadVideoById({videoId: id, startSeconds: player.getCurrentTime()});
  }

  function check() {
    askSetting();
    var player = element(), id = player && videoId(player);
    if (!id) return;
    fixMenu();
    var levels = player.getAvailableQualityLevels();
    if (!levels.length) return;
    if (lowered && lowered.id !== id) lowered = null;
    if (!loaded || loaded.id !== id) loaded = {id: id, limit: limit()};
    if (levels.some(large)) lower(player, id);
    else if (lowered) restore(player);
    else if (loaded.limit < limit()) reload(player, id);
  }

  // YouTube's menu has its own object for the player, in its own namespace.
  var menu = null;
  function fixMenu() {
    if (menu) return;
    var all = window._yttv || {};
    for (var name in all) {
      var it = all[name];
      if (it && typeof it === 'object' && typeof it.getAvailableQualityData === 'function' && typeof it.setPlaybackQualityRange === 'function') {
        menu = it;
        break;
      }
    }
    if (!menu) return;
    function wrap(name, make) {
      var original = menu[name];
      if (typeof original === 'function') menu[name] = make(original.bind(menu));
    }
    function filtered(quality) {
      return function(original) {
        return function() {
          var all = original.apply(null, arguments);
          if (!Array.isArray(all)) return all;
          var fit = all.filter(function(entry) { return !large(quality(entry)); });
          return fit.some(function(entry) { return quality(entry) !== 'auto'; }) ? fit : all;
        };
      };
    }
    wrap('getAvailableQualityData', filtered(function(entry) { return entry.quality; }));
    wrap('getAvailableQualityLevels', filtered(function(entry) { return entry; }));
    // The limit of this script is not a choice of the user.
    wrap('getUserPlaybackQualityPreference', function(original) {
      return function() {
        var limited = lowered ? !lowered.chosen && lowered.wish === 'auto' : after && after.high === 'auto';
        return limited ? 'auto' : original();
      };
    });
    wrap('setPlaybackQualityRange', function(original) {
      return function(low, high) {
        after = null;
        if (lowered) {
          lowered.chosen = low !== 'auto';
          if (!lowered.chosen) {
            lowered.wish = 'auto';
            localStorage.removeItem(SAVED);
            return unsaved(function() { return original('tiny', lowered.to); });
          }
        }
        return original.apply(null, arguments);
      };
    });
  }

  function safely(action) {
    return function() {
      try { action(); } catch (e) { console.error('Screen: ' + e); }
    };
  }
  // Up to 0.14.1 a video that was changed when the console left the dock left its
  // 1080p there. Once, as it looks the same as a choice.
  safely(function() {
    if (localStorage.getItem('ouncetube-quality')) return;
    localStorage.removeItem(SAVED);
    localStorage.setItem('ouncetube-quality', '1');
  })();
  window.addEventListener('resize', safely(check));
  // A TV can have the size of the console's own screen.
  var asking = false;
  function askOften() {
    if (asking || !askSetting().varies) return;
    asking = true;
    setInterval(safely(function() { if (askSetting().changed) check(); }), 2000);
  }
  safely(askOften)();
  // From mods/ui/ounceTube.js in OunceTube Injector.
  window.addEventListener('ouncetube-settings', safely(function() { askOften(); check(); }));
  // The next video can be loaded before the screen changes.
  document.addEventListener('playing', safely(function() {
    var player = element();
    if (after && player) {
      var range = after;
      after = null;
      if (videoId(player) === range.id) setRange(player, range.low, range.high);
    }
    check();
  }), true);
})();
