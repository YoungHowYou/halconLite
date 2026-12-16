/* message.c test -- message and message queue containers (P4.1)
 *
 * Verified on the shipped runtime with tools/dump_message_ops.py:
 *   create_message()                              -> h
 *   set_message_tuple(Msg,"k",(1,2))              -> ok
 *   enqueue_message(Q,Msg,"timeout","infinite")   -> ok
 * The read side (get_message_tuple / dequeue_message) leaves the shipped
 * process, so HalconLite implements it from the recovered architecture: the
 * message accessors live in the same CDict.c as the dict operators.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "HalconC.h"

static int failures = 0;

#define CHECK(cond)                                                           \
  do                                                                          \
  {                                                                           \
    if (!(cond))                                                              \
    {                                                                         \
      printf("FAIL line %d: %s\n", __LINE__, #cond);                          \
      failures++;                                                             \
    }                                                                         \
  } while (0)

static void mk_s(Htuple* t, char const* s)
{
  F_create_tuple_s(t, s);
}

static void mk_i2(Htuple* t, Hlong a, Hlong b)
{
  F_create_tuple_i(t, a);
  F_resize_tuple(t, 2);
  F_set_i(t, a, 0);
  F_set_i(t, b, 1);
}

int main(void)
{
  Htuple msg = HTUPLE_INITIALIZER;
  Htuple queue = HTUPLE_INITIALIZER;
  Htuple out = HTUPLE_INITIALIZER;

  setvbuf(stdout, NULL, _IONBF, 0);

  /* create_message answers one handle element */
  CHECK(T_create_message(&msg) == H_MSG_OK);
  CHECK(msg.num == 1 && msg.val.type == HANDLE_PAR);

  /* set_message_tuple / get_message_tuple behave like the dict accessors */
  {
    Htuple key = HTUPLE_INITIALIZER;
    Htuple val = HTUPLE_INITIALIZER;
    mk_s(&key, "k");
    mk_i2(&val, 1, 2);
    CHECK(T_set_message_tuple(msg, key, val) == H_MSG_OK);
    CHECK(T_get_message_tuple(msg, key, &out) == H_MSG_OK);
    CHECK(out.num == 2 && out.val.type == MIXED_PAR);
    if (out.num == 2 && out.val.type == MIXED_PAR)
    {
      Hcpar const* cpar = (Hcpar const*)out.elem.cpar;
      CHECK(cpar[0].par.l == 1 && cpar[1].par.l == 2);
    }
    F_destroy_tuple(&out);
    F_destroy_tuple(&key);
    F_destroy_tuple(&val);
  }

  /* get_message_param / set_message_param */
  {
    Htuple gen = HTUPLE_INITIALIZER;
    Htuple key = HTUPLE_INITIALIZER;
    mk_s(&gen, "key_exists");
    mk_s(&key, "k");
    CHECK(T_get_message_param(msg, gen, key, &out) == H_MSG_OK);
    CHECK(out.num == 1 && F_get_i(&out, 0) == 1);
    F_destroy_tuple(&out);
    F_destroy_tuple(&gen);
    F_destroy_tuple(&key);
  }

  /* queue round trip: enqueue the message, dequeue it again */
  {
    Htuple gen = HTUPLE_INITIALIZER;
    Htuple val = HTUPLE_INITIALIZER;
    Htuple got = HTUPLE_INITIALIZER;
    Htuple key = HTUPLE_INITIALIZER;

    CHECK(T_create_message_queue(&queue) == H_MSG_OK);
    CHECK(queue.num == 1 && queue.val.type == HANDLE_PAR);

    mk_s(&gen, "timeout");
    mk_s(&val, "infinite");
    CHECK(T_enqueue_message(queue, msg, gen, val) == H_MSG_OK);

    /* the shipped GenParamName is message_num (verified with hrun -d); a fresh
       queue answers max_message_num = -1 (unlimited) and is_empty = 1 */
    {
      Htuple cgen = HTUPLE_INITIALIZER;
      Htuple mgen = HTUPLE_INITIALIZER;
      mk_s(&cgen, "message_num");
      CHECK(T_get_message_queue_param(queue, cgen, &out) == H_MSG_OK);
      CHECK(out.num == 1 && F_get_i(&out, 0) == 1);
      F_destroy_tuple(&out);
      mk_s(&mgen, "max_message_num");
      CHECK(T_get_message_queue_param(queue, mgen, &out) == H_MSG_OK);
      CHECK(out.num == 1 && F_get_i(&out, 0) == -1);
      F_destroy_tuple(&out);
      F_destroy_tuple(&cgen);
      F_destroy_tuple(&mgen);
    }

    CHECK(T_dequeue_message(queue, gen, val, &got) == H_MSG_OK);
    CHECK(got.num == 1 && got.val.type == HANDLE_PAR);

    mk_s(&key, "k");
    CHECK(T_get_message_tuple(got, key, &out) == H_MSG_OK);
    CHECK(out.num == 2);
    if (out.num == 2 && out.val.type == MIXED_PAR)
    {
      Hcpar const* cpar = (Hcpar const*)out.elem.cpar;
      CHECK(cpar[0].par.l == 1 && cpar[1].par.l == 2);
    }
    F_destroy_tuple(&out);

    /* the queue is empty again */
    {
      Htuple cgen = HTUPLE_INITIALIZER;
      mk_s(&cgen, "message_num");
      CHECK(T_get_message_queue_param(queue, cgen, &out) == H_MSG_OK);
      CHECK(out.num == 1 && F_get_i(&out, 0) == 0);
      F_destroy_tuple(&out);
      mk_s(&cgen, "is_empty");
      CHECK(T_get_message_queue_param(queue, cgen, &out) == H_MSG_OK);
      CHECK(out.num == 1 && F_get_i(&out, 0) == 1);
      F_destroy_tuple(&out);
      F_destroy_tuple(&cgen);
    }

    /* An empty queue answers immediately unless the caller asked for
       'timeout','infinite'. The shipped operator waits in that case, which is
       what the consumer thread of producer_consumer.hdpl relies on: it loops on
       dequeue_message (QueueMessages, 'timeout', 'infinite', MessageData) and a
       non blocking answer would hand it an empty message. Checked here with a
       finite timeout, which is the non blocking form. */
    {
      Htuple empty  = HTUPLE_INITIALIZER;
      Htuple nowait = HTUPLE_INITIALIZER;

      mk_s(&nowait, "0");
      CHECK(T_dequeue_message(queue, gen, nowait, &empty) == H_MSG_OK);
      CHECK(empty.num == 0);
      F_destroy_tuple(&empty);
      F_destroy_tuple(&nowait);
    }

    CHECK(T_clear_message_queue(queue) == H_MSG_OK);
    CHECK(T_clear_message(got) == H_MSG_OK);
    F_destroy_tuple(&got);
    F_destroy_tuple(&key);
    F_destroy_tuple(&gen);
    F_destroy_tuple(&val);
  }

  CHECK(T_clear_message(msg) == H_MSG_OK);
  F_destroy_tuple(&msg);
  F_destroy_tuple(&queue);

  if (failures == 0)
  {
    printf("message: OK\n");
    return 0;
  }
  printf("message: %d failure(s)\n", failures);
  return 1;
}