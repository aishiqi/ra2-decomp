// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright 2026 ra2-decomp contributors

// Serves the game's memory to port/inspect/inspector.py on 127.0.0.1, one client thread per connection.
// Requests are text lines: "INFO", "READ <hex address> <length>" (never faults) and requests the
// game answers on its main thread, such as "FILE <name>"; see RA2_Inspect_Handle.

#include <arpa/inet.h>
#include <mach-o/dyld.h>
#include <mach-o/loader.h>
#include <TargetConditionals.h>
#include <mach/mach.h>
#if !TARGET_OS_IPHONE
#include <mach/mach_vm.h>
#endif
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

enum { MAX_READ = 16 << 20 };

// Implemented by the game; runs on the main thread and returns a malloc'd reply, or 0 to refuse.
int RA2_Inspect_Handle(const char *request, void **data, size_t *size);

static pthread_mutex_t CallLock = PTHREAD_MUTEX_INITIALIZER;
static pthread_mutex_t SlotLock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t SlotDone = PTHREAD_COND_INITIALIZER;
static const char *SlotRequest;
static void *SlotData;
static size_t SlotSize;
static int SlotResult;
static int SlotFinished;
static int Serving;

// Runs a pending main-thread request; the game calls this once per message pump.
void RA2_Inspect_Service(void)
{
	if (!Serving) return;
	pthread_mutex_lock(&SlotLock);
	if (SlotRequest != NULL && !SlotFinished) {
		SlotData = NULL;
		SlotSize = 0;
		SlotResult = RA2_Inspect_Handle(SlotRequest, &SlotData, &SlotSize);
		SlotFinished = 1;
		pthread_cond_broadcast(&SlotDone);
	}
	pthread_mutex_unlock(&SlotLock);
}

// Hands request to the main thread and waits up to five seconds for its reply.
static int Call_Main_Thread(const char *request, void **data, size_t *size)
{
	int result = 0;
	pthread_mutex_lock(&CallLock);
	pthread_mutex_lock(&SlotLock);
	SlotRequest = request;
	SlotFinished = 0;
	struct timespec deadline;
	clock_gettime(CLOCK_REALTIME, &deadline);
	deadline.tv_sec += 5;
	while (!SlotFinished) {
		if (pthread_cond_timedwait(&SlotDone, &SlotLock, &deadline) != 0) break;
	}
	if (SlotFinished) {
		result = SlotResult;
		*data = SlotData;
		*size = SlotSize;
	}
	SlotRequest = NULL;
	SlotFinished = 0;
	pthread_mutex_unlock(&SlotLock);
	pthread_mutex_unlock(&CallLock);
	return result;
}

static void Image_UUID(char out[33])
{
	const struct mach_header_64 *header = (const struct mach_header_64 *)_dyld_get_image_header(0);
	const uint8_t *cmd = (const uint8_t *)(header + 1);
	out[0] = 0;
	for (uint32_t i = 0; i < header->ncmds; i++) {
		const struct load_command *lc = (const struct load_command *)cmd;
		if (lc->cmd == LC_UUID) {
			const uint8_t *uuid = ((const struct uuid_command *)lc)->uuid;
			for (int b = 0; b < 16; b++) sprintf(out + b * 2, "%02X", uuid[b]);
			return;
		}
		cmd += lc->cmdsize;
	}
}

static int Send_All(int fd, const void *data, size_t size)
{
	const char *p = (const char *)data;
	while (size > 0) {
		ssize_t n = send(fd, p, size, 0);
		if (n <= 0) return 0;
		p += n;
		size -= (size_t)n;
	}
	return 1;
}

static int Read_Line(int fd, char *line, size_t size)
{
	size_t n = 0;
	while (n + 1 < size) {
		char c;
		if (recv(fd, &c, 1, 0) != 1) return 0;
		if (c == '\n') break;
		if (c != '\r') line[n++] = c;
	}
	line[n] = 0;
	return 1;
}

