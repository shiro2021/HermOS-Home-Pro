/*
 * HermOS MyKee router — the "one key for all LLMs" gateway.
 *
 * A Genode *libc* component. It is the single backend the AI agent talks to:
 *
 *   * one MyKee key lives at /ai/mykee.key (written by the installer);
 *   * an ordered route list lives at /config/mykee.conf (JSON): the local Shiro
 *     route first (local://shiro), then one OpenAI-compatible /chat/completions
 *     route, either the MyKee service or a provider used directly (D-022: MyKee
 *     is optional, set by the build);
 *   * the prompt arrives as the /mykee/mykee_request report (written by
 *     hermes_agent_cpp) and the answer leaves as /mykee/mykee_response;
 *   * a prompt is routed down the list — the first route that returns a usable
 *     completion wins (fallback chain).
 */

/* Genode / libc component entry */
#include <libc/component.h>
#include <base/log.h>

/* libc I/O */
#include <stdio.h>
#include <unistd.h>
#include <fcntl.h>
#include <string.h>
#include <stdlib.h>
#include <time.h>

/* C++ */
#include <algorithm>
#include <string>
#include <vector>

/* sockets for curl */
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>

/* HTTP + JSON */
#include <curl/curl.h>
#include <nlohmann/json.hpp>

#include <hermos_ai/providers.h>

using nlohmann::json;

namespace {

	struct Route
	{
		std::string name;
		std::string url;
		std::string model;
		bool        completion_tokens = false;
		bool        no_thinking = false;
	};

	std::string read_file(char const *path)
	{
		int fd = open(path, O_RDONLY);
		if (fd < 0) return std::string();

		std::string out;
		char        buf[1024];
		ssize_t     n;
		while ((n = read(fd, buf, sizeof(buf))) > 0)
			out.append(buf, static_cast<size_t>(n));

		close(fd);
		return out;
	}

	void write_file(char const *path, std::string const &data)
	{
		int fd = open(path, O_WRONLY | O_TRUNC);
		if (fd < 0) return;
		ssize_t const n = write(fd, data.data(), data.size());
		(void)n;
		close(fd);
	}

	/* a prompt is private and a reply is untrusted: the log gets a short printable excerpt only */
	std::string log_safe(std::string const &in, size_t max = 80)
	{
		std::string out;
		for (char ch : in) {
			if (out.size() >= max) { out += "..."; break; }
			out += (ch >= 0x20 && ch <= 0x7e) ? ch : '?';
		}
		return out;
	}

