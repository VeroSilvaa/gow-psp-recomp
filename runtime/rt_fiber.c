#include "rt_fiber.h"

#include <stdio.h>
#include <stdlib.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

struct RtFiber { void *handle; RtFiberProc proc; void *arg; int is_main; };

static void WINAPI fiber_entry(void *p) {
    RtFiber *f = (RtFiber *)p;
    f->proc(f->arg);
    fprintf(stderr, "rt: fiber procedure returned\n");
    abort();
}

RtFiber *rt_fiber_init_main(void) {
    RtFiber *f = (RtFiber *)calloc(1, sizeof(*f));
    f->handle = ConvertThreadToFiber(NULL);
    f->is_main = 1;
    if (!f->handle) { fprintf(stderr, "rt: ConvertThreadToFiber failed\n"); exit(1); }
    return f;
}

RtFiber *rt_fiber_create(size_t stack_size, RtFiberProc proc, void *arg) {
    RtFiber *f = (RtFiber *)calloc(1, sizeof(*f));
    f->proc = proc;
    f->arg = arg;
    /* Commit little, reserve a lot: recompiled code nests C calls as deeply as the game nests calls */
    f->handle = CreateFiberEx(64 * 1024, stack_size, FIBER_FLAG_FLOAT_SWITCH, fiber_entry, f);
    if (!f->handle) { fprintf(stderr, "rt: CreateFiberEx failed\n"); exit(1); }
    return f;
}

void rt_fiber_switch(RtFiber *from, RtFiber *to) {
    (void)from;
    SwitchToFiber(to->handle);
}

void rt_fiber_delete(RtFiber *f) {
    if (!f) return;
    if (!f->is_main) DeleteFiber(f->handle);
    free(f);
}
void rt_fiber_call_main(void (*fn)(void *), void *arg) { fn(arg); }

#elif defined(__x86_64__) || defined(__aarch64__)
/* Android's libc has no ucontext, and swapcontext makes a system call for the signal mask at every switch: a small
 * switch of our own, which saves what the C calling convention asks a function to keep. */
#include <stdint.h>
#include <sys/mman.h>

struct RtFiber { void *sp; void *stack; size_t size; RtFiberProc proc; void *arg; int is_main; };

void rt_fiber_swap_(void **save_sp, void *to_sp);
void rt_fiber_start_(void);
void rt_call_on_(void (*fn)(void *), void *arg, void *sp);
__attribute__((used, visibility("hidden"))) void rt_fiber_entry_(RtFiber *f);

#if defined(__x86_64__)
__asm__(
    ".text\n.p2align 4\n.globl rt_fiber_swap_\n.hidden rt_fiber_swap_\n.type rt_fiber_swap_,@function\nrt_fiber_swap_:\n"
    "  pushq %rbp\n  pushq %rbx\n  pushq %r12\n  pushq %r13\n  pushq %r14\n  pushq %r15\n"
    "  subq $8, %rsp\n  stmxcsr (%rsp)\n  fnstcw 4(%rsp)\n"
    "  movq %rsp, (%rdi)\n  movq %rsi, %rsp\n"
    "  ldmxcsr (%rsp)\n  fldcw 4(%rsp)\n  addq $8, %rsp\n"
    "  popq %r15\n  popq %r14\n  popq %r13\n  popq %r12\n  popq %rbx\n  popq %rbp\n  ret\n"
    ".size rt_fiber_swap_, .-rt_fiber_swap_\n"
    ".p2align 4\n.globl rt_fiber_start_\n.hidden rt_fiber_start_\n.type rt_fiber_start_,@function\nrt_fiber_start_:\n"
    "  movq %rbx, %rdi\n  xorl %ebp, %ebp\n  call rt_fiber_entry_\n  ud2\n"
    ".size rt_fiber_start_, .-rt_fiber_start_\n"
    ".p2align 4\n.globl rt_call_on_\n.hidden rt_call_on_\n.type rt_call_on_,@function\nrt_call_on_:\n"
    "  pushq %rbp\n  movq %rsp, %rbp\n  movq %rdi, %rax\n  movq %rsi, %rdi\n  movq %rdx, %rsp\n  call *%rax\n"
    "  movq %rbp, %rsp\n  popq %rbp\n  ret\n"
    ".size rt_call_on_, .-rt_call_on_\n");
