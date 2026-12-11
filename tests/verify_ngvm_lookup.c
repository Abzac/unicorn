/* Exercise cached indirect jumps between ARM and Thumb code on the TI925T. */
#include <unicorn/unicorn.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

static void check(uc_err e) {
    if (e != UC_ERR_OK) { fprintf(stderr, "%s\n", uc_strerror(e)); exit(1); }
}
static void put(uc_engine *uc, int id, uint32_t v) { check(uc_reg_write(uc,id,&v)); }
static unsigned jump(uc_engine *uc, uint32_t target) {
    uint32_t value=0;
    put(uc,UC_ARM_REG_R2,target);
    put(uc,UC_ARM_REG_LR,0x7000);
    check(uc_emu_start(uc,0x1000,0x7000,0,0));
    check(uc_reg_read(uc,UC_ARM_REG_R0,&value));
    return value;
}
int main(void) {
    const uint32_t arm_target[2]={0xe3a0000b,0xe12fff1e}, bx_r2=0xe12fff12;
    for (unsigned page=1024;page<=4096;page*=2) {
        uc_engine *uc;
        check(uc_open(UC_ARCH_ARM,UC_MODE_ARM,&uc));
        check(uc_ctl_set_page_size(uc,page));
        check(uc_ctl_set_cpu_model(uc,UC_CPU_ARM_TI925T));
        check(uc_ctl_set_tcg_buffer_size(uc,8u<<20));
        check(uc_mem_map(uc,0x1000,0x8000,UC_PROT_ALL));
        check(uc_mem_write(uc,0x1000,&bx_r2,sizeof bx_r2));
        check(uc_mem_write(uc,0x2000,arm_target,sizeof arm_target));
        for (unsigned epoch=0;epoch<8;++epoch) {
            uint16_t thumb_target[2]={(uint16_t)(0x2016+epoch),0x4770};
            check(uc_mem_write(uc,0x4000,thumb_target,sizeof thumb_target));
            check(uc_ctl_remove_cache(uc,0x4000,0x4004));
            for(unsigned i=0;i<32;++i) {
                if(jump(uc,0x2000)!=11 || jump(uc,0x4001)!=22+epoch)return 2;
            }
            check(uc_mem_unmap(uc,0x4000,page));
            check(uc_mem_map(uc,0x4000,page,UC_PROT_ALL));
        }
        uint32_t actual;
        check(uc_ctl_get_page_size(uc,&actual));
        printf("page=%u actual=%u alternating=512 remaps=8\n",page,actual);
        if(actual!=page)return 3;
        check(uc_close(uc));
    }
}
