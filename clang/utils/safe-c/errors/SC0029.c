#include <signal.h>
#include <stdio.h>
static void on(int s) { (void)s; printf("caught\n"); }
int main(void) { (void)signal(SIGINT, on); return 0; }
