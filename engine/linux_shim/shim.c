/* SPDX-License-Identifier: BSD-3-Clause
 * Runtime for kernel.h. One thread calls everything here. */
#include <windows.h>
#include <bcrypt.h>
#include <stdarg.h>
#undef min
#undef max
#include "kernel.h"

int shim_log_level = 1;
void (*shim_pump)(void);
static struct work_struct *work_head;
static unsigned long work_seq;	/* rises with every item queued */
static struct workqueue_struct the_wq;

void shim_log(int level, const char *fmt, ...)
{
	va_list ap;

	if (level > shim_log_level)
		return;
	va_start(ap, fmt);
	vfprintf(stderr, fmt, ap);
	va_end(ap);
}

unsigned long shim_jiffies(void)
{
	return (unsigned long)GetTickCount64();
}

/* Short waits spin on the performance counter; Sleep() is too coarse. */
void shim_sleep_us(unsigned long us)
{
	LARGE_INTEGER f, a, b;

	if (us >= 2000) {
		Sleep((us + 999) / 1000);
		return;
	}
	QueryPerformanceFrequency(&f);
	QueryPerformanceCounter(&a);
	do {
		YieldProcessor();
		QueryPerformanceCounter(&b);
	} while ((b.QuadPart - a.QuadPart) * 1000000 / f.QuadPart < (LONGLONG)us);
}

struct workqueue_struct *shim_wq(void)
{
	return &the_wq;
}

bool shim_queue(struct work_struct *w, unsigned long delay)
{
	struct work_struct **p = &work_head;

	if (w->queued)
		return false;
	w->queued = true;
	w->due = jiffies + delay;
	w->seq = ++work_seq;
	w->next = NULL;
	while (*p)
		p = &(*p)->next;
	*p = w;
	return true;
}

bool shim_cancel(struct work_struct *w)
{
	struct work_struct **p;

	for (p = &work_head; *p; p = &(*p)->next)
		if (*p == w) {
			*p = w->next;
			w->queued = false;
			return true;
		}
	return false;
}

/* Run everything due now. Work queued meanwhile waits for the next call. */
void shim_run(void)
{
	static bool running;
	struct work_struct *w;
	unsigned long now = jiffies;
	unsigned long last = work_seq;

	if (running)
		return;
	running = true;
	for (;;) {
		for (w = work_head; w && (time_after(w->due, now) || time_after(w->seq, last)); w = w->next)
			;
		if (!w)
			break;
		shim_cancel(w);
		w->func(w);
	}
	running = false;
}

void shim_timer_fire(struct work_struct *w)
{
	struct timer_list *t = container_of(w, struct timer_list, work);

	t->fn(t);
}

void shim_wait_step(void)
{
	if (shim_pump)
		shim_pump();
	Sleep(1);
}

u32 get_random_u32(void)
{
	u32 v = 0;

	BCryptGenRandom(NULL, (PUCHAR)&v, sizeof(v), BCRYPT_USE_SYSTEM_PREFERRED_RNG);
	return v;
}

void eth_random_addr(u8 *a)
{
	BCryptGenRandom(NULL, a, 6, BCRYPT_USE_SYSTEM_PREFERRED_RNG);
	a[0] = (u8)((a[0] & 0xfe) | 2);
}

struct sk_buff *alloc_skb(u32 n, gfp_t g)
{
	struct sk_buff *s = calloc(1, sizeof(*s));

	(void)g;
	if (!s)
		return NULL;
	s->head = malloc(n ? n : 1);
	if (!s->head) {
		free(s);
		return NULL;
	}
	s->data = s->tail = s->head;
	s->end = s->head + n;
	s->truesize = n;
	return s;
}

void kfree_skb(struct sk_buff *s)
{
	if (s)
		free(s->head);
	free(s);
}

static void skb_bug(const char *what)
{
	shim_log(0, "skb %s out of bounds\n", what);
	abort();
}

u8 *skb_put(struct sk_buff *s, u32 n)
{
	u8 *p = s->tail;

	if (n > (size_t)(s->end - s->tail))
		skb_bug("put");
	s->tail += n;
	s->len += n;
	return p;
}

u8 *skb_push(struct sk_buff *s, u32 n)
{
	if (n > (size_t)(s->data - s->head))
		skb_bug("push");
	s->data -= n;
	s->len += n;
	return s->data;
}

u8 *skb_pull(struct sk_buff *s, u32 n)
{
	if (n > s->len)
		skb_bug("pull");
	s->data += n;
	s->len -= n;
	return s->data;
}

struct sk_buff *skb_copy(const struct sk_buff *s, gfp_t g)
{
	u32 room = (u32)(s->data - s->head);
	struct sk_buff *n = alloc_skb((u32)(s->end - s->head), g);

	if (!n)
		return NULL;
	skb_reserve(n, (int)room);
	memcpy(skb_put(n, s->len), s->data, s->len);
	memcpy(n->cb, s->cb, sizeof(n->cb));
	n->priority = s->priority;
	n->queue_mapping = s->queue_mapping;
	return n;
}