	/* an API key is one token of URL-safe characters; anything else is never sent as a credential */
	bool key_plausible(std::string const &k)
	{
		if (k.size() < 16 || k.size() > 256) return false;
		for (char const ch : k) {
			bool const ok = (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
			                (ch >= '0' && ch <= '9') || ch == '-' || ch == '_' || ch == '.';
			if (!ok) return false;
		}
		return true;
	}

	/* TLS needs real randomness: two separate opens of /dev/random must differ and vary */
	bool entropy_ok()
	{
		unsigned char a[32] = { }, b[32] = { };
		int fd = open("/dev/random", O_RDONLY);
		if (fd < 0) return false;
		ssize_t const na = read(fd, a, sizeof(a));
		close(fd);
		fd = open("/dev/random", O_RDONLY);
		if (fd < 0) return false;
		ssize_t const nb = read(fd, b, sizeof(b));
		close(fd);
		if (na != (ssize_t)sizeof(a) || nb != (ssize_t)sizeof(b)) return false;
		bool varied = false;
		for (unsigned i = 0; i < sizeof(a); i++) if (a[i] != a[0]) varied = true;
		return varied && memcmp(a, b, sizeof(a)) != 0;
	}

	void trim(std::string &s)
	{
		size_t const b = s.find_first_not_of(" \t\r\n");
		if (b == std::string::npos) { s.clear(); return; }
		size_t const e = s.find_last_not_of(" \t\r\n");
		s = s.substr(b, e - b + 1);
	}

	/* why the last cloud call gave no answer, for the user (never contains the key) */
	std::string g_last_error;

	/*
	 * What the person chose at System > AI: "mykee_key | ai: claude | key: ... | test: 3". Read again for each
	 * request. The key belongs to that provider alone; without "ai" (a build with its own route) to the route.
	 */
	struct Choice { std::string ai, key; unsigned test = 0; };

	Choice current_choice()
	{
		std::string raw = read_file("/ai/mykee.key");
		trim(raw);
		auto value = [&] (char const *name) {
			std::string const tag = std::string("| ") + name + ": ";
			size_t const h = raw.find(tag);
			if (h == std::string::npos) return std::string();
			std::string v = raw.substr(h + tag.size());
			v.erase(std::min(v.find_first_of(" \t\r\n|"), v.size()));
			return v;
		};
		Choice c;
		c.ai  = value("ai");
		c.key = value("key");
		if (c.key.empty() && raw.find_first_of(" |<") == std::string::npos) c.key = raw;   /* a plain key file */
		if (!key_plausible(c.key)) c.key.clear();
		c.test = unsigned(strtoul(value("test").c_str(), nullptr, 10));
		return c;
	}

	bool load_routes(std::vector<Route> &routes)
	{
		std::string raw = read_file("/config/mykee.conf");
		trim(raw);
		if (raw.empty()) {
			printf("MyKee: no config at /config/mykee.conf\n");
			return false;
		}

		json cfg;
		try {
			cfg = json::parse(raw);
		} catch (std::exception const &e) {
			printf("MyKee: config JSON parse failed: %s\n", e.what());
			return false;
		}

		if (!cfg.contains("routes") || !cfg["routes"].is_array()) {
			printf("MyKee: config missing 'routes' array\n");
			return false;
		}

		for (auto const &r : cfg["routes"]) {
			Route rt;
			rt.name  = r.value("name",  std::string("?"));
			rt.url   = r.value("url",   std::string());
			rt.model = r.value("model", std::string("default"));
			if (rt.url.compare(0, 8, "https://") != 0 && rt.url.compare(0, 8, "local://") != 0) {
				printf("MyKee: route '%s' is neither https nor local, skipping\n", rt.name.c_str());
				continue;
			}
			if (rt.url.empty()) {
				printf("MyKee: route '%s' has no url, skipping\n", rt.name.c_str());
				continue;
			}
			routes.push_back(rt);
		}
		return true;
	}

	size_t write_cb(char *ptr, size_t size, size_t nmemb, void *userdata)
	{
		auto *out = static_cast<std::string *>(userdata);
		enum { MAX_BODY = 4 << 20 };               /* OpenRouter's list of models is the largest */
		if (out->size() + size * nmemb > MAX_BODY) return 0;   /* aborts the transfer */
		out->append(ptr, size * nmemb);
		return size * nmemb;
	}

	/* one HTTPS request; a body makes it a POST. Returns the HTTP status, 0: no connection */
	long https(std::string const &name, std::string const &url, std::string const &key,
	           std::string const *body, std::string &response)
	{
		curl_slist *headers = nullptr;
		if (body) headers = curl_slist_append(headers, "Content-Type: application/json");
		if (!key.empty()) {
			headers = curl_slist_append(headers, ("Authorization: Bearer " + key).c_str());
			/* Anthropic's list of models knows only its own headers */
			if (!body && url.compare(0, 26, "https://api.anthropic.com/") == 0) {
				headers = curl_slist_append(headers, ("x-api-key: " + key).c_str());
				headers = curl_slist_append(headers, "anthropic-version: 2023-06-01");
			}
		}
		CURL *c = curl_easy_init();
		if (!c) { curl_slist_free_all(headers); return 0; }

		curl_easy_setopt(c, CURLOPT_URL, url.c_str());
		if (body) {
			curl_easy_setopt(c, CURLOPT_POST, 1L);
			curl_easy_setopt(c, CURLOPT_POSTFIELDS, body->c_str());
			curl_easy_setopt(c, CURLOPT_POSTFIELDSIZE, static_cast<long>(body->size()));
		}
		curl_easy_setopt(c, CURLOPT_HTTPHEADER, headers);
		/* the request carries the key and the prompt: verify the server, https only, no downgrade */
		curl_easy_setopt(c, CURLOPT_SSL_VERIFYPEER, 1L);
		curl_easy_setopt(c, CURLOPT_SSL_VERIFYHOST, 2L);
		curl_easy_setopt(c, CURLOPT_CAINFO, "/etc/ssl/ca-bundle.crt");
		curl_easy_setopt(c, CURLOPT_PROTOCOLS_STR, "https");
		curl_easy_setopt(c, CURLOPT_REDIR_PROTOCOLS_STR, "https");
		curl_easy_setopt(c, CURLOPT_FOLLOWLOCATION, 0L);
		curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, write_cb);
		curl_easy_setopt(c, CURLOPT_WRITEDATA, &response);
		curl_easy_setopt(c, CURLOPT_TIMEOUT, body ? 60L : 20L);
		curl_easy_setopt(c, CURLOPT_CONNECTTIMEOUT, 10L);

		CURLcode const res = curl_easy_perform(c);
		long http = 0;
		curl_easy_getinfo(c, CURLINFO_RESPONSE_CODE, &http);
		curl_slist_free_all(headers);
		curl_easy_cleanup(c);
		if (res != CURLE_OK) { g_last_error = "no connection to " + name + " (" + curl_easy_strerror(res) + ")"; return 0; }
		if (http == 401 || http == 403) g_last_error = name + " refused the key: check it in System > AI";
		else if (http == 402 || http == 429) g_last_error = name + " says: no credit left, or too many questions at once";
		else if (http >= 400) g_last_error = name + " answered HTTP " + std::to_string(http);
		return http;
	}

