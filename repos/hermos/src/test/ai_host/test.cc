/* host test of mykee_router: which model is taken, how answers are read, whose key is used. run.sh */
#include "../../app/mykee_router/main.cc"
#include <map>
static int bad = 0;
static void is(char const *what, std::string const &a, std::string const &b)
{ if (a != b) { ++bad; printf("FAIL %s: [%s], expected [%s]\n", what, a.c_str(), b.c_str()); } else printf("PASS %s\n", what); }
int main(int argc, char **)
{
	auto pick = [] (char const *ai, char const *list) { return choose_model(Ai::providers[Ai::index_of(ai)], model_names(list)); };
	is("claude takes the newest sonnet", pick("claude", R"({"data":[{"id":"claude-opus-5-6"},{"id":"claude-sonnet-5-6"},{"id":"claude-sonnet-5-5"}]})"), "claude-sonnet-5-6");
	is("openai takes chat-latest", pick("openai", R"({"data":[{"id":"gpt-image-2"},{"id":"gpt-5.6-sol"},{"id":"chat-latest"}]})"), "chat-latest");
	is("gemini without models/", pick("gemini", R"({"data":[{"id":"models/embedding-1"},{"id":"models/gemini-3.8-flash"}]})"), "gemini-3.8-flash");
	is("mistral", pick("mistral", R"({"data":[{"id":"codestral-latest"},{"id":"mistral-small-latest"}]})"), "mistral-small-latest");
	is("deepseek takes the flash", pick("deepseek", R"({"data":[{"id":"deepseek-v4-pro"},{"id":"deepseek-flash"}]})"), "deepseek-flash");
	is("deepseek's answer, not its thoughts", answer_of(R"({"choices":[{"message":{"reasoning_content":"hm","content":"Bread."}}]})"), "Bread.");
	{ json q; q["thinking"] = {{ "type", "disabled" }}; is("thinking switched off", q.dump(), R"({"thinking":{"type":"disabled"}})"); }
	is("nothing known", pick("mistral", R"({"data":[{"id":"x"}]})"), "");
	is("broken list", pick("claude", "<html>"), "");
	is("answer text", answer_of(R"({"choices":[{"message":{"content":"Bread."}}]})"), "Bread.");
	is("answer in parts", answer_of(R"({"choices":[{"message":{"content":[{"type":"thinking","thinking":"hm"},{"type":"text","text":"Bread."}]}}]})"), "Bread.");
	is("no content", answer_of(R"({"choices":[{"message":{"content":null}}]})"), "");
	is("error", answer_of(R"({"error":{"message":"no"}})"), "");
	is("no AI known", std::to_string(Ai::index_of("shiro")), "-1");
	for (auto const &p : Ai::providers) is(p.name, std::string(p.base).substr(0, 8), "https://");
	if (argc > 1) {   /* "online": every address exists and refuses a wrong key */
		curl_global_init(CURL_GLOBAL_DEFAULT);
		for (auto const &p : Ai::providers) {
			std::string body, req = R"({"model":"x","messages":[{"role":"user","content":"hi"}]})", out;
			long const list = https(p.name, std::string(p.base) + (p.check ? p.check : "/models"), "wrong-key-0123456789", nullptr, body);
			long const chat = https(p.name, std::string(p.base) + "/chat/completions", "wrong-key-0123456789", &req, out);
			printf("%s: models %ld, chat %ld (%s)\n", p.name, list, chat, g_last_error.c_str());
		}
	}
	printf(bad ? "%d FAILED\n" : "all right\n", bad);
	return bad != 0;
}
