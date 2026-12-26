/*
 * \brief  W1 script engine: QuickJS with W1's DOM (dom.js)
 *
 * Runs the scripts of one page and returns the page as the scripts left it.
 * The engine has no network, files, or clock: the caller limits memory and
 * time (interrupt callback), and supplies the page's scripts up front.
 * Used by the w1_script component and by the host test (w1_script_host).
 */

#ifndef _W1_SCRIPT__ENGINE_H_
#define _W1_SCRIPT__ENGINE_H_

#define CONFIG_TEMPORAL_INTL 1   /* Intl and Temporal are built (lib/mk/quickjs.mk) */
extern "C" {
#include "quickjs.h"
}

#include <stdlib.h>
#include <string.h>

namespace W1_script {

	struct Script { char const *url; size_t url_len; char const *text; size_t len; };

	struct Result
	{
		char  *html     = nullptr;   /* owned by the engine, valid until the engine goes away */
		size_t html_len = 0;
		unsigned ran = 0, missing = 0, skipped = 0, blocked = 0, errors = 0;
		unsigned requested = 0, answered = 0;
		bool   out_of_time = false, out_of_memory = false, failed = false;
		bool   pending = false;   /* requests outstanding: deliver, resume, finish */
		char   error[200] { };
	};

	/* time limit: returns true when the scripts must stop */
	using Interrupt = int (*)(JSRuntime *, void *);

	/**
	 * Allocation with a size header: QuickJS keeps its memory limit with it
	 * (the C library of Genode has no malloc_usable_size)
	 */
	namespace Mem {
		static constexpr size_t HDR = 16;
		static inline size_t &size_of(void *p) { return *(size_t *)((char *)p - HDR); }

		static void *alloc(JSMallocState *s, size_t n)
		{
			if (s->malloc_size + n + HDR > s->malloc_limit) return nullptr;
			char *p = (char *)malloc(n + HDR);
			if (!p) return nullptr;
			*(size_t *)p = n;
			s->malloc_count++; s->malloc_size += n + HDR;
			return p + HDR;
		}
		static void release(JSMallocState *s, void *p)
		{
			if (!p) return;
			s->malloc_count--; s->malloc_size -= size_of(p) + HDR;
			free((char *)p - HDR);
		}
		static void *resize(JSMallocState *s, void *p, size_t n)
		{
			if (!p) return n ? alloc(s, n) : nullptr;
			if (!n) { release(s, p); return nullptr; }
			size_t const old = size_of(p);
			if (n > old && s->malloc_size + (n - old) > s->malloc_limit) return nullptr;
			char *q = (char *)realloc((char *)p - HDR, n + HDR);
			if (!q) return nullptr;
			*(size_t *)q = n;
			s->malloc_size = s->malloc_size - old + n;
			return q + HDR;
		}
		static size_t usable(void const *p) { return p ? size_of((void *)p) : 0; }

		static JSMallocFunctions const functions { alloc, release, resize, usable };
	}

	class Engine
	{
		private:

			JSRuntime *_rt  = nullptr;
			Interrupt  _interrupt;
			void      *_opaque;
			bool       _finishing = false;   /* time is up: only the document is still written out */

			static int _check(JSRuntime *rt, void *self)
			{
				Engine &e = *(Engine *)self;
				return e._finishing ? 0 : e._interrupt(rt, e._opaque);
			}
			JSContext *_ctx = nullptr;
			JSValue    _out = JS_UNDEFINED;
			JSValue    _errors = JS_UNDEFINED;

			static void _copy_error(JSContext *ctx, char *dst, size_t size)
			{
				JSValue e = JS_GetException(ctx);
				JSValue st = JS_GetPropertyStr(ctx, e, "stack");
				char const *s = JS_IsString(st) ? JS_ToCString(ctx, st) : JS_ToCString(ctx, e);
				JS_FreeValue(ctx, st);
				size_t n = 0;
				if (s) { for (; s[n] && n + 1 < size; n++) dst[n] = s[n]; JS_FreeCString(ctx, s); }
				dst[n] = 0;
				JS_FreeValue(ctx, e);
			}

