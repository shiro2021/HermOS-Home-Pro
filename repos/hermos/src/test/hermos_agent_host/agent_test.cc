/* Host test of the agent core rules (hermos_agent/core.h): g++ -std=gnu++20 -I../../../include agent_test.cc && ./a.out */
#include <cstdio>
#include <cstring>
#include <hermos_agent/core.h>
using namespace Hermos::Agent;
static int bad = 0;
static void ck(bool ok, char const *w) { bad += !ok; std::printf("%s %s\n", ok ? "PASS" : "FAIL", w); }
struct Probe { int ran = 0, verified = 0; bool run_ok = true, verify_ok = true; };
static bool do_run(void *c)    { Probe &p = *(Probe *)c; ++p.ran; return p.run_ok; }
static bool do_verify(void *c) { Probe &p = *(Probe *)c; ++p.verified; return p.verify_ok; }
static Procedure const procs[] = {
	{ "test.read@1",  "read",  CAP_READ_SYSTEM, EFFECT_NONE,        do_run, do_verify },
	{ "test.write@1", "write", CAP_WRITE_FILES, EFFECT_REVERSIBLE,  do_run, do_verify },
	{ "test.wipe@1",  "wipe",  CAP_WRITE_FILES, EFFECT_DESTRUCTIVE, do_run, do_verify },
	{ "test.net@1",   "fetch", CAP_NETWORK,     EFFECT_NONE,        do_run, do_verify } };
static unsigned const GRANTED = CAP_READ_SYSTEM | CAP_WRITE_FILES;      /* no network, no AI */
int main()
{
	{ Probe p; Core c(procs, 4, GRANTED, &p); auto r = c.submit(1, "read"); ck(r.state == TASK_SUCCEEDED && p.ran == 1 && p.verified == 1 && !c.task(1)->held_caps && c.audit_count() == 3, "reading runs at once and gives its rights back"); }
	{ Probe p; Core c(procs, 4, GRANTED, &p); auto r = c.submit(1, "do something clever"); ck(r.state == TASK_AWAITING_CLARIFICATION && !p.ran && c.approve(1, 0) == STATUS_BAD_STATE && std::strstr(c.audit_at(0).note, "no AI backend") && c.cancel(1) == STATUS_OK, "an unknown goal runs nothing"); }
	for (int i = 1; i < 3; i++) { Probe p; Core c(procs, 4, GRANTED, &p); auto r = c.submit(7, procs[i].goal); bool ok = r.state == TASK_AWAITING_APPROVAL && !p.ran && r.digest;
		ok &= c.approve(7, r.digest ^ 1) == STATUS_DIGEST_MISMATCH && !p.ran && c.approve(7, r.digest) == STATUS_OK && p.ran == 1 && c.approve(7, r.digest) == STATUS_BAD_STATE && p.ran == 1; ck(ok, i == 1 ? "a change waits for the yes to exactly this plan" : "deleting, too"); }
	{ Probe p; Core c(procs, 4, GRANTED, &p); c.submit(3, "wipe"); ck(c.reject(3) == STATUS_OK && !p.ran && c.reject(3) == STATUS_BAD_STATE, "a no is a no"); }
	{ Probe p; Core c(procs, 4, GRANTED, &p); auto r = c.submit(1, "fetch"); ck(r.state == TASK_DENIED && c.approve(1, r.digest) == STATUS_BAD_STATE && !p.ran, "a right that was not given cannot be approved"); }
	{ Probe p; p.run_ok = false; Core c(procs, 4, GRANTED, &p); bool a = c.submit(1, "read").state == TASK_FAILED && !p.verified && !c.task(1)->held_caps; Probe q; q.verify_ok = false; Core d(procs, 4, GRANTED, &q); ck(a && d.submit(1, "read").state == TASK_FAILED, "a failure is told as a failure"); }
	{ Probe p; Core c(procs, 4, GRANTED, &p); char big[GOAL_MAX + 8]; std::memset(big, 'x', sizeof big); big[sizeof big - 1] = 0; ck(c.submit(0, "read").status == STATUS_INVALID && c.submit(1, "").status == STATUS_INVALID && c.submit(1, nullptr).status == STATUS_INVALID && c.submit(1, big).status == STATUS_INVALID && c.submit(1, "read").status == STATUS_OK && c.submit(1, "read").status == STATUS_INVALID && c.approve(99, 0) == STATUS_NOT_FOUND, "nonsense is refused"); }
	{ Probe p; Core c(procs, 4, GRANTED, &p); bool ok = true; for (unsigned i = 1; i <= MAX_TASKS; i++) ok &= c.submit(i, "wipe").status == STATUS_OK; ok &= c.submit(100, "read").status == STATUS_BUSY && c.task(1)->state == TASK_AWAITING_APPROVAL && c.cancel(1) == STATUS_OK && c.submit(100, "read").status == STATUS_OK; ck(ok, "nothing that waits for a person is thrown away"); }
	{ Probe p; Core c(procs, 4, GRANTED, &p); for (unsigned i = 1; i <= 40; i++) c.submit(i, "read"); bool ok = c.audit_count() == AUDIT_CAP && c.audit_at(AUDIT_CAP - 1).seq == 120; for (unsigned i = 1; i < c.audit_count(); i++) ok &= c.audit_at(i).seq == c.audit_at(i - 1).seq + 1; ck(ok, "the diary has no gaps"); }
	std::printf(bad ? "%d FAILED\n" : "agent core: all right\n", bad); return bad;
}