#else
__asm__(
    ".text\n.p2align 4\n.globl rt_fiber_swap_\n.hidden rt_fiber_swap_\n.type rt_fiber_swap_,%function\nrt_fiber_swap_:\n"
    "  sub sp, sp, #160\n"
    "  stp x19, x20, [sp, #0]\n  stp x21, x22, [sp, #16]\n  stp x23, x24, [sp, #32]\n  stp x25, x26, [sp, #48]\n"
    "  stp x27, x28, [sp, #64]\n  stp x29, x30, [sp, #80]\n"
    "  stp d8, d9, [sp, #96]\n  stp d10, d11, [sp, #112]\n  stp d12, d13, [sp, #128]\n  stp d14, d15, [sp, #144]\n"
    "  mov x9, sp\n  str x9, [x0]\n  mov sp, x1\n"
    "  ldp x19, x20, [sp, #0]\n  ldp x21, x22, [sp, #16]\n  ldp x23, x24, [sp, #32]\n  ldp x25, x26, [sp, #48]\n"
    "  ldp x27, x28, [sp, #64]\n  ldp x29, x30, [sp, #80]\n"
    "  ldp d8, d9, [sp, #96]\n  ldp d10, d11, [sp, #112]\n  ldp d12, d13, [sp, #128]\n  ldp d14, d15, [sp, #144]\n"
    "  add sp, sp, #160\n  ret\n"
    ".size rt_fiber_swap_, .-rt_fiber_swap_\n"
    ".p2align 4\n.globl rt_fiber_start_\n.hidden rt_fiber_start_\n.type rt_fiber_start_,%function\nrt_fiber_start_:\n"
    "  mov x0, x19\n  mov x29, xzr\n  mov x30, xzr\n  bl rt_fiber_entry_\n  brk #1\n"
    ".size rt_fiber_start_, .-rt_fiber_start_\n"
    ".p2align 4\n.globl rt_call_on_\n.hidden rt_call_on_\n.type rt_call_on_,%function\nrt_call_on_:\n"
    "  stp x29, x30, [sp, #-16]!\n  mov x29, sp\n  mov x9, x0\n  mov x0, x1\n  mov sp, x2\n  blr x9\n"
    "  mov sp, x29\n  ldp x29, x30, [sp], #16\n  ret\n"
    ".size rt_call_on_, .-rt_call_on_\n");
#endif

#ifdef __ANDROID__
#include "rt_state.h"
#define SLOTS 1024
#define SLOT ((size_t)16 << 20)
RT_STATE_BEGIN
static RtFiber *g_slot[SLOTS];  /* whose stack each place is */
RT_STATE_END
static uint8_t *g_stacks;
static void *stack_new(RtFiber *f) {
    if (!g_stacks) g_stacks = rt_st_map(RT_FIXED_STACK, SLOTS * SLOT);
    if (g_stacks && f->size <= SLOT)
        for (int i = 0; i < SLOTS; i++) if (!g_slot[i]) { g_slot[i] = f; return g_stacks + (size_t)i * SLOT; }
    return MAP_FAILED;
}
static void stack_free(RtFiber *f) {
    madvise(f->stack, f->size, MADV_DONTNEED);
    g_slot[((uint8_t *)f->stack - g_stacks) / SLOT] = NULL;
}
void rt_fiber_state_stacks(void (*each)(void *lo, size_t size)) {
    for (int i = 0; i < SLOTS; i++) {
        const RtFiber *f = g_slot[i];
        if (f) each(f->sp, (size_t)((uint8_t *)f->stack + f->size - (uint8_t *)f->sp));
    }
}
void rt_fiber_state_drop(void) { if (g_stacks) madvise(g_stacks, SLOTS * SLOT, MADV_DONTNEED); }
#define calloc rt_st_alloc
#define free rt_st_free
#else
#define stack_new(f) mmap(NULL, (f)->size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0)
#define stack_free(f) munmap((f)->stack, (f)->size)
#endif

static RtFiber *g_main_fiber;  /* the one on the thread's own stack */
static int g_on_main = 1;

void rt_fiber_entry_(RtFiber *f) {
    f->proc(f->arg);
    fprintf(stderr, "rt: fiber procedure returned\n");
    abort();
}

