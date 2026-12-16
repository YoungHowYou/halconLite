/* tsps_probe.c -- the TSPSysInfo handle stack, compared by shape rather than by
   address. A pushed node carries a sentinel in +0x88 so that popping it without
   an intervening create shows whether pop returns the stored handle or the node
   itself. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "Halcon.h"
#include "hlib/HInstance.h"

#define NODE_SIZE   0x90
#define NODE_NEXT   0x80
#define NODE_HANDLE 0x88
#define SENTINEL    ((void*)(size_t)0x5A5A)

static char const* tag(void* p, void* node)
{
  if (p == NULL)   return "null";
  if (p == node)   return "node";
  if (p == SENTINEL) return "sentinel";
  return "other";
}

int main(void)
{
  Hproc_handle proc = NULL;
  unsigned char* node;
  void* h0;
  void* h1;
  void* p1;
  void* p2;

  setvbuf(stdout, NULL, _IONBF, 0);
  if (HCreateHProc(-1, &proc) != H_MSG_OK) { printf("noproc\n"); return 1; }

  h0 = HCreateTSPSysInfoHandle();
  printf("create#1      %s\n", h0 ? "non-null" : "null");

  node = (unsigned char*)calloc(1, NODE_SIZE);
  *(void**)(node + NODE_HANDLE) = SENTINEL;
  printf("push          %d\n", HPushTSPSysInfoHandle(node));

  /* Top is `node` now. Popping without a create must report the sentinel that
     the node stores in +0x88. */
  p1 = HPopTSPSysInfoHandle();
  printf("pop(raw)      %s\n", tag(p1, node));
  printf("pop        %d\n", 0);

  /* Push again, then create: create rewrites +0x88 to the node itself. */
  *(void**)(node + NODE_HANDLE) = SENTINEL;
  printf("push2         %d\n", HPushTSPSysInfoHandle(node));
  h1 = HCreateTSPSysInfoHandle();
  printf("create#2      %s\n", tag(h1, node));
  p1 = HPopTSPSysInfoHandle();
  printf("pop(self)     %s\n", tag(p1, node));
  p2 = HPopTSPSysInfoHandle();
  printf("pop(empty)    %s\n", tag(p2, node));

  printf("clear         %d\n", HClearTSPSysInfoHandle(node));
  printf("after clear   %s\n", *(void**)(node + NODE_HANDLE) == NULL ? "cleared" : "kept");

  free(node);
  HDeleteHProc(proc, false, H_MSG_OK);
  return 0;
}