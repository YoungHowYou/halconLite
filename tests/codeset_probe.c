/* codeset_probe.c -- HTranscodeCodesetToUtf8 and, above all, its fast path.

   The fast path answers the caller's own pointer and reports nothing allocated,
   which is the one behaviour a naive implementation gets wrong. The probe keeps
   the source buffers alive for the whole run so pointer identity means what it
   should. */
#include <stdio.h>
#include <string.h>
#include "Halcon.h"
#include "hlib/HInstance.h"

static void show(char const* tag, Herror rc, char* out, char const* src,
                 int degraded, int allocated)
{
  printf("%-10s rc=%d alias=%d degraded=%d allocated=%d text=%s\n", tag, rc,
         out == src ? 1 : 0, degraded, allocated,
         out != NULL ? out : "(null)");
}

int main(void)
{
  Hproc_handle proc = NULL;
  char*  out;
  int    degraded;
  bool   allocated;
  Herror rc;

  setvbuf(stdout, NULL, _IONBF, 0);
  if (HCreateHProc(-1, &proc) != H_MSG_OK) { printf("noproc\n"); return 1; }
  printf("proc ok\n");

  {
    static char const ascii[] = "hello";
    out = NULL; degraded = -1; allocated = false;
    rc = HTranscodeCodesetToUtf8(proc, 4, 1252, &out, ascii, &degraded, &allocated);
    show("ascii", rc, out, ascii, degraded, allocated);
  }

  {
    static char const empty[] = "";
    out = NULL; degraded = -1; allocated = false;
    rc = HTranscodeCodesetToUtf8(proc, 4, 1252, &out, empty, &degraded, &allocated);
    show("empty", rc, out, empty, degraded, allocated);
  }

  {
    static char const latin[] = "caf\xe9";        /* 0xE9 is e-acute in CP1252 */
    out = NULL; degraded = -1; allocated = false;
    rc = HTranscodeCodesetToUtf8(proc, 4, 1252, &out, latin, &degraded, &allocated);
    show("latin1", rc, out, latin, degraded, allocated);
    if (allocated && out != NULL) (void)HXFreeGeneral(proc, out);
  }

  {
    static char const utf8[] = "caf\xc3\xa9";     /* the same text as UTF-8 */
    out = NULL; degraded = -1; allocated = false;
    rc = HTranscodeCodesetToUtf8(proc, 4, 65001, &out, utf8, &degraded, &allocated);
    show("utf8src", rc, out, utf8, degraded, allocated);
    if (allocated && out != NULL) (void)HXFreeGeneral(proc, out);
  }

  {
    static char const ascii[] = "plain";
    out = NULL; degraded = -1;
    rc = HTranscodeCodesetToUtf8(proc, 4, 1252, &out, ascii, &degraded, NULL);
    show("noallocp", rc, out, ascii, degraded, 0);
    if (out != NULL && out != ascii) (void)HXFreeGeneral(proc, out);
  }

  {
    static char const bad[] = "\xff\xfe";         /* invalid in UTF-8 */
    out = NULL; degraded = -1; allocated = false;
    rc = HTranscodeCodesetToUtf8(proc, 4, 65001, &out, bad, &degraded, &allocated);
    show("badutf8", rc, out, bad, degraded, allocated);
    if (allocated && out != NULL) (void)HXFreeGeneral(proc, out);
  }

  /* ---- the reverse direction ---- */

  {
    static char const ascii[] = "hello";
    out = NULL; degraded = -1; allocated = false;
    rc = HTranscodeUtf8ToCodeset(proc, 4, 1252, &out, ascii, &degraded, &allocated);
    show("r-ascii", rc, out, ascii, degraded, allocated);
  }

  {
    static char const utf8[] = "caf\xc3\xa9";     /* representable in CP1252 */
    out = NULL; degraded = -1; allocated = false;
    rc = HTranscodeUtf8ToCodeset(proc, 4, 1252, &out, utf8, &degraded, &allocated);
    show("r-fits", rc, out, utf8, degraded, allocated);
    if (allocated && out != NULL) (void)HXFreeGeneral(proc, out);
  }

  {
    /* U+4E2D is not representable in CP1252, so the default char is used and
       the replacement has to be reported through the high bit of degraded. */
    /* Split so the hex escape does not swallow the following b. */
    static char const cjk[] = "a" "\xe4\xb8\xad" "b";
    out = NULL; degraded = -1; allocated = false;
    rc = HTranscodeUtf8ToCodeset(proc, 4, 1252, &out, cjk, &degraded, &allocated);
    show("r-lossy", rc, out, cjk, degraded, allocated);
    if (allocated && out != NULL) (void)HXFreeGeneral(proc, out);
  }

  {
    static char const bad[] = "\xff\xfe";
    out = NULL; degraded = -1; allocated = false;
    rc = HTranscodeUtf8ToCodeset(proc, 4, 1252, &out, bad, &degraded, &allocated);
    show("r-badutf8", rc, out, bad, degraded, allocated);
    if (allocated && out != NULL) (void)HXFreeGeneral(proc, out);
  }

  {
    static char const utf8[] = "caf\xc3\xa9";
    out = NULL; degraded = -1;
    rc = HTranscodeUtf8ToCodeset(proc, 4, 1252, &out, utf8, &degraded, NULL);
    show("r-noallocp", rc, out, utf8, degraded, 0);
    if (out != NULL && out != utf8) (void)HXFreeGeneral(proc, out);
  }

  HDeleteHProc(proc, false, H_MSG_OK);
  printf("end\n");
  return 0;
}