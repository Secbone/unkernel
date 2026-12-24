// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 Secbone
// Android kernel variant: ashmem permissions follow a memfd sent over SCM_RIGHTS.
// mkdir -p vendor/ashmem-probe
// zig cc -target aarch64-linux-musl -mcpu=generic -static -O2 -s test/android/ashmem.c -o vendor/ashmem-probe/ashmem
// node js/cli.ts --kernel vendor/build-android/bundle/unkernel.wasm --distro none --no-net --mount "$PWD/vendor/ashmem-probe:/mnt:ro" --input '{3}/mnt/ashmem\npoweroff\n' --timeout 30
// Check for the success line, not just the exit code: the CLI reports poweroff status.
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>

#define ASHMEM_GET_SIZE _IO('w', 4)
#define ASHMEM_SET_PROT_MASK _IOW('w', 5, unsigned long)
#define ASHMEM_GET_PROT_MASK _IO('w', 6)
#define CHECK(expr) do { if (!(expr)) { fprintf(stderr, "%d: %s (errno %d)\n", __LINE__, #expr, errno); return 1; } } while (0)

static int check(int seals)
{
	int pair[2], status;
	char byte = 0;
	struct iovec io = { &byte, 1 };
	union { struct cmsghdr align; char bytes[CMSG_SPACE(sizeof(int))]; } control = { 0 };
	struct msghdr msg = { .msg_iov = &io, .msg_iovlen = 1,
		.msg_control = control.bytes, .msg_controllen = sizeof(control.bytes) };
	CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, pair) == 0);
	// Fork before creation so the recipient has no inherited fd or mapping.
	pid_t child = fork();
	CHECK(child >= 0);
	if (!child) {
		int fd;
		close(pair[0]);
		CHECK(recvmsg(pair[1], &msg, 0) == 1 && !(msg.msg_flags & MSG_CTRUNC));
		struct cmsghdr *c = CMSG_FIRSTHDR(&msg);
		CHECK(c && c->cmsg_level == SOL_SOCKET && c->cmsg_type == SCM_RIGHTS && c->cmsg_len == CMSG_LEN(sizeof(fd)));
		memcpy(&fd, CMSG_DATA(c), sizeof(fd));
		CHECK(ioctl(fd, ASHMEM_GET_SIZE, 0) == 4096);
		CHECK(ioctl(fd, ASHMEM_GET_PROT_MASK, 0) == (PROT_READ | PROT_EXEC));
		CHECK(ioctl(fd, ASHMEM_SET_PROT_MASK, PROT_READ) == 0);
		CHECK(ioctl(fd, ASHMEM_SET_PROT_MASK, PROT_READ | PROT_WRITE) == -1 && errno == EINVAL);
		CHECK(mmap(NULL, 4096, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0) == MAP_FAILED && errno == EPERM);
		char *p = mmap(NULL, 4096, PROT_READ, MAP_SHARED, fd, 0);
		CHECK(p != MAP_FAILED && p[0] == 42);
		CHECK(mprotect(p, 4096, PROT_READ | PROT_WRITE) == -1 && errno == EACCES);
		// A writable private mapping is a copy, not write access to the shared region.
		volatile char *copy = mmap(NULL, 4096, PROT_READ | PROT_WRITE, MAP_PRIVATE, fd, 0);
		CHECK(copy != MAP_FAILED && copy[0] == 42);
		copy[0] = 17;
		CHECK(copy[0] == 17 && p[0] == 42);
		_exit(0);
	}
	close(pair[1]);
	int fd = memfd_create("ashmem-test", MFD_ALLOW_SEALING);
	CHECK(fd >= 0 && ftruncate(fd, 4096) == 0);
	CHECK(fcntl(fd, F_ADD_SEALS, F_SEAL_GROW | F_SEAL_SHRINK) == 0);
	CHECK(ioctl(fd, ASHMEM_GET_PROT_MASK, 0) == (PROT_READ | PROT_WRITE | PROT_EXEC));
	char *p = mmap(NULL, 4096, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
	CHECK(p != MAP_FAILED);
	if (seals)
		CHECK(fcntl(fd, F_ADD_SEALS, F_SEAL_FUTURE_WRITE | F_SEAL_SEAL) == 0);
	else
		CHECK(ioctl(fd, ASHMEM_SET_PROT_MASK, PROT_READ) == 0);
	CHECK(fcntl(fd, F_GET_SEALS) == (F_SEAL_GROW | F_SEAL_SHRINK | F_SEAL_FUTURE_WRITE | (seals ? F_SEAL_SEAL : 0)));
	p[0] = 42; // Existing producer mappings remain writable.
	struct cmsghdr *c = CMSG_FIRSTHDR(&msg);
	c->cmsg_level = SOL_SOCKET;
	c->cmsg_type = SCM_RIGHTS;
	c->cmsg_len = CMSG_LEN(sizeof(fd));
	memcpy(CMSG_DATA(c), &fd, sizeof(fd));
	CHECK(sendmsg(pair[0], &msg, 0) == 1);
	close(fd);
	close(pair[0]);
	CHECK(waitpid(child, &status, 0) == child && WIFEXITED(status) && WEXITSTATUS(status) == 0);
	CHECK(p[0] == 42);
	munmap(p, 4096);
	return 0;
}

int main(void)
{
	if (check(0) || check(1))
		return 1;
	puts("ashmem: ioctl and fcntl protections survived fd transfer");
	return 0;
}
