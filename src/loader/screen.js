// Runs in each page. When the console leaves the dock, a video above 1080p
// changes to 1080p at once, and back when it is docked again. YouTube asks
// what the screen can show only when it loads a video.
(function() {
  if (location.hostname !== 'www.youtube.com' || location.pathname.indexOf('/tv') !== 0) return;
  var LARGE = ['highres', 'hd2880', 'hd2160', 'hd1440'];
  var lowered = null;  // {id, from, wish, to} of the video that this script changed.
  var after = null;    // What to allow once the change is done.

  function large(quality) { return LARGE.indexOf(quality) >= 0; }
  function smallScreen() { return Math.max(window.innerWidth, window.innerHeight) <= 1920; }

  // A range of one quality replaces what is loaded already; a wider one only
  // counts for what comes next, but lets YouTube go lower on a slow network.
  function change(player, from, to, low, high) {
    after = {id: player.getVideoData().video_id, low: low, high: high};
    console.info('Screen: video from ' + from + ' to ' + to);
    player.setPlaybackQualityRange(to, to);
  }

  function check() {
    var player = document.querySelector('.html5-video-player');
    if (!player || !player.setPlaybackQualityRange || !player.getVideoData) return;
    var id = (player.getVideoData() || {}).video_id, quality = player.getPlaybackQuality();
    if (!id) return;
    if (lowered && lowered.id !== id) lowered = null;
    if (smallScreen()) {
      // Once for each video: a choice in the menu after that stays.
      var levels = player.getAvailableQualityLevels(), wish = player.getPreferredQuality();
      var to = levels.filter(function(q) { return q !== 'auto' && !large(q); })[0];
      if (lowered || !to || !levels.some(large) || (wish !== 'auto' && !large(wish))) return;
      lowered = {id: id, from: quality, wish: wish, to: to};
      if (large(quality)) change(player, quality, to, 'tiny', to);
      else player.setPlaybackQualityRange('tiny', to);  // It could have gone up later.
    } else if (lowered) {
      var was = lowered;
      lowered = null;
      if (player.getPreferredQuality() !== was.to) return;  // Someone chose another.
      if (large(was.from)) change(player, quality, was.from, was.wish, was.wish);
      else player.setPlaybackQualityRange(was.wish, was.wish);
    }
  }

  function safely(action) {
    return function() {
      try { action(); } catch (e) { console.error('Screen: ' + e); }
    };
  }
  window.addEventListener('resize', safely(check));
  // The next video can be loaded before the screen changes.
  document.addEventListener('playing', safely(function() {
    var player = document.querySelector('.html5-video-player');
    if (after && player) {
      var range = after;
      after = null;
      if (player.getVideoData().video_id === range.id) player.setPlaybackQualityRange(range.low, range.high);
    }
    check();
  }), true);
})();
