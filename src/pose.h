#pragma once
#include "motion.h"
bool pose_save(const char *path,const Actor *a,const Motion *m);
bool pose_read(Bytes bytes,const Actor *a,const Clip *clips,Motion *m);

typedef enum { STUDIO_INVALID, STUDIO_UNSUPPORTED, STUDIO_IK_OFF, STUDIO_STANDING } StudioType;
StudioType studio_targets(Bytes file,V3 targets[13]);
bool studio_apply(Actor *a,const Clip *clips,Motion *m,const V3 targets[13]);
