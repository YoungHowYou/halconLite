// pkglprobe.c -- load an extension package exactly the way the runtime does and
// report whether it (and its dependency chain) resolves. Used to prove a package
// folder is self-contained, i.e. works without PATH/env on a field machine.
#include <windows.h>
#include <stdio.h>

int main(int argc, char** argv)
{
  HMODULE mod;
  FARPROC init;
  if (argc < 2) { printf("usage: pkglprobe <path-to-pkg.dll> [<preload.dll> ...]\n"); return 2; }
  /* Packages import the runtime (litecore.dll); a host always has it loaded
     already, so preload whatever the caller names to reproduce that state. */
  {
    int i;
    for (i = 2; i < argc; ++i) {
      /* altered search path here too: a preload must resolve its own
         dependencies from its own folder, exactly like the host does. */
      HMODULE pre = LoadLibraryExA(argv[i], NULL, LOAD_WITH_ALTERED_SEARCH_PATH);
      printf("preload %s -> %p (err %lu)\n", argv[i], (void*)pre,
             pre == NULL ? (unsigned long)GetLastError() : 0UL);
      if (pre == NULL) return 4;
    }
  }
  mod = LoadLibraryExA(argv[1], NULL, LOAD_WITH_ALTERED_SEARCH_PATH);
  if (mod == NULL) {
    printf("LOAD FAIL %lu %s\n", (unsigned long)GetLastError(), argv[1]);
    return 1;
  }
  init = GetProcAddress(mod, "HXPkgInit");
  printf("loaded=%p HXPkgInit=%p\n", (void*)mod, (void*)init);
  return init == NULL ? 3 : 0;
}
