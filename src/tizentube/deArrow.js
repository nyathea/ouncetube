// DeArrow (https://dearrow.ajay.app): titles and thumbnails that its users wrote and
// chose, for the videos that are on the screen, and for the one in the player.
//
// The page draws only the tiles near the screen, and keeps the data of each one at its
// element. An answer changes both: the data for the next time the tile is drawn, and
// what is drawn now. Off, this does nothing at all.
//
// Nothing changes in front of the user: a title or thumbnail stays hidden until its answer
// is there. If that takes too long YouTube's is shown, and stays while it is on the screen.
import sha256 from '../tiny-sha256.js';
import { configRead, configChangeEmitter } from '../config.js';

const TITLES = 'https://sponsor.ajay.app/api/branding/';
const PICTURES = 'https://dearrow-thumb.ajay.app/api/v1/getThumbnail';
const AT_ONCE = 8, TIMEOUT = 15000, PAUSE = 60000, PATIENCE = 2500;  // ms
const ID = /^[\w-]{11}$/, COVER = 'linear-gradient(#212121, #212121)';  // As a thumbnail that loads.

const answers = new Map();  // Video ID: {title, time, picture}, each may be missing.
const asking = new Set();
const ahead = [];  // Video IDs that are about to be drawn.
const originals = new Map();  // Data that is changed: a copy from before.
const written = new WeakMap();  // Element: the text we gave it.
const covered = new Map();  // Element: the style that hides it, and the one before.
let tiles = new WeakMap();  // Element of a video: its ID, until when it may wait, and what it showed of YouTube's.
let observer = null, pauseUntil = 0, frame = 0;

// Cobalt's lists of elements are not iterable before YouTube's scripts have run.
function find(element, selector) {
  return Array.from(element.querySelectorAll(selector));
}

function text(title) {
  return title.runs ? title.runs.map(run => run.text).join('') : title.simpleText ?? title.content ?? '';
}

function change(object, key, value) {
  if (!originals.has(object)) originals.set(object, Object.assign({}, object));
  object[key] = value;
}

function changeTitle(title, value) {
  if (text(title) === value) return;
  if (title.runs) return change(title, 'runs', [{ text: value }]);
  change(title, title.simpleText !== undefined ? 'simpleText' : 'content', value);
  // They count letters of the old title.
  for (const key of ['styleRuns', 'commandRuns', 'attachmentRuns']) if (title[key]) delete title[key];
}

function textNodes(node, all = []) {
  for (const child of Array.from(node.childNodes)) child.nodeType === 3 ? all.push(child) : textNodes(child, all);
  return all;
}

