/* SPDX-License-Identifier: BSD-3-Clause
 * The small part of the Linux kernel API that third_party/rtw88 uses, written
 * for this project. All driver code runs on ONE thread (see shim.c), so locks
 * are no-ops and work items run from shim_run(). */
#ifndef PRINTERWIFI_SHIM_KERNEL_H
#define PRINTERWIFI_SHIM_KERNEL_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>

typedef uint8_t u8;   typedef int8_t s8;
typedef uint16_t u16; typedef int16_t s16;
typedef uint32_t u32; typedef int32_t s32;
typedef uint64_t u64; typedef int64_t s64;
typedef u16 __le16, __be16; typedef u32 __le32, __be32; typedef u64 __le64;
typedef unsigned gfp_t;
typedef long long ssize_t_shim;

#define __packed __attribute__((packed))
#define __aligned(n) __attribute__((aligned(n)))
#define __printf(a, b) __attribute__((format(printf, a, b)))
#define __maybe_unused __attribute__((unused))
#define __always_unused __attribute__((unused))
#define __must_check
#define __iomem
#define __rcu
#define __counted_by(x)
#define __nonstring
#ifndef typeof
#define typeof __typeof__
#endif
#define offsetofend(t, m) (offsetof(t, m) + sizeof(((t *)0)->m))
#define fallthrough __attribute__((fallthrough))
#define likely(x) (x)
#define unlikely(x) (x)
#define EXPORT_SYMBOL(x) _Static_assert(1, "")
#define EXPORT_SYMBOL_GPL(x) _Static_assert(1, "")
#define MODULE_AUTHOR(x) _Static_assert(1, "")
#define MODULE_LICENSE(x) _Static_assert(1, "")
#define MODULE_DESCRIPTION(x) _Static_assert(1, "")
#define MODULE_FIRMWARE(x) _Static_assert(1, "")
#define MODULE_PARM_DESC(a, b) _Static_assert(1, "")
#define module_param_named(a, b, c, d) _Static_assert(1, "")
#define THIS_MODULE NULL
#define IS_ENABLED(x) 0
#define READ_ONCE(x) (x)
#define WRITE_ONCE(x, v) ((x) = (v))

#define ETH_ALEN 6
#define U8_MAX 0xff
#define S8_MAX 127
#define S8_MIN (-128)
#define U16_MAX 0xffff
#define U32_MAX 0xffffffffu
#define PAGE_SIZE 4096
#define GFP_KERNEL 0u
#define GFP_ATOMIC 0u

#ifndef ENOTSUPP
#define ENOTSUPP 524
#endif
#ifndef ESHUTDOWN
#define ESHUTDOWN 108
#endif

/* bits */
#define BITS_PER_LONG 32	/* long is 32 bits on Windows */
#define BIT(n) (1ULL << (n))
#define BIT_ULL(n) (1ULL << (n))
#define GENMASK(h, l) ((~0ULL >> (63 - (h))) & (~0ULL << (l)))
#define GENMASK_ULL GENMASK
#define BITS_TO_LONGS(n) (((n) + BITS_PER_LONG - 1) / BITS_PER_LONG)
#define DECLARE_BITMAP(name, n) unsigned long name[BITS_TO_LONGS(n)]
static inline void set_bit(int n, unsigned long *p) { p[n / 32] |= 1ul << (n % 32); }
static inline void clear_bit(int n, unsigned long *p) { p[n / 32] &= ~(1ul << (n % 32)); }
static inline bool test_bit(int n, const unsigned long *p) { return p[n / 32] >> (n % 32) & 1; }
static inline bool test_and_set_bit(int n, unsigned long *p) { bool r = test_bit(n, p); set_bit(n, p); return r; }
static inline bool test_and_clear_bit(int n, unsigned long *p) { bool r = test_bit(n, p); clear_bit(n, p); return r; }
#define __set_bit set_bit
#define __clear_bit clear_bit
static inline unsigned long find_next_bit(const unsigned long *p, unsigned long n, unsigned long i)
{ for (; i < n; i++) if (test_bit((int)i, p)) return i; return n; }
static inline unsigned long find_first_zero_bit(const unsigned long *p, unsigned long n)
{ unsigned long i; for (i = 0; i < n; i++) if (!test_bit((int)i, p)) return i; return n; }
static inline unsigned long find_next_zero_bit(const unsigned long *p, unsigned long n, unsigned long i)
{ for (; i < n; i++) if (!test_bit((int)i, p)) return i; return n; }
#define find_first_bit(p, n) find_next_bit(p, n, 0)
#define for_each_set_bit(b, p, n) for ((b) = find_next_bit(p, n, 0); (b) < (n); (b) = find_next_bit(p, n, (b) + 1))
static inline void bitmap_zero(unsigned long *p, unsigned n) { memset(p, 0, BITS_TO_LONGS(n) * sizeof(long)); }
static inline unsigned bitmap_weight(const unsigned long *p, unsigned n)
{ unsigned i, c = 0; for (i = 0; i < n; i++) c += test_bit((int)i, p); return c; }
static inline int fls(unsigned x) { return x ? 32 - __builtin_clz(x) : 0; }
static inline int __fls(unsigned x) { return 31 - __builtin_clz(x); }
static inline int __ffs(unsigned x) { return __builtin_ctz(x); }
static inline int ffs_shim(unsigned x) { return __builtin_ffs((int)x); }
#define ffs ffs_shim
#define hweight8(x) __builtin_popcount((u8)(x))
#define hweight16(x) __builtin_popcount((u16)(x))
#define hweight32(x) __builtin_popcount((u32)(x))
static inline s32 sign_extend32(u32 v, int i) { int s = 31 - i; return (s32)(v << s) >> s; }