			/*
			 * JS_Eval reads one byte behind the code and needs a zero there. dom.js is linked into
			 * the program, where any other data may follow it: a copy with its own zero.
			 */
			JSValue _eval_dom(char const *dom, size_t len)
			{
				char *copy = (char *)malloc(len + 1);
				if (!copy) return JS_ThrowOutOfMemory(_ctx);
				memcpy(copy, dom, len); copy[len] = 0;
				JSValue r = JS_Eval(_ctx, copy, len, "dom.js", JS_EVAL_TYPE_GLOBAL);
				free(copy);
				return r;
			}

			/* __w1_eval(code, name): run a page script in the global scope */
			static JSValue _eval(JSContext *ctx, JSValueConst, int argc, JSValueConst *argv)
			{
				if (argc < 2) return JS_UNDEFINED;
				size_t len = 0;
				char const *code = JS_ToCStringLen(ctx, &len, argv[0]);
				char const *name = JS_ToCString(ctx, argv[1]);
				if (!code) return JS_EXCEPTION;
				JSValue r = JS_Eval(ctx, code, len, name ? name : "script", JS_EVAL_TYPE_GLOBAL);
				JS_FreeCString(ctx, code);
				if (name) JS_FreeCString(ctx, name);
				if (JS_IsException(r)) return r;   /* dom.js counts it and goes on */
				JS_FreeValue(ctx, r);
				return JS_UNDEFINED;
			}

			/* __w1_jobs(): run what promises have queued */
			static JSValue _jobs(JSContext *ctx, JSValueConst, int, JSValueConst *)
			{
				JSRuntime *rt = JS_GetRuntime(ctx);
				JSContext *job_ctx;
				for (unsigned i = 0; i < 100000; i++) {
					int const r = JS_ExecutePendingJob(rt, &job_ctx);
					if (r <= 0) break;
				}
				return JS_UNDEFINED;
			}

			static JSValue _log(JSContext *, JSValueConst, int, JSValueConst *) { return JS_UNDEFINED; }

			/* a promise rejected without a handler: an error of the page's scripts */
			static void _rejected(JSContext *ctx, JSValueConst, JSValueConst reason, JS_BOOL handled, void *)
			{
				if (handled) return;
				JSValue global = JS_GetGlobalObject(ctx);
				JSValue fn = JS_GetPropertyStr(ctx, global, "__w1_unhandled");
				if (JS_IsFunction(ctx, fn)) {
					JSValue arg = JS_DupValue(ctx, reason);
					JSValue r = JS_Call(ctx, fn, global, 1, &arg);
					JS_FreeValue(ctx, arg);
					if (JS_IsException(r)) JS_FreeValue(ctx, JS_GetException(ctx));
					JS_FreeValue(ctx, r);
				}
				JS_FreeValue(ctx, fn);
				JS_FreeValue(ctx, global);
			}

			unsigned _uint(JSValue obj, char const *name)
			{
				JSValue v = JS_GetPropertyStr(_ctx, obj, name);
				uint32_t n = 0;
				JS_ToUint32(_ctx, &n, v);
				JS_FreeValue(_ctx, v);
				return n;
			}

			void last_error_copy(char const *e) { size_t n = 0; for (; e[n] && n + 1 < sizeof(last_error); n++) last_error[n] = e[n]; last_error[n] = 0; }

		public:

			char last_error[200] { };

			Engine(size_t memory_limit, Interrupt interrupt, void *opaque)
			: _interrupt(interrupt), _opaque(opaque)
			{
				_rt = JS_NewRuntime2(&Mem::functions, nullptr);
				if (!_rt) return;
				JS_SetMemoryLimit(_rt, memory_limit);
				JS_SetMaxStackSize(_rt, 640*1024);   /* below the component's stack: deep recursion ends as a JavaScript error */
				JS_SetInterruptHandler(_rt, _check, this);
				JS_SetHostPromiseRejectionTracker(_rt, _rejected, nullptr);
				_ctx = JS_NewContext(_rt);
				/* web apps format dates and numbers with Intl (it needs Temporal's calendars) */
				if (_ctx) { JS_AddIntrinsicTemporal(_ctx); JS_AddIntrinsicIntl(_ctx); }
			}

