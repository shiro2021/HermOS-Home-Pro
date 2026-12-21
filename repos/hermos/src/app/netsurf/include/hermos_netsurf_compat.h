/*
 * Declarations NetSurf expects from glibc that Genode's (FreeBSD) libc hides while
 * _POSIX_C_SOURCE is defined (BSD visibility off). The functions are in Genode's libc.
 */
#ifndef _HERMOS_NETSURF_COMPAT_H_
#define _HERMOS_NETSURF_COMPAT_H_
struct in_addr;
int inet_aton(const char *, struct in_addr *);
#endif
