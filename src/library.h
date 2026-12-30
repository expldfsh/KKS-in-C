#pragma once
#include "data.h"

typedef bool (*Visit)(const char *path,uint64_t size,uint64_t time,void *context);
bool list_level(const char *dir,const char *suffix,Visit files,Visit folders,void *context);
bool walk_files(const char *dir,const char *suffix,Visit callback,void *context);