/* bit fields */
#define __mask_lsb(m) ((m) & -(m))
#define FIELD_GET(m, v) ((u32)(((u64)(v) & (m)) / __mask_lsb((u64)(m))))
#define FIELD_PREP(m, v) ((u32)(((u64)(v) * __mask_lsb((u64)(m))) & (m)))
#define SHIM_BITFIELD(n, t) \
static inline t n##_get_bits(t v, t m) { return (t)((v & m) / __mask_lsb((u64)m)); } \
static inline t n##_encode_bits(t v, t m) { return (t)(((u64)v * __mask_lsb((u64)m)) & m); } \
static inline t n##_replace_bits(t o, t v, t m) { return (t)((o & ~m) | n##_encode_bits(v, m)); } \
static inline void n##p_replace_bits(t *p, t v, t m) { *p = n##_replace_bits(*p, v, m); }
SHIM_BITFIELD(u8, u8) SHIM_BITFIELD(u16, u16) SHIM_BITFIELD(u32, u32)
SHIM_BITFIELD(le16, u16) SHIM_BITFIELD(le32, u32) SHIM_BITFIELD(u64, u64)
SHIM_BITFIELD(le64, u64)
#define __LITTLE_ENDIAN 1234	/* selects bit layouts in the driver headers */
#define __le16_to_cpu(x) ((u16)(x))
#define __le32_to_cpu(x) ((u32)(x))
#define cpu_to_le16(x) ((u16)(x))
#define cpu_to_le32(x) ((u32)(x))
#define cpu_to_le64(x) ((u64)(x))
#define le16_to_cpu(x) ((u16)(x))
#define le32_to_cpu(x) ((u32)(x))
#define le64_to_cpu(x) ((u64)(x))
#define le16_to_cpup(p) (*(const u16 *)(p))
#define le32_to_cpup(p) (*(const u32 *)(p))
#define cpu_to_be16(x) __builtin_bswap16(x)
#define be16_to_cpu(x) __builtin_bswap16(x)
static inline void le16_add_cpu(__le16 *p, u16 v) { *p = (u16)(*p + v); }
static inline u16 get_unaligned_le16(const void *p) { u16 v; memcpy(&v, p, 2); return v; }
static inline u32 get_unaligned_le32(const void *p) { u32 v; memcpy(&v, p, 4); return v; }
static inline u8 bcd2bin(u8 v) { return (u8)((v & 15) + (v >> 4) * 10); }

