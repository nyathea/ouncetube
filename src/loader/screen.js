// Runs in each page. YouTube asks what the screen can show only when it loads
// a video. When the console leaves the dock, this changes a video above 1080p
// to 1080p at once, and takes the larger sizes out of the quality menu. Docked
// again, both come back.
(function() {
  if (location.hostname !== 'www.youtube.com' || location.pathname.indexOf('/tv') !== 0) return;
  var LARGE = ['highres', 'hd2880', 'hd2160', 'hd1440'];
  var lowered = null;     // {id, from, wish, to, chosen} of the video that this script changed.
  var after = null;       // {id, low, high} to allow once a change is done.
  var loadedSmall = null;  // The video that was loaded for the small screen.

  function large(quality) { return LARGE.indexOf(quality) >= 0; }
  function smallScreen() { return Math.max(window.innerWidth, window.innerHeight) <= 1920; }
  function element() {
    var player = document.querySelector('.html5-video-player');
    return player && player.setPlaybackQualityRange && player.getVideoData ? player : null;
  }
  function videoId(player) { return (player.getVideoData() || {}).video_id; }
  function largestSmall(player) {
    return player.getAvailableQualityLevels().filter(function(q) { return q !== 'auto' && !large(q); })[0];
  }

  // A range of one quality replaces what is loaded already; a wider one only
  // counts for what comes next, but lets YouTube go lower on a slow network.
  function change(player, from, to, low, high) {
    after = {id: videoId(player), low: low, high: high};
    console.info('Screen: video from ' + from + ' to ' + to);
    player.setPlaybackQualityRange(to, to);
  }

  function leaveDock(player, id) {
    var levels = player.getAvailableQualityLevels(), quality = player.getPlaybackQuality();
    var wish = player.getUserPlaybackQualityPreference(), to = largestSmall(player);
    if (!to) return;
    if (!levels.some(large)) loadedSmall = id;
    if (lowered || !levels.some(large) || (wish !== 'auto' && !large(wish))) return;
    lowered = {id: id, from: quality, wish: wish, to: to, chosen: false};
    if (large(quality)) change(player, quality, to, 'tiny', to);
    else player.setPlaybackQualityRange('tiny', to);  // It could have gone up later.
  }

  function dock(player, id) {
    if (lowered) {
      var was = lowered;
      lowered = null;
      if (was.chosen) return;
      if (large(was.from)) change(player, player.getPlaybackQuality(), was.from, was.wish, was.wish);
      else player.setPlaybackQualityRange(was.wish, was.wish);
    } else if (loadedSmall === id && player.getPlayerState() === 1) {
      // It has no larger sizes, so it has to load again.
      loadedSmall = null;
      var data = player.getVideoData(), formats = ((player.getPlayerResponse() || {}).streamingData || {}).adaptiveFormats || [];
      if (data.isLive || !formats.some(function(f) {
        return large(f.quality) && MediaSource.isTypeSupported(f.mimeType + '; width=' + f.width + '; height=' + f.height + '; framerate=' + f.fps);
      })) return;
      var wish = player.getUserPlaybackQualityPreference();
      if (wish !== 'auto') after = {id: id, low: wish, high: wish};
      console.info('Screen: loading the video again for the larger screen');
      player.loadVideoById({videoId: id, startSeconds: player.getCurrentTime()});
    }
  }

  function check() {
    var player = element(), id = player && videoId(player);
    if (!id) return;
    fixMenu();
    if (lowered && lowered.id !== id) lowered = null;
    if (smallScreen()) leaveDock(player, id);
    else dock(player, id);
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
          if (!smallScreen() || !Array.isArray(all)) return all;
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
        if (lowered && smallScreen()) {
          lowered.chosen = low !== 'auto';
          if (!lowered.chosen) {
            lowered.wish = 'auto';
            return original('tiny', lowered.to);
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
  window.addEventListener('resize', safely(check));
  // The next video can be loaded before the screen changes.
  document.addEventListener('playing', safely(function() {
    var player = element();
    if (after && player) {
      var range = after;
      after = null;
      if (videoId(player) === range.id) player.setPlaybackQualityRange(range.low, range.high);
    }
    check();
  }), true);
})();
