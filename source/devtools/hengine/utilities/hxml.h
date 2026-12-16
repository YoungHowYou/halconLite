/*****************************************************************************
 * hxml.h -- the XML reader the HDevelop file format needs
 *****************************************************************************
 *
 * A .hdev file is XML (verified with the shipped hrun: handing it a plain text
 * script fails with "Start tag expected"). Only the small subset the format
 * uses is supported:
 *
 *   <hdevelop ...>                 document element
 *   <procedure name="...">         one procedure, several may follow
 *   <interface> ... </interface>   parameter declarations (parsed as text)
 *   <body>                         the statements
 *     <l>one or more source lines</l>
 *     <c>a comment</c>
 *   </body>
 *   <docu> ... </docu>             documentation, ignored here
 *
 * Character and predefined entities are decoded. Everything else is reported
 * as a parse error instead of being silently dropped.
 *
 *****************************************************************************/

#ifndef HENGINE_HXML_H
#define HENGINE_HXML_H

#include "Halcon.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct HXmlProc
{
  char*  name;        /* procedure name, owned                       */
  char** lines;       /* decoded <l> / <c> texts in document order    */
  char*  is_comment;  /* 1 for <c> entries, 0 for <l> ones            */
  int    count;
  char*  interface_text; /* raw <interface> body, NULL when absent    */
} HXmlProc;

typedef struct HXmlDoc
{
  HXmlProc* procs;
  int       count;
} HXmlDoc;

/* Parse a file. Returns NULL and writes a message to `err` (when non NULL) on
   failure. */
HXmlDoc* HXmlParseFile(char const* path, char* err, int err_size);

void HXmlFree(HXmlDoc* doc);

/* Index of a procedure by name, or -1. */
int HXmlFindProc(HXmlDoc const* doc, char const* name);

#ifdef __cplusplus
}
#endif

/* fopen that understands a UTF-8 path on Windows (wide characters first, ANSI
 * fallback).  Used for the script, the procedure files and the procedure-path
 * probes so a deploy folder under a non-ASCII path still loads. */
FILE* HXmlOpenUtf8(char const* path);

#endif /* HENGINE_HXML_H */