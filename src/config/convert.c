/*
 * An old config, once.
 *
 * When dragonfruit finds a config.conf or config.toml in the user's config
 * directories and no config.wren, it runs dragonfruit-conf2wren
 * (assets/conf2wren.sh) and reads the config.wren it writes from then on. The
 * old file stays as it was. A config.wren that does not parse is renamed to
 * config.wren.failed and the old file is read again; the .failed file also
 * stops a second try, until the user removes it.
 */
#include "mango/config/convert.h"
#include "mango/common/log.h"
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <signal.h>
#include <spawn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

extern char **environ;

#define TOOL "dragonfruit-conf2wren"

// next to this binary (a build tree has its copy there), then where it is
// installed, then PATH. self is this binary, for the tool's own -p runs
static void find_tool(char *tool, size_t size, char *self, size_t self_size) {
	ssize_t n = readlink("/proc/self/exe", self, self_size - 1);
	self[n > 0 ? n : 0] = '\0';
	char *slash = strrchr(self, '/');
	if (slash) {
		snprintf(tool, size, "%.*s/" TOOL, (int)(slash - self), self);
		if (access(tool, X_OK) == 0)
			return;
	}
	snprintf(tool, size, "%s", BINDIR "/" TOOL);
	if (access(tool, X_OK) == 0)
		return;
	snprintf(tool, size, "%s", TOOL); // posix_spawnp looks in PATH
}

// the environment with DRAGONFRUIT=self, so a .toml is read by this binary
static char **tool_env(const char *self, char *entry, size_t size) {
	size_t n = 0;
	while (environ[n])
		n++;
	char **env = calloc(n + 2, sizeof(*env));
	if (!env)
		return NULL;
	size_t k = 0;
	for (size_t i = 0; i < n; i++)
		if (!self[0] || strncmp(environ[i], "DRAGONFRUIT=", 12) != 0)
			env[k++] = environ[i];
	if (self[0]) {
		snprintf(entry, size, "DRAGONFRUIT=%s", self);
		env[k++] = entry;
	}
	return env;
}

// runs the tool with its output in tmp, returns its exit status or -1
static int run_tool(const char *from, const char *tmp) {
	char tool[PATH_MAX], self[PATH_MAX], entry[PATH_MAX + 16];
	find_tool(tool, sizeof(tool), self, sizeof(self));
	int fd = open(tmp, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
	if (fd < 0)
		return -1;
	char **env = tool_env(self, entry, sizeof(entry));
	posix_spawn_file_actions_t actions;
	posix_spawnattr_t attr;
	posix_spawn_file_actions_init(&actions);
	posix_spawn_file_actions_adddup2(&actions, fd, STDOUT_FILENO);
	posix_spawnattr_init(&attr);
	sigset_t none, defaults, blocked, old;
	sigemptyset(&none);
	sigemptyset(&defaults);
	sigaddset(&defaults, SIGCHLD);
	sigaddset(&defaults, SIGPIPE);
	posix_spawnattr_setsigmask(&attr, &none);
	posix_spawnattr_setsigdefault(&attr, &defaults);
	posix_spawnattr_setflags(&attr,
							 POSIX_SPAWN_SETSIGMASK | POSIX_SPAWN_SETSIGDEF);

	// the SIGCHLD handler reaps every child: held off until this one is in
	sigemptyset(&blocked);
	sigaddset(&blocked, SIGCHLD);
	sigprocmask(SIG_BLOCK, &blocked, &old);
	char *argv[] = {tool, (char *)from, NULL};
	pid_t pid;
	int status = -1;
	if (env && posix_spawnp(&pid, tool, &actions, &attr, argv, env) == 0) {
		int got;
		while ((got = waitpid(pid, &status, 0)) < 0 && errno == EINTR)
			;
		if (got != pid || !WIFEXITED(status))
			status = -1;
		else
			status = WEXITSTATUS(status);
	} else {
		mango_error(false, WLR_ERROR, "config: cannot run %s\n", tool);
	}
	sigprocmask(SIG_SETMASK, &old, NULL);

	posix_spawnattr_destroy(&attr);
	posix_spawn_file_actions_destroy(&actions);
	free(env);
	close(fd);
	return status;
}

bool config_convert_to_wren(const char *from, char *out, size_t size) {
	const char *home = getenv("HOME");
	if (!home || !from)
		return false;
	char dir[PATH_MAX], tmp[PATH_MAX + 8], failed[PATH_MAX + 16];
	snprintf(dir, sizeof(dir), "%s/.config", home);
	mkdir(dir, 0755);
	snprintf(dir, sizeof(dir), "%s/.config/dragonfruit", home);
	mkdir(dir, 0755);
	snprintf(out, size, "%s/config.wren", dir);
	snprintf(failed, sizeof(failed), "%s.failed", out);
	if (access(failed, F_OK) == 0)
		return false;
	snprintf(tmp, sizeof(tmp), "%s.new", out);

	int status = run_tool(from, tmp);
	struct stat st;
	if (status != 0 || stat(tmp, &st) != 0 || st.st_size == 0 ||
		rename(tmp, out) != 0) {
		unlink(tmp);
		mango_error(false, WLR_ERROR,
					"config: could not write %s from %s (exit %d), reading %s\n",
					out, from, status, from);
		return false;
	}
	mango_error(false, WLR_INFO,
				"config: wrote %s from %s, it is read from now on and %s is "
				"no longer read\n",
				out, from, from);
	return true;
}

void config_convert_failed(const char *wren, const char *from, char *note,
						   size_t size) {
	char failed[PATH_MAX + 16];
	snprintf(failed, sizeof(failed), "%s.failed", wren);
	rename(wren, failed);
	snprintf(note, size,
			 "config: %s from %s does not parse, renamed it to %s and read %s",
			 wren, from, failed, from);
}
