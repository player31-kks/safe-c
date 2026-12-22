#include <mutex.h>
static struct mutex lock = MUTEX_INIT;
static int count _Guarded_by(&lock);
void f(void) { count++; }