	/* the names of a provider's models, in its order */
	std::vector<std::string> model_names(std::string const &body)
	{
		std::vector<std::string> out;
		try {
			json const j = json::parse(body);
			for (auto const &m : j.at("data")) {
				std::string id = m.value("id", std::string());
				if (id.compare(0, 7, "models/") == 0) id = id.substr(7);
				if (!id.empty()) out.push_back(id);
			}
		} catch (std::exception const &) { }
		return out;
	}

	std::string choose_model(Ai::Provider const &p, std::vector<std::string> const &names)
	{
		for (char const *want : p.models) {
			if (!want) break;
			for (auto const &n : names) if (Ai::matches(want, n.c_str())) return n;
		}
		return std::string();
	}

	/*
	 * The route of a provider with its model. The list is asked once per provider and key; asking costs
	 * nothing, so it is also the test of a key. Empty url: does not work, g_last_error says why.
	 */
	Route provider_route(int i, std::string const &key, bool again)
	{
		static std::string known_key; static int known = -1; static Route route;
		if (!again && known == i && known_key == key && !route.url.empty()) return route;
		Ai::Provider const &p = Ai::providers[i];
		route = Route(); route.name = p.name; known = i; known_key = key;
		std::string body;
		if (p.check && https(p.name, std::string(p.base) + p.check, key, nullptr, body) != 200) return route;
		body.clear();
		long const http = https(p.name, std::string(p.base) + "/models", key, nullptr, body);
		/* Google calls a wrong key a bad request */
		if (http == 400) g_last_error = std::string(p.name) + " refused the key: check it in System > AI";
		if (http != 200) return route;
		route.model = choose_model(p, model_names(body));
		if (route.model.empty()) { g_last_error = std::string(p.name) + " offers no model that HermOS knows"; return route; }
		route.completion_tokens = p.completion_tokens;
		route.no_thinking = p.no_thinking;
		route.url = std::string(p.base) + "/chat/completions";
		return route;
	}

	/* the answer in a chat completion; empty: none */
	std::string answer_of(std::string const &body)
	{
		try {
			json const resp = json::parse(body);
			auto const &content = resp.at("choices").at(0).at("message").at("content");
			if (content.is_string()) return content.get<std::string>();
			/* some send a list of parts: thoughts and text */
			std::string out;
			for (auto const &part : content) if (part.value("type", std::string()) == "text") out += part.value("text", std::string());
			return out;
		} catch (std::exception const &) { return std::string(); }
	}

