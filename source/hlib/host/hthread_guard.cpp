/*****************************************************************************
 * hthread_guard.cpp -- keep C++ exceptions from escaping the worker threads
 *                       this runtime spawns for par_start.
 *
 * The thread body is written in C and calls straight into the operator that the
 * script started. When an extension package (OpenVINO inside VisionExt, say)
 * throws, the exception unwinds out of a raw thread entry point; the CRT then
 * calls std::terminate and the whole process disappears without a diagnostic.
 * Catching here turns that into an ordinary "the parallel call failed" result
 * so the script's catch (Exception) can report it.
 *****************************************************************************/

#include <windows.h>

#include <exception>
#include <string>

extern "C" {

typedef void* (*HtsHThreadEntry)(void* arg);

/* Runs one parallel entry with the C++ exception barrier in place. Defined in
   C so hthread.c keeps its plain C bookkeeping (status/result/Join). */
void* HtsCallEntryGuarded(HtsHThreadEntry entry, void* arg)
{
  if (entry == nullptr) return nullptr;
  try
  {
    return entry(arg);
  }
  catch (const std::exception& e)
  {
    OutputDebugStringA("hthread: parallel call failed: ");
    OutputDebugStringA(e.what());
    OutputDebugStringA("\n");
    return nullptr;
  }
  catch (...)
  {
    OutputDebugStringA("hthread: parallel call failed with an unknown exception\n");
    return nullptr;
  }
}

}  /* extern "C" */