static void *Client_Thread(void *arg)
{
	int fd = (int)(intptr_t)arg;
	char line[256];
	char *buffer = (char *)malloc(MAX_READ);
	int one = 1;
	setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof(one));

	while (buffer != NULL && Read_Line(fd, line, sizeof(line))) {
		char reply[1200];
		unsigned long long address = 0;
		unsigned long length = 0;
		if (strcmp(line, "INFO") == 0) {
			char uuid[33];
			Image_UUID(uuid);
			snprintf(reply, sizeof(reply), "slide=0x%llx uuid=%s pid=%d path=%s\n",
				(unsigned long long)_dyld_get_image_vmaddr_slide(0), uuid, (int)getpid(),
				_dyld_get_image_name(0));
			if (!Send_All(fd, reply, strlen(reply))) break;
		} else if (sscanf(line, "READ %llx %lu", &address, &length) == 2 && length <= MAX_READ) {
#if TARGET_OS_IPHONE
			vm_size_t got = 0;
			kern_return_t kr = vm_read_overwrite(mach_task_self(), (vm_address_t)address,
				length, (vm_address_t)buffer, &got);
#else
			mach_vm_size_t got = 0;
			kern_return_t kr = mach_vm_read_overwrite(mach_task_self(), (mach_vm_address_t)address,
				length, (mach_vm_address_t)buffer, &got);
#endif
			if (kr != KERN_SUCCESS || got != length) {
				if (!Send_All(fd, "ERR\n", 4)) break;
				continue;
			}
			snprintf(reply, sizeof(reply), "OK %lu\n", length);
			if (!Send_All(fd, reply, strlen(reply)) || !Send_All(fd, buffer, length)) break;
		} else if (strncmp(line, "FILE ", 5) == 0 || strncmp(line, "VIEW ", 5) == 0) {
			void *data = NULL;
			size_t size = 0;
			if (!Call_Main_Thread(line, &data, &size)) {
				free(data);
				if (!Send_All(fd, "ERR\n", 4)) break;
				continue;
			}
			snprintf(reply, sizeof(reply), "OK %lu\n", (unsigned long)size);
			int sent = Send_All(fd, reply, strlen(reply)) && Send_All(fd, data, size);
			free(data);
			if (!sent) break;
		} else {
			if (!Send_All(fd, "ERR\n", 4)) break;
		}
	}
	free(buffer);
	close(fd);
	return NULL;
}

static void *Listen_Thread(void *arg)
{
	int server = (int)(intptr_t)arg;
	for (;;) {
		int fd = accept(server, NULL, NULL);
		if (fd < 0) continue;
		pthread_t thread;
		if (pthread_create(&thread, NULL, Client_Thread, (void *)(intptr_t)fd) == 0) {
			pthread_detach(thread);
		} else {
			close(fd);
		}
	}
	return NULL;
}

// Starts the server when RA2_INSPECT is set; its value is the port ("1" means 5577).
void RA2_Inspect_Start(void)
{
	const char *value = getenv("RA2_INSPECT");
	if (value == NULL || value[0] == 0) return;
	int port = atoi(value);
	if (port <= 1) port = 5577;

	int server = socket(AF_INET, SOCK_STREAM, 0);
	if (server < 0) return;
	int one = 1;
	setsockopt(server, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
	struct sockaddr_in addr;
	memset(&addr, 0, sizeof(addr));
	addr.sin_family = AF_INET;
	addr.sin_port = htons((uint16_t)port);
	addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
	if (bind(server, (struct sockaddr *)&addr, sizeof(addr)) != 0 || listen(server, 4) != 0) {
		fprintf(stderr, "[inspect] cannot listen on 127.0.0.1:%d\n", port);
		close(server);
		return;
	}
	Serving = 1;
	pthread_t thread;
	if (pthread_create(&thread, NULL, Listen_Thread, (void *)(intptr_t)server) != 0) {
		Serving = 0;
		close(server);
		return;
	}
	pthread_detach(thread);
	fprintf(stderr, "[inspect] listening on 127.0.0.1:%d\n", port);
}
