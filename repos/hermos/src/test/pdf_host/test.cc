/* Host test of the PDF Cell's engine: test <pdf> <out dir> [mutations] */
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>
#include "engine.h"
using namespace Hermos_pdf;
static int bad = 0; static void ck(bool ok, char const *w) { if (!ok) { bad++; printf("WRONG %s\n", w); } }
static std::vector<u8> slurp(char const *p) { std::vector<u8> v; if (FILE *f = fopen(p, "rb")) { int c; while ((c = fgetc(f)) != EOF) v.push_back(u8(c)); fclose(f); } return v; }
static void ppm(std::string p, Answer const &a) { FILE *f = fopen(p.c_str(), "wb"); fprintf(f, "P6\n%u %u\n255\n", a.w, a.h); u32 const *x = (u32 const *)a.data(); for (u32 i = 0; i < a.w*a.h; i++) { fputc(x[i] >> 16 & 255, f); fputc(x[i] >> 8 & 255, f); fputc(x[i] & 255, f); } fclose(f); }
static Request *R = (Request *)calloc(1, REQUEST_BYTES); static Answer *A = (Answer *)malloc(ANSWER_BYTES);
static u32 ask(Engine &e, u32 op, u32 page, float scale = 1.5f, char const *query = "") { R->magic = REQUEST_MAGIC; R->id++; R->op = op; R->page = page; R->scale = scale; snprintf(R->query, sizeof R->query, "%s", query); size_t n = e.handle(*R, *A, ANSWER_BYTES); ck(n <= ANSWER_BYTES && A->id == R->id, "answer"); return A->status; }
int main(int argc, char **v)
{
	std::vector<u8> const d = slurp(v[1]); std::string const o = v[2];
	{ Engine e(d.data(), d.size());
	  ck(ask(e, OP_PAGE, 0) == ST_OK, "first page"); printf("%u pages, %ux%u px, %u letters, %u links\n", A->pages, A->w, A->h, A->num_chars, A->num_links); ppm(o + "/page1.ppm", *A);
	  Char const *c = (Char const *)(A->data() + size_t(A->w)*A->h*4); std::string t; for (u32 i = 0; i < A->num_chars && i < 60; i++) { char b[8]; int l = fz_runetochar(b, int(c[i].cp)); t.append(b, size_t(l)); } printf("text: %s\n", t.c_str());
	  Mark hl { HIGHLIGHT, 0, 0xffd54a, 0, 0, 0, 0, 0, 0, 0 }; if (A->num_chars > 12) { hl.x0 = c[0].x0; hl.y0 = c[0].y0; hl.x1 = c[11].x1; hl.y1 = c[11].y1; }
	  ck(ask(e, OP_PAGE, 999999) == ST_PAGE, "page out of range"); ck(ask(e, OP_PAGE, 0, 1e9f) == ST_OK && A->w*A->h <= MAX_PIXELS, "huge scale"); ck(ask(e, OP_PAGE, 0, -1) == ST_OK, "negative scale");
	  ck(ask(e, OP_FIND, 0, 1, "hermos") == ST_OK, "find"); printf("%u hits\n", A->num_hits);
	  char const *txt = "Grüße aus HermOS, déjà vu, Здравей, Привет!"; memcpy(R->pool(), txt, strlen(txt)); float *xy = (float *)(R->pool() + 1024); for (int i = 0; i < 40; i++) { xy[2*i] = 100 + 6*i; xy[2*i + 1] = 500 + (i % 8)*5; }
	  R->marks[0] = hl; R->marks[1] = { TEXT, 0, 0xc04000, 80, 420, 420, 450, 14, 0, u32(strlen(txt)) }; R->marks[2] = { INK, 0, 0x2060d0, 0, 0, 0, 0, 3, 1024, 320 }; R->marks[3] = { TEXT, 0, 0, 0, 0, 9, 9, 9, 0xfffffff0, 0xffffffff }; R->num_marks = 4;
	  ck(ask(e, OP_SAVE, 0) == ST_OK && A->num_bytes > d.size(), "save"); FILE *f = fopen((o + "/marked.pdf").c_str(), "wb"); fwrite(A->data(), 1, A->num_bytes, f); fclose(f); R->num_marks = 0; }
	{ std::vector<u8> const m = slurp((o + "/marked.pdf").c_str()); Engine e(m.data(), m.size()); ck(ask(e, OP_PAGE, 0) == ST_OK, "marked file opens"); ppm(o + "/marked.ppm", *A); }
	{ u8 const junk[] = "this is not a pdf at all"; Engine e(junk, sizeof junk); ck(ask(e, OP_PAGE, 0) != ST_OK, "junk refused"); }
	/* damaged files: an error or a picture, never a crash */
	int const rounds = argc > 3 ? atoi(v[3]) : 0; srand(1); int okay = 0;
	for (int i = 0; i < rounds; i++) { std::vector<u8> x = d; for (int k = 1 + rand() % 40; k--; ) x[size_t(rand()) % x.size()] = u8(rand()); if (i % 5 == 0) x.resize(1 + size_t(rand()) % x.size()); Engine e(x.data(), x.size()); if (ask(e, OP_PAGE, u32(rand() % 3), 0.7f) == ST_OK) okay++; }
	if (rounds) printf("%d damaged files, %d still readable\n", rounds, okay);
	puts(bad ? "pdf: FAILED" : "pdf: all right"); return bad;
}
