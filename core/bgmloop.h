// core/bgmloop.h — BGM loops under wine / Proton without the track-length silent gap (see bgmloop.c).
#ifndef RML_BGMLOOP_H
#define RML_BGMLOOP_H
void bgmloop_bringup(void);
int  bgmloop_restarts(void);  // BGM buffer restarts so far (a repeat that landed while the last pass played)   // bring-up, after sym_verify (hooks patch code); bgmloop=auto|on|off
#endif
