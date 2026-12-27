// s9spin [seconds]: a target for debugserver/lldb (docs/ios26-27.md, "B3"). Signed with get-task-allow
// (scripts/build-devtools-ios.py), so task_for_pid on it is allowed. Prints its pid, then counts once a second.
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

static volatile unsigned long ticks;

static void tick(void) { ticks++; }

int main(int argc, char **argv)
{
	int seconds = argc > 1 ? atoi(argv[1]) : 300;
	printf("s9spin: pid %d, %d s\n", (int)getpid(), seconds);
	fflush(stdout);
	for (int i = 0; i < seconds; i++) {
		tick();
		sleep(1);
	}
	printf("s9spin: %lu ticks\n", ticks);
	return 0;
}
