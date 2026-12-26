/*
 * W1 script cell: a small DOM for running a page's scripts in QuickJS
 *
 * The cell gets the page and its scripts, nothing else: no network, no files,
 * no screen. It builds a document from the HTML, runs the scripts against it
 * with a virtual clock, and hands the resulting HTML back to W1.
 *
 * What scripts load with fetch() or XMLHttpRequest (GET only) is requested
 * from outside: the cell lists the requests (__w1_outstanding), the web reader
 * lets page_fetch download them, and each answer comes back with __w1_deliver.
 * The cell itself never reaches the network.
 *
 * Entry: __w1_run(html, url, scripts, virtual_ms) where scripts maps script
 * URLs to their text. Returns the HTML of the document after the scripts ran,
 * or null while requests are outstanding: then __w1_deliver for each answer,
 * __w1_continue(ms), and __w1_finish() at the end.
 */
"use strict";

(function (G) {

const VOID = new Set(["area","base","br","col","embed","hr","img","input","link","meta","param","source","track","wbr"]);
const RAW  = new Set(["script","style","textarea","title","xmp","noscript","template"]);
/* elements that close an open <p> */
const CLOSES_P = new Set(["address","article","aside","blockquote","div","dl","fieldset","figure","footer","form",
                          "h1","h2","h3","h4","h5","h6","header","hr","main","nav","ol","p","pre","section","table","ul","details","summary"]);

const ENT = { amp: "&", lt: "<", gt: ">", quot: "\"", apos: "'", nbsp: "\u00a0", copy: "\u00a9", reg: "\u00ae",
              mdash: "\u2014", ndash: "\u2013", hellip: "\u2026", laquo: "\u00ab", raquo: "\u00bb", rsquo: "\u2019",
              lsquo: "\u2018", rdquo: "\u201d", ldquo: "\u201c", bull: "\u2022", middot: "\u00b7", times: "\u00d7" };

function decode(s) {
	if (s.indexOf("&") < 0) return s;
	return s.replace(/&(#x[0-9a-fA-F]+|#[0-9]+|[a-zA-Z]+);?/g, function (m, e) {
		if (e[0] === "#") {
			const n = e[1] === "x" || e[1] === "X" ? parseInt(e.slice(2), 16) : parseInt(e.slice(1), 10);
			return n > 0 && n < 0x110000 ? String.fromCodePoint(n) : m;
		}
		return Object.prototype.hasOwnProperty.call(ENT, e) ? ENT[e] : m;
	});
}

function esc_text(s) { return s.replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;"); }
function esc_attr(s) { return s.replace(/&/g, "&amp;").replace(/"/g, "&quot;"); }


/***********
 ** Nodes **
 ***********/

class Event {
	constructor(type, init) {
		this.type = type; init = init || {};
		this.bubbles = !!init.bubbles; this.cancelable = !!init.cancelable;
		this.detail = init.detail; this.defaultPrevented = false;
		this.target = null; this.currentTarget = null; this._stop = false;
		this.timeStamp = G.performance ? G.performance.now() : 0;
	}
	preventDefault() { this.defaultPrevented = true; }
	stopPropagation() { this._stop = true; }
	stopImmediatePropagation() { this._stop = true; }
}
class CustomEvent extends Event {}

class EventTarget {
	addEventListener(type, fn, opt) {
		if (!fn) return;
		const l = this._listeners || (this._listeners = {});
		(l[type] || (l[type] = [])).push({ fn: fn, once: !!(opt && opt.once) });
	}
	removeEventListener(type, fn) {
		const l = this._listeners && this._listeners[type];
		if (l) this._listeners[type] = l.filter(function (e) { return e.fn !== fn; });
	}
	dispatchEvent(ev) {
		if (!ev.target) ev.target = this;
		let node = this;
		while (node) {
			ev.currentTarget = node;
			const l = node._listeners && node._listeners[ev.type];
			if (l) for (const e of l.slice()) {
				if (e.once) node.removeEventListener(ev.type, e.fn);
				safe(function () {
					if (typeof e.fn === "function") e.fn.call(node, ev);
					else if (e.fn && typeof e.fn.handleEvent === "function") e.fn.handleEvent(ev);
				});
			}
			const h = node["on" + ev.type];
			if (typeof h === "function") safe(function () { h.call(node, ev); });
			if (!ev.bubbles || ev._stop) break;
			node = node.parentNode || (node === G.document ? G : null);
		}
		return !ev.defaultPrevented;
	}
}

class Node extends EventTarget {
	constructor(type, name) {
		super();
		this.nodeType = type; this.nodeName = name;
		this.parentNode = null; this.childNodes = [];
	}
	get ownerDocument()   { return G.document; }
	get firstChild()      { return this.childNodes[0] || null; }
	get lastChild()       { return this.childNodes[this.childNodes.length - 1] || null; }
	get parentElement()   { return this.parentNode && this.parentNode.nodeType === 1 ? this.parentNode : null; }
	get isConnected()     { let n = this; while (n.parentNode) n = n.parentNode; return n === G.document; }
	get nextSibling()     { const p = this.parentNode; if (!p) return null; return p.childNodes[p.childNodes.indexOf(this) + 1] || null; }
	get previousSibling() { const p = this.parentNode; if (!p) return null; return p.childNodes[p.childNodes.indexOf(this) - 1] || null; }
	hasChildNodes()       { return this.childNodes.length > 0; }
	getRootNode()         { let n = this; while (n.parentNode) n = n.parentNode; return n; }
	isSameNode(o)         { return this === o; }
	isEqualNode(o)        { return !!o && serialize(this) === serialize(o); }
	normalize()           {}
	compareDocumentPosition(o) {
		if (o === this) return 0;
		if (this.contains(o)) return 20;   /* contained by, following */
		if (o.contains && o.contains(this)) return 10;
		const all = collect(G.document, function () { return true; }, []);
		return all.indexOf(o) > all.indexOf(this) ? 4 : 2;
	}
	lookupNamespaceURI() { return null; }
	get baseURI() { return G.location.href; }
	contains(n)           { while (n) { if (n === this) return true; n = n.parentNode; } return false; }

	get textContent() {
		if (this.nodeType === 3 || this.nodeType === 8) return this.data;
		let s = ""; for (const c of this.childNodes) if (c.nodeType !== 8) s += c.textContent; return s;
	}
	set textContent(v) {
		if (this.nodeType === 3 || this.nodeType === 8) { this.data = String(v); return; }
		this._clear();
		if (v !== null && v !== undefined && String(v) !== "") this.appendChild(new Text(String(v)));
	}
	get nodeValue() { return this.nodeType === 3 || this.nodeType === 8 ? this.data : null; }
	set nodeValue(v) { if (this.nodeType === 3 || this.nodeType === 8) this.data = String(v); }

	_clear() { for (const c of this.childNodes) c.parentNode = null; this.childNodes = []; }

	_adopt(n) {
		if (n.nodeType === 11) { const kids = n.childNodes.slice(); n._clear(); return kids; }
		if (n.parentNode) n.parentNode.removeChild(n);
		return [n];
	}
	appendChild(n) {
		for (const k of this._adopt(n)) { k.parentNode = this; this.childNodes.push(k); inserted(k); }
		return n;
	}
	insertBefore(n, ref) {
		if (!ref) return this.appendChild(n);
		const kids = this._adopt(n);
		const i = this.childNodes.indexOf(ref);
		if (i < 0) throw new Error("NotFoundError");
		for (const k of kids) k.parentNode = this;
		this.childNodes.splice(i, 0, ...kids);
		for (const k of kids) inserted(k);
		return n;
	}
	removeChild(n) {
		const i = this.childNodes.indexOf(n);
		if (i < 0) throw new Error("NotFoundError");
		this.childNodes.splice(i, 1); n.parentNode = null; return n;
	}
	replaceChild(n, old) { this.insertBefore(n, old); return this.removeChild(old); }
	remove()             { if (this.parentNode) this.parentNode.removeChild(this); }

	_nodes(args) { return args.map(function (a) { return typeof a === "string" ? new Text(a) : a; }); }
	append(...a)  { for (const n of this._nodes(a)) this.appendChild(n); }
	prepend(...a) { const f = this.firstChild; for (const n of this._nodes(a)) this.insertBefore(n, f); }
	before(...a)  { if (this.parentNode) for (const n of this._nodes(a)) this.parentNode.insertBefore(n, this); }
	after(...a)   { const p = this.parentNode, nx = this.nextSibling; if (p) for (const n of this._nodes(a)) p.insertBefore(n, nx); }
	replaceWith(...a) { if (this.parentNode) { this.before(...a); this.remove(); } }
	replaceChildren(...a) { this._clear(); this.append(...a); }

	cloneNode(deep) {
		let c;
		if (this.nodeType === 3) c = new Text(this.data);
		else if (this.nodeType === 8) c = new Comment(this.data);
		else if (this.nodeType === 11) c = new DocumentFragment();
		else { c = new Element(this.localName); c.attrs = this.attrs.map(function (a) { return [a[0], a[1]]; }); }
		if (deep) for (const k of this.childNodes) c.appendChild(k.cloneNode(true));
		return c;
	}
}

class Text extends Node {
	constructor(d) { super(3, "#text"); this.data = d; }
	get wholeText() { return this.data; }
	get length() { return this.data.length; }
}
class Comment extends Node { constructor(d) { super(8, "#comment"); this.data = d; } }
class DocumentFragment extends Node {
	constructor() { super(11, "#document-fragment"); }
	querySelector(s)    { return query(this, s, true); }
	querySelectorAll(s) { return query(this, s, false); }
	getElementById(id)  { return find(this, function (e) { return e.getAttribute("id") === id; }); }
	get children()      { return this.childNodes.filter(function (c) { return c.nodeType === 1; }); }
}

function find(root, pred) {
	for (const c of root.childNodes) {
		if (c.nodeType !== 1) continue;
		if (pred(c)) return c;
		const r = find(c, pred); if (r) return r;
	}
	return null;
}
function collect(root, pred, out) {
	for (const c of root.childNodes) {
		if (c.nodeType !== 1) continue;
		if (pred(c)) out.push(c);
		collect(c, pred, out);
	}
	return out;
}

class ClassList {
	constructor(el) { this.el = el; }
	_get() { return (this.el.getAttribute("class") || "").split(/\s+/).filter(Boolean); }
	_set(l) { this.el.setAttribute("class", l.join(" ")); }
	get length() { return this._get().length; }
	item(i) { return this._get()[i] || null; }
	contains(c) { return this._get().indexOf(c) >= 0; }
	add(...c) { const l = this._get(); for (const x of c) if (l.indexOf(x) < 0) l.push(x); this._set(l); }
	remove(...c) { this._set(this._get().filter(function (x) { return c.indexOf(x) < 0; })); }
	toggle(c, force) {
		const has = this.contains(c), want = force === undefined ? !has : !!force;
		if (want && !has) this.add(c); if (!want && has) this.remove(c); return want;
	}
	replace(a, b) { if (!this.contains(a)) return false; this.remove(a); this.add(b); return true; }
	toString() { return this.el.getAttribute("class") || ""; }
	forEach(fn) { this._get().forEach(fn); }
	[Symbol.iterator]() { return this._get()[Symbol.iterator](); }
}

/* style: properties are kept; display:none and visibility:hidden reach W1 as attributes */
function make_style(el) {
	const data = {};
	const target = {
		setProperty(k, v) { data[k] = String(v); sync(); },
		getPropertyValue(k) { return data[k] || ""; },
		removeProperty(k) { delete data[k]; sync(); },
		get cssText() { return Object.keys(data).map(function (k) { return k + ": " + data[k]; }).join("; "); },
		set cssText(v) { for (const k in data) delete data[k]; parse(String(v)); sync(); }
	};
	function css_name(p) { return p.replace(/[A-Z]/g, function (m) { return "-" + m.toLowerCase(); }); }
	function parse(s) {
		for (const decl of s.split(";")) {
			const i = decl.indexOf(":"); if (i < 0) continue;
			const k = decl.slice(0, i).trim().toLowerCase(), v = decl.slice(i + 1).trim();
			if (k) data[k] = v;
		}
	}
	function sync() { el._set_attr_raw("style", target.cssText); }
	parse(el.getAttribute("style") || "");
	return new Proxy(target, {
		get(t, p) { if (p in t) return t[p]; if (typeof p !== "string") return undefined; return data[css_name(p)] || ""; },
		set(t, p, v) {
			if (p === "cssText") { t.cssText = v; return true; }
			const k = css_name(String(p));
			if (v === null || v === "") delete data[k]; else data[k] = String(v);
			sync(); return true;
		}
	});
}

class Element extends Node {
	constructor(name) {
		name = String(name).toLowerCase();
		super(1, name.toUpperCase());
		this.localName = name; this.attrs = [];
	}
	get tagName() { return this.nodeName; }
	get namespaceURI() { return "http://www.w3.org/1999/xhtml"; }

	getAttribute(k) { k = String(k).toLowerCase(); for (const a of this.attrs) if (a[0] === k) return a[1]; return null; }
	hasAttribute(k) { return this.getAttribute(k) !== null; }
	_set_attr_raw(k, v) {
		for (const a of this.attrs) if (a[0] === k) { a[1] = v; return; }
		this.attrs.push([k, v]);
	}
	setAttribute(k, v) {
		k = String(k).toLowerCase(); v = String(v);
		this._set_attr_raw(k, v);
		if (k === "style") this._style = null;
	}
	removeAttribute(k) { k = String(k).toLowerCase(); this.attrs = this.attrs.filter(function (a) { return a[0] !== k; }); if (k === "style") this._style = null; }
	toggleAttribute(k, f) { const h = this.hasAttribute(k), w = f === undefined ? !h : !!f; if (w) this.setAttribute(k, ""); else this.removeAttribute(k); return w; }
	get attributes() { return this.attrs.map(function (a) { return { name: a[0], value: a[1], nodeName: a[0], nodeValue: a[1] }; }); }
	getAttributeNames() { return this.attrs.map(function (a) { return a[0]; }); }

	get id() { return this.getAttribute("id") || ""; }
	set id(v) { this.setAttribute("id", v); }
	get className() { return this.getAttribute("class") || ""; }
	set className(v) { this.setAttribute("class", v); }
	get classList() { return this._cl || (this._cl = new ClassList(this)); }
	get style() { return this._style || (this._style = make_style(this)); }
	set style(v) { this.setAttribute("style", v); }
	get dataset() {
		const el = this;
		return new Proxy({}, {
			get(t, p) { return typeof p === "string" ? (el.getAttribute("data-" + p.replace(/[A-Z]/g, function (m) { return "-" + m.toLowerCase(); })) ?? undefined) : undefined; },
			set(t, p, v) { el.setAttribute("data-" + String(p).replace(/[A-Z]/g, function (m) { return "-" + m.toLowerCase(); }), v); return true; }
		});
	}
	get hidden() { return this.hasAttribute("hidden"); }
	set hidden(v) { if (v) this.setAttribute("hidden", ""); else this.removeAttribute("hidden"); }

	get children() { return this.childNodes.filter(function (c) { return c.nodeType === 1; }); }
	get childElementCount() { return this.children.length; }
	get firstElementChild() { return this.children[0] || null; }
	get lastElementChild() { const c = this.children; return c[c.length - 1] || null; }
	get nextElementSibling() { let n = this.nextSibling; while (n && n.nodeType !== 1) n = n.nextSibling; return n; }
	get previousElementSibling() { let n = this.previousSibling; while (n && n.nodeType !== 1) n = n.previousSibling; return n; }

	get innerHTML() { return this.childNodes.map(serialize).join(""); }
	set innerHTML(v) {
		this._clear();
		const frag = parse_fragment(String(v), this.localName);
		this.appendChild(frag);
	}
	get outerHTML() { return serialize(this); }
	set outerHTML(v) { if (this.parentNode) { const f = parse_fragment(String(v), "div"); this.parentNode.replaceChild(f, this); } }
	get innerText() { return this.textContent; }
	set innerText(v) { this.textContent = v; }
	insertAdjacentHTML(pos, html) {
		const f = parse_fragment(String(html), "div");
		this._insert_adjacent(pos, f);
	}
	insertAdjacentElement(pos, el) { this._insert_adjacent(pos, el); return el; }
	insertAdjacentText(pos, t) { this._insert_adjacent(pos, new Text(String(t))); }
	_insert_adjacent(pos, n) {
		switch (String(pos).toLowerCase()) {
		case "beforebegin": if (this.parentNode) this.parentNode.insertBefore(n, this); break;
		case "afterbegin":  this.insertBefore(n, this.firstChild); break;
		case "beforeend":   this.appendChild(n); break;
		case "afterend":    if (this.parentNode) this.parentNode.insertBefore(n, this.nextSibling); break;
		}
	}

	getElementsByTagName(t) { t = String(t).toLowerCase(); return collect(this, function (e) { return t === "*" || e.localName === t; }, []); }
	getElementsByClassName(c) { const want = String(c).split(/\s+/).filter(Boolean); return collect(this, function (e) { return want.every(function (w) { return e.classList.contains(w); }); }, []); }
	querySelector(s) { return query(this, s, true); }
	querySelectorAll(s) { return query(this, s, false); }
	matches(s) { return matches_list(this, parse_selector(s)); }
	closest(s) { const sel = parse_selector(s); let n = this; while (n && n.nodeType === 1) { if (matches_list(n, sel)) return n; n = n.parentNode; } return null; }

	/* attributes as properties for the usual cases */
	get href() { return resolve(this.getAttribute("href") || ""); }
	set href(v) { this.setAttribute("href", v); }
	get src() { return resolve(this.getAttribute("src") || ""); }
	set src(v) { this.setAttribute("src", v); }
	get value() { return this.getAttribute("value") || ""; }
	set value(v) { this.setAttribute("value", v); }
	get title() { return this.getAttribute("title") || ""; }
	set title(v) { this.setAttribute("title", v); }
	get alt() { return this.getAttribute("alt") || ""; }
	set alt(v) { this.setAttribute("alt", v); }
	get name() { return this.getAttribute("name") || ""; }
	set name(v) { this.setAttribute("name", v); }
	get type() { return this.getAttribute("type") || ""; }
	set type(v) { this.setAttribute("type", v); }
	get rel() { return this.getAttribute("rel") || ""; }
	set rel(v) { this.setAttribute("rel", v); }
	get content() {
		if (this.localName === "template") return this._content || (this._content = parse_fragment(this.innerHTML, "div"));
		return this.getAttribute("content") || "";
	}
	get checked() { return this.hasAttribute("checked"); }
	set checked(v) { this.toggleAttribute("checked", !!v); }
	get disabled() { return this.hasAttribute("disabled"); }
	set disabled(v) { this.toggleAttribute("disabled", !!v); }

	/* no layout: sizes are plausible numbers so scripts do not divide by zero */
	getBoundingClientRect() { return { x: 0, y: 0, top: 0, left: 0, right: 1024, bottom: 20, width: 1024, height: 20 }; }
	getClientRects() { return [this.getBoundingClientRect()]; }
	get offsetWidth() { return 1024; } get offsetHeight() { return 20; }
	get clientWidth() { return 1024; } get clientHeight() { return 20; }
	get scrollWidth() { return 1024; } get scrollHeight() { return 20; }
	get offsetTop() { return 0; } get offsetLeft() { return 0; } get offsetParent() { return this.parentElement; }
	/* audio and video: nothing plays in the script cell, but pages can use the elements */
	play() { return Promise.resolve(); } pause() { this._paused = true; } load() {} fastSeek() {}
	canPlayType() { return ""; } addTextTrack() { return { cues: [], mode: "disabled", addCue() {}, removeCue() {} }; }
	get textTracks() { const t = []; t.addEventListener = t.removeEventListener = function () {}; return t; }
	get audioTracks() { return []; } get videoTracks() { return []; }
	get paused() { return this._paused !== false; } get ended() { return false; } get readyState() { return 0; }
	get currentTime() { return this._t || 0; } set currentTime(v) { this._t = +v || 0; }
	get duration() { return NaN; } get buffered() { return { length: 0, start() { return 0; }, end() { return 0; } }; }
	get muted() { return this.hasAttribute("muted"); } set muted(v) { this.toggleAttribute("muted", !!v); }
	get volume() { return 1; } set volume(v) {} get playbackRate() { return 1; } set playbackRate(v) {}
	get videoWidth() { return 0; } get videoHeight() { return 0; }
	scroll() {} scrollTo() {} scrollBy() {}
	get scrollTop() { return this._st || 0; } set scrollTop(v) { this._st = +v || 0; }
	get scrollLeft() { return this._sl || 0; } set scrollLeft(v) { this._sl = +v || 0; }
	get clientTop() { return 0; } get clientLeft() { return 0; }
	checkVisibility() { return true; } requestFullscreen() { return Promise.reject(new Error("no")); }
	hasPointerCapture() { return false; } getAnimations() { return []; }
	computedStyleMap() { return new Map(); }
	scrollIntoView() {} focus() {} blur() {} click() { this.dispatchEvent(new Event("click", { bubbles: true })); }
	attachShadow() { const f = new DocumentFragment(); this._shadow = f; f.host = this; return f; }
	get shadowRoot() { return this._shadow || null; }
	animate() { return { finished: Promise.resolve(), cancel() {}, play() {}, pause() {} }; }
	setPointerCapture() {} releasePointerCapture() {}
}

function serialize(n) {
	if (n.nodeType === 3) {
		const p = n.parentNode && n.parentNode.localName;
		return p && RAW.has(p) && p !== "textarea" && p !== "title" ? n.data : esc_text(n.data);
	}
	if (n.nodeType === 8) return "<!--" + n.data + "-->";
	if (n.nodeType === 11 || n.nodeType === 9) return n.childNodes.map(serialize).join("");
	let s = "<" + n.localName;
	for (const a of n.attrs) s += " " + a[0] + (a[1] === "" ? "" : "=\"" + esc_attr(a[1]) + "\"");
	s += ">";
	if (VOID.has(n.localName)) return s;
	const kids = n._shadow ? n._shadow.childNodes.concat(n.childNodes) : n.childNodes;
	return s + kids.map(serialize).join("") + "</" + n.localName + ">";
}


/****************
 ** HTML parser **
 ****************/

/* implied end tags: opening 'tag' closes these if they are open */
const IMPLIED = {
	li: ["li"], dt: ["dt", "dd"], dd: ["dt", "dd"], tr: ["tr", "td", "th"], td: ["td", "th"], th: ["td", "th"],
	option: ["option"], thead: ["tbody", "tfoot", "thead"], tbody: ["tbody", "thead", "tfoot"], tfoot: ["tbody", "thead"]
};

function parse_into(root, html, on_script) {
	const stack = [root];
	const top = function () { return stack[stack.length - 1]; };
	let i = 0;
	const n = html.length;

	function text(t) {
		if (!t) return;
		const p = top(), last = p.lastChild;
		if (last && last.nodeType === 3) last.data += t; else p.appendChild(new Text(t));
	}
	function close(name) {
		for (let k = stack.length - 1; k > 0; k--)
			if (stack[k].localName === name) { stack.length = k; return true; }
		return false;
	}
	function in_scope(name) { for (let k = stack.length - 1; k > 0; k--) if (stack[k].localName === name) return true; return false; }

	while (i < n) {
		const lt = html.indexOf("<", i);
		if (lt < 0) { text(decode(html.slice(i))); break; }
		if (lt > i) text(decode(html.slice(i, lt)));
		i = lt;

		if (html.startsWith("<!--", i)) {
			const e = html.indexOf("-->", i + 4);
			const end = e < 0 ? n : e;
			top().appendChild(new Comment(html.slice(i + 4, end)));
			i = e < 0 ? n : e + 3; continue;
		}
		if (html[i + 1] === "!" || html[i + 1] === "?") {
			const e = html.indexOf(">", i); i = e < 0 ? n : e + 1; continue;
		}
		if (html[i + 1] === "/") {
			const m = /^<\/([a-zA-Z][a-zA-Z0-9:_-]*)[^>]*>/.exec(html.slice(i, i + 200));
			if (!m) { text("<"); i++; continue; }
			const name = m[1].toLowerCase();
			if (name === "p" && !in_scope("p")) top().appendChild(new Element("p")); /* </p> without <p> */
			else close(name);
			i += m[0].length; continue;
		}

		const m = /^<([a-zA-Z][a-zA-Z0-9:_-]*)/.exec(html.slice(i, i + 100));
		if (!m) { text("<"); i++; continue; }
		const name = m[1].toLowerCase();
		let j = i + m[0].length;
		const el = new Element(name);

		/* attributes */
		const attr_re = /\s*([^\s"'>\/=]+)(?:\s*=\s*("[^"]*"|'[^']*'|[^\s>]*))?/y;
		let self_close = false;
		while (j < n) {
			while (j < n && /\s/.test(html[j])) j++;
			if (html[j] === ">") { j++; break; }
			if (html[j] === "/" ) { if (html[j + 1] === ">") { self_close = true; j += 2; break; } j++; continue; }
			attr_re.lastIndex = j;
			const a = attr_re.exec(html);
			if (!a || a[0].length === 0) { j++; continue; }
			let v = a[2] === undefined ? "" : a[2];
			if (v[0] === "\"" || v[0] === "'") v = v.slice(1, -1);
			const k = a[1].toLowerCase();
			if (el.getAttribute(k) === null) el.attrs.push([k, decode(v)]);
			j = attr_re.lastIndex;
		}

		if (CLOSES_P.has(name) && in_scope("p")) close("p");
		const implied = IMPLIED[name];
		if (implied) {
			/* only within the nearest list or table */
			for (let k = stack.length - 1; k > 0; k--) {
				const t = stack[k].localName;
				if (implied.indexOf(t) >= 0) { stack.length = k; break; }
				if (t === "ul" || t === "ol" || t === "dl" || t === "table" || t === "select") break;
			}
		}

		top().appendChild(el);
		i = j;

		if (VOID.has(name) || self_close) continue;

		if (RAW.has(name)) {
			const re = new RegExp("</" + name + "\\s*>", "ig");
			re.lastIndex = i;
			const e = re.exec(html);
			const end = e ? e.index : n;
			const body = html.slice(i, end);
			if (body) el.appendChild(new Text(name === "textarea" || name === "title" ? decode(body) : body));
			i = e ? end + e[0].length : n;
			if (name === "script") {
				if (on_script) on_script(el);
				else el._w1_done = true;   /* scripts that come with innerHTML do not run */
			}
			continue;
		}
		stack.push(el);
	}
}

/*
 * Scripts that scripts insert while the page runs (code split into parts that
 * are loaded later) run as in a browser: fetched like any other request, then
 * run, then their load event
 */
let dynamic_scripts = false;

function inserted(n) {
	if (!dynamic_scripts || n.nodeType !== 1) return;
	if (n.localName === "script" && !n._w1_done && n.isConnected) load_script(n);
	for (const c of n.childNodes) if (c.nodeType === 1) inserted(c);
}

function load_script(el) {
	el._w1_done = true;
	if (!script_runs(el)) return;
	const src = el.getAttribute("src");
	const run = function (code, name) {
		G.__w1_current_script = el;
		safe(function () { G.__w1_eval(code, name); G.__w1_ran++; });
		G.__w1_current_script = null;
		el.dispatchEvent(new Event("load"));
	};
	if (!src) { const code = el.textContent; if (code && code.trim()) run(code, "inline"); return; }
	const url = resolve(src);
	const known = G.__w1_scripts && Object.prototype.hasOwnProperty.call(G.__w1_scripts, url) ? G.__w1_scripts[url] : null;
	if (known !== null) { set_timer(function () { run(known, url); }, 0, [], false); return; }
	const ok = request(url, function (status, text) {
		if (status >= 200 && status < 300 && text) run(text, url);
		else el.dispatchEvent(new Event("error"));
	});
	if (!ok) set_timer(function () { el.dispatchEvent(new Event("error")); }, 0, [], false);
}

function parse_fragment(html, context) {
	const f = new DocumentFragment();
	parse_into(f, html, null);
	return f;
}


/***************
 ** Selectors **
 ***************/

/* tag, #id, .class, [attr], [attr=v], [attr^=v], [attr$=v], [attr*=v], [attr~=v], :not(x),
   :first-child, :last-child, descendant " ", child ">", sibling "+" "~", groups "," */
const sel_cache = new Map();

function parse_selector(s) {
	s = String(s).trim();
	if (sel_cache.has(s)) return sel_cache.get(s);
	const groups = [];
	for (const g of split_top(s, ",")) {
		const parts = []; let comb = " ";
		const re = /\s*([>+~])\s*|\s+|([^\s>+~]+(?:\([^)]*\)[^\s>+~]*)*)/g;
		let m;
		const str = g.trim();
		while ((m = re.exec(str))) {
			if (m[1]) comb = m[1];
			else if (m[2]) { parts.push({ comb: comb, simple: parse_simple(m[2]) }); comb = " "; }
			else if (m[0].trim() === "" && parts.length) comb = " ";
			if (m[0].length === 0) re.lastIndex++;
		}
		groups.push(parts);
	}
	sel_cache.set(s, groups);
	return groups;
}

function split_top(s, ch) {
	const out = []; let depth = 0, b = 0;
	for (let i = 0; i < s.length; i++) {
		const c = s[i];
		if (c === "(" || c === "[") depth++;
		else if (c === ")" || c === "]") depth--;
		else if (c === ch && depth === 0) { out.push(s.slice(b, i)); b = i + 1; }
	}
	out.push(s.slice(b));
	return out;
}

function parse_simple(s) {
	const t = { tag: null, id: null, cls: [], attrs: [], pseudo: [] };
	const re = /^(\*|[a-zA-Z][\w-]*)|#([\w-]+)|\.([\w-]+)|\[\s*([\w:-]+)\s*(?:([~^$*|]?=)\s*("[^"]*"|'[^']*'|[^\]]*))?\s*\]|:([\w-]+)(?:\(([^)]*)\))?/g;
	let m;
	while ((m = re.exec(s))) {
		if (m[0].length === 0) { re.lastIndex++; continue; }
		if (m[1]) { if (m[1] !== "*") t.tag = m[1].toLowerCase(); }
		else if (m[2]) t.id = m[2];
		else if (m[3]) t.cls.push(m[3]);
		else if (m[4]) {
			let v = m[6]; if (v && (v[0] === "\"" || v[0] === "'")) v = v.slice(1, -1);
			t.attrs.push({ k: m[4].toLowerCase(), op: m[5] || null, v: v === undefined ? null : v });
		}
		else if (m[7]) t.pseudo.push({ name: m[7], arg: m[8] });
	}
	return t;
}

function match_simple(el, t) {
	if (t.tag && el.localName !== t.tag) return false;
	if (t.id && el.getAttribute("id") !== t.id) return false;
	for (const c of t.cls) if (!el.classList.contains(c)) return false;
	for (const a of t.attrs) {
		const v = el.getAttribute(a.k);
		if (v === null) return false;
		if (!a.op) continue;
		switch (a.op) {
		case "=":  if (v !== a.v) return false; break;
		case "^=": if (!v.startsWith(a.v)) return false; break;
		case "$=": if (!v.endsWith(a.v)) return false; break;
		case "*=": if (v.indexOf(a.v) < 0) return false; break;
		case "~=": if (v.split(/\s+/).indexOf(a.v) < 0) return false; break;
		case "|=": if (v !== a.v && !v.startsWith(a.v + "-")) return false; break;
		}
	}
	for (const p of t.pseudo) {
		const parent = el.parentNode;
		const sibs = parent ? parent.childNodes.filter(function (c) { return c.nodeType === 1; }) : [el];
		switch (p.name) {
		case "first-child": if (sibs[0] !== el) return false; break;
		case "last-child":  if (sibs[sibs.length - 1] !== el) return false; break;
		case "only-child":  if (sibs.length !== 1) return false; break;
		case "not":         if (matches_list(el, parse_selector(p.arg || ""))) return false; break;
		case "nth-child": {
			const idx = sibs.indexOf(el) + 1, a = (p.arg || "").trim();
			if (a === "odd" ? idx % 2 !== 1 : a === "even" ? idx % 2 !== 0 : /^\d+$/.test(a) ? idx !== +a : false) return false;
			break;
		}
		case "scope": case "root": break;
		default: break;   /* :hover and the like: treat as matching */
		}
	}
	return true;
}

function match_parts(el, parts, k) {
	if (!match_simple(el, parts[k].simple)) return false;
	if (k === 0) return true;
	const comb = parts[k].comb;
	if (comb === ">") return el.parentNode && el.parentNode.nodeType === 1 && match_parts(el.parentNode, parts, k - 1);
	if (comb === "+") { const p = el.previousElementSibling; return !!p && match_parts(p, parts, k - 1); }
	if (comb === "~") { let p = el.previousElementSibling; while (p) { if (match_parts(p, parts, k - 1)) return true; p = p.previousElementSibling; } return false; }
	let p = el.parentNode;
	while (p && p.nodeType === 1) { if (match_parts(p, parts, k - 1)) return true; p = p.parentNode; }
	return false;
}

function matches_list(el, groups) {
	for (const parts of groups) if (parts.length && match_parts(el, parts, parts.length - 1)) return true;
	return false;
}

function query(root, s, first) {
	let groups;
	try { groups = parse_selector(s); } catch (e) { return first ? null : []; }
	if (first) return find(root, function (e) { return matches_list(e, groups); });
	return collect(root, function (e) { return matches_list(e, groups); }, []);
}


/**************
 ** Document **
 **************/

class Document extends Node {
	constructor() {
		super(9, "#document");
		this.readyState = "loading";
		this._cookie = "";
	}
	get documentElement() { return this.childNodes.find(function (c) { return c.nodeType === 1; }) || null; }
	get head() { return find(this, function (e) { return e.localName === "head"; }); }
	get body() { return find(this, function (e) { return e.localName === "body"; }); }
	get title() { const t = find(this, function (e) { return e.localName === "title"; }); return t ? t.textContent : ""; }
	set title(v) {
		let t = find(this, function (e) { return e.localName === "title"; });
		if (!t && this.head) { t = new Element("title"); this.head.appendChild(t); }
		if (t) t.textContent = v;
	}
	get cookie() { return this._cookie; }
	set cookie(v) { /* kept for this page only */ this._cookie = (this._cookie ? this._cookie + "; " : "") + String(v).split(";")[0]; }
	get location() { return G.location; }
	get defaultView() { return G; }
	get visibilityState() { return "visible"; }
	get hidden() { return false; }
	get currentScript() { return G.__w1_current_script || null; }
	get referrer() { return ""; }
	get URL() { return G.location.href; }
	get domain() { return G.location.hostname; }
	get characterSet() { return "UTF-8"; }
	get compatMode() { return "CSS1Compat"; }
	get activeElement() { return this.body; }
	get scripts() { return this.getElementsByTagName("script"); }
	/* fonts: none are drawn, all count as loaded at once */
	get fonts() {
		if (!this._fonts) {
			const set = new Set();
			this._fonts = Object.assign(new EventTarget(), {
				status: "loaded", ready: Promise.resolve(null),
				add(f) { set.add(f); return this; }, delete(f) { return set.delete(f); }, clear() { set.clear(); },
				has(f) { return set.has(f); }, check() { return true; },
				load() { return Promise.resolve([]); }, forEach(fn) { set.forEach(fn); },
				get size() { return set.size; }, [Symbol.iterator]() { return set.values(); }
			});
			this._fonts.ready = Promise.resolve(this._fonts);
		}
		return this._fonts;
	}
	get forms() { return this.getElementsByTagName("form"); }
	get images() { return this.getElementsByTagName("img"); }
	get links() { return collect(this, function (e) { return e.localName === "a" && e.hasAttribute("href"); }, []); }
	hasFocus() { return true; }

	createElement(t) { return new Element(t); }
	createElementNS(ns, t) { return new Element(String(t).split(":").pop()); }
	createTextNode(t) { return new Text(String(t)); }
	createComment(t) { return new Comment(String(t)); }
	createDocumentFragment() { return new DocumentFragment(); }
	createEvent() { return new Event(""); }
	createRange() { return { selectNodeContents() {}, setStart() {}, setEnd() {}, collapse() {},
	                         createContextualFragment: function (h) { return parse_fragment(String(h), "div"); },
	                         getBoundingClientRect() { return { top: 0, left: 0, width: 0, height: 0 }; } }; }
	createTreeWalker(root) { const all = collect(root, function () { return true; }, []); let i = -1;
	                         return { currentNode: root, nextNode() { i++; this.currentNode = all[i] || null; return this.currentNode; } }; }
	importNode(n, deep) { return n.cloneNode(deep); }
	adoptNode(n) { return n; }
	getElementById(id) { return find(this, function (e) { return e.getAttribute("id") === id; }); }
	getElementsByTagName(t) { t = String(t).toLowerCase(); return collect(this, function (e) { return t === "*" || e.localName === t; }, []); }
	getElementsByClassName(c) { const want = String(c).split(/\s+/).filter(Boolean); return collect(this, function (e) { return want.every(function (w) { return e.classList.contains(w); }); }, []); }
	getElementsByName(nm) { return collect(this, function (e) { return e.getAttribute("name") === nm; }, []); }
	querySelector(s) { return query(this, s, true); }
	querySelectorAll(s) { return query(this, s, false); }

	/* document.write while a script runs inserts after that script */
	write(...parts) {
		const html = parts.join("");
		const s = G.__w1_current_script;
		const f = parse_fragment(html, "body");
		if (s && s.parentNode) s.parentNode.insertBefore(f, s.nextSibling);
		else if (this.body) this.body.appendChild(f);
	}
	writeln(...parts) { this.write(parts.join("") + "\n"); }
	open() {} close() {}
	execCommand() { return false; }
}


/*************
 ** Helpers **
 *************/

function safe(fn) {
	try { return fn(); }
	catch (e) {
		const where = e && e.stack ? String(e.stack).split("\n").slice(0, 2).join(" ").trim() : "";
		G.__w1_errors.push((String(e && e.message || e) + (where ? " @ " + where : "")).slice(0, 300));
	}
}

function parse_url(s, base) {
	s = String(s).trim();
	const m = /^([a-zA-Z][a-zA-Z0-9+.-]*):(.*)$/.exec(s);
	let proto, rest;
	if (m) { proto = m[1].toLowerCase() + ":"; rest = m[2]; }
	else {
		if (!base) throw new TypeError("Invalid URL");
		const b = typeof base === "string" ? parse_url(base) : base;
		proto = b.protocol;
		if (s.startsWith("//")) rest = s;
		else if (s.startsWith("/")) rest = "//" + b.host + s;
		else if (s.startsWith("?")) rest = "//" + b.host + b.pathname + s;
		else if (s.startsWith("#")) rest = "//" + b.host + b.pathname + b.search + s;
		else if (s === "") rest = "//" + b.host + b.pathname + b.search;
		else {
			const dir = b.pathname.slice(0, b.pathname.lastIndexOf("/") + 1);
			rest = "//" + b.host + dir + s;
		}
	}
	const u = { protocol: proto, username: "", password: "", host: "", hostname: "", port: "", pathname: "", search: "", hash: "" };
	let r = rest;
	if (r.startsWith("//")) {
		r = r.slice(2);
		const e = r.search(/[\/?#]/);
		u.host = (e < 0 ? r : r.slice(0, e)).toLowerCase();
		r = e < 0 ? "" : r.slice(e);
		const at = u.host.lastIndexOf("@"); if (at >= 0) u.host = u.host.slice(at + 1);
		const c = u.host.lastIndexOf(":");
		u.hostname = c >= 0 && u.host.indexOf("]") < c ? u.host.slice(0, c) : u.host;
		u.port = c >= 0 && u.host.indexOf("]") < c ? u.host.slice(c + 1) : "";
	}
	const h = r.indexOf("#"); if (h >= 0) { u.hash = r.slice(h); r = r.slice(0, h); }
	const q = r.indexOf("?"); if (q >= 0) { u.search = r.slice(q); r = r.slice(0, q); }
	/* remove dot segments */
	const segs = []; for (const p of r.split("/")) { if (p === "..") segs.pop(); else if (p !== ".") segs.push(p); }
	u.pathname = (u.host && !r.startsWith("/") ? "/" : "") + segs.join("/");
	if (u.host && u.pathname === "") u.pathname = "/";
	return u;
}

class URLSearchParams {
	constructor(init) {
		this._p = [];
		if (typeof init === "string") {
			for (const kv of init.replace(/^\?/, "").split("&")) {
				if (!kv) continue;
				const i = kv.indexOf("=");
				const dec = function (x) { try { return decodeURIComponent(x.replace(/\+/g, " ")); } catch (e) { return x; } };
				this._p.push([dec(i < 0 ? kv : kv.slice(0, i)), dec(i < 0 ? "" : kv.slice(i + 1))]);
			}
		} else if (init && typeof init === "object") {
			for (const k of Object.keys(init)) this._p.push([k, String(init[k])]);
		}
	}
	get(k) { const e = this._p.find(function (p) { return p[0] === k; }); return e ? e[1] : null; }
	getAll(k) { return this._p.filter(function (p) { return p[0] === k; }).map(function (p) { return p[1]; }); }
	has(k) { return this._p.some(function (p) { return p[0] === k; }); }
	set(k, v) { this.delete(k); this._p.push([k, String(v)]); }
	append(k, v) { this._p.push([k, String(v)]); }
	delete(k) { this._p = this._p.filter(function (p) { return p[0] !== k; }); }
	forEach(fn) { for (const p of this._p) fn(p[1], p[0], this); }
	entries() { return this._p.map(function (p) { return [p[0], p[1]]; })[Symbol.iterator](); }
	keys() { return this._p.map(function (p) { return p[0]; })[Symbol.iterator](); }
	values() { return this._p.map(function (p) { return p[1]; })[Symbol.iterator](); }
	[Symbol.iterator]() { return this.entries(); }
	toString() { return this._p.map(function (p) { return encodeURIComponent(p[0]) + "=" + encodeURIComponent(p[1]); }).join("&"); }
}

class URL {
	constructor(s, base) { Object.assign(this, parse_url(s, base)); }
	get origin() { return this.protocol + "//" + this.host; }
	get href() { return this.protocol + (this.host ? "//" + this.host : "") + this.pathname + this.search + this.hash; }
	set href(v) { Object.assign(this, parse_url(v)); }
	get searchParams() {
		const u = this, p = new URLSearchParams(this.search);
		const sync = function () { const s = URLSearchParams.prototype.toString.call(p); u.search = s ? "?" + s : ""; };
		for (const m of ["set", "append", "delete"]) { const f = p[m]; p[m] = function () { f.apply(p, arguments); sync(); }; }
		return p;
	}
	toString() { return this.href; }
	toJSON() { return this.href; }
	static canParse(s, b) { try { parse_url(s, b); return true; } catch (e) { return false; } }
}

function resolve(s) { try { return new URL(s, G.location.href).href; } catch (e) { return s; } }

function storage() {
	const d = new Map();
	return {
		getItem(k) { return d.has(String(k)) ? d.get(String(k)) : null; },
		setItem(k, v) { d.set(String(k), String(v)); },
		removeItem(k) { d.delete(String(k)); },
		clear() { d.clear(); },
		key(i) { return Array.from(d.keys())[i] ?? null; },
		get length() { return d.size; }
	};
}

const B64 = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
function btoa(s) {
	s = String(s); let o = "";
	for (let i = 0; i < s.length; i += 3) {
		const a = s.charCodeAt(i), b = s.charCodeAt(i + 1), c = s.charCodeAt(i + 2);
		const n = (a << 16) | ((b || 0) << 8) | (c || 0);
		o += B64[(n >> 18) & 63] + B64[(n >> 12) & 63] + (isNaN(b) ? "=" : B64[(n >> 6) & 63]) + (isNaN(c) ? "=" : B64[n & 63]);
	}
	return o;
}
function atob(s) {
	s = String(s).replace(/[^A-Za-z0-9+/]/g, ""); let o = "";
	for (let i = 0; i < s.length; i += 4) {
		const n = (B64.indexOf(s[i]) << 18) | (B64.indexOf(s[i + 1]) << 12) | ((B64.indexOf(s[i + 2]) & 63) << 6) | (B64.indexOf(s[i + 3]) & 63);
		o += String.fromCharCode((n >> 16) & 255);
		if (i + 2 < s.length) o += String.fromCharCode((n >> 8) & 255);
		if (i + 3 < s.length) o += String.fromCharCode(n & 255);
	}
	return o;
}

class TextEncoder {
	encode(s) {
		s = String(s); const out = [];
		for (const ch of s) {
			let c = ch.codePointAt(0);
			if (c < 0x80) out.push(c);
			else if (c < 0x800) out.push(0xc0 | (c >> 6), 0x80 | (c & 63));
			else if (c < 0x10000) out.push(0xe0 | (c >> 12), 0x80 | ((c >> 6) & 63), 0x80 | (c & 63));
			else out.push(0xf0 | (c >> 18), 0x80 | ((c >> 12) & 63), 0x80 | ((c >> 6) & 63), 0x80 | (c & 63));
		}
		return new Uint8Array(out);
	}
	get encoding() { return "utf-8"; }
}
class TextDecoder {
	decode(b) {
		if (!b) return "";
		const a = b instanceof Uint8Array ? b : new Uint8Array(b.buffer || b);
		let s = "";
		for (let i = 0; i < a.length; ) {
			const c = a[i];
			let cp, n;
			if (c < 0x80) { cp = c; n = 1; }
			else if (c < 0xe0) { cp = ((c & 31) << 6) | (a[i + 1] & 63); n = 2; }
			else if (c < 0xf0) { cp = ((c & 15) << 12) | ((a[i + 1] & 63) << 6) | (a[i + 2] & 63); n = 3; }
			else { cp = ((c & 7) << 18) | ((a[i + 1] & 63) << 12) | ((a[i + 2] & 63) << 6) | (a[i + 3] & 63); n = 4; }
			s += String.fromCodePoint(cp); i += n;
		}
		return s;
	}
	get encoding() { return "utf-8"; }
}


/*************************
 ** Timers and the loop **
 *************************/

const timers = [];
let timer_seq = 1, now = 0;

function set_timer(fn, ms, args, repeat) {
	const id = timer_seq++;
	if (typeof fn !== "function") return id;
	ms = Math.max(0, +ms || 0);
	timers.push({ id: id, at: now + ms, fn: fn, args: args, every: repeat ? Math.max(ms, 10) : 0 });
	return id;
}
function clear_timer(id) { const i = timers.findIndex(function (t) { return t.id === id; }); if (i >= 0) timers.splice(i, 1); }

/* what the script cell cannot do over the network */
function no_network(what) {
	G.__w1_blocked++;
	return new TypeError(what + ": not available to page scripts in W1");
}

/*
 * Requests: the cell lists them, the web reader downloads them (GET only,
 * through page_fetch, at most MAX_REQUESTS per page) and delivers the answers
 */
const MAX_REQUESTS = 40;
const outstanding = new Map();   /* seq -> { url, done(status, text) } */
let request_seq = 0;

function request(url, done) {
	if (request_seq >= MAX_REQUESTS) return false;
	const seq = ++request_seq;
	outstanding.set(seq, { url: url, done: done });
	G.__w1_requested++;
	return true;
}

G.__w1_outstanding = function () {
	const out = [];
	for (const [seq, r] of outstanding) out.push([seq, r.url]);
	return out;
};

G.__w1_deliver = function (seq, status, text) {
	const r = outstanding.get(seq);
	if (!r) return;
	outstanding.delete(seq);
	if (status) G.__w1_answered++;
	safe(function () { r.done(status, text); });
	G.__w1_jobs();
};

G.__w1_continue = function (ms) {
	G.__w1_jobs();
	run_timers(now + (ms || 2000));
	return outstanding.size;
};

class Headers {
	constructor(init) {
		this._h = new Map();
		if (!init) return;
		if (init instanceof Headers) { for (const [k, v] of init) this.append(k, v); return; }
		if (Array.isArray(init)) { for (const kv of init) this.append(kv[0], kv[1]); return; }
		for (const k of Object.keys(init)) this.append(k, init[k]);
	}
	append(k, v) { k = String(k).toLowerCase(); v = String(v); this._h.set(k, this._h.has(k) ? this._h.get(k) + ", " + v : v); }
	set(k, v) { this._h.set(String(k).toLowerCase(), String(v)); }
	get(k) { const v = this._h.get(String(k).toLowerCase()); return v === undefined ? null : v; }
	has(k) { return this._h.has(String(k).toLowerCase()); }
	delete(k) { this._h.delete(String(k).toLowerCase()); }
	forEach(fn, self) { for (const [k, v] of this._h) fn.call(self, v, k, this); }
	entries() { return this._h.entries(); }
	keys() { return this._h.keys(); }
	values() { return this._h.values(); }
	getSetCookie() { return []; }
	[Symbol.iterator]() { return this._h.entries(); }
}

/* streams: enough for download bodies read chunk by chunk */
class ReadableStream {
	constructor(src) {
		this._chunks = []; this._closed = false; this._waiting = [];
		const self = this;
		const ctl = { enqueue(c) { self._chunks.push(c); self._wake(); }, close() { self._closed = true; self._wake(); },
		              error(e) { self._error = e; self._wake(); }, desiredSize: 1 };
		if (src && src.start) safe(function () { src.start(ctl); });
		this._pull = src && src.pull ? function () { return src.pull(ctl); } : null;
		this.locked = false;
	}
	_wake() { const w = this._waiting; this._waiting = []; for (const f of w) f(); }
	getReader() {
		const self = this; this.locked = true;
		return {
			read() {
				return new Promise(function (res, rej) {
					const take = function () {
						if (self._error) return rej(self._error);
						if (self._chunks.length) return res({ value: self._chunks.shift(), done: false });
						if (self._closed) return res({ value: undefined, done: true });
						if (self._pull) { const p = self._pull(); if (p && p.then) p.then(take, rej); else take(); return; }
						self._waiting.push(take);
					};
					take();
				});
			},
			releaseLock() { self.locked = false; }, cancel() { self._closed = true; return Promise.resolve(); },
			get closed() { return Promise.resolve(); }
		};
	}
	cancel() { this._closed = true; return Promise.resolve(); }
	pipeThrough(t) { return t && t.readable ? t.readable : this; }
	pipeTo() { return Promise.resolve(); }
	tee() { return [this, this]; }
	async *[Symbol.asyncIterator]() { const r = this.getReader(); for (;;) { const x = await r.read(); if (x.done) return; yield x.value; } }
}
class WritableStream { constructor() { } getWriter() { return { write() { return Promise.resolve(); }, close() { return Promise.resolve(); }, releaseLock() {}, ready: Promise.resolve() }; } }
class TransformStream { constructor() { this.readable = new ReadableStream(); this.writable = new WritableStream(); } }

class Response {
	constructor(status, text, url) {
		this.status = status; this.ok = status >= 200 && status < 300; this.url = url;
		this.statusText = this.ok ? "OK" : ""; this.redirected = false; this.type = "basic";
		this._text = text || ""; this.bodyUsed = false;
		this.headers = new Headers({ "content-type": /^\s*[\[{]/.test(text || "") ? "application/json" : "text/plain" });
	}
	get body() {
		const bytes = new TextEncoder().encode(this._text);
		return new ReadableStream({ start(c) { c.enqueue(bytes); c.close(); } });
	}
	text() { this.bodyUsed = true; return Promise.resolve(this._text); }
	json() { this.bodyUsed = true; const t = this._text; return new Promise(function (res) { res(JSON.parse(t)); }); }
	arrayBuffer() { return Promise.resolve(new TextEncoder().encode(this._text).buffer); }
	blob() { return Promise.resolve(new G.Blob([this._text])); }
	clone() { return new Response(this.status, this._text, this.url); }
}

class XMLHttpRequest extends EventTarget {
	constructor() {
		super(); this.readyState = 0; this.status = 0; this.statusText = ""; this.responseText = "";
		this.response = null; this.responseType = ""; this.responseURL = ""; this.timeout = 0; this.withCredentials = false;
		this.upload = new EventTarget();
	}
	open(m, u) { this._method = String(m || "GET").toUpperCase(); this._url = resolve(u); this.readyState = 1; }
	setRequestHeader() {} overrideMimeType() {} abort() { this._aborted = true; }
	getAllResponseHeaders() { return ""; } getResponseHeader() { return null; }
	_end(type) {
		this.readyState = 4;
		this.dispatchEvent(new Event("readystatechange"));
		this.dispatchEvent(new Event(type));
		this.dispatchEvent(new Event("loadend"));
	}
	send() {
		const x = this;
		const fail = function () { set_timer(function () { x._end("error"); }, 1, [], false); };
		if (this._method !== "GET" && this._method !== "HEAD") { no_network("XMLHttpRequest " + this._method); fail(); return; }
		const ok = request(this._url, function (status, text) {
			if (x._aborted) return;
			if (!status) { x._end("error"); return; }
			x.status = status; x.statusText = status === 200 ? "OK" : ""; x.responseURL = x._url;
			x.responseText = text;
			if (x.responseType === "json") { try { x.response = JSON.parse(text); } catch (e) { x.response = null; } }
			else x.response = text;
			x._end("load");
		});
		if (!ok) { no_network("XMLHttpRequest (request limit)"); fail(); }
	}
}

function w1_fetch(input, init) {
	const url = resolve(typeof input === "string" ? input : (input && input.url) || String(input));
	const method = String((init && init.method) || (input && input.method) || "GET").toUpperCase();
	if (method !== "GET" && method !== "HEAD") return Promise.reject(no_network("fetch " + method));
	return new Promise(function (res, rej) {
		const ok = request(url, function (status, text) {
			if (!status) rej(new TypeError("fetch: the download failed"));
			else res(new Response(status, text, url));
		});
		if (!ok) rej(no_network("fetch (request limit)"));
	});
}

/*
 * IndexedDB in memory, for this page only: web apps keep their state in it.
 * Requests complete on the next timer turn, as in a browser.
 */
function idb_request(fn, tx) {
	const req = new EventTarget();
	req.readyState = "pending"; req.result = undefined; req.error = null; req.transaction = tx || null;
	set_timer(function () {
		try { req.result = fn(); req.readyState = "done"; req.dispatchEvent(new Event("success")); }
		catch (e) { req.error = e; req.readyState = "done"; req.dispatchEvent(new Event("error")); }
		if (tx) tx._done();
	}, 0, [], false);
	if (tx) tx._pending++;
	return req;
}

class IDBKeyRange {
	static only(v) { return Object.assign(new IDBKeyRange(), { lower: v, upper: v }); }
	static lowerBound(v) { return Object.assign(new IDBKeyRange(), { lower: v }); }
	static upperBound(v) { return Object.assign(new IDBKeyRange(), { upper: v }); }
	static bound(a, b) { return Object.assign(new IDBKeyRange(), { lower: a, upper: b }); }
	includes(k) { return (this.lower === undefined || k >= this.lower) && (this.upper === undefined || k <= this.upper); }
}

function idb_matches(q, k) { return q === undefined || q === null ? true : q instanceof IDBKeyRange ? q.includes(k) : q === k; }

class IDBObjectStore {
	constructor(store, tx) { this._s = store; this.transaction = tx; this.name = store.name;
	                         this.keyPath = store.keyPath; this.autoIncrement = store.autoIncrement; this.indexNames = []; }
	_key(value, key) {
		if (key !== undefined) return key;
		if (this.keyPath) return String(this.keyPath).split(".").reduce(function (o, k) { return o == null ? o : o[k]; }, value);
		if (this.autoIncrement) return ++this._s.seq;
		throw new Error("DataError");
	}
	put(value, key) { const self = this; return idb_request(function () { const k = self._key(value, key);
	                  self._s.data.set(JSON.stringify(k), { k: k, v: structuredClone(value) }); return k; }, this.transaction); }
	add(value, key) { return this.put(value, key); }
	get(q) { const d = this._s.data; return idb_request(function () {
	         for (const e of d.values()) if (idb_matches(q, e.k)) return structuredClone(e.v); return undefined; }, this.transaction); }
	getKey(q) { const d = this._s.data; return idb_request(function () { for (const e of d.values()) if (idb_matches(q, e.k)) return e.k; }, this.transaction); }
	getAll(q, n) { const d = this._s.data; return idb_request(function () { const out = [];
	         for (const e of d.values()) if (idb_matches(q, e.k) && (!n || out.length < n)) out.push(structuredClone(e.v)); return out; }, this.transaction); }
	getAllKeys(q) { const d = this._s.data; return idb_request(function () { const out = []; for (const e of d.values()) if (idb_matches(q, e.k)) out.push(e.k); return out; }, this.transaction); }
	count(q) { const d = this._s.data; return idb_request(function () { let n = 0; for (const e of d.values()) if (idb_matches(q, e.k)) n++; return n; }, this.transaction); }
	delete(q) { const d = this._s.data; return idb_request(function () { for (const [s, e] of Array.from(d)) if (idb_matches(q, e.k)) d.delete(s); }, this.transaction); }
	clear() { const d = this._s.data; return idb_request(function () { d.clear(); }, this.transaction); }
	createIndex(name) { this.indexNames.push(name); return this; }
	index() { return this; }
	deleteIndex() {}
	openCursor() { const req = new EventTarget(); const d = Array.from(this._s.data.values()); let i = 0;
	               const step = function () { set_timer(function () {
	                   req.result = i < d.length ? { key: d[i].k, primaryKey: d[i].k, value: d[i].v, continue() { i++; step(); },
	                                                 delete() {}, update() {} } : null;
	                   req.dispatchEvent(new Event("success")); }, 0, [], false); };
	               step(); return req; }
	openKeyCursor() { return this.openCursor(); }
}

class IDBTransaction extends EventTarget {
	constructor(db, names, mode) { super(); this.db = db; this.mode = mode || "readonly"; this._names = names; this._pending = 0; this.error = null;
	                               const self = this; set_timer(function () { if (!self._pending) self._finish(); }, 1, [], false); }
	objectStore(n) { const st = this.db._stores.get(n); if (!st) throw new Error("NotFoundError"); return new IDBObjectStore(st, this); }
	_done() { this._pending--; const self = this; if (!this._pending) set_timer(function () { if (!self._pending) self._finish(); }, 0, [], false); }
	_finish() { if (this._finished) return; this._finished = true; this.dispatchEvent(new Event("complete")); }
	abort() { this.dispatchEvent(new Event("abort")); }
	commit() {}
	get objectStoreNames() { return this._names; }
}

class IDBDatabase extends EventTarget {
	constructor(name, version) { super(); this.name = name; this.version = version; this._stores = new Map(); }
	get objectStoreNames() { const n = Array.from(this._stores.keys()); n.contains = function (x) { return n.indexOf(x) >= 0; }; return n; }
	createObjectStore(name, opt) { const st = { name: name, keyPath: opt && opt.keyPath, autoIncrement: !!(opt && opt.autoIncrement), data: new Map(), seq: 0 };
	                               this._stores.set(name, st); return new IDBObjectStore(st, null); }
	deleteObjectStore(name) { this._stores.delete(name); }
	transaction(names, mode) { return new IDBTransaction(this, [].concat(names), mode); }
	close() {}
}

const idb_dbs = new Map();
const indexedDB = {
	open(name, version) {
		const req = new EventTarget();
		set_timer(function () {
			let db = idb_dbs.get(name);
			const old = db ? db.version : 0;
			const want = version || old || 1;
			if (!db) { db = new IDBDatabase(name, want); idb_dbs.set(name, db); }
			req.result = db;
			if (want > old) {
				db.version = want;
				req.transaction = new IDBTransaction(db, Array.from(db._stores.keys()), "versionchange");
				const ev = new Event("upgradeneeded"); ev.oldVersion = old; ev.newVersion = want;
				req.dispatchEvent(ev);
			}
			req.readyState = "done";
			req.dispatchEvent(new Event("success"));
		}, 0, [], false);
		return req;
	},
	deleteDatabase(name) { idb_dbs.delete(name); return idb_request(function () { return undefined; }); },
	databases() { return Promise.resolve(Array.from(idb_dbs.values()).map(function (d) { return { name: d.name, version: d.version }; })); },
	cmp(a, b) { return a < b ? -1 : a > b ? 1 : 0; }
};

const noop_observer = class { constructor(cb) { this.cb = cb; } observe() {} unobserve() {} disconnect() {} takeRecords() { return []; } };

/* all content counts as visible: lazy loaders show their content */
class IntersectionObserver {
	constructor(cb) { this.cb = cb; }
	observe(el) {
		const self = this;
		set_timer(function () { self.cb([{ target: el, isIntersecting: true, intersectionRatio: 1,
		                                   boundingClientRect: el.getBoundingClientRect() }], self); }, 0, [], false);
	}
	unobserve() {} disconnect() {} takeRecords() { return []; }
}


/***************************
 ** The page and its run **
 ***************************/

G.__w1_errors = [];
G.__w1_unhandled = function (e) {
	let text = "promise:";
	for (let c = e, depth = 0; c && depth < 4; c = c.cause, depth++) {   /* errors wrapped in errors */
		const where = c.stack ? String(c.stack).split("\n").slice(0, 2).join(" ").trim() : "";
		text += (depth ? " <- cause: " : " ") + String(c.message || c) + (where ? " @ " + where : "");
		if (typeof c !== "object") break;
	}
	G.__w1_errors.push(text.slice(0, 600));
};
G.__w1_blocked = 0;
G.__w1_requested = 0;
G.__w1_answered = 0;

function install(url) {
	const loc = new URL(url);
	const location = {
		get href() { return loc.href; }, set href(v) { G.__w1_navigate = resolve(v); },
		get protocol() { return loc.protocol; }, get host() { return loc.host; }, get hostname() { return loc.hostname; },
		get port() { return loc.port; }, get pathname() { return loc.pathname; }, get search() { return loc.search; },
		get hash() { return loc.hash; }, set hash(v) {}, get origin() { return loc.origin; },
		assign(v) { G.__w1_navigate = resolve(v); }, replace(v) { G.__w1_navigate = resolve(v); }, reload() {},
		toString() { return loc.href; }
	};
	const perf_start = 0;
	Object.assign(G, {
		window: G, self: G, globalThis: G, top: G, parent: G, frames: G, opener: null,
		Node, Element, HTMLElement: Element, HTMLDivElement: Element, HTMLAnchorElement: Element, HTMLImageElement: Element,
		HTMLScriptElement: Element, HTMLInputElement: Element, HTMLTemplateElement: Element, HTMLIFrameElement: Element,
		SVGElement: Element, Text, Comment, DocumentFragment, Document, Event, CustomEvent, EventTarget,
		KeyboardEvent: Event, MouseEvent: Event, FocusEvent: Event, UIEvent: Event, PopStateEvent: Event, MessageEvent: Event,
		URL, URLSearchParams, TextEncoder, TextDecoder, XMLHttpRequest,
		MutationObserver: noop_observer, ResizeObserver: noop_observer, PerformanceObserver: noop_observer,
		IntersectionObserver,
		location,
		navigator: { userAgent: "Mozilla/5.0 (compatible; HermOS-W1/0.5; scripts without network)", language: "en-US",
		             languages: ["en-US", "en"], platform: "HermOS", onLine: false, cookieEnabled: false,
		             hardwareConcurrency: 1, maxTouchPoints: 0, doNotTrack: "1", webdriver: false,
		             sendBeacon() { G.__w1_blocked++; return false; }, vendor: "", mediaDevices: undefined,
		             serviceWorker: undefined, clipboard: undefined,
		             permissions: { query() { return Promise.resolve({ state: "denied", onchange: null,
		                                                                addEventListener() {}, removeEventListener() {} }); } },
		             geolocation: { getCurrentPosition(ok, err) { if (err) set_timer(function () { err({ code: 1, message: "denied" }); }, 0, [], false); },
		                            watchPosition() { return 0; }, clearWatch() {} },
		             storage: { estimate() { return Promise.resolve({ quota: 0, usage: 0 }); }, persist() { return Promise.resolve(false); } } },
		screen: { width: 1280, height: 800, availWidth: 1280, availHeight: 800, colorDepth: 24, pixelDepth: 24 },
		innerWidth: 1280, innerHeight: 800, outerWidth: 1280, outerHeight: 800, devicePixelRatio: 1,
		scrollX: 0, scrollY: 0, pageXOffset: 0, pageYOffset: 0,
		history: { length: 1, state: null, pushState() {}, replaceState() {}, back() {}, forward() {}, go() {} },
		localStorage: storage(), sessionStorage: storage(),
		performance: { now() { return now - perf_start; }, mark() {}, measure() {}, getEntriesByType() { return []; },
		               getEntriesByName() { return []; }, timing: {}, timeOrigin: 0 },
		setTimeout(fn, ms, ...a) { return set_timer(fn, ms, a, false); },
		setInterval(fn, ms, ...a) { return set_timer(fn, ms, a, true); },
		clearTimeout: clear_timer, clearInterval: clear_timer,
		setImmediate(fn, ...a) { return set_timer(fn, 0, a, false); },
		requestAnimationFrame(fn) { return set_timer(function () { fn(now); }, 16, [], false); },
		cancelAnimationFrame: clear_timer,
		requestIdleCallback(fn) { return set_timer(function () { fn({ didTimeout: false, timeRemaining() { return 10; } }); }, 1, [], false); },
		cancelIdleCallback: clear_timer,
		queueMicrotask(fn) { Promise.resolve().then(fn); },
		fetch: w1_fetch, Response, ReadableStream, WritableStream, TransformStream,
		TextDecoderStream: TransformStream, TextEncoderStream: TransformStream,
		CompressionStream: TransformStream, DecompressionStream: TransformStream, 
		Request: class { constructor(u, o) { o = o || {}; this.url = resolve(typeof u === "string" ? u : u.url);
		                 this.method = String(o.method || (u && u.method) || "GET").toUpperCase();
		                 this.headers = new Headers(o.headers || (u && u.headers)); this.signal = o.signal || null; this.body = o.body || null; }
		                 clone() { return this; } },
		WebSocket: class { constructor() { throw no_network("WebSocket"); } },
		EventSource: class { constructor() { throw no_network("EventSource"); } },
		Worker: class { constructor() { throw new Error("W1 runs no workers"); } },
		matchMedia(q) { return { matches: /prefers-reduced-motion/.test(q), media: q, addListener() {}, removeListener() {},
		                         addEventListener() {}, removeEventListener() {}, onchange: null }; },
		getComputedStyle(el) { return el && el.style ? el.style : make_style(new Element("div")); },
		getSelection() { return { rangeCount: 0, removeAllRanges() {}, addRange() {}, toString() { return ""; } }; },
		scrollTo() {}, scroll() {}, scrollBy() {}, focus() {}, blur() {}, print() {}, stop() {},
		alert() {}, confirm() { return false; }, prompt() { return null; }, open() { return null; }, close() {},
		postMessage() {},
		atob, btoa,
		structuredClone(v) { return JSON.parse(JSON.stringify(v)); },
		console: G.console || { log() {}, warn() {}, error() {}, info() {}, debug() {} },
		CSS: { supports() { return false; }, escape(s) { return String(s).replace(/[^\w-]/g, "\\$&"); } },
		Image: class extends Element { constructor() { super("img"); } },
		Audio: class extends Element { constructor() { super("audio"); } play() { return Promise.resolve(); } pause() {} },
		crypto: { getRandomValues(a) { for (let i = 0; i < a.length; i++) a[i] = Math.floor(Math.random() * 256); return a; },
		          randomUUID() { return "10000000-1000-4000-8000-100000000000".replace(/[018]/g, function (c) {
		                         return (c ^ Math.random() * 16 >> c / 4).toString(16); }); } },
		customElements: { define() {}, get() { return undefined; }, whenDefined() { return new Promise(function () {}); } },
		Blob: class { constructor(parts) { this._t = (parts || []).join(""); this.size = this._t.length; } text() { return Promise.resolve(this._t); } },
		FormData: class { constructor() { this._d = []; } append(k, v) { this._d.push([k, v]); } get(k) { const e = this._d.find(function (p) { return p[0] === k; }); return e ? e[1] : null; } },
		AbortController: class { constructor() { this.signal = { aborted: false, addEventListener() {}, removeEventListener() {} }; } abort() { this.signal.aborted = true; } },
		Headers
	});
	/* the element classes scripts test against (instanceof) or extend */
	for (const n of ["HTMLButtonElement","HTMLFormElement","HTMLVideoElement","HTMLAudioElement","HTMLMediaElement",
	                 "HTMLCanvasElement","HTMLSpanElement","HTMLParagraphElement","HTMLHeadingElement","HTMLLIElement",
	                 "HTMLUListElement","HTMLOListElement","HTMLTableElement","HTMLTableRowElement","HTMLTableCellElement",
	                 "HTMLSelectElement","HTMLOptionElement","HTMLTextAreaElement","HTMLLabelElement","HTMLLinkElement",
	                 "HTMLMetaElement","HTMLStyleElement","HTMLBodyElement","HTMLHeadElement","HTMLHtmlElement",
	                 "HTMLPreElement","HTMLSlotElement","HTMLUnknownElement","HTMLDialogElement","HTMLDetailsElement",
	                 "HTMLPictureElement","HTMLSourceElement","HTMLObjectElement","HTMLEmbedElement","HTMLBRElement",
	                 "HTMLHRElement","HTMLTitleElement","HTMLBaseElement","HTMLFieldSetElement","HTMLLegendElement",
	                 "SVGSVGElement","SVGGraphicsElement","SVGPathElement","MathMLElement","CharacterData","Attr"])
		if (!(n in G)) G[n] = Element;
	Object.assign(G, {
		ShadowRoot: DocumentFragment, HTMLDocument: Document, XMLDocument: Document,
		NodeList: Array, HTMLCollection: Array, NamedNodeMap: Array, DOMTokenList: ClassList,
		CSSStyleDeclaration: Object, CSSStyleSheet: class { constructor() { this.cssRules = []; } insertRule() { return 0; } deleteRule() {} replaceSync() {} replace() { return Promise.resolve(this); } },
		StyleSheet: Object, MediaQueryList: Object, Selection: Object, Range: Object, DOMRect: class { constructor(x, y, w, h) { Object.assign(this, { x: x || 0, y: y || 0, width: w || 0, height: h || 0, top: y || 0, left: x || 0, right: (x || 0) + (w || 0), bottom: (y || 0) + (h || 0) }); } },
		DOMParser: class { parseFromString(html) { const d = new Document(); parse_into(d, String(html), null); return d; } },
		XMLSerializer: class { serializeToString(n) { return serialize(n); } },
		PointerEvent: Event, TouchEvent: Event, WheelEvent: Event, InputEvent: Event, CompositionEvent: Event,
		AnimationEvent: Event, TransitionEvent: Event, ErrorEvent: Event, PromiseRejectionEvent: Event,
		StorageEvent: Event, HashChangeEvent: Event, PageTransitionEvent: Event, ProgressEvent: Event, DragEvent: Event,
		ClipboardEvent: Event, BeforeUnloadEvent: Event, SubmitEvent: Event, SecurityPolicyViolationEvent: Event,
		BroadcastChannel: class extends EventTarget { constructor() { super(); } postMessage() {} close() {} },
		MessageChannel: class { constructor() { this.port1 = new EventTarget(); this.port2 = new EventTarget();
		                        const p1 = this.port1, p2 = this.port2;
		                        p1.postMessage = function (d) { set_timer(function () { p2.dispatchEvent(Object.assign(new Event("message"), { data: d })); if (p2.onmessage) {} }, 0, [], false); };
		                        p2.postMessage = function (d) { set_timer(function () { p1.dispatchEvent(Object.assign(new Event("message"), { data: d })); }, 0, [], false); };
		                        p1.start = p2.start = p1.close = p2.close = function () {}; } },
		visualViewport: Object.assign(new EventTarget(), { width: 1280, height: 800, scale: 1, offsetLeft: 0, offsetTop: 0, pageLeft: 0, pageTop: 0 }),
		FontFace: class { constructor(family) { this.family = family; this.status = "loaded"; this.loaded = Promise.resolve(this); }
		                  load() { return Promise.resolve(this); } },
		indexedDB, IDBKeyRange, IDBDatabase, IDBTransaction, IDBObjectStore, IDBRequest: EventTarget,
		caches: undefined, isSecureContext: true, origin: loc.origin, name: "",
		trustedTypes: undefined, reportError(e) { G.__w1_errors.push(String(e && e.message || e).slice(0, 200)); },
		File: class { constructor(parts, name) { this.name = name; this._t = (parts || []).join(""); this.size = this._t.length; } },
		FileReader: class extends EventTarget { readAsText() {} readAsDataURL() {} }
	});
	/* console.error of a page goes into the errors: frameworks report caught errors there */
	const c = G.console;
	if (c && !c.__w1) {
		const keep = function (args) {
			const parts = [];
			for (const x of args) parts.push(x && x.stack ? String(x.message) + " @ " + String(x.stack).split("\n").slice(0, 3).join(" ") : String(x));
			G.__w1_errors.push(("console: " + parts.join(" ")).slice(0, 600));
		};
		G.console = Object.assign({}, c, { __w1: true, error() { keep(arguments); } });
	}
	/* errors a page shows as text (error screens): their place goes into the errors too */
	if (!Error.prototype.__w1) {
		const to_string = Error.prototype.toString;
		const seen = new Set();
		Object.defineProperty(Error.prototype, "toString", { configurable: true, writable: true, value: function () {
			const t = to_string.call(this);
			if (this && this.stack && !seen.has(this.stack) && seen.size < 8) {
				seen.add(this.stack);
				G.__w1_errors.push(("shown: " + t + " @ " + String(this.stack).split("\n").slice(0, 3).join(" ")).slice(0, 600));
			}
			return t;
		} });
		Error.prototype.__w1 = true;
	}
	G.addEventListener = EventTarget.prototype.addEventListener;
	G.removeEventListener = EventTarget.prototype.removeEventListener;
	G.dispatchEvent = EventTarget.prototype.dispatchEvent;
}

/* a script element as the browser would run it */
function script_runs(el) {
	const type = (el.getAttribute("type") || "").trim().toLowerCase();
	if (type && ["text/javascript", "application/javascript", "module", "text/ecmascript", "application/ecmascript"].indexOf(type) < 0)
		return false;
	return !el.hasAttribute("nomodule") || type === "module";
}

function run_script(el, scripts) {
	if (el._w1_done || !script_runs(el)) return;
	el._w1_done = true;
	let code = null, name = "inline";
	const src = el.getAttribute("src");
	if (src) {
		const u = resolve(src);
		code = Object.prototype.hasOwnProperty.call(scripts, u) ? scripts[u] : null;
		name = u;
		if (code === null) { G.__w1_missing++; return; }
	} else code = el.textContent;
	if (!code || !code.trim()) return;
	/* module syntax is not run as a module: imports would need the network */
	if (/^\s*import[\s{*]/m.test(code) || /^\s*export\s/m.test(code)) { G.__w1_skipped++; return; }
	G.__w1_current_script = el;
	safe(function () { G.__w1_eval(code, name); G.__w1_ran++; });
	G.__w1_current_script = null;
	el.dispatchEvent(new Event("load"));
}

function run_timers(deadline_ms) {
	let rounds = 0;
	while (timers.length && rounds < 2000) {
		rounds++;
		timers.sort(function (a, b) { return a.at - b.at; });
		const t = timers.shift();
		now = Math.max(now, t.at);
		if (now > deadline_ms) break;
		if (t.every) { t.at = now + t.every; timers.push(t); }
		safe(function () { t.fn.apply(G, t.args); });
		G.__w1_jobs();
		if (t.every && rounds > 400) clear_timer(t.id);   /* animations and polling end here */
	}
}

G.__w1_run = function (html, url, scripts, virtual_ms) {
	G.__w1_ran = 0; G.__w1_missing = 0; G.__w1_skipped = 0; G.__w1_navigate = null;
	install(url);

	const doc = new Document();
	G.document = doc;

	/* parse the whole page; scripts run in document order afterwards (like defer) */
	const order = [];
	G.__w1_scripts = scripts;
	dynamic_scripts = false;
	parse_into(doc, html, function (el) { order.push(el); });
	if (!doc.documentElement) { const h = new Element("html"); doc.appendChild(h); }
	if (!doc.head) doc.documentElement.insertBefore(new Element("head"), doc.documentElement.firstChild);
	if (!doc.body) {
		const b = new Element("body");
		for (const c of doc.documentElement.childNodes.slice()) if (c !== doc.head) b.appendChild(c);
		doc.documentElement.appendChild(b);
	}

	dynamic_scripts = true;   /* from now on, inserted scripts load and run */
	for (const el of order) { run_script(el, scripts); G.__w1_jobs(); }

	/* scripts that scripts added */
	for (let pass = 0; pass < 3; pass++) {
		const more = doc.getElementsByTagName("script").filter(function (s) { return !s._w1_done; });
		if (!more.length) break;
		for (const el of more) { run_script(el, scripts); G.__w1_jobs(); }
	}

	doc.readyState = "interactive";
	doc.dispatchEvent(new Event("readystatechange"));
	doc.dispatchEvent(new Event("DOMContentLoaded", { bubbles: true }));
	G.__w1_jobs();
	doc.readyState = "complete";
	doc.dispatchEvent(new Event("readystatechange"));
	G.dispatchEvent.call(G, new Event("load"));
	G.dispatchEvent.call(G, new Event("pageshow"));
	G.__w1_jobs();
	run_timers(virtual_ms || 5000);

	/* requests outstanding: the answers come with __w1_deliver */
	if (outstanding.size) return null;
	return G.__w1_finish();
};

/* the document as it is now, without its scripts: also when time ran out */
G.__w1_finish = function () {
	const doc = G.document;
	if (!doc) return "";
	for (const s of doc.getElementsByTagName("script")) s.remove();
	for (const s of doc.getElementsByTagName("noscript")) s.remove();
	return "<!DOCTYPE html>" + serialize(doc);
};

G.__w1_timers = function () {
	return { now: now, pending: timers.map(function (t) { return [t.at - now, t.every, String(t.fn).slice(0, 80)]; }) };
};

G.__w1_report = function () {
	return { ran: G.__w1_ran, missing: G.__w1_missing, skipped: G.__w1_skipped, blocked: G.__w1_blocked,
	         requested: G.__w1_requested, answered: G.__w1_answered,
	         errors: G.__w1_errors.slice(0, 8), navigate: G.__w1_navigate };
};

/* the script URLs of a page, for the reader that fetches them before the run */
G.__w1_script_urls = function (html, url) {
	install(url);
	const doc = new Document();
	G.document = doc;
	const out = [];
	parse_into(doc, html, function (el) {
		const s = el.getAttribute("src");
		if (s && script_runs(el)) out.push(resolve(s));
	});
	return out;
};

})(globalThis);