/* helpers */
#define ARRAY_SIZE(a) (sizeof(a) / sizeof((a)[0]))
#define container_of(p, t, m) ((t *)((char *)(p) - offsetof(t, m)))
#undef min
#undef max
#define min(a, b) ({ __typeof__(a) _a = (a); __typeof__(b) _b = (b); _a < _b ? _a : _b; })
#define max(a, b) ({ __typeof__(a) _a = (a); __typeof__(b) _b = (b); _a > _b ? _a : _b; })
#undef min_t
#undef max_t
#define min_t(t, a, b) ({ t _a = (t)(a); t _b = (t)(b); _a < _b ? _a : _b; })
#define max_t(t, a, b) ({ t _a = (t)(a); t _b = (t)(b); _a > _b ? _a : _b; })
#define min3(a, b, c) min(min(a, b), c)
#define max3(a, b, c) max(max(a, b), c)
#define clamp_t(t, v, l, h) min_t(t, max_t(t, v, l), h)
#define clamp(v, l, h) min_t(__typeof__(v), max_t(__typeof__(v), v, l), h)
#define swap(a, b) do { __typeof__(a) _t = (a); (a) = (b); (b) = _t; } while (0)
#define abs_shim(x) ({ __typeof__(x) _x = (x); _x < 0 ? -_x : _x; })
#define abs_diff(a, b) ({ __typeof__(a) _a = (a); __typeof__(b) _b = (b); _a > _b ? _a - _b : _b - _a; })
#undef abs
#define abs(x) abs_shim(x)
#define round_up(x, y) ((((x) - 1) | ((__typeof__(x))(y) - 1)) + 1)
#define round_down(x, y) ((x) & ~((__typeof__(x))(y) - 1))
#define roundup(x, y) ((((x) + (y) - 1) / (y)) * (y))
#define ALIGN(x, a) round_up(x, a)
#define DIV_ROUND_UP(n, d) (((n) + (d) - 1) / (d))
#define DIV_ROUND_CLOSEST(n, d) (((n) + (d) / 2) / (d))
#define struct_size(p, m, n) (sizeof(*(p)) + sizeof((p)->m[0]) * (n))
#define BUILD_BUG_ON(c) ((void)0)
#define BUILD_BUG_ON_MSG(c, m) ((void)0)
static inline u64 div_u64(u64 a, u32 b) { return a / b; }
static inline s64 div_s64(s64 a, s32 b) { return a / b; }
#define do_div(n, b) ({ u32 _r = (u32)((n) % (b)); (n) /= (b); _r; })
u32 get_random_u32(void);
static inline u32 prandom_u32_shim(void) { return get_random_u32(); }
#define strscpy(d, s, ...) snprintf(d, sizeof(d), "%s", s)
#define scnprintf snprintf

/* log */
struct device { void *priv; };
extern int shim_log_level;	/* 0 errors, 1 warnings, 2 info */
void shim_log(int level, const char *fmt, ...) __printf(2, 3);
#define dev_err(d, ...) ((void)(d), shim_log(0, __VA_ARGS__))
#define dev_warn(d, ...) ((void)(d), shim_log(1, __VA_ARGS__))
#define dev_info(d, ...) ((void)(d), shim_log(2, __VA_ARGS__))
#define dev_dbg(d, ...) ((void)(d))
#define dev_dbg_ratelimited dev_dbg
#define pr_err(...) shim_log(0, __VA_ARGS__)
#define pr_err_once pr_err
#define pr_warn(...) shim_log(1, __VA_ARGS__)
#define KERN_INFO ""
#define KERN_DEBUG ""
#define DUMP_PREFIX_OFFSET 0
#define DUMP_PREFIX_NONE 0
#define print_hex_dump(...) ((void)0)
#define print_hex_dump_bytes(...) ((void)0)
#define WARN(c, ...) ({ bool _c = !!(c); if (_c) shim_log(0, __VA_ARGS__); _c; })
#define WARN_ON(c) WARN(c, "WARN %s:%d %s\n", __func__, __LINE__, #c)
#define WARN_ON_ONCE WARN_ON
#define WARN_ONCE WARN

/* memory */
#define kzalloc(n, g) calloc(1, n)
#define kmalloc(n, g) malloc(n)
#define kcalloc(n, s, g) calloc(n, s)
#define kmalloc_array(n, s, g) calloc(n, s)
#define vmalloc(n) malloc(n)
#define vzalloc(n) calloc(1, n)
#define kfree(p) free((void *)(p))
#define vfree(p) free((void *)(p))
#define kfree_rcu(p, f) free(p)
static inline void *kmemdup(const void *p, size_t n, gfp_t g) { void *r = malloc(n); (void)g; if (r) memcpy(r, p, n); return r; }

