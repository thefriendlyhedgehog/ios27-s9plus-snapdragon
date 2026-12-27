/*
 * s9devd: the debug shell's launcher on the S9+ (HANDOFF "The debug loop"). The kernel runs it in place of
 * /usr/libexec/mtmergeprops, a root launchd job with no Mach services that iOS starts once at boot
 * (deny-exec=/usr/libexec/mtmergeprops=/private/var/s9dev/bin/s9devd, s9-exec-dev.patch), and exec-waive=/private/var/s9dev/
 * lets it and everything under /private/var/s9dev run from the Data volume.
 *
 * It makes dropbear's host key on first use, then keeps dropbear running in the foreground on 127.0.0.1:22 (usbmux reaches the
 * device's loopback; the Mac runs iproxy, see dev-ssh.sh): key logins only, from /private/var/s9dev/etc/authorized_keys. If
 * dropbear exits (loopback not up yet, say), it is started again 5 s later. It never exits, so launchd leaves the job alone.
 * Its own lines and dropbear's go to /private/var/s9dev/log/s9devd.log and to syslog (idevicesyslog shows them).
 *
 * Wi-Fi (HANDOFF "Wi-Fi"): a second child watches /private/var/s9dev/run/wifi.addr, which the kernel's Wi-Fi driver writes once it
 * has a DHCP lease, and keeps a second dropbear on that address, port 22 (keys only, as the first), restarting it when the address
 * changes or it exits. That dropbear's own output goes to /dev/null, since it logs client addresses; s9devd logs no address either.
 *
 * GPS: a third child keeps s9gps running (package/s9tools/s9gps.m, the modem's fixes for locationd), but only in a boot whose kernel
 * has the modem's GPS on (sysctl debug.s9gps, s9mss=8) and when bin/s9gps is installed. It prints no place, only counts.
 */
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/sysctl.h>
#include <sys/wait.h>
#include <syslog.h>
#include <time.h>
#include <unistd.h>

#define ROOT "/private/var/s9dev"
#define HOST_KEY ROOT "/etc/dropbear_ed25519_host_key"
#define LOG ROOT "/log/s9devd.log"

static void
say(const char *fmt, ...)
{
	char line[512];
	va_list ap;
	va_start(ap, fmt);
	vsnprintf(line, sizeof(line), fmt, ap);
	va_end(ap);
	syslog(LOG_NOTICE, "%s", line);
	char stamp[32];
	time_t now = time(NULL);
	strftime(stamp, sizeof(stamp), "%Y-%m-%d %H:%M:%S", localtime(&now));
	fprintf(stderr, "%s s9devd[%d]: %s\n", stamp, getpid(), line);
}

/* Run argv to completion; its status, or -1 */
static int
run(char *const argv[])
{
	pid_t pid = fork();
	if (pid < 0) {
		say("fork: %s", strerror(errno));
		return -1;
	}
	if (pid == 0) {
		execv(argv[0], argv);
		fprintf(stderr, "s9devd: exec %s: %s\n", argv[0], strerror(errno));
		_exit(127);
	}
	int status = 0;
	while (waitpid(pid, &status, 0) < 0) {
		if (errno != EINTR) {
			return -1;
		}
	}
	return status;
}

