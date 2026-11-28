/* Shared snapshot readiness and registration error codes. */
#ifndef FRF_SNAP_STATUS_H
#define FRF_SNAP_STATUS_H
enum { FRF_SNAP_REG_IDLE=0, FRF_SNAP_REG_READY=1, FRF_SNAP_REG_PENDING=6 };
enum { FRF_SNAP_REG_ARGS=-7, FRF_SNAP_REG_MAP=-8, FRF_SNAP_REG_LIST=-9,
       FRF_SNAP_REG_OWNER=-10, FRF_SNAP_REG_OVERLAP=-11, FRF_SNAP_REG_OFF=-12 };
static inline unsigned frf_snap_status_word(int st,unsigned slots){
    return 0xA500u|(slots<<4)|(st<0?0x80u|((unsigned)(-st)&15u):(unsigned)st&15u);
}
static inline const char *frf_snap_readiness(unsigned slots,unsigned slot,int st){
    if(st==FRF_SNAP_REG_PENDING)return "REGISTERING";
    if(!slots){
        switch(st){
        case FRF_SNAP_REG_ARGS:return "BAD SLOT ARGS";
        case FRF_SNAP_REG_MAP:return "RAM MAP FAIL";
        case FRF_SNAP_REG_LIST:return "MEM LIST FAIL";
        case FRF_SNAP_REG_OWNER:return "MEM OWNER FAIL";
        case FRF_SNAP_REG_OVERLAP:return "MEM OVERLAP";
        case FRF_SNAP_REG_OFF:return "CHIPSET OFF";
        default:return st<0?"REG REFUSED":"RUN START";
        }
    }
    if(slot>slots)return "UNAVAILABLE";
    return 0;
}
#endif
