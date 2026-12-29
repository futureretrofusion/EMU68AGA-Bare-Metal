/* Save state results, as the OSD shows them. */
#ifndef FRF_SNAP_STATUS_H
#define FRF_SNAP_STATUS_H
enum {
    SNAP_ST_IDLE=0, SNAP_ST_SAVING=2, SNAP_ST_SAVED=3, SNAP_ST_LOADED=4, SNAP_ST_LOADING=5,
    SNAP_ST_NO_GAME=-1,  SNAP_ST_NO_LIST=-2, SNAP_ST_TOO_BIG=-3, SNAP_ST_OTHER=-4,
    SNAP_ST_MOVED=-5,    SNAP_ST_EMPTY=-6,   SNAP_ST_NO_RAM=-7,  SNAP_ST_OFF=-8,
    SNAP_ST_DAMAGED=-9,  SNAP_ST_TWO=-10,
    SNAP_ST_BUSY_CPU=-11, SNAP_ST_BUSY_BLIT=-12, SNAP_ST_BUSY_KEYS=-13,
    SNAP_ST_BUSY_DISK=-14, SNAP_ST_BUSY_VIDEO=-15
};
static inline int frf_snap_is_busy(int st){return st<=SNAP_ST_BUSY_CPU&&st>=SNAP_ST_BUSY_VIDEO;}
static inline unsigned frf_snap_status_word(int st,unsigned slots){
    return 0xA500u|(slots<<4)|(st<0?0x80u|((unsigned)(-st)&15u):(unsigned)st&15u);
}
static inline const char *frf_snap_error_text(int st){
    switch(st){
    case SNAP_ST_NO_GAME:   return "No WHDLoad game";
    case SNAP_ST_NO_LIST:   return "No memory list";
    case SNAP_ST_TOO_BIG:   return "Game too big";
    case SNAP_ST_OTHER:     return "Another game's";
    case SNAP_ST_MOVED:     return "Game is at another address";
    case SNAP_ST_EMPTY:     return "Empty";
    case SNAP_ST_NO_RAM:    return "No memory for slots";
    case SNAP_ST_OFF:       return "Chipset off";
    case SNAP_ST_DAMAGED:   return "Slot damaged";
    case SNAP_ST_TWO:       return "Two games found";
    case SNAP_ST_BUSY_CPU:  return "Busy: CPU";
    case SNAP_ST_BUSY_BLIT: return "Busy: blitter";
    case SNAP_ST_BUSY_KEYS: return "Busy: keyboard";
    case SNAP_ST_BUSY_DISK: return "Busy: disk";
    case SNAP_ST_BUSY_VIDEO:return "Busy: video";
    default:                return "Failed";
    }
}
#endif
