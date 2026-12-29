// The few things the C library expects from a system. Linked into every app.
static int error;
int *__errno(void) { return &error; }