// Large tiles have a gradient on the picture, behind their title. Cobalt leaves out its
// name here, and would not take it back like that.
function background(element) {
  return element.style.backgroundImage.replace(/^(to .*?), (?=url\()/, 'linear-gradient($1), ');
}

function cover(element, property, value, before) {
  if (covered.get(element)?.value === element.style[property]) return;
  element.style[property] = value;
  covered.set(element, { property, value: element.style[property], before });
}

function uncover(element) {
  const it = covered.get(element);
  // Else the page has given it another one since.
  if (it && element.style[it.property] === it.value) element.style[it.property] = it.before;
  covered.delete(element);
}

function titleElement(element, title) {
  return find(element, 'yt-formatted-string, yt-core-attributed-string').find(it => it.__instance?.props?.data === title);
}

function pictureElement(element, id) {
  return find(element, 'ytlr-thumbnail-details, image').find(it => {
    const now = it.style?.backgroundImage;
    return now && (now.includes(`/${id}/`) || now.includes(`${PICTURES}?videoID=${id}&`));
  });
}

// The page does not notice a change in its data, and draws again only what is new to it.
function drawTitle(it, title) {
  const now = it.textContent, value = text(title);
  // The second: an element that shows another video now, whose old title was the same.
  if (now === value || (!originals.has(title) && written.get(it) !== now)) return;
  textNodes(it).forEach((node, i) => { node.data = i ? '' : value; });
  written.set(it, value);
}

function drawPicture(it, url) {
  if (!it.style.backgroundImage.includes(url)) it.style.backgroundImage = background(it).replace(/url\(.*\)$/, `url("${url}")`);
}

function videos() {
  const all = [];
  for (const element of find(document, 'ytlr-tile-renderer, yt-lockup-view-model')) {
    const data = element.__instance?.props?.data;
    if (data?.contentType !== 'TILE_CONTENT_TYPE_VIDEO' && data?.contentType !== 'LOCKUP_CONTENT_TYPE_VIDEO') continue;
    all.push({
      element, id: data.contentId, tile: true,
      title: (data.metadata?.tileMetadataRenderer || data.metadata?.lockupMetadataViewModel)?.title,
      image: data.header?.tileHeaderRenderer?.thumbnail || data.contentImage?.thumbnailViewModel?.image
    });
  }
  const player = document.querySelector('ytlr-watch-default'), tray = player?.querySelector('ytlr-video-title-tray');
  if (tray) all.push({
    element: tray, id: player.__instance?.props?.data?.currentVideoEndpoint?.watchEndpoint?.videoId,
    title: tray.querySelector('yt-formatted-string')?.__instance?.props?.data
  });
  return all.filter(video => ID.test(video.id) && video.title);
}

// The first is the best one. Without enough votes it is only for those who vote.
function best(list) {
  const first = list?.[0];
  return first && !first.original && (first.locked || first.votes >= 0) ? first : null;
}

function ask(id) {
  asking.add(id);
  const late = new Promise((_, reject) => setTimeout(reject, TIMEOUT));
  // The start of the hash fits many videos, so the server does not learn which one it is.
  const answer = fetch(TITLES + sha256(id).substring(0, 4)).then(response => {
    if (response.status === 404) return {};
    if (!response.ok) throw new Error(response.status);
    return response.json();
  });
  Promise.race([answer, late]).then(all => {
    const found = Object.prototype.hasOwnProperty.call(all, id) ? all[id] : {};
    // A > before a word is a note for programs that change its capital letters.
    const title = best(found.titles)?.title.replace(/(^|\s)>(\S)/g, '$1$2').trim();
    const time = best(found.thumbnails)?.timestamp, answer = { title, time: typeof time === 'number' ? time : undefined };
    answers.set(id, answer);
    if (observer && configRead('enableDeArrowThumbnails')) loadPicture(id, answer);
  }).catch(() => {
    pauseUntil = Date.now() + PAUSE;
    setTimeout(update, PAUSE + 100);
  }).then(() => {
    asking.delete(id);
    update();
  });
}

function askAhead() {
  while (ahead.length && asking.size < AT_ONCE && Date.now() > pauseUntil) {
    const id = ahead.shift();
    if (!answers.has(id) && !asking.has(id)) ask(id);
  }
}

// The start of each of the first rows, as soon as the page has their data.
export function expect(items) {
  if (!observer) return;
  for (const { tileRenderer, lockupViewModel } of items.slice(0, 5)) {
    const data = tileRenderer || lockupViewModel;
    if (ahead.length < 15 && /_VIDEO$/.test(data?.contentType) && ID.test(data.contentId)) ahead.push(data.contentId);
  }
  askAhead();
}

// Its server makes the picture when someone asks for it, and not always. This one has
// to be told the video.
function loadPicture(id, answer) {
  if (answer.time === undefined || answer.picture !== undefined) return;
  answer.picture = '';
  const url = `${PICTURES}?videoID=${id}&time=${answer.time}`, image = new Image();
  image.onload = () => { answer.picture = url; update(); };
  image.onerror = () => { answer.picture = null; update(); };
  image.src = url;
}

function onScreen(element) {
  const { left, top, right, bottom } = element.getBoundingClientRect();
  return right > 0 && bottom > 0 && left < innerWidth && top < innerHeight;
}

function check() {
  const pictures = configRead('enableDeArrowThumbnails'), now = Date.now(), unused = new Set(covered.keys());
  for (const { element, id, tile, title, image } of videos()) {
    const answer = answers.get(id);
    if (!answer && !asking.has(id) && asking.size < AT_ONCE && now > pauseUntil) ask(id);
    if (answer && pictures && tile) loadPicture(id, answer);

    let state = tiles.get(element);
    if (state?.id !== id) {
      tiles.set(element, state = { id, until: now + PATIENCE });
      if (!answer || answer.picture === '') setTimeout(update, PATIENCE + 10);
    }
    const patient = now < state.until && now > pauseUntil;
    // Whether part is to show DeArrow's now. If not, it shows YouTube's or, while it waits, none.
    const ready = (part, shownBy, wait, ours, property, value, before) => {
      unused.delete(shownBy);
      if (wait && patient && !state[part]) return cover(shownBy, property, value, before);
      uncover(shownBy);
      if (!ours) state[part] = true;
      return ours && !(state[part] && onScreen(element));
    };
    const words = titleElement(element, title);
    if (words) {
      if (ready('title', words, !answer, answer?.title, 'opacity', '0', '')) changeTitle(title, answer.title);
      drawTitle(words, title);
    }
    const picture = pictures && tile && pictureElement(element, id);
    const before = picture && background(picture);
    if (picture && ready('picture', picture, !answer || answer.picture === '', answer?.picture, 'backgroundImage', `${COVER}, ${before}`, before)) {
      const key = image?.sources ? 'sources' : 'thumbnails';
      if (image?.[key] && image[key][0]?.url !== answer.picture) change(image, key, [{ url: answer.picture, width: 1280, height: 720 }]);
      drawPicture(picture, answer.picture);
    }
  }
  // The page shows something else in these now.
  unused.forEach(uncover);
  askAhead();
}

function update() {
  if (!observer) return;
  try { check(); } catch (e) { console.error('DeArrow: ' + e); }
}

function restore() {
  Array.from(covered.keys()).forEach(uncover);
  const changed = videos().filter(({ title, image }) => originals.has(title) || originals.has(image));
  for (const [object, original] of originals) {
    for (const key of Object.keys(object)) delete object[key];
    Object.assign(object, original);
  }
  for (const { element, id, title, image } of changed) {
    const words = titleElement(element, title), picture = pictureElement(element, id);
    if (words) drawTitle(words, title);
    const list = image?.sources || image?.thumbnails;
    if (picture?.style.backgroundImage.includes(PICTURES) && list?.length) drawPicture(picture, list[list.length - 1].url);
  }
  originals.clear();
}

function start() {
  if (observer) {
    observer.disconnect();
    observer = null;
    try { restore(); } catch (e) { console.error('DeArrow: ' + e); }
  }
  tiles = new WeakMap();
  ahead.length = 0;
  if (!configRead('deArrow')) return;
  observer = new MutationObserver(() => {
    update();
    // Some tiles get their data only after they are in the page, but before they are drawn.
    if (!frame) frame = requestAnimationFrame(() => { frame = 0; update(); });
  });
  observer.observe(document, { childList: true, characterData: true, subtree: true });
  update();
}

configChangeEmitter.addEventListener('configChange', event => {
  if (event.detail.key === 'deArrow' || event.detail.key === 'enableDeArrowThumbnails') start();
});
start();
