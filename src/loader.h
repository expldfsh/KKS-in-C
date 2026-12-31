#pragma once
#include "motion.h"
#include <SDL3/SDL.h>

// A request owns its path strings. A negative slot means "use the saved
// outfit". An optional outfit path replaces clothes for this load only.
typedef struct {
    char *root,*card,*outfit;
    int slot,serial;
    Wear wear;
} Request;
typedef struct {
    Request source;
    Actor actor;
    Clip clips[NATIVE_CLIPS];
    const char *error;
} Candidate;

// The UI thread owns pending and may replace it while one job runs.
// The worker builds result in isolation. Only poll_result transfers it to
// the viewer, after joining the worker and checking the request serial.
typedef struct {
    SDL_Thread *thread,*warming;
    SDL_AtomicInt indexing,stop_index;
    char *index_root;
    SDL_AtomicInt serial,done;
    Request pending;
    Candidate *result;
} Loader;

void prepare_index(Loader *l,const char *root);
void finish_index(Loader *l,bool cancel);
bool valid_root(const char *root);
void candidate_free(Candidate *c);
bool request_wear(Loader *l,const char *root,const char *path,int slot,const char *outfit,Wear wear);
bool request(Loader *l,const char *root,const char *path,int slot,const char *outfit);
Candidate *poll_result(Loader *l);
void loader_cancel(Loader *l,bool wait);
bool busy(Loader *l);