			~Engine()
			{
				if (_ctx) { JS_FreeValue(_ctx, _out); JS_FreeValue(_ctx, _errors); JS_FreeContext(_ctx); }
				if (_rt) JS_FreeRuntime(_rt);
			}

			bool valid() const { return _ctx != nullptr; }

			/**
			 * Run the page's scripts
			 *
			 * \param dom      source of dom.js
			 * \param virtual_ms  how far the page's timers may run, in page time
			 */
			Result run(char const *dom, size_t dom_len, char const *html, size_t html_len,
			           char const *url, Script const *scripts, unsigned num_scripts, unsigned virtual_ms)
			{
				Result res { };
				if (!_ctx) { res.failed = true; return res; }

				JSValue global = JS_GetGlobalObject(_ctx);
				JS_SetPropertyStr(_ctx, global, "__w1_eval", JS_NewCFunction(_ctx, _eval, "__w1_eval", 2));
				JS_SetPropertyStr(_ctx, global, "__w1_jobs", JS_NewCFunction(_ctx, _jobs, "__w1_jobs", 0));
				JSValue console = JS_NewObject(_ctx);
				static char const * const console_methods[] = {
					"log", "warn", "error", "info", "debug", "trace", "group", "groupEnd", "table", "time", "timeEnd" };
				for (char const *m : console_methods)
					JS_SetPropertyStr(_ctx, console, m, JS_NewCFunction(_ctx, _log, m, 0));
				JS_SetPropertyStr(_ctx, global, "console", console);

				JSValue r = _eval_dom(dom, dom_len);
				if (JS_IsException(r)) {
					_copy_error(_ctx, res.error, sizeof(res.error));
					res.failed = true; JS_FreeValue(_ctx, global); return res;
				}
				JS_FreeValue(_ctx, r);

				JSValue map = JS_NewObject(_ctx);
				for (unsigned i = 0; i < num_scripts; i++) {
					JSAtom key = JS_NewAtomLen(_ctx, scripts[i].url, scripts[i].url_len);
					JS_SetProperty(_ctx, map, key, JS_NewStringLen(_ctx, scripts[i].text, scripts[i].len));
					JS_FreeAtom(_ctx, key);
				}

				JSValue fn = JS_GetPropertyStr(_ctx, global, "__w1_run");
				JSValue args[4] = { JS_NewStringLen(_ctx, html, html_len), JS_NewString(_ctx, url), map,
				                    JS_NewUint32(_ctx, virtual_ms) };
				JSValue out = JS_Call(_ctx, fn, global, 4, args);
				for (JSValue &a : args) JS_FreeValue(_ctx, a);
				JS_FreeValue(_ctx, fn);

				if (JS_IsException(out)) {
					_copy_error(_ctx, res.error, sizeof(res.error));
					res.failed = true;
					/* a timer that never ends, or memory: say which */
					for (char const *p = res.error; *p; p++) {
						if (p[0] == 'i' && p[1] == 'n' && p[2] == 't' && p[3] == 'e' && p[4] == 'r') res.out_of_time = true;
						if (p[0] == 'o' && p[1] == 'u' && p[2] == 't' && p[3] == ' ' && p[4] == 'o' && p[5] == 'f' && p[6] == ' ' && p[7] == 'm') res.out_of_memory = true;
					}
					/* what the scripts built until then is still the page */
					if (res.out_of_time) {
						_finishing = true;
						JSValue fin = JS_GetPropertyStr(_ctx, global, "__w1_finish");
						JSValue doc = JS_Call(_ctx, fin, global, 0, nullptr);
						JS_FreeValue(_ctx, fin);
						if (!JS_IsException(doc)) {
							_out = doc;
							res.html = (char *)JS_ToCStringLen(_ctx, &res.html_len, _out);
							res.failed = false;
						} else JS_FreeValue(_ctx, JS_GetException(_ctx));
					}
				} else if (JS_IsNull(out)) {
					res.pending = true;   /* requests outstanding */
				} else {
					_out = out;
					res.html = (char *)JS_ToCStringLen(_ctx, &res.html_len, _out);
				}

				_collect(res);
				JS_FreeValue(_ctx, global);
				return res;
			}

