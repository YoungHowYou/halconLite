/* file_probe.c -- HAccess, HStat and HSetCurDir on both builds.

   Paths go through the transcoding family first, so this also exercises
   HTranscodeUtf8ToSystem and the long path normaliser. The fixture file holds
   exactly ten bytes, so a correct stat path must report size 10. */
#include <stdio.h>
#include <string.h>
#include "Halcon.h"
#include "hlib/HInstance.h"

/* The MSVC _stat64 layout: st_size sits at +24, after six small fields and the
   padding that follows them, and the whole record is 56 bytes. */
typedef struct probe_stat
{
  unsigned char pad0[24];
  long long     st_size;
  long long     st_atime;
  long long     st_mtime;
  long long     st_ctime;
} ProbeStat;

int main(void)
{
  Hproc_handle proc = NULL;
  ProbeStat    st;
  int          modes[] = { 0, 2, 4, 6 };
  int          i;

  setvbuf(stdout, NULL, _IONBF, 0);
  if (HCreateHProc(-1, &proc) != H_MSG_OK) { printf("noproc\n"); return 1; }
  printf("proc ok\n");

  for (i = 0; i < 4; i++)
    printf("access mode=%d  existing=%d  dir=%d  absent=%d  empty=%d\n",
           modes[i],
           HAccess(proc, "probe_fixture.txt", modes[i]),
           HAccess(proc, ".", modes[i]),
           HAccess(proc, "no_such_file_xyz", modes[i]),
           HAccess(proc, "", modes[i]));
  printf("access done\n");

  memset(&st, 0, sizeof st);
  printf("stat utf8   rc=%d size=%lld\n", HStat(proc, "probe_fixture.txt", &st, 2), st.st_size);
  memset(&st, 0, sizeof st);
  printf("stat loc    rc=%d size=%lld\n", HStat(proc, "probe_fixture.txt", &st, 3), st.st_size);
  memset(&st, 0, sizeof st);
  printf("stat narrow rc=%d size=%lld\n", HStat(proc, "probe_fixture.txt", &st, 0), st.st_size);
  memset(&st, 0, sizeof st);
  printf("stat absent rc=%d\n", HStat(proc, "no_such_file_xyz", &st, 2));
  printf("stat done\n");

  printf("chdir sub   =%d\n", HSetCurDir(proc, "probe_sub", 2));
  printf("chdir up    =%d\n", HSetCurDir(proc, "..", 3));
  printf("chdir bogus =%d\n", HSetCurDir(proc, "no_such_dir_xyz", 2));
  printf("chdir done\n");

  HDeleteHProc(proc, false, H_MSG_OK);
  printf("end\n");
  return 0;
}