	/* POST a prompt to ONE route. Empty on any failure, so that the next route can answer. */
	std::string route_call(Route const &r, std::string const &prompt, std::string const &key, bool plain = false)
	{
		json req;
		req["model"] = r.model;
		req["messages"] = json::array();
		if (!plain) {
			std::string sys = read_file("/ai/shiro.system");
			trim(sys);
			/* the text is written for Claude: another AI gets its own name */
			for (size_t at; r.name != "Claude" && r.name != "claude" && (at = sys.find("through Claude")) != std::string::npos; )
				sys.replace(at, 14, "through " + r.name);
			if (!sys.empty()) req["messages"].push_back({ { "role", "system" }, { "content", sys } });
		}
		req["messages"].push_back({ { "role", "user" }, { "content", prompt } });
		/* models that think first need room for it, or the answer stays empty */
		req[r.completion_tokens ? "max_completion_tokens" : "max_tokens"] = 4096;
		if (r.no_thinking) req["thinking"] = {{ "type", "disabled" }};
		req["stream"] = false;
		std::string const body = req.dump();

		std::string response;
		if (https(r.name, r.url, key, &body, response) != 200) return std::string();
		std::string const out = answer_of(response);
		if (out.empty()) g_last_error = r.name + " sent an empty answer";
		return out;
	}

	/*
	 * The local model (shiro_brain): "<seq>\n<prompt>" out, "<seq>\n<answer>" back. An answer with another
	 * sequence number is an old one and is ignored. Empty = no answer (the chain advances).
	 */
	std::string local_call(std::string const &prompt)
	{
		static unsigned seq = 0;
		++seq;
		write_file("/brain/brain_request", std::to_string(seq) + "\n" + prompt);

		for (unsigned waited_ms = 0; waited_ms < 900000; waited_ms += 200) {
			std::string resp = read_file("/brain/brain_response");
			trim(resp);
			size_t const nl = resp.find('\n');
			if (nl != std::string::npos && resp.compare(0, nl, std::to_string(seq)) == 0) {
				std::string ans = resp.substr(nl + 1);
				trim(ans);
				return ans;
			}
			struct timespec const ts = { 0, 200 * 1000 * 1000 };
			nanosleep(&ts, nullptr);
		}
		return std::string();
	}

	/*
	 * Who answers: the AI chosen at System > AI, then the local model. If the chosen one fails, the answer
	 * says so: a refused key must not hide behind the small local AI.
	 */
	std::string mykee_route(std::vector<Route> const &routes, std::string const &prompt,
	                        Choice const &choice, bool rng_ok)
	{
		if (routes.empty())
			return "This live session has no AI model, so I can only answer questions about HermOS. "
			       "Type \"help\" to see what I know.";

		/* a question about HermOS that needs a model able to stick to the given facts (see hermes_agent_cpp):
		 * the local one is not, so without the cloud the agent offers its closest topics instead */
		bool const facts_only = prompt.compare(0, 19, "Facts about HermOS:") == 0;
		int  const provider   = Ai::index_of(choice.ai.c_str());

		std::string failed;   /* the name of the AI that should have answered */
		if (provider >= 0 && !choice.key.empty()) {
			failed = Ai::providers[provider].name;
			if (!rng_ok) g_last_error = "this computer has no source of random numbers, so no safe connection";
			else {
				Route route = provider_route(provider, choice.key, false);
				if (!route.url.empty()) {
					printf("MyKee: asking %s (model %s)\n", route.name.c_str(), log_safe(route.model).c_str());
					std::string const out = route_call(route, prompt, choice.key);
					if (!out.empty()) return "@by " + failed + "\n" + out;     /* the desktop writes the name over the answer */
				}
			}
			printf("MyKee: %s failed, advancing\n", failed.c_str());
		}

		bool has_local = false;
		for (auto const &r : routes) {
			bool const local = r.url.compare(0, 8, "local://") == 0;
			if (local) has_local = true;
			/* a route of the build itself (MyKee service, own server): only while no AI is chosen */
			if (!local && (!choice.ai.empty() || choice.key.empty() || !rng_ok)) continue;
			if (local && facts_only) continue;
			printf("MyKee: routing to '%s'\n", r.name.c_str());
			std::string const out = local ? local_call(prompt) : route_call(r, prompt, choice.key);
			if (!out.empty())
				return !local ? out : out + "\n\n(Answer of the small local AI. It can be wrong." +
				       (failed.empty() ? std::string() : " " + failed + " did not answer: " + g_last_error + ".") + ")";
			printf("MyKee: route '%s' failed, advancing\n", r.name.c_str());
		}
		if (!failed.empty() && !(facts_only && has_local))
			return "Shiro could not reach " + failed + ": " + (g_last_error.empty() ? std::string("unknown error") : g_last_error) + ".";
		if (facts_only) return "@suggest";
		if (has_local)
			return "Shiro did not answer in time. It may still be starting (loading its model takes a "
			       "moment after boot); please ask again in a minute.";
		if (choice.key.empty())
			return "I can answer questions about HermOS by myself. For anything else, this system has no AI model: "
			       "enter the key of an AI in System > AI (this needs the internet), or install HermOS, "
			       "which brings the local AI.";
		return "Shiro could not get an answer: " + (g_last_error.empty() ? std::string("unknown error") : g_last_error) + ".";
	}

