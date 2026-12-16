/*****************************************************************************
 * message.h -- message and message queue payloads
 *****************************************************************************
 *
 * Architecture recovered with tools/op_strings.py: a message is a dict with a
 * kind tag (both live in source/hlib/container/CDict.c of the shipped tree) and
 * the queue is a separate handle type (source/hlib/system/CMessageQueue.c).
 *
 *****************************************************************************/

#ifndef HALCONLITE_MESSAGE_H
#define HALCONLITE_MESSAGE_H

#include <windows.h>

#include "Halcon.h"

#include "dict.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct HtsMsgQueueNode
{
  struct HtsMsgQueueNode* next;
  HtsDict*                msg;
} HtsMsgQueueNode;

/* A queue is shared between threads: producer_consumer pushes from a producer
   thread and pops from a consumer thread, and dequeue_message with
   timeout='infinite' has to wait for a message instead of spinning. The handle
   registry lock does not cover the queue body, so the queue carries its own lock
   and a condition variable that push signals. */
typedef struct HtsMsgQueue
{
  HtsMsgQueueNode*   head;
  HtsMsgQueueNode*   tail;
  INT4_8             count;
  INT4_8             max_size; /* -1 = unlimited (the shipped default) */
  CRITICAL_SECTION   lock;
  CONDITION_VARIABLE ready;
} HtsMsgQueue;

HtsMsgQueue* HtsMsgQueueNew(void);
void         HtsMessageDestroy(void* data);
void         HtsMessageQueueDestroy(void* data);
bool         HtsMsgQueuePush(HtsMsgQueue* q, HtsDict* msg);
HtsDict*     HtsMsgQueuePop(HtsMsgQueue* q);

/* Pop, waiting for a message when `block` is set (dequeue_message 'infinite'). */
HtsDict*     HtsMsgQueuePopWait(HtsMsgQueue* q, bool block);
void         HtsMsgQueueClear(HtsMsgQueue* q);

#ifdef __cplusplus
}
#endif

#endif /* HALCONLITE_MESSAGE_H */