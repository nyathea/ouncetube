// Runs in each page. YouTube offers a phone or the voice to write a comment.
// This adds the console's keyboard below them. The text goes where that of the
// voice goes: to the page with "send" and "redo".
//
// YouTube's names are other ones in each version, except for the few here. If
// one of them is missing, there is no button, and the rest stays as it is.
(function() {
  if (location.hostname !== 'www.youtube.com' || location.pathname.indexOf('/tv') !== 0) return;
  var SERVICE = 'com.nyathea.ouncetube.Keyboard';  // src/sb/keyboard.h
  var VIEW = 'ytlr-comment-compose-voice-input-view-model';
  var BUTTON = 'ytlr-button-view-model';
  var LABEL = 'Use on-screen keyboard';
  var MOST = 500;  // Characters, as in src/switch/keyboard.cc.
  var service = null, waiting = false;

  function send(message) {
    var bytes = unescape(encodeURIComponent(message)), data = new Uint8Array(bytes.length);
    for (var i = 0; i < bytes.length; ++i) data[i] = bytes.charCodeAt(i);
    var answer = service.send(data.buffer), text = '';
    if (answer) new Uint8Array(answer).forEach(function(byte) { text += String.fromCharCode(byte); });
    return decodeURIComponent(escape(text));
  }

  function type(text, done) {
    if (waiting) return;
    if (!service) service = window.H5vccPlatformService.open(SERVICE, function() {});
    send('o' + text);
    waiting = true;
    var timer = setInterval(function() {
      var answer = 'c';
      try { answer = send('r'); } catch (e) { console.error('Keyboard: ' + e); }
      if (!answer) return;
      clearInterval(timer);
      waiting = false;
      if (answer[0] === 't' && answer.slice(1).trim()) done(answer.slice(1).trim());
    }, 100);
  }

  // The view is a tree of {type, props, children}, where children can be lists.
  function find(list, key) {
    for (var i = 0; i < list.length; ++i) {
      var it = list[i], found = Array.isArray(it) ? find(it, key) : it && it.props && it.props.idomKey === key && {list: list, index: i, node: it};
      if (found) return found;
    }
    return null;
  }
  function copy(node, props) {
    return Object.assign({}, node, {props: Object.assign({}, node.props, props)});
  }

  // A name from the code of the view.
  function nameIn(view, pattern) {
    for (var name in view) {
      var match = typeof view[name] === 'function' && pattern.exec(Function.prototype.toString.call(view[name]));
      if (match) return match[1];
    }
    return null;
  }

  // The class of YouTube's with this tag, or null.
  function classOf(tag) {
    var all = window._yttv || {};
    for (var name in all) {
      var it = all[name];
      if (typeof it !== 'function' || !it.prototype || typeof it.prototype.template !== 'function') continue;
      if (Object.keys(it).some(function(key) { return it[key] === tag; })) return it;
    }
    return null;
  }

  // The comment that was chosen last, to have its text when it is edited.
  var chosen = null;
  function remember(target) {
    for (var element = target; element; element = element.parentElement) {
      var data = element.__instance && element.__instance.props && element.__instance.props.data;
      if (!data || !data.contentText || !data.actionButtons) continue;
      chosen = data;
      return;
    }
  }
  // The text of the comment that the view changes, or '' for a new one.
  function oldText(view) {
    try {
      var id = /"update(?:Comment|Reply)Params":("[^"]+")/.exec(JSON.stringify(view.props.data.sendCommentCommand));
      if (!id || !chosen || JSON.stringify(chosen.actionButtons).indexOf(id[1]) < 0) return '';
      var content = chosen.contentText, runs = content.runs || [{text: content.simpleText || content.content || ''}];
      // YouTube shortens links, and has emoji that are only pictures.
      if (runs.some(function(run) { return typeof run.text !== 'string' || (run.navigationEndpoint && run.navigationEndpoint.urlEndpoint) || (run.emoji && run.emoji.isCustomEmoji); })) return '';
      var text = runs.map(function(run) { return run.text; }).join('');
      return text.length <= MOST ? text : '';
    } catch (e) {
      console.error('Keyboard: ' + e);
      return '';
    }
  }

  // The button for a phone. Where there is none, as for a change, one like it.
  function phoneButton(view, state, list) {
    var phone = find(list, 'handoffButton');
    if (phone) return phone.node;
    if (!find(list, 'noHandoffButton')) return null;  // It listens, for example.
    var button = classOf(BUTTON), like = view.props.data.redoButton || view.props.data.sendButton;
    if (!button || !like || !like.buttonViewModel) return null;
    return {type: button, props: {className: state.className, data: like.buttonViewModel}};
  }

  function addButton(view, tree) {
    var state = view.ounceKeyboard || (view.ounceKeyboard = {
      action: nameIn(view, /idomKey:\s*"redoButton",\s*([\w$]+):/),  // The property for what a button does.
      complete: nameIn(view, /onComplete:\s*this\.([\w$]+)/),  // The function that gets the text of the voice.
      className: nameIn(view, /className:\s*"([\w-]+)",\s*data:\s*[\w$]+,\s*idomKey:\s*"handoffButton"/) || '',
      text: null
    });
    var box = tree.children.filter(function(child) { return child && Array.isArray(child.children) && child.children.length === 3; })[0];
    if (!state.action || typeof view[state.complete] !== 'function' || !box) return;
    var redo = find(box.children, 'redoButton');
    if (redo) {
      // What was typed can be changed. After the voice, "redo" listens again.
      if (state.text === null) return;
      var again = {};
      again[state.action] = function() { type(state.text, state.enter); };
      redo.list[redo.index] = copy(redo.node, again);
      return;
    }
    state.text = null;
    var phone = phoneButton(view, state, box.children), voice = find(box.children, 'inlineVoiceEntry');
    var free = find(box.children, 'emptyCommentPreview');  // Its place, the third, is not used here.
    if (!phone || !free) return;
    // Of the functions of the box, one tells which places can be chosen.
    var choose = Object.keys(box.props).filter(function(name) {
      return typeof box.props[name] === 'function' && /\bswitch\b/.test(Function.prototype.toString.call(box.props[name]));
    })[0];
    if (!choose && !(choose = state.choose)) return;
    state.choose = choose;
    var original = box.props[choose];
    box.props[choose] = function(place) { return place === 2 || original.apply(this, arguments); };
    if (!original(0) && !original(1)) box.props.selectedIndex = 2;
    state.enter = function(text) {
      state.text = text;
      view[state.complete](text);
    };
    var data = Object.assign({}, phone.props.data, {title: LABEL, accessibilityText: LABEL});
    if (data.titleFormatted) data.titleFormatted = {content: LABEL};
    ['onTap', 'iconName', 'iconImage', 'secondaryIconImage', 'leadingAsset', 'loggingDirectives', 'rendererContext', 'accessibilityId', 'trackingParams', 'entityKey'].forEach(function(name) { delete data[name]; });
    var props = {data: data, idomKey: 'ounceKeyboardButton'};
    // The voice's has the space between two buttons.
    if (voice) props.className = [phone.props.className].concat(voice.node.props.className);
    props[state.action] = function() { type(oldText(view), state.enter); };
    free.list[free.index] = Object.assign({}, free.node, {type: phone.type, props: Object.assign({}, phone.props, props)});
  }

  // YouTube loads the view with the page for videos.
  var found = false;
  function look() {
    var view = classOf(VIEW);
    if (!view) return;
    patch(view.prototype);
    found = true;
  }
  function patch(prototype) {
    var original = prototype.template;
    prototype.template = function() {
      var tree = original.apply(this, arguments);
      try { addButton(this, tree); } catch (e) { console.error('Keyboard: ' + e); }
      return tree;
    };
    console.info('Keyboard: ready');
  }
  function check(event) {
    if (event.type === 'keydown' && event.keyCode !== 13) return;
    try {
      if (event.type !== 'playing') remember(event.target);
      if (found) return;
      if (!window.H5vccPlatformService || !window.H5vccPlatformService.has(SERVICE)) return;
      look();
    } catch (e) { console.error('Keyboard: ' + e); }
  }
  window.addEventListener('keydown', check, true);
  window.addEventListener('pointerdown', check, true);
  document.addEventListener('playing', check, true);
})();