/* locks: one driver thread, nothing to do */
typedef struct { int unused; } spinlock_t;
struct mutex { int unused; };
#define spin_lock_init(l) ((void)(l))
#define spin_lock(l) ((void)(l))
#define spin_unlock(l) ((void)(l))
#define spin_lock_bh(l) ((void)(l))
#define spin_unlock_bh(l) ((void)(l))
#define spin_lock_irqsave(l, f) ((void)(l), (f) = 0)
#define spin_unlock_irqrestore(l, f) ((void)(l), (void)(f))
#define mutex_init(l) ((void)(l))
#define mutex_destroy(l) ((void)(l))
#define mutex_lock(l) ((void)(l))
#define mutex_unlock(l) ((void)(l))
#define lockdep_assert_held(l) ((void)(l))
#define rcu_read_lock() ((void)0)
#define rcu_read_unlock() ((void)0)
#define rcu_dereference(p) (p)
#define synchronize_rcu() ((void)0)
#define might_sleep() ((void)0)
typedef struct { int v; } atomic_t;
#define atomic_set(a, x) ((a)->v = (x))
#define atomic_read(a) ((a)->v)
#define atomic_inc(a) ((void)(a)->v++)
#define atomic_inc_return(a) (++(a)->v)

/* time */
#define HZ 1000
#define jiffies shim_jiffies()
unsigned long shim_jiffies(void);
void shim_sleep_us(unsigned long us);
#define msecs_to_jiffies(m) ((unsigned long)(m))
#define usecs_to_jiffies(u) ((unsigned long)DIV_ROUND_UP(u, 1000))
#define jiffies_to_msecs(j) ((unsigned)(j))
#define round_jiffies_relative(j) (j)
#define time_after(a, b) ((long)((b) - (a)) < 0)
#define time_before(a, b) time_after(b, a)
#define time_is_before_jiffies(a) time_after(jiffies, a)
#define udelay(u) shim_sleep_us(u)
#define ndelay(n) ((void)(n))
#define mdelay(m) shim_sleep_us((m) * 1000ul)
#define msleep(m) shim_sleep_us((m) * 1000ul)
#define usleep_range(a, b) shim_sleep_us(a)
#define fsleep(u) shim_sleep_us(u)
#define read_poll_timeout(op, val, cond, sleep_us, timeout_us, before, args...) ({ \
	unsigned long _end = shim_jiffies() + (timeout_us) / 1000 + 2; \
	if (before) shim_sleep_us(sleep_us); \
	for (;;) { \
		(val) = op(args); \
		if (cond) break; \
		if (time_after(shim_jiffies(), _end)) { (val) = op(args); break; } \
		shim_sleep_us(sleep_us); \
	} \
	(cond) ? 0 : -ETIMEDOUT; })
#define read_poll_timeout_atomic read_poll_timeout

/* lists */
struct list_head { struct list_head *next, *prev; };
#define INIT_LIST_HEAD(l) ((l)->next = (l)->prev = (l))
static inline void __list_ins(struct list_head *n, struct list_head *p, struct list_head *x) { n->prev = p; n->next = x; p->next = n; x->prev = n; }
static inline void list_add(struct list_head *n, struct list_head *h) { __list_ins(n, h, h->next); }
static inline void list_add_tail(struct list_head *n, struct list_head *h) { __list_ins(n, h->prev, h); }
static inline void list_del(struct list_head *n) { n->prev->next = n->next; n->next->prev = n->prev; n->next = n->prev = n; }
#define list_del_init list_del
static inline bool list_empty(const struct list_head *h) { return h->next == h; }
static inline void list_move_tail(struct list_head *n, struct list_head *h) { list_del(n); list_add_tail(n, h); }
#define list_entry(p, t, m) container_of(p, t, m)
#define list_first_entry(h, t, m) list_entry((h)->next, t, m)
#define list_first_entry_or_null(h, t, m) (list_empty(h) ? NULL : list_first_entry(h, t, m))
#define list_for_each_entry(p, h, m) \
	for (p = list_entry((h)->next, __typeof__(*p), m); &p->m != (h); p = list_entry(p->m.next, __typeof__(*p), m))
#define list_for_each_entry_safe(p, n, h, m) \
	for (p = list_entry((h)->next, __typeof__(*p), m), n = list_entry(p->m.next, __typeof__(*p), m); \
	     &p->m != (h); p = n, n = list_entry(n->m.next, __typeof__(*n), m))

