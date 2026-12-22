#include <mutex.h>
static struct mutex lock = MUTEX_INIT;
void f(void) { mutex_unlock(&lock); }
