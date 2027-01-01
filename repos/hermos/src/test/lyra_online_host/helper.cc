/* The helpers on the host: helper find|load DIR. Runs until it is stopped */
#define STB_IMAGE_IMPLEMENTATION
#include <vector>
#include "work.h"
int main(int n, char **a)
{
	if (n < 3) return 2;
	Online::Place at; at.videos = std::string(a[2]) + "/Videos"; at.music = std::string(a[2]) + "/Music"; at.ca = getenv("CA") ? getenv("CA") : ""; at.test = getenv("PROXY"); char const *said = ""; size_t c = 0;
	if (!strcmp(a[1], "load")) { Online::Loader l(at); for (;; Online::nap(100)) if (l.step(said)) { printf("load: %s, %.1f MB\n", said, double(l.have)/1e6); fflush(stdout); } }
	Online::Finder f(at); for (;; Online::nap(100)) if (f.step(said, c)) { printf("find: %s, %zu\n", said, c); fflush(stdout); }
}