/* deferred work, run by shim_run() */
struct work_struct { void (*func)(struct work_struct *); struct work_struct *next; bool queued; unsigned long due, seq; };
struct delayed_work { struct work_struct work; };
struct workqueue_struct { int unused; };
#define WQ_UNBOUND 0
#define WQ_HIGHPRI 0
#define WQ_BH 0
#define INIT_WORK(w, f) (*(w) = (struct work_struct){ .func = (f) })
#define INIT_DELAYED_WORK(w, f) ((w)->work = (struct work_struct){ .func = (f) })
#define to_delayed_work(w) container_of(w, struct delayed_work, work)
struct workqueue_struct *shim_wq(void);
#define alloc_workqueue(...) shim_wq()
#define create_singlethread_workqueue(n) shim_wq()
#define destroy_workqueue(w) ((void)(w))
#define flush_workqueue(w) shim_run()
bool shim_queue(struct work_struct *w, unsigned long delay);
bool shim_cancel(struct work_struct *w);
void shim_run(void);
#define queue_work(q, w) ((void)(q), shim_queue(w, 0))
#define schedule_work(w) shim_queue(w, 0)
#define queue_delayed_work(q, w, d) ((void)(q), shim_queue(&(w)->work, d))
#define cancel_work_sync(w) shim_cancel(w)
#define cancel_work(w) shim_cancel(w)
#define cancel_delayed_work_sync(w) shim_cancel(&(w)->work)
#define cancel_delayed_work(w) shim_cancel(&(w)->work)
#define flush_work(w) shim_run()

struct timer_list { struct work_struct work; void (*fn)(struct timer_list *); };
void shim_timer_fire(struct work_struct *w);
#define timer_setup(t, f, fl) ((t)->work = (struct work_struct){ .func = shim_timer_fire }, (t)->fn = (f))
#define mod_timer(t, j) (shim_cancel(&(t)->work), shim_queue(&(t)->work, (j) - jiffies))
#define timer_delete_sync(t) shim_cancel(&(t)->work)
#define timer_delete(t) shim_cancel(&(t)->work)
#define timer_container_of(v, t, f) container_of(t, __typeof__(*v), f)

struct completion { bool done; };
#define init_completion(c) ((c)->done = false)
#define reinit_completion(c) ((c)->done = false)
#define complete(c) ((void)((c)->done = true))
#define complete_all complete
/* Waits pump the USB receive path through this hook; nested work does not run. */
extern void (*shim_pump)(void);
void shim_wait_step(void);
static inline unsigned long wait_for_completion_timeout(struct completion *c, unsigned long t)
{ unsigned long end = jiffies + t; while (!c->done) { if (time_after(jiffies, end)) return 0; shim_wait_step(); } return 1; }
#define wait_for_completion(c) ((void)wait_for_completion_timeout(c, 10000))
typedef struct { int unused; } wait_queue_head_t;
#define init_waitqueue_head(w) ((void)(w))
#define wake_up(w) ((void)(w))
#define wait_event_timeout(w, cond, t) ({ unsigned long _e = jiffies + (t); \
	while (!(cond) && !time_after(jiffies, _e)) shim_wait_step(); (long)!!(cond); })

/* running average, same interface as linux/average.h */
#define DECLARE_EWMA(name, prec, rcp) \
struct ewma_##name { unsigned long internal; }; \
static inline void ewma_##name##_init(struct ewma_##name *e) { e->internal = 0; } \
static inline unsigned long ewma_##name##_read(struct ewma_##name *e) { return e->internal >> (prec); } \
static inline void ewma_##name##_add(struct ewma_##name *e, unsigned long v) \
{ e->internal = (unsigned long)(e->internal ? ((u64)e->internal * ((rcp) - 1) + ((u64)v << (prec))) / (rcp) : (u64)v << (prec)); }

struct firmware { size_t size; const u8 *data; };
extern const char *shim_firmware_path;	/* file handed to the driver; see radio/firmware.c */
int request_firmware_nowait(void *mod, bool uevent, const char *name, struct device *dev, gfp_t g,
			    void *ctx, void (*cb)(const struct firmware *, void *));
void release_firmware(const struct firmware *fw);
#define dev_coredumpv(d, p, n, g) vfree(p)

