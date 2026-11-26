// core/devserver.h — opt-in localhost control server for agents / tests (devserver=PORT in
// rml_loader.cfg, or env RML_DEVSERVER=PORT).  Line protocol; Lua runs on the engine thread only.
#ifndef RML_DEVSERVER_H
#define RML_DEVSERVER_H
void devserver_start(void);
#endif
