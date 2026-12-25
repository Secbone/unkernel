// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 Secbone
// The android variant's ashmem device (mm/ashmem_dev.c, KW_ANDROID_ASHMEM) as Android's ashmem
// driver behaved: size and name fixed before the first mapping, protection bits only going, and
// no writable mapping, shared or private, of a read-only region; a region passed to another process.
// mkdir -p vendor/ashmem-probe
// zig cc -target aarch64-linux-musl -mcpu=generic -static -O2 -s test/android/ashmem-device.c -o vendor/ashmem-probe/ashmem-device
// node js/cli.ts --kernel vendor/build-android/bundle/unkernel.wasm --distro none --no-net --mount "$PWD/vendor/ashmem-probe:/mnt:ro" --input '{3}/mnt/ashmem-device\npoweroff\n' --timeout 30
// Check for the success line, not just the exit code: the CLI reports poweroff status.
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#define ASHMEM_NAME_LEN 256
#define ASHMEM_NOT_PURGED 0
#define ASHMEM_IS_PINNED 1
struct ashmem_pin {
	unsigned offset; /* page-aligned */
	unsigned len; /* page-aligned; 0: to the end */
};
#define ASHMEM_SET_NAME _IOW(0x77, 1, char[ASHMEM_NAME_LEN])
#define ASHMEM_GET_NAME _IOR(0x77, 2, char[ASHMEM_NAME_LEN])
#define ASHMEM_SET_SIZE _IOW(0x77, 3, size_t)
#define ASHMEM_GET_SIZE _IO(0x77, 4)
#define ASHMEM_SET_PROT_MASK _IOW(0x77, 5, unsigned long)
#define ASHMEM_GET_PROT_MASK _IO(0x77, 6)
#define ASHMEM_PIN _IOW(0x77, 7, struct ashmem_pin)
#define ASHMEM_UNPIN _IOW(0x77, 8, struct ashmem_pin)
#define ASHMEM_GET_PIN_STATUS _IO(0x77, 9)
#define ASHMEM_PURGE_ALL_CACHES _IO(0x77, 10)
#define ASHMEM_GET_FILE_ID _IOR(0x77, 11, unsigned long)
#define PROT_MASK (PROT_READ | PROT_WRITE | PROT_EXEC)
#define CHECK(expr) do { if (!(expr)) { fprintf(stderr, "%d: %s (errno %d)\n", __LINE__, #expr, errno); return 1; } } while (0)

static int open_region(const char *name, size_t size)
{
	int fd = open("/dev/ashmem", O_RDWR | O_CLOEXEC);

	if (fd < 0)
		return -1;
	if (ioctl(fd, ASHMEM_SET_NAME, name) || ioctl(fd, ASHMEM_SET_SIZE, size)) {
		close(fd);
		return -1;
	}
	return fd;
}