/* socket buffers */
struct sk_buff {
	struct sk_buff *next, *prev;
	u32 len, truesize;
	u8 *head, *data, *tail, *end;
	u32 priority;
	u16 queue_mapping;
	__be16 protocol;
	char cb[160] __aligned(8);
};
struct sk_buff_head { struct sk_buff *next, *prev; u32 qlen; spinlock_t lock; };
struct sk_buff *alloc_skb(u32 n, gfp_t g);
void kfree_skb(struct sk_buff *s);
u8 *skb_put(struct sk_buff *s, u32 n);
u8 *skb_push(struct sk_buff *s, u32 n);
u8 *skb_pull(struct sk_buff *s, u32 n);
struct sk_buff *skb_copy(const struct sk_buff *s, gfp_t g);
#define dev_alloc_skb(n) alloc_skb(n, 0)
#define dev_kfree_skb kfree_skb
#define dev_kfree_skb_any kfree_skb
static inline void skb_reserve(struct sk_buff *s, int n) { s->data += n; s->tail += n; }
static inline void *skb_put_zero(struct sk_buff *s, u32 n) { return memset(skb_put(s, n), 0, n); }
static inline void *skb_put_data(struct sk_buff *s, const void *p, u32 n) { return memcpy(skb_put(s, n), p, n); }
static inline void skb_queue_head_init(struct sk_buff_head *q) { q->next = q->prev = (struct sk_buff *)q; q->qlen = 0; }
static inline bool skb_queue_empty(const struct sk_buff_head *q) { return q->qlen == 0; }
static inline u32 skb_queue_len(const struct sk_buff_head *q) { return q->qlen; }
static inline void skb_queue_tail(struct sk_buff_head *q, struct sk_buff *s)
{ s->next = (struct sk_buff *)q; s->prev = q->prev; q->prev->next = s; q->prev = s; q->qlen++; }
#define __skb_queue_tail skb_queue_tail
static inline void skb_unlink(struct sk_buff *s, struct sk_buff_head *q)
{ s->prev->next = s->next; s->next->prev = s->prev; s->next = s->prev = NULL; q->qlen--; }
#define __skb_unlink skb_unlink
static inline struct sk_buff *skb_dequeue(struct sk_buff_head *q)
{ struct sk_buff *s = q->next; if (!q->qlen) return NULL; skb_unlink(s, q); return s; }
static inline void skb_queue_purge(struct sk_buff_head *q) { struct sk_buff *s; while ((s = skb_dequeue(q))) kfree_skb(s); }
#define skb_queue_walk_safe(q, s, t) \
	for (s = (q)->next, t = s->next; s != (struct sk_buff *)(q); s = t, t = s->next)
#define skb_get_queue_mapping(s) ((s)->queue_mapping)
#define skb_set_queue_mapping(s, v) ((s)->queue_mapping = (v))

/* Ethernet addresses */
#define ETH_P_PAE 0x888E
static inline void ether_addr_copy(u8 *d, const u8 *s) { memcpy(d, s, 6); }
static inline bool ether_addr_equal(const u8 *a, const u8 *b) { return !memcmp(a, b, 6); }
static inline bool is_multicast_ether_addr(const u8 *a) { return a[0] & 1; }
static inline bool is_zero_ether_addr(const u8 *a) { return !(a[0] | a[1] | a[2] | a[3] | a[4] | a[5]); }
static inline bool is_broadcast_ether_addr(const u8 *a) { return (a[0] & a[1] & a[2] & a[3] & a[4] & a[5]) == 0xff; }
static inline bool is_valid_ether_addr(const u8 *a) { return !is_multicast_ether_addr(a) && !is_zero_ether_addr(a); }
static inline void eth_zero_addr(u8 *a) { memset(a, 0, 6); }
static inline void eth_broadcast_addr(u8 *a) { memset(a, 0xff, 6); }
void eth_random_addr(u8 *a);
static inline void get_random_mask_addr(u8 *b, const u8 *a, const u8 *m)
{ int i; eth_random_addr(b); for (i = 0; i < 6; i++) b[i] = (u8)((b[i] & ~m[i]) | (a[i] & m[i])); }

enum led_brightness { LED_OFF };
struct led_classdev { const char *name; };
enum usb_device_speed { USB_SPEED_UNKNOWN, USB_SPEED_LOW, USB_SPEED_FULL, USB_SPEED_HIGH, USB_SPEED_WIRELESS, USB_SPEED_SUPER };
struct usb_device { enum usb_device_speed speed; void *priv; };
struct usb_interface { int unused; };
struct usb_device_id { int unused; };
struct urb;
#endif