			void _collect(Result &res)
			{
				JSValue global = JS_GetGlobalObject(_ctx);
				JSValue rep_fn = JS_GetPropertyStr(_ctx, global, "__w1_report");
				JSValue rep = JS_Call(_ctx, rep_fn, global, 0, nullptr);
				if (!JS_IsException(rep)) {
					res.ran       = _uint(rep, "ran");
					res.missing   = _uint(rep, "missing");
					res.skipped   = _uint(rep, "skipped");
					res.blocked   = _uint(rep, "blocked");
					res.requested = _uint(rep, "requested");
					res.answered  = _uint(rep, "answered");
					JSValue errs = JS_GetPropertyStr(_ctx, rep, "errors");
					res.errors = _uint(errs, "length");
					JS_FreeValue(_ctx, errs);
				} else JS_FreeValue(_ctx, JS_GetException(_ctx));
				JS_FreeValue(_ctx, rep);
				JS_FreeValue(_ctx, rep_fn);
				JS_FreeValue(_ctx, global);
			}

			JSValue _call(char const *fn_name, int argc, JSValue *argv)
			{
				JSValue global = JS_GetGlobalObject(_ctx);
				JSValue fn = JS_GetPropertyStr(_ctx, global, fn_name);
				JSValue r = JS_Call(_ctx, fn, global, argc, argv);
				for (int i = 0; i < argc; i++) JS_FreeValue(_ctx, argv[i]);
				JS_FreeValue(_ctx, fn);
				JS_FreeValue(_ctx, global);
				return r;
			}

			/**
			 * Call 'fn(seq, url, url_len)' for each request the scripts wait for
			 */
			template <typename FN>
			unsigned outstanding(FN const &fn)
			{
				JSValue list = _call("__w1_outstanding", 0, nullptr);
				unsigned n = 0;
				if (!JS_IsException(list)) {
					n = _uint(list, "length");
					for (unsigned i = 0; i < n; i++) {
						JSValue e = JS_GetPropertyUint32(_ctx, list, i);
						JSValue seq_v = JS_GetPropertyUint32(_ctx, e, 0);
						JSValue url_v = JS_GetPropertyUint32(_ctx, e, 1);
						uint32_t seq = 0; JS_ToUint32(_ctx, &seq, seq_v);
						size_t len = 0;
						char const *url = JS_ToCStringLen(_ctx, &len, url_v);
						if (url) { fn(seq, url, len); JS_FreeCString(_ctx, url); }
						JS_FreeValue(_ctx, seq_v); JS_FreeValue(_ctx, url_v); JS_FreeValue(_ctx, e);
					}
				} else JS_FreeValue(_ctx, JS_GetException(_ctx));
				JS_FreeValue(_ctx, list);
				return n;
			}

			/* evaluate an expression to a string (host tests) */
			char const *eval_string(char const *expr, size_t &len)
			{
				len = 0;
				JSValue r = JS_Eval(_ctx, expr, strlen(expr), "<test>", JS_EVAL_TYPE_GLOBAL);
				if (JS_IsException(r)) { JS_FreeValue(_ctx, JS_GetException(_ctx)); return nullptr; }
				JS_FreeValue(_ctx, _errors);
				_errors = r;
				return JS_ToCStringLen(_ctx, &len, _errors);
			}

