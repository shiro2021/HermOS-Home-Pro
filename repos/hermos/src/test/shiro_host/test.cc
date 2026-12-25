/*
 * Host test of Shiro's knowledge: test KB QUESTIONS [-v]
 *
 * QUESTIONS has lines "question | words the answer must contain, separated by ;" or "question | -" for a question
 * that must not be answered from the knowledge base.
 */
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iostream>
#include <iterator>
#include "../../app/hermes_agent_cpp/knowledge.h"

static std::string lower(std::string s) { for (auto &c : s) if (c >= 'A' && c <= 'Z') c = char(c + 32); return s; }

int main(int argc, char **argv)
{
	if (argc < 3) return 2;
	bool const verbose = argc > 3;
	std::ifstream kb(argv[1]), qs(argv[2]);
	Shiro_knowledge::Base base;
	base.load(std::string(std::istreambuf_iterator<char>(kb), { }));

	unsigned ok = 0, wrong = 0, unsure = 0;
	std::string line;
	while (std::getline(qs, line)) {
		size_t const bar = line.rfind(" | ");
		if (line.empty() || line[0] == '#' || bar == std::string::npos) continue;
		std::string const q = line.substr(0, bar), want = lower(line.substr(bar + 3));
		auto const hits = base.search(q, 3);
		bool const sure = !hits.empty() && base.sure(hits[0]);
		std::string const answer = sure ? lower(base.entry(hits[0].entry).answer) : "";
		bool good = want == "-" ? !sure : sure;
		if (want != "-") for (size_t p = 0; good && p <= want.size(); ) {
			size_t e = want.find(';', p); if (e == std::string::npos) e = want.size();
			good = answer.find(want.substr(p, e - p)) != std::string::npos; p = e + 1;
		}
		if (good) ok++; else if (!sure) unsure++; else wrong++;
		if (!good || verbose)
			printf("%s %-55s score %.2f cover %.2f -> %s\n", good ? "ok    " : sure ? "WRONG " : "unsure", q.c_str(),
			       hits.empty() ? 0 : hits[0].score, hits.empty() ? 0 : hits[0].cover, hits.empty() ? "nothing" : base.entry(hits[0].entry).title.c_str());
	}

	using Shiro_knowledge::last_attribute;
	auto check = [&] (std::string const &in, char const *name, char const *want) {
		std::string const got = last_attribute(in, name);
		if (got == want) ok++; else { wrong++; printf("WRONG  attribute [%s] -> [%s]\n", in.c_str(), got.c_str()); } };
	check("ui_intent | prompt: What is a Cell?\n-", "prompt", "What is a Cell?");
	check("ui_intent | id: 3 | prompt: a | b: c\n-", "prompt", "a | b: c");
	check("ui_intent\n-", "prompt", "");
	check("<ui_intent prompt=\"What is a Cell?\"/>", "prompt", "What is a Cell?");
	check("mykee_key | key: abc-DEF_1\n-", "key", "abc-DEF_1");

	printf("%u right, %u wrong, %u left to a model\n", ok, wrong, unsure);
	return wrong != 0;
}
