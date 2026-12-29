#ifndef FRF_R153C_PAD_RESYNC_H
#define FRF_R153C_PAD_RESYNC_H
static inline int frf_pad_same_receiver(unsigned oldvid,unsigned oldpid,unsigned vid,unsigned pid,unsigned protocol){
    if(oldvid==vid&&oldpid==pid)return 1;
    return protocol==0&&oldvid==0x2563&&vid==0x2563&&
      (oldpid==0x0575||oldpid==0x0576)&&(pid==0x0575||pid==0x0576);
}
static inline int frf_pad_manual_eligible(unsigned proto,unsigned n,unsigned protected_port,unsigned attached){
    return proto==0&&n==1&&!protected_port&&attached;
}
#endif
