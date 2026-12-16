/*****************************************************************************
 * message.c -- message and message queue payloads
 *****************************************************************************
 *
 * Recovered architecture (tools/op_strings.py reads the source paths out of the
 * shipped operator bodies):
 *
 *   create_message / set_message_tuple / get_message_tuple / get_message_param
 *   / set_message_param / get_message_obj / set_message_obj / clear_message
 *   / read_message / write_message        -> source/hlib/container/CDict.c
 *   create_message_queue / enqueue_message / dequeue_message
 *   / get_message_queue_param / set_message_queue_param / clear_message_queue
 *                                         -> source/hlib/system/CMessageQueue.c
 *
 * So a message *is* a dict with a different kind tag: get_message_tuple carries
 * the same code as get_dict_tuple plus the stricter "Specified key not found"
 * reporting. The queue owns independent copies of the message payloads.
 *
 * Verified on the shipped runtime (tools/dump_message_ops.py):
 *   create_message()                            -> h
 *   set_message_tuple(Msg, "k", (1,2))          -> ok
 *   enqueue_message(Q, Msg, "timeout","infinite") -> ok
 *
 *****************************************************************************/

#include <stdlib.h>
#include <string.h>

#include "Halcon.h"

#include "handle.h"
#include "dict.h"
#include "message.h"

/* ---- queue -------------------------------------------------------------- */

HtsMsgQueue* HtsMsgQueueNew(void)
{
  HtsMsgQueue* q = (HtsMsgQueue*)calloc(1, sizeof(HtsMsgQueue));

  if (q != NULL)
  {
    q->max_size = -1; /* measured: a fresh queue answers max_message_num = -1 */
    InitializeCriticalSection(&q->lock);
    InitializeConditionVariable(&q->ready);
  }
  return q;
}

void HtsMessageDestroy(void* data)
{
  HtsDictDestroy(data);
}

void HtsMessageQueueDestroy(void* data)
{
  HtsMsgQueue*     q = (HtsMsgQueue*)data;
  HtsMsgQueueNode* n;

  if (q == NULL)
    return;
  n = q->head;
  while (n != NULL)
  {
    HtsMsgQueueNode* next = n->next;
    HtsDictDestroy(n->msg);
    free(n);
    n = next;
  }
  DeleteCriticalSection(&q->lock);
  free(q);
}

bool HtsMsgQueuePush(HtsMsgQueue* q, HtsDict* msg)
{
  HtsMsgQueueNode* node;
  HtsDict*         copy;

  if (q == NULL || msg == NULL)
    return false;
  node = (HtsMsgQueueNode*)calloc(1, sizeof(HtsMsgQueueNode));
  if (node == NULL)
    return false;
  copy = HtsDictCopy(msg, NULL, 0);
  if (copy == NULL)
  {
    free(node);
    return false;
  }
  node->msg = copy;
  node->next = NULL;
  EnterCriticalSection(&q->lock);
  /* -1 means unlimited; a finite limit is what makes enqueue_message answer
     2891 "Message queue overflow". The test and the append must see one count. */
  if (q->max_size >= 0 && q->count >= q->max_size)
  {
    LeaveCriticalSection(&q->lock);
    HtsDictDestroy(copy);
    free(node);
    return false;
  }
  if (q->tail != NULL)
    q->tail->next = node;
  else
    q->head = node;
  q->tail = node;
  q->count++;
  WakeConditionVariable(&q->ready);
  LeaveCriticalSection(&q->lock);
  return true;
}

HtsDict* HtsMsgQueuePop(HtsMsgQueue* q)
{
  return HtsMsgQueuePopWait(q, false);
}

/* Same, but a blocking pop waits for a producer instead of spinning.
   dequeue_message ('timeout','infinite') is what the consumer thread of
   producer_consumer calls in a loop; without the wait that thread burned a core
   and its retry raced the producer's push, which corrupted the list. */
HtsDict* HtsMsgQueuePopWait(HtsMsgQueue* q, bool block)
{
  HtsMsgQueueNode* node;
  HtsDict*         msg;

  if (q == NULL)
    return NULL;
  EnterCriticalSection(&q->lock);
  while (block && q->head == NULL)
    SleepConditionVariableCS(&q->ready, &q->lock, INFINITE);
  if (q->head == NULL)
  {
    LeaveCriticalSection(&q->lock);
    return NULL;
  }
  node    = q->head;
  q->head = node->next;
  if (q->head == NULL)
    q->tail = NULL;
  msg = node->msg;
  free(node);
  q->count--;
  LeaveCriticalSection(&q->lock);
  return msg;
}

void HtsMsgQueueClear(HtsMsgQueue* q)
{
  HtsDict* msg;

  if (q == NULL)
    return;
  while ((msg = HtsMsgQueuePop(q)) != NULL)
    HtsDictDestroy(msg);
}