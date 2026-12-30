#pragma once
#include <stdbool.h>
#include <stddef.h>

const char *localized(bool english,const char *message);
void local_details(bool english,const char *text,char *dest,size_t capacity);
