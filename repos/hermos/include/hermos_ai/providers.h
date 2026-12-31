/*
 * \brief  The AIs that HermOS can ask with the person's own key (System > AI)
 *
 * All of them speak the OpenAI-compatible form: BASE/chat/completions and BASE/models. A key goes to the
 * address of its own provider and nowhere else. Model names change every few months, so none is needed
 * here: the router asks the provider for its list and takes the first entry of "models" that is in it
 * ("name*": the first name that starts like this). Alphabetical order; a place is not for sale.
 */
#ifndef _HERMOS_AI__PROVIDERS_H_
#define _HERMOS_AI__PROVIDERS_H_

namespace Ai {

	struct Provider
	{
		char const *id, *name, *base, *key_page;
		char const *models[4];
		bool completion_tokens;   /* the limit is called max_completion_tokens */
		char const *check;        /* the list of models is open to everybody: this address tests the key */
		bool no_thinking = false; /* it thinks at length unless told not to: a short question should not wait for that */
	};

	enum { COUNT = 6 };

	static Provider const providers[COUNT] = {
		{ "openai",     "ChatGPT",    "https://api.openai.com/v1",  "platform.openai.com/api-keys",
		  { "chat-latest", "gpt-5.6-sol", "gpt-6*", "gpt-5*" }, true, nullptr },
		{ "claude",     "Claude",     "https://api.anthropic.com/v1", "console.anthropic.com/settings/keys",
		  { "claude-sonnet*", "claude-haiku*", "claude-opus*", nullptr }, false, nullptr },
		{ "deepseek",   "DeepSeek",   "https://api.deepseek.com",   "platform.deepseek.com/api_keys",
		  { "deepseek-flash", "deepseek-v4*", "deepseek*", nullptr }, false, nullptr, true },
		{ "gemini",     "Gemini",     "https://generativelanguage.googleapis.com/v1beta/openai", "aistudio.google.com/apikey",
		  { "gemini-flash-latest", "gemini-3.8-flash", "gemini-3*", nullptr }, false, nullptr },
		{ "mistral",    "Mistral",    "https://api.mistral.ai/v1",  "console.mistral.ai/api-keys",
		  { "mistral-large-latest", "mistral-medium-latest", "mistral-small-latest", "mistral*" }, false, nullptr },
		{ "openrouter", "OpenRouter", "https://openrouter.ai/api/v1", "openrouter.ai/keys",
		  { "openrouter/auto", nullptr, nullptr, nullptr }, false, "/key" },
	};

	static inline bool same(char const *a, char const *b)
	{
		while (*a && *a == *b) { ++a; ++b; }
		return !*a && !*b;
	}

	/* index of a provider, -1: none (the local Shiro answers) */
	static inline int index_of(char const *id)
	{
		for (int i = 0; i < COUNT; ++i) if (same(providers[i].id, id)) return i;
		return -1;
	}

	static inline bool matches(char const *want, char const *name)
	{
		for (; *want && *want != '*'; ++want, ++name) if (*want != *name) return false;
		return *want == '*' || !*name;
	}
}

#endif /* _HERMOS_AI__PROVIDERS_H_ */
