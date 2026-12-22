void bump(void);
struct _Capability("mutex") mtx { int state; };
extern struct mtx lock;
void bump(void) _Requires(&lock);
