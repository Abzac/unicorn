/*
 * Tiny Code Generator for QEMU
 *
 * Copyright (c) 2008 Fabrice Bellard
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL
 * THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
 * THE SOFTWARE.
 */
#include "qemu/osdep.h"
#include "qemu/host-utils.h"
#include "cpu.h"
#include "exec/helper-proto.h"
#include "exec/cpu_ldst.h"
#include "exec/exec-all.h"
#include "exec/tb-lookup.h"
#include "tcg/tcg.h"

#include <uc_priv.h>

/* 32-bit helpers */

int32_t HELPER(div_i32)(int32_t arg1, int32_t arg2)
{
    return arg1 / arg2;
}

int32_t HELPER(rem_i32)(int32_t arg1, int32_t arg2)
{
    return arg1 % arg2;
}

uint32_t HELPER(divu_i32)(uint32_t arg1, uint32_t arg2)
{
    return arg1 / arg2;
}

uint32_t HELPER(remu_i32)(uint32_t arg1, uint32_t arg2)
{
    return arg1 % arg2;
}

/* 64-bit helpers */

uint64_t HELPER(shl_i64)(uint64_t arg1, uint64_t arg2)
{
    return arg1 << arg2;
}

uint64_t HELPER(shr_i64)(uint64_t arg1, uint64_t arg2)
{
    return arg1 >> arg2;
}

int64_t HELPER(sar_i64)(int64_t arg1, int64_t arg2)
{
    return arg1 >> arg2;
}

int64_t HELPER(div_i64)(int64_t arg1, int64_t arg2)
{
    return arg1 / arg2;
}

int64_t HELPER(rem_i64)(int64_t arg1, int64_t arg2)
{
    return arg1 % arg2;
}

uint64_t HELPER(divu_i64)(uint64_t arg1, uint64_t arg2)
{
    return arg1 / arg2;
}

uint64_t HELPER(remu_i64)(uint64_t arg1, uint64_t arg2)
{
    return arg1 % arg2;
}

uint64_t HELPER(muluh_i64)(uint64_t arg1, uint64_t arg2)
{
    uint64_t l, h;
    mulu64(&l, &h, arg1, arg2);
    return h;
}

int64_t HELPER(mulsh_i64)(int64_t arg1, int64_t arg2)
{
    uint64_t l, h;
    muls64(&l, &h, arg1, arg2);
    return h;
}

uint32_t HELPER(clz_i32)(uint32_t arg, uint32_t zero_val)
{
    return arg ? clz32(arg) : zero_val;
}

uint32_t HELPER(ctz_i32)(uint32_t arg, uint32_t zero_val)
{
    return arg ? ctz32(arg) : zero_val;
}

uint64_t HELPER(clz_i64)(uint64_t arg, uint64_t zero_val)
{
    return arg ? clz64(arg) : zero_val;
}

uint64_t HELPER(ctz_i64)(uint64_t arg, uint64_t zero_val)
{
    return arg ? ctz64(arg) : zero_val;
}

uint32_t HELPER(clrsb_i32)(uint32_t arg)
{
    return clrsb32(arg);
}

uint64_t HELPER(clrsb_i64)(uint64_t arg)
{
    return clrsb64(arg);
}

uint32_t HELPER(ctpop_i32)(uint32_t arg)
{
    return ctpop32(arg);
}

uint64_t HELPER(ctpop_i64)(uint64_t arg)
{
    return ctpop64(arg);
}

void *HELPER(lookup_tb_ptr)(CPUArchState *env)
{
    CPUState *cpu = env_cpu(env);
    TranslationBlock *tb;
    target_ulong cs_base, pc;
    uint32_t flags;
    struct uc_struct *uc = (struct uc_struct *)cpu->uc;

    tb = tb_lookup__cpu_state(cpu, &pc, &cs_base, &flags, curr_cflags());
    if (tb == NULL) {
        return uc->tcg_ctx->code_gen_epilogue;
    }
    return tb->tc.ptr;
}

#ifdef TARGET_ARM
static inline TranslationBlock *
ngvm_ti925_lookup(CPUState *cpu, target_ulong *pc, target_ulong *cs_base,
                     uint32_t *flags, uint32_t cf_mask)
{
    CPUArchState *env = (CPUArchState *)cpu->env_ptr;
    TranslationBlock *tb;
    uint32_t hash;

    uint32_t f = env->hflags;
    *pc = env->regs[15];
    *cs_base = 0;
    FIELD_DP32(f, TBFLAG_A32, VECLEN, env->vfp.vec_len, f);
    FIELD_DP32(f, TBFLAG_A32, VECSTRIDE, env->vfp.vec_stride, f);
    if (env->vfp.xregs[ARM_VFP_FPEXC] & (1u << 30)) {
        FIELD_DP32(f, TBFLAG_A32, VFPEN, 1, f);
    }
    FIELD_DP32(f, TBFLAG_AM32, THUMB, env->thumb, f);
    FIELD_DP32(f, TBFLAG_AM32, CONDEXEC, env->condexec_bits, f);
    if (FIELD_EX32(f, TBFLAG_ANY, SS_ACTIVE) && (env->uncached_cpsr & PSTATE_SS)) {
        FIELD_DP32(f, TBFLAG_ANY, PSTATE_SS, 1, f);
    }
    *flags = f;
    hash = tb_jmp_cache_hash_func(env->uc, *pc);
    tb = cpu->tb_jmp_cache[hash];

    cf_mask &= ~CF_CLUSTER_MASK;
    cf_mask |= ((uint32_t)cpu->cluster_index) << CF_CLUSTER_SHIFT;

    if (likely(tb &&
               tb->pc == *pc &&
               tb->cs_base == *cs_base &&
               tb->flags == *flags &&
               tb->trace_vcpu_dstate == *cpu->trace_dstate &&
               (tb_cflags(tb) & (CF_HASH_MASK | CF_INVALID)) == cf_mask)) {
        return tb;
    }
    tb = tb_htable_lookup(cpu, *pc, *cs_base, *flags, cf_mask);
    if (tb == NULL) {
        return NULL;
    }
    cpu->tb_jmp_cache[hash] = tb;
    return tb;
}


