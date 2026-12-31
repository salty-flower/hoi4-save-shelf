// Include after defining any of these macros. The others expand to nothing.
#ifndef SHELF_OPTION
#define SHELF_OPTION(type, name, initial)
#endif
#ifndef SHELF_CHOICES
#define SHELF_CHOICES(type, name, ...)
#endif
#ifndef SHELF_TEXT
#define SHELF_TEXT(name, initial)
#endif
#ifndef SHELF_LABEL
#define SHELF_LABEL(name, initial)
#endif
#include "settings.def"
#undef SHELF_OPTION
#undef SHELF_CHOICES
#undef SHELF_TEXT
#undef SHELF_LABEL
