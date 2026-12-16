/* transcode_probe.c -- HTranscode* aliases and HTransfer pairs.

   The shipped export table gives HTranscodeUtf8ToSystem and HTranscodeUtf8ToWstr
   the same RVA 0x821500, and HTranscodeSystemToUtf8 / HTranscodeWstrToUtf8 the
   same 0x821380, so those are aliases. HTranscodeLocal8bitToWstr (0x821b80) and
   HTranscodeWstrToLocal8bit (0x821980) are separate bodies but use the ANSI code
   page 0 instead of 65001.

   The last two report through two out parameters. Their exact meaning is not
   obvious from the disassembly -- the branch on used_default == 0 sets the flag
   -- so this probe only prints what comes back and lets the differential run
   decide whether this build agrees. */
#include <stdio.h>
#include <string.h>
#include <wchar.h>
#include "Halcon.h"

extern Herror HTranscodeUtf8ToWstr(Hproc_handle, int, wchar_t**, char const*,
                                  int*, int*);
extern Herror HTranscodeWstrToUtf8(Hproc_handle, int, char**, wchar_t const*,
                                  long long*, int*);
extern Herror HTranscodeLocal8bitToWstr(Hproc_handle, int, wchar_t**, char const*,
                                        int*, int*);
extern Herror HTranscodeWstrToLocal8bit(Hproc_handle, int, char**, wchar_t const*,
                                        int*, int*);
extern void HSnprintf(char*, size_t, char const*, ...);

static void wide(char const* tag, Herror rc, void* p, int a, int b)
{
  printf("%-24s rc=%d a=%d b=%d", tag, rc, a, b);
  if (rc == 2 && p)
  {
    unsigned short const* w = (unsigned short const*)p;
    int i;

    printf(" cps=");
    for (i = 0; i < 4 && w[i]; i++) printf("%04x,", w[i]);
  }
  printf("\n");
}

static void narrow(char const* tag, Herror rc, void* p, int a, int b)
{
  printf("%-24s rc=%d a=%d b=%d", tag, rc, a, b);
  if (rc == 2 && p) printf(" bytes=");
  if (rc == 2 && p)
  {
    unsigned char const* c = (unsigned char const*)p;
    int i;

    for (i = 0; i < 4 && c[i]; i++) printf("%02x,", c[i]);
  }
  printf("\n");
}

int main(void)
{
  Hproc_handle proc = NULL;
  void* out;
  int   a, b;
  Herror rc;
  char  buf[64];

  setvbuf(stdout, NULL, _IONBF, 0);
  if (HCreateHProc(-1, &proc) != H_MSG_OK) { printf("noproc\n"); return 1; }
  printf("proc ok\n");

  out = NULL; a = 7; b = 7;
  rc = HTranscodeUtf8ToWstr(NULL, 0, (wchar_t**)&out, "hi", &a, &b);
  wide("utf8->wstr ascii", rc, out, a, b);

  out = NULL; a = 7; b = 7;
  rc = HTranscodeUtf8ToWstr(NULL, 0, (wchar_t**)&out, "\xe2\x82\xac", &a, &b);
  wide("utf8->wstr euro", rc, out, a, b);

  out = NULL; a = 7; b = 7;
  rc = HTranscodeLocal8bitToWstr(NULL, 0, (wchar_t**)&out, "hi", &a, &b);
  wide("local->wstr ascii", rc, out, a, b);

  out = NULL; a = 7; b = 7;
  rc = HTranscodeLocal8bitToWstr(NULL, 0, (wchar_t**)&out, NULL, &a, &b);
  wide("local->wstr null", rc, out, a, b);

  /* a pure ASCII wide string round trips through ANSI unchanged */
  {
    wchar_t const* w = L"plain";
    long long len = 7;

    out = NULL; a = 7; b = 7;
    rc = HTranscodeWstrToUtf8(NULL, 0, (char**)&out, w, &len, &a);
    narrow("wstr->utf8 ascii", rc, out, (int)len, a);
  }

  {
    wchar_t const* w = L"plain";

    out = NULL; a = 7; b = 7;
    rc = HTranscodeWstrToLocal8bit(NULL, 0, (char**)&out, w, &a, &b);
    narrow("wstr->local ascii", rc, out, a, b);
  }

  /* U+20AC is not in every ANSI code page, so this is the lossy case */
  {
    wchar_t const w[2] = { 0x20ac, 0 };

    out = NULL; a = 7; b = 7;
    rc = HTranscodeWstrToLocal8bit(NULL, 0, (char**)&out, w, &a, &b);
    narrow("wstr->local euro", rc, out, a, b);
  }

  {
    out = NULL; a = 7; b = 7;
    rc = HTranscodeWstrToLocal8bit(NULL, 0, (char**)&out, NULL, &a, &b);
    narrow("wstr->local null", rc, out, a, b);
  }

  HSnprintf(buf, sizeof buf, "%d-%s-%.2f", 42, "xy", 1.5);
  printf("%-24s \"%s\"\n", "HSnprintf", buf);
  HSnprintf(buf, 5, "%s", "abcdefg");
  printf("%-24s \"%s\"\n", "HSnprintf trunc", buf);

  HDeleteHProc(proc, false, H_MSG_OK);
  printf("end\n");
  return 0;
}