	/* the click on "Test" at System > AI: "<number> ok <model>" or "<number> failed <reason>" */
	void answer_test(Choice const &choice, bool rng_ok)
	{
		int const provider = Ai::index_of(choice.ai.c_str());
		g_last_error.clear();
		std::string out;
		if (provider < 0 || choice.key.empty()) g_last_error = "no key";
		else if (!rng_ok) g_last_error = "this computer has no source of random numbers";
		else {
			Route const route = provider_route(provider, choice.key, true);
			if (!route.url.empty()) out = " ok " + log_safe(route.model, 60);
		}
		if (out.empty()) out = " failed " + log_safe(g_last_error, 100);
		write_file("/mykee/ai_state", std::to_string(choice.test) + out);
		printf("MyKee: test of %s:%s\n", log_safe(choice.ai, 12).c_str(), out.c_str());
	}

	/*
	 * Hermes' own line (src/app/hermes): plans and work of the agents. Only the AI that the person chose;
	 * the small local model does not answer here, it cannot plan. "<seq>\n<ok|failed>\n<text>"
	 */
	void answer_hermes(std::string &last, Choice const &choice, bool rng_ok)
	{
		std::string req = read_file("/mykee/hermes_request"); trim(req);
		if (req.empty() || req == last) return;
		last = req;
		size_t const nl = req.find('\n'); if (nl == std::string::npos) return;
		std::string const seq = req.substr(0, nl); std::string out;
		printf("MyKee: Hermes asks, %u bytes\n", (unsigned)(req.size() - nl - 1));
		int const provider = Ai::index_of(choice.ai.c_str()); g_last_error.clear();
		if (provider < 0 || choice.key.empty()) g_last_error = "Agents need an AI with a key: System > AI";
#ifdef HERMOS_HERMES_TEST
		/* only in test images (.github/hermes-test): a plan and an answer without the internet */
		else if (choice.key.compare(0, 11, "hermes-test") == 0) {
			std::string const q = req.substr(nl + 1);
			out = q.find("Write a plan") != std::string::npos
			    ? (q.find("impossible") != std::string::npos ? "{\"cannot\":\"HermOS has no coffee machine.\"}"
			     : "Here it is: {\"name\":\"Test agent\",\"when\":{\"daily\":\"08:00\"},\"steps\":[{\"do\":\"ai.ask\",\"in\":{\"text\":\"Say hello\"},\"as\":\"hello\"},"
			       "{\"do\":\"note.new\",\"in\":{\"title\":\"From Hermes {date}\",\"text\":\"{hello}\"}},{\"do\":\"memory.add\",\"in\":{\"text\":\"The test ran\"}},{\"do\":\"tell\",\"in\":{\"text\":\"I wrote: {hello}\"}}]}")
			    : "Hello from the test AI.";
		}
#endif
		else if (!rng_ok) g_last_error = "no source of randomness, so no safe connection";
		else {
			Route const route = provider_route(provider, choice.key, false);
			if (!route.url.empty()) out = route_call(route, req.substr(nl + 1), choice.key, true);
		}
		if (out.size() > 60000) out.resize(60000);
		write_file("/mykee/hermes_response", seq + (out.empty() ? "\nfailed\n" + (g_last_error.empty() ? std::string("the AI sent no answer") : g_last_error) : "\nok\n" + out));
	}

} /* anonymous namespace */