void *HELPER(ngvm_known_lookup)(CPUArchState *env)
{
    CPUState *cpu = env_cpu(env);
    TranslationBlock *tb;
    target_ulong cs_base, pc;
    uint32_t flags;
    struct uc_struct *uc = (struct uc_struct *)cpu->uc;

    tb = ngvm_ti925_lookup(cpu, &pc, &cs_base, &flags, curr_cflags());
    if (tb == NULL) {
        return uc->tcg_ctx->code_gen_epilogue;
    }
    return tb->tc.ptr;
}

static __attribute__((noinline, cold)) void *ngvm_lookup_miss(CPUState *cpu,
        target_ulong pc, uint32_t flags, unsigned cflags, unsigned index)
{
    TranslationBlock *tb = tb_htable_lookup(cpu, pc, 0, flags, cflags);
    if (!tb) {
        return cpu->uc->tcg_ctx->code_gen_epilogue;
    }
    cpu->tb_jmp_cache[index] = tb;
    return tb->tc.ptr;
}

static inline __attribute__((always_inline)) void *ngvm_fixed_page_lookup(
        CPUArchState *env, unsigned page_bits)
{
    CPUState *cpu = env_cpu(env);
    target_ulong pc = env->regs[15];
    unsigned index = tb_jmp_cache_index(pc, page_bits);
    TranslationBlock *tb = cpu->tb_jmp_cache[index];
    unsigned cflags = (curr_cflags() & ~CF_CLUSTER_MASK) |
                      ((uint32_t)cpu->cluster_index << CF_CLUSTER_SHIFT);
    uint32_t f = env->hflags;
    FIELD_DP32(f, TBFLAG_A32, VECLEN, env->vfp.vec_len, f);
    FIELD_DP32(f, TBFLAG_A32, VECSTRIDE, env->vfp.vec_stride, f);
    if (env->vfp.xregs[ARM_VFP_FPEXC] & (1u << 30)) {
        FIELD_DP32(f, TBFLAG_A32, VFPEN, 1, f);
    }
    FIELD_DP32(f, TBFLAG_AM32, THUMB, env->thumb, f);
    FIELD_DP32(f, TBFLAG_AM32, CONDEXEC, env->condexec_bits, f);
    if (FIELD_EX32(f, TBFLAG_ANY, SS_ACTIVE) && (env->uncached_cpsr & PSTATE_SS)) {
        FIELD_DP32(f, TBFLAG_ANY, PSTATE_SS, 1, f);
    }

    if (likely(tb && tb->pc == pc && tb->cs_base == 0 && tb->flags == f &&
               tb->trace_vcpu_dstate == *cpu->trace_dstate &&
               (tb_cflags(tb) & (CF_HASH_MASK | CF_INVALID)) == cflags)) {
        return tb->tc.ptr;
    }
    return ngvm_lookup_miss(cpu, pc, f, cflags, index);
}

void *HELPER(ngvm_lookup_1k)(CPUArchState *env) { return ngvm_fixed_page_lookup(env, 10); }
void *HELPER(ngvm_lookup_4k)(CPUArchState *env) { return ngvm_fixed_page_lookup(env, 12); }

#endif

void HELPER(exit_atomic)(CPUArchState *env)
{
    cpu_loop_exit_atomic(env_cpu(env), GETPC());
}

static inline __attribute__((always_inline)) void ngvm_finish_exit(
        uc_engine *uc, uint32_t in_delay_slot, uintptr_t return_address)
{
    if (cpu_loop_exit_requested(uc->cpu) && !in_delay_slot) {
        // There are stil something we have to before exiting to be compatible with previous behaviors

        // from cpu_tb_exec
        if (uc->nested_level == 1) {
            // Only unlock (allow writing to JIT area) if we are the outmost uc_emu_start
            tb_exec_unlock(uc);
        }
        uc->cpu->tcg_exit_req = 0;

        if (uc->skip_sync_pc_on_exit) {
            uc->skip_sync_pc_on_exit = false;
            cpu_loop_exit(uc->cpu);
        } else {
            cpu_loop_exit_restore(uc->cpu, return_address);
        }
    }
}
#ifdef TARGET_ARM
void HELPER(ngvm_memory_poll)(CPUArchState *env)
{
    ngvm_finish_exit(env->uc, 0, GETPC());
}
#endif
void HELPER(check_exit_request)(void *p, uint32_t in_delay_slot, void *tb_ptr) {
    uc_engine *uc = p;
    if (tb_ptr && uc->ngvm_block_budget && uc->emu_count && !uc->stop_request) {
        TranslationBlock *tb = tb_ptr;
        if (uc->emu_counter >= uc->emu_count) {
            CPU_GET_CLASS(uc->cpu)->synchronize_from_tb(uc->cpu, tb);
            uc_emu_stop(uc);
            uc->skip_sync_pc_on_exit = true;
        } else {
            uc->emu_counter += tb->icount;
        }
    }

    ngvm_finish_exit(uc, in_delay_slot, GETPC());
}