RtFiber *rt_fiber_init_main(void) {
    RtFiber *f = (RtFiber *)calloc(1, sizeof(*f));
    f->is_main = 1;
    g_main_fiber = f;
    g_on_main = 1;
    return f;
}

RtFiber *rt_fiber_create(size_t stack_size, RtFiberProc proc, void *arg) {
    RtFiber *f = (RtFiber *)calloc(1, sizeof(*f));
    f->proc = proc;
    f->arg = arg;
    f->size = (stack_size + 0xFFFFu) & ~(size_t)0xFFFFu;
    /* only the pages used take memory; the lowest 64 KB (pages may be 16 KB) stop an overflow */
    f->stack = stack_new(f);
    if (f->stack == MAP_FAILED) { fprintf(stderr, "rt: no memory for a fiber's stack\n"); exit(1); }
    mprotect(f->stack, 0x10000, PROT_NONE);
    uint64_t *top = (uint64_t *)((uint8_t *)f->stack + f->size - 64);  /* 16-byte aligned */
#if defined(__x86_64__)
    uint64_t *sp = top - 8;  /* mxcsr + x87 control word, r15 r14 r13 r12 rbx rbp, return address */
    ((uint32_t *)sp)[0] = 0x1F80u;
    ((uint32_t *)sp)[1] = 0x037Fu;
    sp[5] = (uint64_t)(uintptr_t)f;                /* rbx */
    sp[7] = (uint64_t)(uintptr_t)rt_fiber_start_;  /* leaves rsp = top, aligned for the call in it */
#else
    uint64_t *sp = top - 20;
    sp[0] = (uint64_t)(uintptr_t)f;                 /* x19 */
    sp[11] = (uint64_t)(uintptr_t)rt_fiber_start_;  /* x30 */
#endif
    f->sp = sp;
    return f;
}

void rt_fiber_switch(RtFiber *from, RtFiber *to) {
    g_on_main = to->is_main;
    rt_fiber_swap_(&from->sp, to->sp);
}

void rt_fiber_delete(RtFiber *f) {
    if (!f) return;
    if (f->stack) stack_free(f);
    free(f);
}

/* Android's Java runtime checks that a thread calling it is on the stack it knows: calls that may reach Java (SDL's
 * events, gamepads, sound device, window) leave the fiber for the thread's own stack, below where that one waits. */
void rt_fiber_call_main(void (*fn)(void *), void *arg) {
    if (g_on_main || !g_main_fiber) { fn(arg); return; }
    g_on_main = 1;
    rt_call_on_(fn, arg, (void *)(((uintptr_t)g_main_fiber->sp - 256) & ~(uintptr_t)15));
    g_on_main = 0;
}

#else
#include <stdint.h>
#include <ucontext.h>

struct RtFiber { ucontext_t ctx; void *stack; RtFiberProc proc; void *arg; };

static void fiber_entry(unsigned hi, unsigned lo) {
    RtFiber *f = (RtFiber *)(((uintptr_t)hi << 32) | (uintptr_t)lo);
    f->proc(f->arg);
    fprintf(stderr, "rt: fiber procedure returned\n");
    abort();
}

RtFiber *rt_fiber_init_main(void) {
    return (RtFiber *)calloc(1, sizeof(RtFiber));
}

RtFiber *rt_fiber_create(size_t stack_size, RtFiberProc proc, void *arg) {
    RtFiber *f = (RtFiber *)calloc(1, sizeof(*f));
    f->proc = proc;
    f->arg = arg;
    f->stack = malloc(stack_size);
    getcontext(&f->ctx);
    f->ctx.uc_stack.ss_sp = f->stack;
    f->ctx.uc_stack.ss_size = stack_size;
    uintptr_t p = (uintptr_t)f;
    makecontext(&f->ctx, (void (*)(void))fiber_entry, 2, (unsigned)(p >> 32), (unsigned)p);
    return f;
}

void rt_fiber_switch(RtFiber *from, RtFiber *to) { swapcontext(&from->ctx, &to->ctx); }

void rt_fiber_delete(RtFiber *f) {
    if (!f) return;
    free(f->stack);
    free(f);
}
void rt_fiber_call_main(void (*fn)(void *), void *arg) { fn(arg); }
#endif
