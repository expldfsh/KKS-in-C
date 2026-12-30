#pragma once
#include "motion.h"
bool pose_save(const char *path,const Actor *a,const Motion *m);
bool pose_read(Bytes bytes,const Actor *a,const Clip *clips,Motion *m);