/* What the process that receives the region over a socket sees of it. */
static int receiver(int sock)
{
	char byte;
	struct iovec io = { &byte, 1 };
	union { struct cmsghdr align; char bytes[CMSG_SPACE(sizeof(int))]; } control = { 0 };
	struct msghdr msg = { .msg_iov = &io, .msg_iovlen = 1, .msg_control = control.bytes, .msg_controllen = sizeof(control.bytes) };
	struct cmsghdr *c;
	int fd;
	char name[ASHMEM_NAME_LEN] = { 0 };
	unsigned long id;
	struct ashmem_pin pin = { 0, 4096 };
	struct stat st;

	CHECK(recvmsg(sock, &msg, 0) == 1);
	c = CMSG_FIRSTHDR(&msg);
	CHECK(c && c->cmsg_level == SOL_SOCKET && c->cmsg_type == SCM_RIGHTS);
	memcpy(&fd, CMSG_DATA(c), sizeof(fd));
	CHECK(ioctl(fd, ASHMEM_GET_SIZE, 0) == 4096);
	CHECK(ioctl(fd, ASHMEM_GET_NAME, name) == 0 && !strcmp(name, "kw-ashmem-device-test"));
	CHECK(ioctl(fd, ASHMEM_GET_PROT_MASK, 0) == PROT_READ);
	CHECK(ioctl(fd, ASHMEM_GET_FILE_ID, &id) == 0 && id != 0);
	/* No writable mapping of the read-only region, shared or private. */
	errno = 0;
	CHECK(mmap(NULL, 4096, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0) == MAP_FAILED && errno == EPERM);
	errno = 0;
	CHECK(mmap(NULL, 4096, PROT_READ | PROT_WRITE, MAP_PRIVATE, fd, 0) == MAP_FAILED && errno == EPERM);
	/* Nor protection gained back with mprotect(). */
	char *r = mmap(NULL, 4096, PROT_READ, MAP_SHARED, fd, 0);
	CHECK(r != MAP_FAILED && r[0] == 43);
	CHECK(mprotect(r, 4096, PROT_READ | PROT_WRITE) == -1 && errno == EACCES);
	/* Nothing is ever purged. */
	CHECK(ioctl(fd, ASHMEM_PIN, &pin) == ASHMEM_NOT_PURGED);
	CHECK(ioctl(fd, ASHMEM_GET_PIN_STATUS, &pin) == ASHMEM_IS_PINNED);
	CHECK(ioctl(fd, ASHMEM_UNPIN, &pin) == 0);
	pin.len = 8192;
	CHECK(ioctl(fd, ASHMEM_PIN, &pin) == -1 && errno == EINVAL);
	/* read() sees the pages; write() is not for a region. */
	char page[4096];
	/* The file position is the sender's (a descriptor passed on is the same open file): back to the start. */
	CHECK(lseek(fd, 0, SEEK_END) == 4096 && lseek(fd, 0, SEEK_SET) == 0);
	CHECK(read(fd, page, sizeof(page)) == 4096 && page[0] == 43);
	CHECK(lseek(fd, 0, SEEK_CUR) == 4096 && lseek(fd, 0, SEEK_SET) == 0 && read(fd, page, 1) == 1 && page[0] == 43);
	CHECK(write(fd, "x", 1) == -1 && errno == EINVAL);
	CHECK(fstat(fd, &st) == 0 && S_ISCHR(st.st_mode));
	/* A mapping larger than the region is refused. */
	errno = 0;
	CHECK(mmap(NULL, 8192, PROT_READ, MAP_SHARED, fd, 0) == MAP_FAILED && errno == EINVAL);
	return 0;
}

