// Runs in the splash screen (src/loader/splash.cc), which stays until YouTube's page
// is there, and starts again with each try. It says why that takes so long.
(function() {
  var OFFLINE_AFTER = 4000, SLOW_AFTER = 15000;  // The console can need a moment for Wi-Fi.
  var START = Date.now(), box = null, shown = '';

  function say(first, second) {
    if (first === shown) return;
    shown = first;
    var parent = document.getElementById('background') || document.body;
    if (!box) {
      box = document.createElement('div');
      var style = box.style;
      style.position = 'fixed';
      style.left = '0';
      style.top = '88vh';
      style.width = '100vw';
      style.color = '#ffffff';
      style.fontFamily = 'Roboto, sans-serif';
      style.fontSize = '3vh';
      style.lineHeight = '4.5vh';
      style.textAlign = 'center';
      parent.appendChild(box);
    }
    box.textContent = '';
    [first, second].forEach(function(line) {
      var it = document.createElement('div');
      it.textContent = line;
      box.appendChild(it);
    });
  }

  function check() {
    var time = Date.now() - START;
    if (!navigator.onLine) {
      if (time > OFFLINE_AFTER) say('No internet connection', 'OunceTube continues on its own when the console is online. Press + to close.');
    } else if (time > SLOW_AFTER) {
      say('YouTube does not answer yet', 'OunceTube keeps trying. Press + to close.');
    } else if (box) {
      say('Connected', 'Starting...');
    }
  }
  setInterval(function() {
    try { check(); } catch (e) { console.error('Offline: ' + e); }
  }, 500);
})();