/* The Wi-Fi dropbear: started on the lease's address (only digits and dots are taken from the file), kept running */
static void
wifi_watch(void)
{
	char current[16] = "";
	pid_t child = 0;
	for (unsigned n = 0;; sleep(5)) {
		char addr[16] = "";
		int fd = open(ROOT "/run/wifi.addr", O_RDONLY);
		if (fd >= 0) {
			ssize_t got = read(fd, addr, sizeof(addr) - 1);
			close(fd);
			addr[got > 0 ? got : 0] = 0;
			size_t len = strspn(addr, "0123456789.");
			addr[len] = 0;
			if (len < 7) addr[0] = 0;
		}
		int status;
		if (child > 0 && waitpid(child, &status, WNOHANG) == child) {
			say("wifi: dropbear ended: %s %d", WIFSIGNALED(status) ? "signal" : "status",
			    WIFSIGNALED(status) ? WTERMSIG(status) : WEXITSTATUS(status));
			child = 0;
		}
		if (child > 0 && strcmp(addr, current) != 0) {
			kill(child, SIGTERM);
			waitpid(child, &status, 0);
			child = 0;
			say("wifi: the lease's address changed; dropbear stopped");
		}
		if (child == 0 && addr[0]) {
			char listen[24];
			snprintf(listen, sizeof(listen), "%s:22", addr);
			char *const server[] = {ROOT "/sbin/dropbear", "-F", "-E", "-s", "-p", listen, "-r", HOST_KEY, "-D", ROOT "/etc",
				"-P", ROOT "/run/dropbear-wifi.pid", NULL};
			child = fork();
			if (child == 0) {
				int null = open("/dev/null", O_WRONLY);
				if (null >= 0) {
					dup2(null, STDOUT_FILENO);
					dup2(null, STDERR_FILENO);
					close(null);
				}
				execv(server[0], server);
				_exit(127);
			}
			strlcpy(current, addr, sizeof(current));
			say("wifi: dropbear start %u on the lease's address", ++n);
		}
	}
}

/* s9gps, started again 30 s after it ends */
static void
gps_watch(void)
{
	size_t len = 0;
	if (sysctlbyname("debug.s9gps", NULL, &len, NULL, 0) != 0 || access(ROOT "/bin/s9gps", X_OK) != 0) {
		return;
	}
	for (unsigned n = 1;; n++) {
		char *const gps[] = {ROOT "/bin/s9gps", NULL};
		say("gps: s9gps start %u", n);
		int status = run(gps);
		say("gps: s9gps ended: %s %d", WIFSIGNALED(status) ? "signal" : "status",
		    WIFSIGNALED(status) ? WTERMSIG(status) : WEXITSTATUS(status));
		sleep(30);
	}
}

int
main(void)
{
	signal(SIGPIPE, SIG_IGN);
	umask(022);
	openlog("s9devd", LOG_PID, LOG_DAEMON);
	mkdir(ROOT "/log", 0755);
	mkdir(ROOT "/run", 0755);
	int fd = open(LOG, O_WRONLY | O_CREAT | O_APPEND, 0644);
	if (fd >= 0) {
		dup2(fd, STDOUT_FILENO);
		dup2(fd, STDERR_FILENO);
		close(fd);
	}
	int null = open("/dev/null", O_RDONLY);
	if (null >= 0) {
		dup2(null, STDIN_FILENO);
		close(null);
	}
	setenv("PATH", ROOT "/bin:" ROOT "/sbin:/usr/bin:/bin:/usr/sbin:/sbin:/usr/libexec", 1);
	setenv("HOME", "/var/root", 1);
	say("started, uid %d", getuid());

	struct stat st;
	if (stat(HOST_KEY, &st) != 0) {
		char *const keygen[] = {ROOT "/bin/dropbearkey", "-t", "ed25519", "-f", HOST_KEY, NULL};
		say("making the host key: %d", run(keygen));
	}
	pid_t watcher = fork();
	if (watcher == 0) {
		wifi_watch();
		_exit(0);
	}
	pid_t gps = fork();
	if (gps == 0) {
		gps_watch();
		_exit(0);
	}
	for (unsigned n = 1;; n++) {
		char *const server[] = {ROOT "/sbin/dropbear", "-F", "-E", "-s", "-p", "127.0.0.1:22", "-r", HOST_KEY,
			"-D", ROOT "/etc", "-P", ROOT "/run/dropbear.pid", NULL};
		say("dropbear start %u", n);
		int status = run(server);
		say("dropbear ended: %s %d", WIFSIGNALED(status) ? "signal" : "status",
		    WIFSIGNALED(status) ? WTERMSIG(status) : WEXITSTATUS(status));
		sleep(5);
	}
}