int main(void)
{
	int pair[2], status, fd, fd2, dev;
	unsigned long id = 0, prot = PROT_MASK;
	struct ashmem_pin pin = { 0, 0 };
	char name[ASHMEM_NAME_LEN] = { 0 };
	char page[4096];

	CHECK((dev = open("/dev/ashmem", O_RDWR | O_CLOEXEC)) >= 0);
	/* A region has no size until it is given one, and cannot be mapped before. */
	CHECK(ioctl(dev, ASHMEM_GET_SIZE, 0) == 0);
	errno = 0;
	CHECK(mmap(NULL, 4096, PROT_READ, MAP_SHARED, dev, 0) == MAP_FAILED && errno == EINVAL);
	CHECK(ioctl(dev, ASHMEM_GET_NAME, name) == 0 && name[0] == '\0');
	CHECK(ioctl(dev, ASHMEM_GET_PROT_MASK, 0) == PROT_MASK);
	CHECK(ioctl(dev, ASHMEM_PURGE_ALL_CACHES, 0) == 0);
	CHECK(ioctl(dev, 0x7701 + 100, 0) == -1 && errno == ENOTTY);
	close(dev);

	CHECK((fd = open_region("kw-ashmem-device-test", 4096)) >= 0);
	CHECK(ioctl(fd, ASHMEM_GET_SIZE, 0) == 4096);
	CHECK(ioctl(fd, ASHMEM_GET_NAME, name) == 0 && !strcmp(name, "kw-ashmem-device-test"));
	CHECK(ioctl(fd, ASHMEM_GET_FILE_ID, &id) == -1 && errno == EINVAL);
	/* Once there is a mapping the size and the name stay. */
	char *w = mmap(NULL, 4096, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
	CHECK(w != MAP_FAILED);
	w[0] = 42;
	CHECK(ioctl(fd, ASHMEM_SET_SIZE, 8192) == -1 && errno == EINVAL);
	CHECK(ioctl(fd, ASHMEM_SET_NAME, "another") == -1 && errno == EINVAL);
	CHECK(ioctl(fd, ASHMEM_GET_FILE_ID, &id) == 0 && id != 0);
	CHECK(ioctl(fd, ASHMEM_GET_PIN_STATUS, &pin) == ASHMEM_IS_PINNED);

	/* Protection bits only go, and what is gone is gone for every mapping. */
	prot = PROT_READ | PROT_WRITE | PROT_EXEC | 0x100;
	CHECK(ioctl(fd, ASHMEM_SET_PROT_MASK, prot) == -1 && errno == EINVAL);
	CHECK(ioctl(fd, ASHMEM_SET_PROT_MASK, PROT_READ) == 0);
	CHECK(ioctl(fd, ASHMEM_GET_PROT_MASK, 0) == PROT_READ);
	CHECK(ioctl(fd, ASHMEM_SET_PROT_MASK, PROT_READ | PROT_WRITE) == -1 && errno == EINVAL);
	errno = 0;
	CHECK(mmap(NULL, 4096, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0) == MAP_FAILED && errno == EPERM);
	errno = 0;
	CHECK(mmap(NULL, 4096, PROT_READ | PROT_WRITE, MAP_PRIVATE, fd, 0) == MAP_FAILED && errno == EPERM);
	errno = 0;
	CHECK(mmap(NULL, 4096, PROT_READ | PROT_EXEC, MAP_SHARED, fd, 0) == MAP_FAILED && errno == EPERM);
	char *r = mmap(NULL, 4096, PROT_READ, MAP_SHARED, fd, 0);
	CHECK(r != MAP_FAILED && r[0] == 42);
	CHECK(mprotect(r, 4096, PROT_READ | PROT_WRITE) == -1 && errno == EACCES);
	w[0] = 43; /* The mapping made before the region was made read-only stays writable. */
	CHECK(r[0] == 43);

	/* A private mapping of a region that is still writable is anonymous memory, as the driver made it. */
	CHECK((fd2 = open_region("kw-ashmem-device-private", 4096)) >= 0);
	char *p = mmap(NULL, 4096, PROT_READ | PROT_WRITE, MAP_SHARED, fd2, 0);
	char *copy = mmap(NULL, 4096, PROT_READ | PROT_WRITE, MAP_PRIVATE, fd2, 0);
	CHECK(p != MAP_FAILED && copy != MAP_FAILED);
	p[0] = 7;
	CHECK(copy[0] == 0);
	copy[0] = 9;
	CHECK(p[0] == 7);
	/* The region is named in the memory map. */
	FILE *maps = fopen("/proc/self/maps", "r");
	char line[512];
	int named = 0;
	while (maps && fgets(line, sizeof(line), maps))
		if (strstr(line, "/dev/ashmem/kw-ashmem-device-test")) {
			named = 1;
			break;
		}
	if (maps)
		fclose(maps);
	CHECK(named);
	CHECK(read(fd, page, sizeof(page)) == 4096 && page[0] == 43);

	/* Fork before the region exists in the child, so its knowledge comes from the descriptor. */
	CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, pair) == 0);
	pid_t child = fork();
	CHECK(child >= 0);
	if (!child) {
		close(pair[0]);
		_exit(receiver(pair[1]));
	}
	close(pair[1]);
	char byte = 0;
	struct iovec io = { &byte, 1 };
	union { struct cmsghdr align; char bytes[CMSG_SPACE(sizeof(int))]; } control = { 0 };
	struct msghdr msg = { .msg_iov = &io, .msg_iovlen = 1, .msg_control = control.bytes, .msg_controllen = sizeof(control.bytes) };
	struct cmsghdr *c = CMSG_FIRSTHDR(&msg);
	c->cmsg_level = SOL_SOCKET;
	c->cmsg_type = SCM_RIGHTS;
	c->cmsg_len = CMSG_LEN(sizeof(fd));
	memcpy(CMSG_DATA(c), &fd, sizeof(fd));
	CHECK(sendmsg(pair[0], &msg, 0) == 1);
	close(pair[0]);
	CHECK(waitpid(child, &status, 0) == child && WIFEXITED(status) && WEXITSTATUS(status) == 0);
	close(fd);
	close(fd2);
	puts("ashmem device: size, name, protection bits and a region passed to another process are as the driver's");
	return 0;
}
