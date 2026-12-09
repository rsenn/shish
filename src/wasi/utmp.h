#ifndef WASI_UTMP_H
#define WASI_UTMP_H

/* no login database on WASI: the record layout only has to compile */
#define USER_PROCESS 7

struct utmp {
  short ut_type;
  int ut_pid;
  char ut_line[32], ut_user[32], ut_host[256];
};

#endif
