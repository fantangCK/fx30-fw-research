#pragma once
#include <stddef.h>
/* One copied row, UI thread only. Registered does not mean enabled next boot. */
typedef struct { char label[80],value[64]; int registered,enabled,options; } FxMenuRow;
typedef int (*FxMenuSnapshot)(unsigned owner,int option,FxMenuRow *out);