void Libc::Component::construct(Libc::Env &env)
{
	(void)env;

	Genode::log("mykee: construct");
	Libc::with_libc([&]() {

		setvbuf(stdout, nullptr, _IOLBF, 0);   /* see hermes_agent_cpp: /dev/log is not a tty */
		setvbuf(stderr, nullptr, _IONBF, 0);
		printf("MyKee router starting\n");

		bool const key_ok = !current_choice().key.empty();
		printf(key_ok ? "MyKee: key loaded from /ai/mykee.key\n"
		              : "MyKee: WARNING: no usable key at /ai/mykee.key (empty or not a key)\n");

		std::vector<Route> routes;
		if (!load_routes(routes)) {
			/* no AI in this image (the live ISO carries no model since V10.7): answer at once
			 * instead of leaving "Waiting for an answer" on the screen */
			printf("MyKee: no usable routes; every request gets the no-AI answer\n");
			std::string last;
			for (;;) {
				std::string req = read_file("/mykee/mykee_request");
				trim(req);
				if (!req.empty() && req != last) {
					last = req;
					size_t const nl = req.find('\n');
					std::string const seq = nl == std::string::npos ? std::string("0") : req.substr(0, nl);
					write_file("/mykee/mykee_response", seq + "\n" +
					           (req.find("\nFacts about HermOS:") != std::string::npos ? "@suggest" :
					            "This live session has no AI model, so I can only answer questions about HermOS. "
					            "Type \"help\" to see what I know."));
				}
				struct timespec const ts = { 0, 200 * 1000 * 1000 };
				nanosleep(&ts, nullptr);
			}
		}

		/* TLS (curl, OpenSSL, the entropy check) only when there is a cloud route: the local
		 * route needs none of it, and must not wait for it */
		bool cloud = false;
		for (auto const &r : routes) if (r.url.compare(0, 8, "local://") != 0) cloud = true;
		bool rng_ok = false;
		if (cloud) {
			Genode::log("mykee: curl init");
			curl_global_init(CURL_GLOBAL_DEFAULT);
			rng_ok = entropy_ok();
			printf(rng_ok ? "MyKee: entropy source OK\n"
			              : "MyKee: ERROR: /dev/random is not random; refusing to open TLS connections\n");
		}

		for (size_t i = 0; i < routes.size(); ++i)
			printf("MyKee route [%zu] '%s' -> %s (model %s)\n",
			       i, routes[i].name.c_str(), routes[i].url.c_str(),
			       routes[i].model.c_str());

		printf("MyKee router ready (%zu routes, fallback chain)\n", routes.size());

		std::string last, last_hermes;
		unsigned tested = current_choice().test;

		for (;;) {

			if (cloud) {
				Choice const choice = current_choice();
				if (choice.test && choice.test != tested) { tested = choice.test; answer_test(choice, rng_ok); }
				answer_hermes(last_hermes, choice, rng_ok);
			}

			std::string req = read_file("/mykee/mykee_request");
			trim(req);

			if (!req.empty() && req != last) {
				last = req;

				/* "<seq>\n<prompt>": the answer carries the same seq, so a stale one is never taken */
				size_t const nl = req.find('\n');
				std::string const seq    = nl == std::string::npos ? std::string("0") : req.substr(0, nl);
				std::string const prompt = nl == std::string::npos ? req : req.substr(nl + 1);
				Genode::log("mykee: new request");
				printf("MyKee: request %s (%u bytes): [%s]\n", log_safe(seq, 12).c_str(), (unsigned)prompt.size(),
				       log_safe(prompt).c_str());

				g_last_error.clear();
				std::string const out = mykee_route(routes, prompt, current_choice(), rng_ok);
				printf("MyKee: response (%u bytes): [%s]\n", (unsigned)out.size(), log_safe(out).c_str());

				write_file("/mykee/mykee_response", seq + "\n" + out);
			}

			struct timespec const ts = { 0, 200 * 1000 * 1000 }; /* 200 ms */
			nanosleep(&ts, nullptr);
		}
	});
}
