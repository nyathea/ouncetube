// Runs in each page. YouTube's TV page normally gets formats that need no DRM.
// In guest mode it can get only Widevine formats (an experiment, yt-dlp issue
// #12563), which this Cobalt build cannot play. The page
// gets the player response either with fetch or as the TV player's streamed
// "onesie" response, which it parses with JSON.parse. When a response has only
// DRM formats, this asks YouTube again as other clients and gives the player
// clear formats: straight in the fetch response, or from a copy it asked for when
// the video was opened. Without such a copy it loads the video again. With an
// account signed in it does nothing. Movies are DRM-only for every client and
// stay so.
(function() {
  if (location.hostname !== 'www.youtube.com' || location.pathname.indexOf('/tv') !== 0) return;
  var nativeFetch = window.fetch;
  if (!nativeFetch) return;
  var origParse = JSON.parse;
  var fetch = function() { return nativeFetch.apply(window, arguments); };

  // Clients to try, fastest and most compatible first. Versions are the ones
  // yt-dlp uses.
  var CLIENTS = [
    // This version still gives the formats as URLs that the TV player can
    // fetch itself, signed out or in.
    {id: '3', clientName: 'ANDROID', clientVersion: '20.05.46', androidSdkVersion: 30,
     osName: 'Android', osVersion: '11',
     userAgent: 'com.google.android.youtube/20.05.46 (Linux; U; Android 11) gzip'},
    // The TV client from before the experiment: same response shape, with the
    // formats as URLs that the TV player can use.
    {id: '7', clientName: 'TVHTML5', clientVersion: '5.20260707',
     userAgent: 'Mozilla/5.0 (ChromiumStylePlatform) Cobalt/Version'},
    {id: '3', clientName: 'ANDROID', clientVersion: '21.26.364', androidSdkVersion: 30,
     osName: 'Android', osVersion: '11',
     userAgent: 'com.google.android.youtube/21.26.364 (Linux; U; Android 11) gzip'},
    {id: '28', clientName: 'ANDROID_VR', clientVersion: '1.65.10', deviceMake: 'Oculus', deviceModel: 'Quest 3',
     androidSdkVersion: 32, osName: 'Android', osVersion: '12L',
     userAgent: 'com.google.android.apps.youtube.vr.oculus/1.65.10 (Linux; U; Android 12L; eureka-user Build/SQ3A.220605.009.A1) gzip'},
    {id: '75', clientName: 'TVHTML5_SIMPLY', clientVersion: '1.0'},
    {id: '1', clientName: 'WEB', clientVersion: '2.20260708.00.00'},
    {id: '5', clientName: 'IOS', clientVersion: '21.26.4', deviceMake: 'Apple', deviceModel: 'iPhone16,2',
     osName: 'iPhone', osVersion: '18.3.2.22D82',
     userAgent: 'com.google.ios.youtube/21.26.4 (iPhone16,2; U; CPU iOS 18_3_2 like Mac OS X;)'},
    {id: '2', clientName: 'MWEB', clientVersion: '2.20260708.05.00',
     userAgent: 'Mozilla/5.0 (iPad; CPU OS 16_7_10 like Mac OS X) AppleWebKit/605.1.15 (KHTML, like Gecko) Version/16.6 Mobile/15E148 Safari/604.1,gzip(gfe)'}
  ];

  function yget(key) {
    try { return window.ytcfg && ytcfg.get(key); } catch (e) { return undefined; }
  }

  // The page keeps who is watching in its storage, and takes nobody for a guest.
  // Read each time, as it changes without a new page.
  function isGuest() {
    try {
      var stored = localStorage.getItem('yt.leanback.default::last-identity-used');
      if (!stored) return true;
      var entry = origParse(stored);
      var identity = entry.d !== undefined ? entry.d : entry.data;
      return String(identity.identityType).indexOf('UNAUTHENTICATED_') === 0;
    } catch (e) {
      return false;
    }
  }

  // For bug reports: the problem above is one of guests.
  var loggedGuest = null;
  function logGuest() {
    var guest = isGuest();
    if (guest === loggedGuest) return;
    loggedGuest = guest;
    console.info('Account: ' + (guest ? 'guest mode' : 'signed in'));
  }

  function hashVideoId() {
    try {
      var hash = location.hash;
      if (!hash) return '';
      var url = new URL(hash.substring(1), location.href);
      var pairs = url.search.replace(/^\?/, '').split('&');
      for (var i = 0; i < pairs.length; i++) {
        var pair = pairs[i].split('=');
        if (pair[0] === 'v' && pair[1]) return decodeURIComponent(pair[1]);
      }
    } catch (e) {}
    return '';
  }

  function isDrm(format) {
    return !!(format && ((format.drmFamilies && format.drmFamilies.length) || format.drmParams));
  }

  // Both a video and sound have to be there without DRM.
  function clearStreamingData(streamingData) {
    if (!streamingData) return false;
    var formats = (streamingData.formats || []).concat(streamingData.adaptiveFormats || []);
    var video = false, audio = false;
    for (var i = 0; i < formats.length; i++) {
      var format = formats[i];
      if (!format || isDrm(format)) continue;
      var mime = format.mimeType || '';
      if (mime.indexOf('video/') === 0) video = true;
      if (mime.indexOf('audio/') === 0 || /codecs="[^"]*(mp4a|opus|vorbis)/.test(mime)) audio = true;
    }
    return video && audio;
  }

  function onlyDrm(streamingData) {
    if (!streamingData) return false;
    var formats = (streamingData.formats || []).concat(streamingData.adaptiveFormats || []);
    return formats.length > 0 && formats.every(isDrm);
  }

  function streamingDataOf(json) {
    if (!json) return null;
    if (json.streamingData) return json.streamingData;
    return json.playerResponse && json.playerResponse.streamingData;
  }

  // The TV player's SABR requests do not match another client's SABR URL. If
  // every format has a URL of its own, leave SABR out so it uses those.
  function preferDirectUrls(streamingData) {
    if (!streamingData || !streamingData.serverAbrStreamingUrl) return streamingData;
    var formats = (streamingData.formats || []).concat(streamingData.adaptiveFormats || []);
    for (var i = 0; i < formats.length; i++) {
      var format = formats[i];
      if (!format || isDrm(format)) continue;
      if (!format.url && !format.signatureCipher && !format.cipher) return streamingData;
    }
    var copy = {};
    for (var key in streamingData) copy[key] = streamingData[key];
    delete copy.serverAbrStreamingUrl;
    return copy;
  }

  function requestFor(client, videoId) {
    var ycontext = null;
    try { ycontext = origParse(JSON.stringify(yget('INNERTUBE_CONTEXT') || {})); } catch (e) {}
    var yclient = (ycontext && ycontext.client) || {};
    var visitor = yclient.visitorData || yget('VISITOR_DATA') || '';
    var ctx = {
      client: {},
      user: (ycontext && ycontext.user) || {lockedSafetyMode: false},
      request: (ycontext && ycontext.request) || {useSsl: true}
    };
    for (var key in client) if (key !== 'id') ctx.client[key] = client[key];
    ctx.client.hl = yclient.hl || 'en';
    ctx.client.gl = yclient.gl || 'US';
    if (visitor) ctx.client.visitorData = visitor;

    var body = {
      videoId: videoId, context: ctx, contentCheckOk: true, racyCheckOk: true,
      playbackContext: {contentPlaybackContext: {html5Preference: 'HTML5_PREF_WANTS'}}
    };
    var headers = {
      'Content-Type': 'application/json',
      'X-Youtube-Client-Name': client.id,
      'X-Youtube-Client-Version': client.clientVersion,
      'X-Youtube-Bootstrap-Logged-In': String(!!yget('LOGGED_IN'))
    };
    if (visitor) headers['X-Goog-Visitor-Id'] = encodeURIComponent(visitor);
    var lava = yget('SERIALIZED_LAVA_DEVICE_CONTEXT');
    if (lava) headers['X-Youtube-Lava-Device-Context'] = lava;
    return {url: '/youtubei/v1/player?prettyPrint=false', options: {
      method: 'POST', headers: headers, body: JSON.stringify(body), credentials: 'same-origin'
    }};
  }

  // Asks for the video again as the clients from |index| to |end|, keeping the page's cookies
  // and visitor but with that client's context. Resolves to clear streamingData
  // or null after trying the rest. ANDROID is not in the experiment, so if it has
  // only DRM formats too, the video itself is protected (a movie) and it stops.
  function fallback(videoId, index, end) {
    if (index >= end) return Promise.resolve(null);
    var client = CLIENTS[index];
    var request = requestFor(client, videoId);
    fallbackActive[videoId] = (fallbackActive[videoId] || 0) + 1;
    function done() {
      fallbackActive[videoId] = (fallbackActive[videoId] || 1) - 1;
    }
    return fetch(request.url, request.options).then(function(response) {
      return response.text();
    }).then(function(text) {
      done();
      var json = null;
      try { json = origParse(text); } catch (e) {}
      var streamingData = streamingDataOf(json);
      if (!json) unsure[videoId] = true;
      if (clearStreamingData(streamingData)) {
        console.info('DRM: clear formats as ' + client.clientName + ' ' + client.clientVersion);
        return preferDirectUrls(streamingData);
      }
      console.info('DRM: ' + client.clientName + ' ' + client.clientVersion +
                   (streamingData ? ' had only DRM formats' : ' had no formats'));
      if (client.clientName === 'ANDROID' && onlyDrm(streamingData)) {
        console.info('DRM: the video itself is protected');
        failed[videoId] = Date.now() + 3600000;
        return null;
      }
      return fallback(videoId, index + 1, end);
    }, function() {
      done();
      unsure[videoId] = true;
      console.info('DRM: ' + client.clientName + ' ' + client.clientVersion + ' failed');
      return fallback(videoId, index + 1, end);
    });
  }

  var clearByVideo = {};  // {data, until}
  var pending = {};
  var failed = {};  // Until when not to ask again.
  var unsure = {};  // A request failed, so the video may still have clear formats.
  var asked = {};  // Until when not to ask ahead again.
  var wanted = {};  // The page got only DRM formats and waits for clear ones.
  var needReload = {};
  var attempts = {};
  var fallbackActive = {};
  var ghostVideo = '';

  function cached(videoId) {
    var entry = clearByVideo[videoId];
    if (entry && Date.now() < entry.until) return entry.data;
    delete clearByVideo[videoId];
    return null;
  }

  function hasFailed(videoId) {
    return failed[videoId] > Date.now();
  }

  // The URLs in the formats stop working after some hours. Stops using them
  // well before that, so that a video started late still plays to its end.
  function keep(videoId, streamingData) {
    var seconds = Number(streamingData.expiresInSeconds) || 3600;
    clearByVideo[videoId] = {data: streamingData, until: Date.now() + seconds * 500};
  }

  function reload(videoId) {
    if (!needReload[videoId] || attempts[videoId]) return;
    attempts[videoId] = true;
    needReload[videoId] = false;
    try {
      var player = document.querySelector('.html5-video-player');
      if (!player || typeof player.loadVideoById !== 'function' || typeof player.getVideoData !== 'function') return;
      var data = player.getVideoData() || {};
      if (data.video_id !== videoId) return;
      ghostVideo = videoId;
      var time = typeof player.getCurrentTime === 'function' ? player.getCurrentTime() : 0;
      console.info('DRM: loading the video again for clear formats');
      player.loadVideoById({videoId: videoId, startSeconds: isFinite(time) && time > 0 ? time : 0});
    } catch (e) {}
  }

  // For guests the page's own player request is held back until the clear formats are
  // ready (or the wait times out). That way its response is swapped before the
  // player sees the DRM formats, so no error popup or second load is needed.
  var GATE_TIMEOUT = 2000;

  function waitForClear(videoId) {
    if (!videoId || cached(videoId) || hasFailed(videoId)) return Promise.resolve();
    return new Promise(function(resolve) {
      var timer = setTimeout(resolve, GATE_TIMEOUT);
      askAhead(videoId).then(function() {
        clearTimeout(timer);
        resolve();
      }, function() {
        clearTimeout(timer);
        resolve();
      });
    });
  }

  function bodyVideoId(body) {
    if (typeof body !== 'string') return '';
    var text = body.replace(/^\s+/, '');
    if (!text || text.charAt(0) !== '{') return '';
    try {
      var data = origParse(text);
      if (data && typeof data.videoId === 'string') return data.videoId;
    } catch (e) {}
    return '';
  }

  function needsGate(url) {
    return /\/youtubei\/v1\/player(\?|$)/.test(String(url || ''));
  }

  // Resolves to clear streaming data for |videoId|, asking YouTube once even if
  // several places want it at the same time.
  function clearFor(videoId) {
    var known = cached(videoId);
    if (known) return Promise.resolve(known);
    if (pending[videoId]) return pending[videoId];
    if (hasFailed(videoId)) return Promise.resolve(null);
    unsure[videoId] = false;
    var promise = fallback(videoId, 0, CLIENTS.length).then(function(streamingData) {
      delete pending[videoId];
      if (!streamingData) {
        if (!hasFailed(videoId)) failed[videoId] = Date.now() + (unsure[videoId] ? 10000 : 3600000);
        console.warn('DRM: no client had clear formats');
        return null;
      }
      keep(videoId, streamingData);
      if (needReload[videoId]) reload(videoId);
      return streamingData;
    });
    pending[videoId] = promise;
    return promise;
  }

  // Asks for clear formats before it is known that the video needs them. Only as
  // the first client: many videos that give it nothing, such as ended streams,
  // give the others nothing either. The rest follow if the page gets only DRM.
  function askAhead(videoId) {
    if (pending[videoId]) return pending[videoId];
    if (cached(videoId) || hasFailed(videoId) || asked[videoId] > Date.now()) return Promise.resolve(null);
    asked[videoId] = Date.now() + 600000;
    var promise = fallback(videoId, 0, 1).then(function(streamingData) {
      delete pending[videoId];
      if (!streamingData) return wanted[videoId] ? clearFor(videoId) : null;
      keep(videoId, streamingData);
      if (needReload[videoId]) reload(videoId);
      return streamingData;
    });
    pending[videoId] = promise;
    return promise;
  }

  // Looks at an object the page parsed for a player response with only DRM
  // formats. With clear formats at hand it swaps them in before the page uses
  // them; otherwise it starts fetching them and reloads the video once ready.
  function inspectParsed(root) {
    if (!root || typeof root !== 'object') return;
    var containers = [];
    if (root.streamingData) containers.push(root);
    if (root.playerResponse && root.playerResponse.streamingData) containers.push(root.playerResponse);
    for (var i = 0; i < containers.length; i++) {
      var container = containers[i];
      if (clearStreamingData(container.streamingData)) continue;
      var videoId = (container.videoDetails && container.videoDetails.videoId) ||
                    (root.videoDetails && root.videoDetails.videoId) || hashVideoId();
      if (!videoId) continue;
      if (!onlyDrm(container.streamingData) || !isGuest()) continue;
      var clear = cached(videoId);
      if (clear) {
        container.streamingData = clear;
        needReload[videoId] = false;
        console.info('DRM: put clear formats in the player response');
      } else {
        needReload[videoId] = wanted[videoId] = true;
        if (!pending[videoId] && !hasFailed(videoId)) {
          console.info('DRM: player response has only DRM formats');
        }
        clearFor(videoId);
      }
    }
  }

  JSON.parse = function() {
    var result = origParse.apply(this, arguments);
    try { inspectParsed(result); } catch (e) {}
    return result;
  };

  window.addEventListener('hashchange', function() {
    var videoId = hashVideoId();
    if (ghostVideo && videoId !== ghostVideo) {
      ghostVideo = '';
      try {
        var player = document.querySelector('.html5-video-player');
        if (player && typeof player.pauseVideo === 'function') player.pauseVideo();
      } catch (e) {}
    }
    if (videoId) {
      logGuest();
      delete attempts[videoId];
      if (isGuest()) askAhead(videoId);
    }
  });

  function fetchVideoId(input, init) {
    var id = bodyVideoId(init && init.body);
    if (id) return Promise.resolve(id);
    if (input && typeof input === 'object' && typeof input.clone === 'function' &&
        typeof input.text === 'function') {
      return new Promise(function(resolve) {
        var finished = false;
        function finish(found) {
          if (finished) return;
          finished = true;
          resolve(found || hashVideoId());
        }
        var timer = setTimeout(function() { finish(hashVideoId()); }, 500);
        try {
          input.clone().text().then(function(text) {
            clearTimeout(timer);
            finish(bodyVideoId(text));
          }, function() { clearTimeout(timer); finish(hashVideoId()); });
        } catch (e) {
          clearTimeout(timer);
          finish(hashVideoId());
        }
      });
    }
    return Promise.resolve(hashVideoId());
  }

  window.fetch = function(input, init) {
    var self = this, args = arguments;
    var url = typeof input === 'string' ? input : ((input && input.url) || String(input || ''));
    if (!needsGate(url) || !isGuest()) return fetch.apply(this, arguments);
    var gateId = '';
    return fetchVideoId(input, init).then(function(videoId) {
      gateId = videoId;
      return fallbackActive[videoId] ? null : waitForClear(videoId);
    }).then(function() {
      return fetch.apply(self, args);
    }).then(function(response) {
      var clone;
      try { clone = response.clone(); } catch (e) { return response; }
      return clone.text().then(function(text) {
        var json = null;
        try { json = origParse(text); } catch (e) {}
        var streamingData = streamingDataOf(json);
        if (!onlyDrm(streamingData)) return response;
        var id = (json.playerResponse && json.playerResponse.videoDetails &&
                  json.playerResponse.videoDetails.videoId) ||
                 (json.videoDetails && json.videoDetails.videoId) || gateId || hashVideoId();
        if (!id) return response;
        console.info('DRM: only DRM formats in player response');
        wanted[id] = true;
        return clearFor(id).then(function(clear) {
          if (!clear) return response;
          if (json.streamingData) json.streamingData = clear;
          else json.playerResponse.streamingData = clear;
          try {
            return new Response(JSON.stringify(json), {
              status: response.status, statusText: response.statusText,
              headers: {'Content-Type': 'application/json'}
            });
          } catch (e) {
            return response;
          }
        });
      }, function() { return response; });
    });
  };

  // The TV player on some builds sends its player request with XHR and parses
  // the streamed response with JSON.parse. Hold that send until the clear
  // formats are cached so the JSON.parse hook can swap them in synchronously.
  if (typeof XMLHttpRequest !== 'undefined' && XMLHttpRequest.prototype) {
    var xhrOpen = XMLHttpRequest.prototype.open;
    var xhrSend = XMLHttpRequest.prototype.send;
    var xhrAbort = XMLHttpRequest.prototype.abort;
    var xhrEntries = new WeakMap();
    XMLHttpRequest.prototype.open = function(method, url) {
      try {
        xhrEntries.set(this, {url: String(url || ''), aborted: false});
      } catch (e) {}
      return xhrOpen.apply(this, arguments);
    };
    XMLHttpRequest.prototype.abort = function() {
      try {
        var entry = xhrEntries.get(this);
        if (entry) entry.aborted = true;
      } catch (e) {}
      return xhrAbort.apply(this, arguments);
    };
    XMLHttpRequest.prototype.send = function(body) {
      var self = this, args = arguments;
      var entry = xhrEntries.get(self);
      if (!entry || !needsGate(entry.url) || !isGuest()) return xhrSend.apply(this, args);
      var videoId = bodyVideoId(body) || hashVideoId();
      if (!videoId || fallbackActive[videoId] || cached(videoId) || hasFailed(videoId)) {
        return xhrSend.apply(this, args);
      }
      waitForClear(videoId).then(function() {
        try {
          if (!entry.aborted) xhrSend.apply(self, args);
        } catch (e) {}
      });
    };
  }

  var initialVideo = hashVideoId();
  if (initialVideo) logGuest();
  if (initialVideo && isGuest()) askAhead(initialVideo);
})();