			/* the first script errors as one string, for tests and logs */
			char const *errors(size_t &len)
			{
				len = 0;
				JSValue rep = _call("__w1_report", 0, nullptr);
				if (JS_IsException(rep)) { JS_FreeValue(_ctx, JS_GetException(_ctx)); return nullptr; }
				JSValue errs = JS_GetPropertyStr(_ctx, rep, "errors");
				JSValue nl = JS_NewString(_ctx, "\n");
				JSValue join = JS_GetPropertyStr(_ctx, errs, "join");
				JSValue joined = JS_Call(_ctx, join, errs, 1, &nl);
				JS_FreeValue(_ctx, nl); JS_FreeValue(_ctx, join); JS_FreeValue(_ctx, errs); JS_FreeValue(_ctx, rep);
				if (JS_IsException(joined)) { JS_FreeValue(_ctx, JS_GetException(_ctx)); return nullptr; }
				JS_FreeValue(_ctx, _errors);
				_errors = joined;
				return JS_ToCStringLen(_ctx, &len, _errors);
			}

			/* the answer to request 'seq': 'status' 0 means the download failed */
			void deliver(unsigned seq, unsigned status, char const *text, size_t len)
			{
				JSValue args[3] = { JS_NewUint32(_ctx, seq), JS_NewUint32(_ctx, status),
				                    JS_NewStringLen(_ctx, text ? text : "", text ? len : 0) };
				JSValue r = _call("__w1_deliver", 3, args);
				if (JS_IsException(r)) JS_FreeValue(_ctx, JS_GetException(_ctx));
				JS_FreeValue(_ctx, r);
			}

			/* let timers run for 'ms' more page time; returns the requests still outstanding */
			unsigned resume(unsigned ms)
			{
				JSValue args[1] = { JS_NewUint32(_ctx, ms) };
				JSValue r = _call("__w1_continue", 1, args);
				uint32_t n = 0;
				if (JS_IsException(r)) JS_FreeValue(_ctx, JS_GetException(_ctx));
				else JS_ToUint32(_ctx, &n, r);
				JS_FreeValue(_ctx, r);
				return n;
			}

			/* the page as it is now: when no request is outstanding, or time is up */
			Result finish()
			{
				Result res { };
				_finishing = true;
				JSValue doc = _call("__w1_finish", 0, nullptr);
				if (!JS_IsException(doc)) {
					JS_FreeValue(_ctx, _out);
					_out = doc;
					res.html = (char *)JS_ToCStringLen(_ctx, &res.html_len, _out);
				} else { JS_FreeValue(_ctx, JS_GetException(_ctx)); res.failed = true; }
				_finishing = false;
				_collect(res);
				return res;
			}

			/**
			 * The page's external scripts, as one string with a URL per line
			 */
			char const *script_urls(char const *dom, size_t dom_len, char const *html, size_t html_len,
			                        char const *url, size_t &len)
			{
				len = 0;
				if (!_ctx) return nullptr;
				JSValue global = JS_GetGlobalObject(_ctx);
				JSValue r = _eval_dom(dom, dom_len);
				if (JS_IsException(r)) { char err[200]; _copy_error(_ctx, err, sizeof(err)); last_error_copy(err); }
				JS_FreeValue(_ctx, r);
				JSValue fn = JS_GetPropertyStr(_ctx, global, "__w1_script_urls");
				JSValue args[2] = { JS_NewStringLen(_ctx, html, html_len), JS_NewString(_ctx, url) };
				JSValue list = JS_Call(_ctx, fn, global, 2, args);
				for (JSValue &a : args) JS_FreeValue(_ctx, a);
				JS_FreeValue(_ctx, fn);
				char const *s = nullptr;
				if (JS_IsException(list)) { char err[200]; _copy_error(_ctx, err, sizeof(err)); last_error_copy(err); }
				if (!JS_IsException(list)) {
					JSValue nl = JS_NewString(_ctx, "\n");
					JSValue join = JS_GetPropertyStr(_ctx, list, "join");
					JSValue joined = JS_Call(_ctx, join, list, 1, &nl);
					JS_FreeValue(_ctx, nl); JS_FreeValue(_ctx, join);
					JS_FreeValue(_ctx, _out);
					_out = joined;
					s = JS_ToCStringLen(_ctx, &len, _out);
				}
				JS_FreeValue(_ctx, list);
				JS_FreeValue(_ctx, global);
				return s;
			}
	};
}

#endif /* _W1_SCRIPT__ENGINE_H_ */
